#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// Cache-friendly sorted flat-vector registry mapping Switch nn::* SDK symbols
// to native Android host functions (zero per-lookup heap allocations).
class NnSdkRegistry {
public:
    NnSdkRegistry();

    void register_symbol(std::string name, uint64_t fn_addr);
    void finalize();
    uint64_t resolve(const std::string& name) const;
    size_t count() const { return symbols_.size(); }

private:
    std::vector<std::pair<std::string, uint64_t>> symbols_;
    bool sorted_ = false;
};
