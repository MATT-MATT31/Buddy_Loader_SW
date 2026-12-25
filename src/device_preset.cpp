#include "device_preset.hpp"

#include <algorithm>
#include <cctype>

DevicePreset get_device_preset(DevicePresetId id) {
    DevicePreset p;
    p.id = id;
    switch (id) {
        case DevicePresetId::HelioG100MaliG57:
            // Tuned for Tecno Pova 7 (MediaTek Helio G100 Ultimate:
            // 2x Cortex-A76 + 6x Cortex-A55, Mali-G57 MC2, 8 GB RAM, Android 15)
            p.name = "helio-g100-mali-g57";
            p.render_width = 960;
            p.render_height = 540;          // 0.75x handheld scale eases Mali-G57 fill-rate
            p.target_fps = 30;              // stable pacing, lower thermal throttling
            p.max_scan_threads = 2;         // matches 2 big Cortex-A76 performance cores
            p.heap_cap_bytes = 2048ull * 1024 * 1024; // safe headroom within 8 GB RAM
            p.handheld_mode_only = true;    // keeps games out of 1080p docked path
            p.persistent_shader_cache = true;
            p.fast_path_tls = true;
            p.nvn_state_dedup = true;
            p.shader_cache_path = "mali_g57_shaders.nxsc";
            break;

        case DevicePresetId::FlagshipAdreno:
            p.name = "flagship-adreno";
            p.render_width = 1280;
            p.render_height = 720;
            p.target_fps = 60;
            p.max_scan_threads = 8;
            p.heap_cap_bytes = 3072ull * 1024 * 1024;
            p.handheld_mode_only = false;
            p.persistent_shader_cache = true;
            p.fast_path_tls = true;
            p.nvn_state_dedup = true;
            p.shader_cache_path = "adreno_shaders.nxsc";
            break;

        case DevicePresetId::Default:
        default:
            p.name = "default";
            p.render_width = 1280;
            p.render_height = 720;
            p.target_fps = 60;
            p.max_scan_threads = 4;
            p.heap_cap_bytes = 512ull * 1024 * 1024;
            p.handheld_mode_only = true;
            p.persistent_shader_cache = true;
            p.fast_path_tls = true;
            p.nvn_state_dedup = true;
            p.shader_cache_path = "nx_shader_cache.nxsc";
            break;
    }
    return p;
}

DevicePreset parse_device_preset(const std::string& flag_value) {
    std::string lower = flag_value;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "helio-g100" || lower == "g100" || lower == "mali-g57" || lower == "pova7") {
        return get_device_preset(DevicePresetId::HelioG100MaliG57);
    }
    if (lower == "adreno" || lower == "flagship") {
        return get_device_preset(DevicePresetId::FlagshipAdreno);
    }
    return get_device_preset(DevicePresetId::Default);
}
