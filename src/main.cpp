#include "aarch64_patcher.hpp"
#include "device_preset.hpp"
#include "gfx_vulkan.hpp"
#include "gpu_maxwell_spirv.hpp"
#include "hle_horizon.hpp"
#include "hle_nnsdk.hpp"
#include "mod0_linker.hpp"
#include "nso_loader.hpp"
#include "nvn_replay.hpp"
#include "patch_cache.hpp"
#include "platform_audio_input.hpp"
#include "port_manifest.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

void write_u32_le(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFF);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

void write_u64_le(std::vector<uint8_t>& buf, size_t off, uint64_t v) {
    std::memcpy(buf.data() + off, &v, sizeof(v));
}

std::vector<uint8_t> make_synthetic_nso() {
    const uint32_t text_off = 0x100;
    const uint32_t text_size = 0x60;
    const uint32_t data_off = 0x200;
    const uint32_t data_mem = 0x1000;
    const uint32_t data_size = 0x100;

    std::vector<uint8_t> raw(data_off + data_size, 0);

    std::memcpy(raw.data(), "NSO0", 4);
    write_u32_le(raw, 0x0C, 0);
    write_u32_le(raw, 0x10, text_off);
    write_u32_le(raw, 0x14, 0x0000);
    write_u32_le(raw, 0x18, text_size);
    write_u32_le(raw, 0x20, text_off + text_size);
    write_u32_le(raw, 0x24, 0x0800);
    write_u32_le(raw, 0x28, 0);
    write_u32_le(raw, 0x30, data_off);
    write_u32_le(raw, 0x34, data_mem);
    write_u32_le(raw, 0x38, data_size);
    write_u32_le(raw, 0x3C, 0x1000);

    write_u32_le(raw, text_off + 0x00, 0xD503201Fu); // nop
    write_u32_le(raw, text_off + 0x04, 0x00000020u); // MOD0 relative offset
    write_u32_le(raw, text_off + 0x08, 0xD53BD060u); // mrs x0, TPIDRRO_EL0
    write_u32_le(raw, text_off + 0x0C, 0xD53BD041u); // mrs x1, TPIDR_EL0
    write_u32_le(raw, text_off + 0x10, 0xD4000521u); // svc #0x29 (GetInfo)
    write_u32_le(raw, text_off + 0x14, 0xD40000E1u); // svc #0x07 (ExitProcess)
    write_u32_le(raw, text_off + 0x18, 0xD65F03C0u); // ret

    const uint32_t mod0 = text_off + 0x20;
    std::memcpy(raw.data() + mod0, "MOD0", 4);
    write_u32_le(raw, mod0 + 0x04, static_cast<uint32_t>(data_mem - 0x20));
    write_u32_le(raw, mod0 + 0x08, 0x10E0);
    write_u32_le(raw, mod0 + 0x0C, 0x20E0);

    write_u64_le(raw, data_off + 0x00, 7);      write_u64_le(raw, data_off + 0x08, 0x1040);
    write_u64_le(raw, data_off + 0x10, 8);      write_u64_le(raw, data_off + 0x18, 24);
    write_u64_le(raw, data_off + 0x20, 9);      write_u64_le(raw, data_off + 0x28, 24);
    write_u64_le(raw, data_off + 0x30, 0);      write_u64_le(raw, data_off + 0x38, 0);

    write_u64_le(raw, data_off + 0x40, 0x1080);
    write_u64_le(raw, data_off + 0x48, 1027);
    write_u64_le(raw, data_off + 0x50, 0x1234);

    return raw;
}

} // namespace

