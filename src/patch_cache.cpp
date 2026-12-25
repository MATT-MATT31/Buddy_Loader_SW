#include "patch_cache.hpp"

#include <cstring>
#include <fstream>

namespace {

constexpr uint32_t kCacheMagic = 0x4350584Eu; // "NXPC"
constexpr uint32_t kCacheVersion = 1;

struct CacheHeader {
    uint32_t magic;
    uint32_t version;
    uint64_t text_hash;
    uint64_t text_size;
    uint64_t site_count;
};

struct CacheEntry {
    uint32_t offset;
    uint32_t raw_insn;
    uint16_t svc_imm;
    uint8_t kind;
    uint8_t rt;
};

} // namespace

uint64_t hash_text_segment(const uint8_t* text, size_t size) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < size; ++i) {
        h ^= text[i];
        h *= 1099511628211ull;
    }
    return h;
}

bool save_patch_cache(const std::string& path, uint64_t text_hash, size_t text_size,
                      const PatchReport& report, std::string& err) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        err = "Failed to open patch cache for writing: " + path;
        return false;
    }

    CacheHeader hdr{kCacheMagic, kCacheVersion, text_hash,
                    static_cast<uint64_t>(text_size),
                    static_cast<uint64_t>(report.sites.size())};
    ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));

    for (const auto& s : report.sites) {
        CacheEntry e{s.offset, s.raw_insn, s.svc_imm, static_cast<uint8_t>(s.kind), s.rt};
        ofs.write(reinterpret_cast<const char*>(&e), sizeof(e));
    }

    return ofs.good();
}

bool load_patch_cache(const std::string& path, uint64_t expected_hash, size_t expected_size,
                      PatchReport& out_report, std::string& err) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        err = "Patch cache not found";
        return false;
    }

    CacheHeader hdr{};
    if (!ifs.read(reinterpret_cast<char*>(&hdr), sizeof(hdr))) {
        err = "Patch cache header truncated";
        return false;
    }
    if (hdr.magic != kCacheMagic || hdr.version != kCacheVersion ||
        hdr.text_hash != expected_hash || hdr.text_size != static_cast<uint64_t>(expected_size)) {
        err = "Patch cache invalidated (hash/size/version mismatch)";
        return false;
    }

    out_report = PatchReport{};
    out_report.sites.reserve(static_cast<size_t>(hdr.site_count));
    for (uint64_t i = 0; i < hdr.site_count; ++i) {
        CacheEntry e{};
        if (!ifs.read(reinterpret_cast<char*>(&e), sizeof(e))) {
            err = "Patch cache entries truncated";
            return false;
        }
        PatchSite s;
        s.offset = e.offset;
        s.raw_insn = e.raw_insn;
        s.svc_imm = e.svc_imm;
        s.kind = static_cast<PatchKind>(e.kind);
        s.rt = e.rt;
        out_report.sites.push_back(s);
        if (s.kind == PatchKind::Svc) {
            ++out_report.svc_count;
        } else {
            ++out_report.tls_count;
        }
    }
    return true;
}
