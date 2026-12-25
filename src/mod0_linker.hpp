#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

struct NsoImage;

struct Mod0Info {
    bool found = false;
    uint32_t mod0_offset = 0;
    uint32_t dynamic_offset = 0;
    uint32_t bss_start_offset = 0;
    uint32_t bss_end_offset = 0;
    uint32_t eh_frame_hdr_start = 0;
    uint32_t eh_frame_hdr_end = 0;
    uint32_t module_obj_offset = 0;
};

struct LinkReport {
    Mod0Info mod0;
    size_t rela_applied = 0;
    size_t jmp_slots_applied = 0;
    size_t symbols_resolved = 0;
    size_t symbols_unresolved = 0;
    std::vector<std::string> needed_libs;
    std::vector<std::string> unresolved_names;
};

using SymbolResolver = std::function<uint64_t(const std::string& name)>;

// Locates and parses the Switch MOD0 header (typically referenced by u32 at .text + 4).
bool parse_mod0_header(const NsoImage& img, Mod0Info& out, std::string& err);

// Parses ELF64 DT_* entries pointed to by MOD0, applies AArch64 relocations,
// and resolves imported symbols using `resolver`.
bool link_nso_mod0(NsoImage& img, const SymbolResolver& resolver,
                   LinkReport& report, std::string& err);