int main(int argc, char** argv) {
    bool self_test = false;
    std::string input_path;
    DevicePreset preset = get_device_preset(DevicePresetId::Default);

    for (int i = 1; i < argc; ++i) {
        std::string arg(argv[i]);
        if (arg == "--self-test") {
            self_test = true;
        } else if (arg.rfind("--preset=", 0) == 0) {
            preset = parse_device_preset(arg.substr(9));
        } else {
            input_path = arg;
        }
    }

    if (!self_test && input_path.empty()) {
        std::printf("Usage: %s [--preset=default|helio-g100|adreno] <path/to/main.nso | --self-test>\n", argv[0]);
        return 1;
    }

    std::printf("[Preset] %s | %ux%u @ %u fps | max_threads=%u | persistent_shaders=%d\n",
                preset.name.c_str(), preset.render_width, preset.render_height,
                preset.target_fps, preset.max_scan_threads,
                preset.persistent_shader_cache ? 1 : 0);

    NsoImage img;
    std::string err;
    bool ok = self_test
        ? load_nso_from_buffer(make_synthetic_nso(), img, err)
        : load_nso_from_file(input_path, img, err);

    if (!ok) {
        std::fprintf(stderr, "Load error: %s\n", err.c_str());
        return 1;
    }

    PatchReport patch_report = scan_text_for_patches(img.text.data(), img.text.size());
    size_t tramp_bytes = estimate_trampoline_bytes(patch_report) + 64;
    if (!map_nso_image(img, tramp_bytes, err)) {
        std::fprintf(stderr, "Map error: %s\n", err.c_str());
        return 1;
    }

    NnSdkRegistry nnsdk;
    LinkReport link_report;
    if (!link_nso_mod0(img, [&](const std::string& name) { return nnsdk.resolve(name); },
                       link_report, err)) {
        std::fprintf(stderr, "Link error: %s\n", err.c_str());
        return 1;
    }

    if (!apply_aarch64_patches(img, patch_report, err) || !finalize_nso_permissions(img, err)) {
        std::fprintf(stderr, "Patch/protect error: %s\n", err.c_str());
        return 1;
    }

    std::printf("[NSO]    .text=%zu B .data=%zu B .bss=%u B | MOD0=%d rela=%zu\n",
                img.text.size(), img.data.size(), img.bss_size,
                link_report.mod0.found ? 1 : 0, link_report.rela_applied);
    std::printf("[Patch]  %zu SVC (192B) + %zu TLS fast-path (64B) -> %zu B used (saved %zu B)\n",
                patch_report.svc_count, patch_report.tls_count,
                patch_report.trampoline_bytes_used, patch_report.fast_path_bytes_saved);

    PortManifestData manifest;
    manifest.module_name = img.module_name;
    manifest.text_bytes = img.text.size();
    manifest.rodata_bytes = img.rodata.size();
    manifest.data_bytes = img.data.size();
    manifest.bss_bytes = img.bss_size;
    manifest.mod0_found = link_report.mod0.found;
    manifest.rela_applied = link_report.rela_applied;
    manifest.svc_sites = patch_report.svc_count;
    manifest.tls_sites = patch_report.tls_count;
    manifest.trampoline_bytes_used = patch_report.trampoline_bytes_used;
    manifest.fast_path_bytes_saved = patch_report.fast_path_bytes_saved;
    manifest.device_preset = preset.name;
    manifest.render_width = preset.render_width;
    manifest.render_height = preset.render_height;
    manifest.target_fps = preset.target_fps;
    manifest.max_scan_threads = preset.max_scan_threads;

    if (self_test) {
        uint64_t relocated = 0;
        std::memcpy(&relocated, img.mapped_base + 0x1080, sizeof(relocated));
        uint64_t expected = reinterpret_cast<uint64_t>(img.mapped_base) + 0x1234;
        std::printf("[MOD0]   R_AARCH64_RELATIVE ok=%d\n", relocated == expected ? 1 : 0);

        // Compile Maxwell shader, persist to disk, reload into fresh cache -> instant hit!
        ShaderCache sc;
        std::vector<uint8_t> maxwell(32, 0);
        write_u64_le(maxwell, 8,  0x50B0000000000000ull); // NOP
        write_u64_le(maxwell, 16, 0xE300000000000000ull); // EXIT

        std::vector<uint32_t> spv;
        bool hit1 = false, hit2 = false;
        std::string sc_err;
        std::string cache_file = "/tmp/" + preset.shader_cache_path;

        sc.get_or_compile(maxwell.data(), maxwell.size(), ShaderStage::Fragment, spv, hit1, sc_err);
        bool sc_saved = sc.save_to_file(cache_file, sc_err);

        ShaderCache sc_reloaded;
        bool sc_loaded = sc_reloaded.load_from_file(cache_file, sc_err);
        sc_reloaded.get_or_compile(maxwell.data(), maxwell.size(), ShaderStage::Fragment, spv, hit2, sc_err);
        std::printf("[Shader] disk_cache saved=%d loaded=%d cold_hit=%d reload_hit=%d\n",
                    sc_saved ? 1 : 0, sc_loaded ? 1 : 0, hit1 ? 1 : 0, hit2 ? 1 : 0);

        VulkanGraphicsBackend gfx;
        gfx.initialize(preset.render_width, preset.render_height, sc_err);
        uint64_t sh = gfx.create_shader_module(spv);

        NvnReplayQueue nvn;
        nvn.cmd_set_viewport(preset.render_width, preset.render_height);
        nvn.cmd_set_viewport(preset.render_width, preset.render_height);
        nvn.cmd_bind_shader(sh);
        nvn.cmd_bind_shader(sh);
        nvn.cmd_draw_arrays(3, 1);
        nvn.cmd_present();
        size_t replayed = nvn.replay(gfx);
        std::printf("[NVN]    replayed=%zu skipped=%zu frames=%llu\n",
                    replayed, nvn.redundant_skipped(),
                    static_cast<unsigned long long>(gfx.frames_submitted()));

        uint64_t thash = hash_text_segment(img.text.data(), img.text.size());
        std::string pc_err;
        bool pc_saved = save_patch_cache("/tmp/main.nxpc", thash, img.text.size(), patch_report, pc_err);
        PatchReport loaded_rep;
        bool pc_loaded = load_patch_cache("/tmp/main.nxpc", thash, img.text.size(), loaded_rep, pc_err);
        std::printf("[Cache]  patch_cache saved=%d loaded=%d sites=%zu\n",
                    pc_saved ? 1 : 0, pc_loaded ? 1 : 0, loaded_rep.sites.size());

        manifest.shader_cache_entries = sc_reloaded.entries();
        manifest.shader_cache_hits = sc_reloaded.hits();
        manifest.nvn_cmds_replayed = replayed;

        std::string m_err;
        bool wrote = write_port_manifest_file("/tmp/nx_port_manifest.json", manifest, m_err);
        std::printf("[Pack]   port manifest written=%d\n", wrote ? 1 : 0);
    }

    return 0;
}
