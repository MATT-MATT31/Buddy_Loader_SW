#include "port_manifest.hpp"

#include <fstream>
#include <sstream>

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        if (c == '\n') { out += "\\n"; continue; }
        out.push_back(c);
    }
    return out;
}

} // namespace

std::string format_port_manifest_json(const PortManifestData& d) {
    std::ostringstream os;
    os << "{\n"
       << "  \"format\": \"switch-android-port-manifest\",\n"
       << "  \"version\": 1,\n"
       << "  \"target_abi\": \"arm64-v8a\",\n"
       << "  \"min_android_api\": 26,\n"
       << "  \"graphics_backend\": \"vulkan\",\n"
       << "  \"audio_backend\": \"aaudio\",\n"
       << "  \"device_preset\": \"" << json_escape(d.device_preset) << "\",\n"
       << "  \"render_resolution\": \"" << d.render_width << "x" << d.render_height << "\",\n"
       << "  \"target_fps\": " << d.target_fps << ",\n"
       << "  \"max_scan_threads\": " << d.max_scan_threads << ",\n"
       << "  \"module_name\": \"" << json_escape(d.module_name.empty() ? "main" : d.module_name) << "\",\n"
       << "  \"segments\": {\n"
       << "    \"text_bytes\": " << d.text_bytes << ",\n"
       << "    \"rodata_bytes\": " << d.rodata_bytes << ",\n"
       << "    \"data_bytes\": " << d.data_bytes << ",\n"
       << "    \"bss_bytes\": " << d.bss_bytes << "\n"
       << "  },\n"
       << "  \"mod0_found\": " << (d.mod0_found ? "true" : "false") << ",\n"
       << "  \"relocations_applied\": " << d.rela_applied << ",\n"
       << "  \"patcher\": {\n"
       << "    \"svc_sites\": " << d.svc_sites << ",\n"
       << "    \"tls_sites\": " << d.tls_sites << ",\n"
       << "    \"trampoline_bytes_used\": " << d.trampoline_bytes_used << ",\n"
       << "    \"fast_path_bytes_saved\": " << d.fast_path_bytes_saved << "\n"
       << "  },\n"
       << "  \"graphics\": {\n"
       << "    \"shader_cache_entries\": " << d.shader_cache_entries << ",\n"
       << "    \"shader_cache_hits\": " << d.shader_cache_hits << ",\n"
       << "    \"nvn_commands_replayed\": " << d.nvn_cmds_replayed << "\n"
       << "  }\n"
       << "}\n";
    return os.str();
}

bool write_port_manifest_file(const std::string& path, const PortManifestData& data, std::string& err) {
    std::ofstream ofs(path);
    if (!ofs) {
        err = "Failed to open manifest path for writing: " + path;
        return false;
    }
    ofs << format_port_manifest_json(data);
    return ofs.good();
}
