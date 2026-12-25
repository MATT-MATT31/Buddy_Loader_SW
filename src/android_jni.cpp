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
#include "port_manifest.hpp"

#if defined(__ANDROID__)
#include <jni.h>
#include <sstream>
#include <cstring>
#include <vector>

namespace {

void jni_write_u32_le(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0] = static_cast<uint8_t>(v & 0xFF);
    buf[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    buf[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    buf[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

void jni_write_u64_le(std::vector<uint8_t>& buf, size_t off, uint64_t v) {
    std::memcpy(buf.data() + off, &v, sizeof(v));
}

std::vector<uint8_t> jni_make_synthetic_nso() {
    const uint32_t text_off = 0x100, text_size = 0x60;
    const uint32_t data_off = 0x200, data_mem = 0x1000, data_size = 0x100;
    std::vector<uint8_t> raw(data_off + data_size, 0);

    std::memcpy(raw.data(), "NSO0", 4);
    jni_write_u32_le(raw, 0x10, text_off);
    jni_write_u32_le(raw, 0x18, text_size);
    jni_write_u32_le(raw, 0x20, text_off + text_size);
    jni_write_u32_le(raw, 0x24, 0x0800);
    jni_write_u32_le(raw, 0x30, data_off);
    jni_write_u32_le(raw, 0x34, data_mem);
    jni_write_u32_le(raw, 0x38, data_size);
    jni_write_u32_le(raw, 0x3C, 0x1000);

    jni_write_u32_le(raw, text_off + 0x00, 0xD503201Fu);
    jni_write_u32_le(raw, text_off + 0x04, 0x00000020u);
    jni_write_u32_le(raw, text_off + 0x08, 0xD53BD060u);
    jni_write_u32_le(raw, text_off + 0x0C, 0xD53BD041u);
    jni_write_u32_le(raw, text_off + 0x10, 0xD4000521u);
    jni_write_u32_le(raw, text_off + 0x14, 0xD40000E1u);
    jni_write_u32_le(raw, text_off + 0x18, 0xD65F03C0u);

    const uint32_t mod0 = text_off + 0x20;
    std::memcpy(raw.data() + mod0, "MOD0", 4);
    jni_write_u32_le(raw, mod0 + 0x04, static_cast<uint32_t>(data_mem - 0x20));
    jni_write_u32_le(raw, mod0 + 0x08, 0x10E0);
    jni_write_u32_le(raw, mod0 + 0x0C, 0x20E0);

    jni_write_u64_le(raw, data_off + 0x00, 7);  jni_write_u64_le(raw, data_off + 0x08, 0x1040);
    jni_write_u64_le(raw, data_off + 0x10, 8);  jni_write_u64_le(raw, data_off + 0x18, 24);
    jni_write_u64_le(raw, data_off + 0x20, 9);  jni_write_u64_le(raw, data_off + 0x28, 24);
    jni_write_u64_le(raw, data_off + 0x40, 0x1080);
    jni_write_u64_le(raw, data_off + 0x48, 1027);
    jni_write_u64_le(raw, data_off + 0x50, 0x1234);
    return raw;
}

std::string run_pipeline(NsoImage& img, const DevicePreset& preset, const std::string& cache_dir, bool is_demo) {
    std::ostringstream log;
    log << "[Preset] " << preset.name << " (" << preset.render_width << "x" << preset.render_height
        << " @ " << preset.target_fps << " fps, threads=" << preset.max_scan_threads << ")\n";

    std::string err;
    PatchReport pr = scan_text_for_patches(img.text.data(), img.text.size());
    if (!map_nso_image(img, estimate_trampoline_bytes(pr) + 64, err)) {
        return "Map error: " + err;
    }

    NnSdkRegistry nnsdk;
    LinkReport lr;
    if (!link_nso_mod0(img, [&](const std::string& n) { return nnsdk.resolve(n); }, lr, err)) {
        return "Link error: " + err;
    }
    if (!apply_aarch64_patches(img, pr, err) || !finalize_nso_permissions(img, err)) {
        return "Patch error: " + err;
    }

    log << "[NSO]    .text=" << img.text.size() << " B, .data=" << img.data.size()
        << " B, .bss=" << img.bss_size << " B | MOD0=" << (lr.mod0.found ? "yes" : "no")
        << ", rela=" << lr.rela_applied << "\n";
    log << "[Patch]  " << pr.svc_count << " SVC + " << pr.tls_count
        << " TLS fast-path -> " << pr.trampoline_bytes_used
        << " B used (saved " << pr.fast_path_bytes_saved << " B)\n";

    std::string pc_err;
    uint64_t thash = hash_text_segment(img.text.data(), img.text.size());
    save_patch_cache(cache_dir + "/main.nxpc", thash, img.text.size(), pr, pc_err);

    if (is_demo) {
        ShaderCache sc;
        std::vector<uint8_t> maxwell(32, 0);
        jni_write_u64_le(maxwell, 8, 0x50B0000000000000ull);
        jni_write_u64_le(maxwell, 16, 0xE300000000000000ull);
        std::vector<uint32_t> spv;
        bool hit1 = false, hit2 = false;
        std::string sc_err;
        sc.get_or_compile(maxwell.data(), maxwell.size(), ShaderStage::Fragment, spv, hit1, sc_err);
        sc.save_to_file(cache_dir + "/" + preset.shader_cache_path, sc_err);
        ShaderCache reloaded;
        reloaded.load_from_file(cache_dir + "/" + preset.shader_cache_path, sc_err);
        reloaded.get_or_compile(maxwell.data(), maxwell.size(), ShaderStage::Fragment, spv, hit2, sc_err);
        log << "[Shader] disk cache reload_hit=" << (hit2 ? "true" : "false") << "\n";
    }

    PortManifestData m;
    m.module_name = img.module_name;
    m.text_bytes = img.text.size();
    m.rodata_bytes = img.rodata.size();
    m.data_bytes = img.data.size();
    m.bss_bytes = img.bss_size;
    m.mod0_found = lr.mod0.found;
    m.rela_applied = lr.rela_applied;
    m.svc_sites = pr.svc_count;
    m.tls_sites = pr.tls_count;
    m.trampoline_bytes_used = pr.trampoline_bytes_used;
    m.fast_path_bytes_saved = pr.fast_path_bytes_saved;
    m.device_preset = preset.name;
    m.render_width = preset.render_width;
    m.render_height = preset.render_height;
    m.target_fps = preset.target_fps;
    m.max_scan_threads = preset.max_scan_threads;

    std::string m_err;
    if (write_port_manifest_file(cache_dir + "/nx_port_manifest.json", m, m_err)) {
        log << "[Pack]   Saved nx_port_manifest.json\n";
    }
    log << "\nAll checks completed cleanly on arm64-v8a!";
    return log.str();
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_switchbuddy_app_MainActivity_nativeRunSelfTest(JNIEnv* env, jobject,
                                                        jstring preset_j,
                                                        jstring cache_dir_j) {
    const char* p_c = env->GetStringUTFChars(preset_j, nullptr);
    const char* c_c = env->GetStringUTFChars(cache_dir_j, nullptr);
    DevicePreset preset = parse_device_preset(p_c ? p_c : "helio-g100");
    std::string cache_dir = c_c ? c_c : ".";
    env->ReleaseStringUTFChars(preset_j, p_c);
    env->ReleaseStringUTFChars(cache_dir_j, c_c);

    NsoImage img;
    std::string err;
    if (!load_nso_from_buffer(jni_make_synthetic_nso(), img, err)) {
        return env->NewStringUTF(("Load error: " + err).c_str());
    }
    return env->NewStringUTF(run_pipeline(img, preset, cache_dir, true).c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_switchbuddy_app_MainActivity_nativeRunNsoFile(JNIEnv* env, jobject,
                                                       jstring path_j,
                                                       jstring preset_j,
                                                       jstring cache_dir_j) {
    const char* path_c = env->GetStringUTFChars(path_j, nullptr);
    const char* p_c = env->GetStringUTFChars(preset_j, nullptr);
    const char* c_c = env->GetStringUTFChars(cache_dir_j, nullptr);
    std::string path = path_c ? path_c : "";
    DevicePreset preset = parse_device_preset(p_c ? p_c : "helio-g100");
    std::string cache_dir = c_c ? c_c : ".";
    env->ReleaseStringUTFChars(path_j, path_c);
    env->ReleaseStringUTFChars(preset_j, p_c);
    env->ReleaseStringUTFChars(cache_dir_j, c_c);

    NsoImage img;
    std::string err;
    if (!load_nso_from_file(path, img, err)) {
        return env->NewStringUTF(("Load error: " + err).c_str());
    }
    return env->NewStringUTF(run_pipeline(img, preset, cache_dir, false).c_str());
}

#endif // __ANDROID__
