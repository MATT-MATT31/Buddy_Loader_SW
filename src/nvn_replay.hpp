#pragma once

#include "gpu_maxwell_spirv.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class VulkanGraphicsBackend;

class ShaderCache {
public:
    bool get_or_compile(const uint8_t* bytecode, size_t size, ShaderStage stage,
                        std::vector<uint32_t>& out_spirv, bool& out_cache_hit,
                        std::string& out_error);

    size_t entries() const { return cache_.size(); }
    size_t hits() const { return hits_; }
    size_t misses() const { return misses_; }

    // Persists compiled SPIR-V shaders to disk (prevents runtime stutter on Mali GPUs).
    bool save_to_file(const std::string& path, std::string& out_error) const;
    bool load_from_file(const std::string& path, std::string& out_error);

private:
    static uint64_t hash_key(const uint8_t* data, size_t size, ShaderStage stage);

    std::unordered_map<uint64_t, std::vector<uint32_t>> cache_;
    size_t hits_ = 0;
    size_t misses_ = 0;
};

enum class NvnCmdType {
    SetViewport,
    BindShader,
    DrawArrays,
    Present,
};

struct NvnCommand {
    NvnCmdType type = NvnCmdType::DrawArrays;
    uint32_t a = 0;
    uint32_t b = 0;
    uint64_t handle = 0;
};

// Lightweight NVN command-buffer recorder with state-change deduplication.
class NvnReplayQueue {
public:
    void cmd_set_viewport(uint32_t width, uint32_t height);
    void cmd_bind_shader(uint64_t shader_module_id);
    void cmd_draw_arrays(uint32_t vertex_count, uint32_t instance_count);
    void cmd_present();

    size_t replay(VulkanGraphicsBackend& backend);
    void clear() { cmds_.clear(); }
    size_t pending() const { return cmds_.size(); }
    size_t redundant_skipped() const { return redundant_skipped_; }

private:
    std::vector<NvnCommand> cmds_;
    uint32_t last_vp_w_ = 0;
    uint32_t last_vp_h_ = 0;
    uint64_t last_shader_ = 0;
    size_t redundant_skipped_ = 0;
};
