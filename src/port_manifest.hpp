#pragma once

#include <cstdint>
#include <string>

struct NsoImage;
struct LinkReport;
struct PatchReport;

struct PortManifestData {
    std::string module_name;
    size_t text_bytes = 0;
    size_t rodata_bytes = 0;
    size_t data_bytes = 0;
    uint32_t bss_bytes = 0;
    bool mod0_found = false;
    size_t rela_applied = 0;
    size_t svc_sites = 0;
    size_t tls_sites = 0;
    size_t trampoline_bytes_used = 0;
    size_t fast_path_bytes_saved = 0;
    size_t shader_cache_entries = 0;
    size_t shader_cache_hits = 0;
    size_t nvn_cmds_replayed = 0;
    std::string device_preset = "default";
    uint32_t render_width = 1280;
    uint32_t render_height = 720;
    uint32_t target_fps = 60;
    uint32_t max_scan_threads = 4;
};

// Serializes an Android APK / data-pack port manifest as valid JSON (inspired by nx2android/nx2arm).
std::string format_port_manifest_json(const PortManifestData& data);
bool write_port_manifest_file(const std::string& path, const PortManifestData& data, std::string& err);
