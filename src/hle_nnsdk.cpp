#include "hle_nnsdk.hpp"

#include <algorithm>
#include <cstdio>

namespace {

void stub_nn_diag_log(const char* msg) {
    std::printf("[nn::diag] %s\n", msg ? msg : "(null)");
}

void stub_nn_oe_initialize() {
    std::printf("[nn::oe] Initialize\n");
}

uint32_t stub_nn_oe_get_operation_mode() {
    return 0;
}

int32_t stub_nn_fs_mount_rom() {
    std::printf("[nn::fs] MountRom -> OK (stub)\n");
    return 0;
}

void stub_nn_hid_initialize_npad() {
    std::printf("[nn::hid] InitializeNpad\n");
}

void stub_nn_vi_initialize() {
    std::printf("[nn::vi] Initialize\n");
}

} // namespace

NnSdkRegistry::NnSdkRegistry() {
    symbols_.reserve(16);
    register_symbol("_ZN2nn4diag6detail8LogImplEPKc", reinterpret_cast<uint64_t>(&stub_nn_diag_log));
    register_symbol("_ZN2nn2oe10InitializeEv", reinterpret_cast<uint64_t>(&stub_nn_oe_initialize));
    register_symbol("_ZN2nn2oe16GetOperationModeEv", reinterpret_cast<uint64_t>(&stub_nn_oe_get_operation_mode));
    register_symbol("_ZN2nn2fs8MountRomEPKcPvm", reinterpret_cast<uint64_t>(&stub_nn_fs_mount_rom));
    register_symbol("_ZN2nn3hid14InitializeNpadEv", reinterpret_cast<uint64_t>(&stub_nn_hid_initialize_npad));
    register_symbol("_ZN2nn2vi10InitializeEv", reinterpret_cast<uint64_t>(&stub_nn_vi_initialize));
    finalize();
}

void NnSdkRegistry::register_symbol(std::string name, uint64_t fn_addr) {
    symbols_.emplace_back(std::move(name), fn_addr);
    sorted_ = false;
}

void NnSdkRegistry::finalize() {
    std::sort(symbols_.begin(), symbols_.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    sorted_ = true;
}

uint64_t NnSdkRegistry::resolve(const std::string& name) const {
    if (sorted_) {
        auto it = std::lower_bound(
            symbols_.begin(), symbols_.end(), name,
            [](const auto& entry, const std::string& key) { return entry.first < key; });
        if (it != symbols_.end() && it->first == name) {
            return it->second;
        }
        return 0;
    }
    for (const auto& entry : symbols_) {
        if (entry.first == name) return entry.second;
    }
    return 0;
}
