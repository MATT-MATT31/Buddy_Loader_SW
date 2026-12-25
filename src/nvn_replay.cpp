#include "nvn_replay.hpp"
#include "gfx_vulkan.hpp"
#include <fstream>

uint64_t ShaderCache::hash_key(const uint8_t* data, size_t size, ShaderStage stage) {
    uint64_t h = 14695981039346656037ull;
    h ^= static_cast<uint64_t>(stage);
    h *= 1099511628211ull;
    for (size_t i = 0; i < size; ++i) {
        h ^= data[i];
        h *= 1099511628211ull;
    }
    return h;
}

bool ShaderCache::get_or_compile(const uint8_t* bytecode, size_t size, ShaderStage stage,
                                 std::vector<uint32_t>& out_spirv, bool& out_cache_hit,
                                 std::string& out_error) {
    if (!bytecode || size == 0) {
        out_error = "Empty shader bytecode";
        out_cache_hit = false;
        return false;
    }

    uint64_t key = hash_key(bytecode, size, stage);
    auto it = cache_.find(key);
    if (it != cache_.end()) {
        out_spirv = it->second;
        out_cache_hit = true;
        ++hits_;
        return true;
    }

    out_cache_hit = false;
    ++misses_;
    MaxwellTranslateResult res = translate_maxwell_to_spirv(bytecode, size, stage);
    if (!res.ok) {
        out_error = res.error;
        return false;
    }

    cache_[key] = res.spirv_words;
    out_spirv = std::move(res.spirv_words);
    return true;
}

void NvnReplayQueue::cmd_set_viewport(uint32_t width, uint32_t height) {
    cmds_.push_back({NvnCmdType::SetViewport, width, height, 0});
}

void NvnReplayQueue::cmd_bind_shader(uint64_t shader_module_id) {
    cmds_.push_back({NvnCmdType::BindShader, 0, 0, shader_module_id});
}

void NvnReplayQueue::cmd_draw_arrays(uint32_t vertex_count, uint32_t instance_count) {
    cmds_.push_back({NvnCmdType::DrawArrays, vertex_count, instance_count, 0});
}

void NvnReplayQueue::cmd_present() {
    cmds_.push_back({NvnCmdType::Present, 0, 0, 0});
}

size_t NvnReplayQueue::replay(VulkanGraphicsBackend& backend) {
    size_t executed = 0;
    bool in_frame = false;

    for (const auto& cmd : cmds_) {
        switch (cmd.type) {
            case NvnCmdType::SetViewport:
                if (cmd.a == last_vp_w_ && cmd.b == last_vp_h_) {
                    ++redundant_skipped_;
                    continue;
                }
                last_vp_w_ = cmd.a;
                last_vp_h_ = cmd.b;
                if (!in_frame) {
                    backend.begin_frame();
                    in_frame = true;
                }
                break;
            case NvnCmdType::BindShader:
                if (cmd.handle == last_shader_) {
                    ++redundant_skipped_;
                    continue;
                }
                last_shader_ = cmd.handle;
                if (!in_frame) {
                    backend.begin_frame();
                    in_frame = true;
                }
                break;
            case NvnCmdType::DrawArrays:
                if (!in_frame) {
                    backend.begin_frame();
                    in_frame = true;
                }
                backend.submit_draw(cmd.a, cmd.b);
                break;
            case NvnCmdType::Present:
                backend.end_frame_and_present();
                in_frame = false;
                // Reset per-frame tracked state on present boundary.
                last_vp_w_ = 0;
                last_vp_h_ = 0;
                last_shader_ = 0;
                break;
        }
        ++executed;
    }

    cmds_.clear();
    return executed;
}

namespace {
constexpr uint32_t kShaderCacheMagic = 0x4353584Eu; // "NXSC"
constexpr uint32_t kShaderCacheVersion = 1;
} // namespace

bool ShaderCache::save_to_file(const std::string& path, std::string& out_error) const {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        out_error = "Failed to open shader cache for writing: " + path;
        return false;
    }
    uint32_t magic = kShaderCacheMagic;
    uint32_t version = kShaderCacheVersion;
    uint64_t count = static_cast<uint64_t>(cache_.size());
    ofs.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
    ofs.write(reinterpret_cast<const char*>(&version), sizeof(version));
    ofs.write(reinterpret_cast<const char*>(&count), sizeof(count));

    for (const auto& kv : cache_) {
        uint64_t key = kv.first;
        uint64_t word_count = static_cast<uint64_t>(kv.second.size());
        ofs.write(reinterpret_cast<const char*>(&key), sizeof(key));
        ofs.write(reinterpret_cast<const char*>(&word_count), sizeof(word_count));
        if (word_count > 0) {
            ofs.write(reinterpret_cast<const char*>(kv.second.data()),
                      static_cast<std::streamsize>(word_count * sizeof(uint32_t)));
        }
    }
    return ofs.good();
}

bool ShaderCache::load_from_file(const std::string& path, std::string& out_error) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        out_error = "Shader cache not found";
        return false;
    }
    uint32_t magic = 0, version = 0;
    uint64_t count = 0;
    if (!ifs.read(reinterpret_cast<char*>(&magic), sizeof(magic)) ||
        !ifs.read(reinterpret_cast<char*>(&version), sizeof(version)) ||
        !ifs.read(reinterpret_cast<char*>(&count), sizeof(count))) {
        out_error = "Shader cache header truncated";
        return false;
    }
    if (magic != kShaderCacheMagic || version != kShaderCacheVersion) {
        out_error = "Shader cache magic/version mismatch";
        return false;
    }

    for (uint64_t i = 0; i < count; ++i) {
        uint64_t key = 0, word_count = 0;
        if (!ifs.read(reinterpret_cast<char*>(&key), sizeof(key)) ||
            !ifs.read(reinterpret_cast<char*>(&word_count), sizeof(word_count))) {
            out_error = "Shader cache entry truncated";
            return false;
        }
        std::vector<uint32_t> words(static_cast<size_t>(word_count));
        if (word_count > 0 &&
            !ifs.read(reinterpret_cast<char*>(words.data()),
                      static_cast<std::streamsize>(word_count * sizeof(uint32_t)))) {
            out_error = "Shader cache payload truncated";
            return false;
        }
        cache_[key] = std::move(words);
    }
    return true;
}
