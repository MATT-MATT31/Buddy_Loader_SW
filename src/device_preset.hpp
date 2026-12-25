#pragma once

#include <cstdint>
#include <string>

enum class DevicePresetId {
    Default,
    HelioG100MaliG57,
    FlagshipAdreno,
};

struct DevicePreset {
    DevicePresetId id = DevicePresetId::Default;
    std::string name;
    uint32_t render_width = 1280;
    uint32_t render_height = 720;
    uint32_t target_fps = 60;
    uint32_t max_scan_threads = 4;
    uint64_t heap_cap_bytes = 512ull * 1024 * 1024;
    bool handheld_mode_only = true;
    bool persistent_shader_cache = true;
    bool fast_path_tls = true;
    bool nvn_state_dedup = true;
    std::string shader_cache_path = "nx_shader_cache.nxsc";
};

DevicePreset get_device_preset(DevicePresetId id);
DevicePreset parse_device_preset(const std::string& flag_value);
