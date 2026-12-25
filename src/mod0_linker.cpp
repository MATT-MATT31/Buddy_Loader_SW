#include "mod0_linker.hpp"
#include "nso_loader.hpp"

#include <cstring>

namespace {

// Minimal ELF64 dynamic/symbol/relocation structs (avoids host <elf.h> differences).
struct Elf64Dyn {
    int64_t d_tag;
    uint64_t d_val;
};

struct Elf64Sym {
    uint32_t st_name;
    uint8_t st_info;
    uint8_t st_other;
    uint16_t st_shndx;
    uint64_t st_value;
    uint64_t st_size;
};

struct Elf64Rela {
    uint64_t r_offset;
    uint64_t r_info;
    int64_t r_addend;
};

constexpr int64_t kDtNull       = 0;
constexpr int64_t kDtNeeded     = 1;
constexpr int64_t kDtPltRelSz   = 2;
constexpr int64_t kDtStrTab     = 5;
constexpr int64_t kDtSymTab     = 6;
constexpr int64_t kDtRela       = 7;
constexpr int64_t kDtRelaSz     = 8;
constexpr int64_t kDtRelaEnt    = 9;
constexpr int64_t kDtJmpRel     = 23;

constexpr uint32_t kRAarch64Abs64    = 257;
constexpr uint32_t kRAarch64GlobDat  = 1025;
constexpr uint32_t kRAarch64JumpSlot = 1026;
constexpr uint32_t kRAarch64Relative = 1027;

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

int32_t read_i32_le(const uint8_t* p) {
    return static_cast<int32_t>(read_u32_le(p));
}

void write_u64_le(uint8_t* p, uint64_t v) {
    std::memcpy(p, &v, sizeof(v));
}

} // namespace

bool parse_mod0_header(const NsoImage& img, Mod0Info& out, std::string& err) {
    if (!img.mapped_base) {
        err = "NSO image must be mapped before parsing MOD0";
        return false;
    }
    if (img.text.size() < 8) {
        out.found = false;
        return true;
    }

    uint32_t text_base_off = img.text_info.memory_offset;
    uint32_t mod_rel = read_u32_le(img.mapped_base + text_base_off + 4);
    uint64_t mod_off = static_cast<uint64_t>(text_base_off) + mod_rel;

    if (mod_off + 0x1C > img.mapped_size) {
        out.found = false;
        return true;
    }

    const uint8_t* p = img.mapped_base + mod_off;
    if (std::memcmp(p, "MOD0", 4) != 0) {
        out.found = false;
        return true;
    }

    out.found = true;
    out.mod0_offset        = static_cast<uint32_t>(mod_off);
    out.dynamic_offset     = static_cast<uint32_t>(static_cast<int64_t>(mod_off) + read_i32_le(p + 0x04));
    out.bss_start_offset   = static_cast<uint32_t>(static_cast<int64_t>(mod_off) + read_i32_le(p + 0x08));
    out.bss_end_offset     = static_cast<uint32_t>(static_cast<int64_t>(mod_off) + read_i32_le(p + 0x0C));
    out.eh_frame_hdr_start = static_cast<uint32_t>(static_cast<int64_t>(mod_off) + read_i32_le(p + 0x10));
    out.eh_frame_hdr_end   = static_cast<uint32_t>(static_cast<int64_t>(mod_off) + read_i32_le(p + 0x14));
    out.module_obj_offset  = static_cast<uint32_t>(static_cast<int64_t>(mod_off) + read_i32_le(p + 0x18));
    return true;
}

static bool apply_rela_table(NsoImage& img,
                             uint64_t rela_off,
                             uint64_t rela_sz,
                             uint64_t rela_ent,
                             uint64_t symtab_off,
                             uint64_t strtab_off,
                             const SymbolResolver& resolver,
                             LinkReport& report,
                             bool is_plt) {
    if (rela_off == 0 || rela_sz == 0) return true;
    if (rela_ent == 0) rela_ent = sizeof(Elf64Rela);

    uint64_t base_addr = reinterpret_cast<uint64_t>(img.mapped_base);

    for (uint64_t off = 0; off + sizeof(Elf64Rela) <= rela_sz; off += rela_ent) {
        if (rela_off + off + sizeof(Elf64Rela) > img.trampoline_offset) return false;
        Elf64Rela rela{};
        std::memcpy(&rela, img.mapped_base + rela_off + off, sizeof(rela));

        if (rela.r_offset + 8 > img.trampoline_offset) return false;
        uint8_t* target = img.mapped_base + rela.r_offset;

        uint32_t type = static_cast<uint32_t>(rela.r_info & 0xFFFFFFFFu);
        uint32_t sym_idx = static_cast<uint32_t>(rela.r_info >> 32);

        if (type == kRAarch64Relative) {
            uint64_t val = static_cast<uint64_t>(static_cast<int64_t>(base_addr) + rela.r_addend);
            write_u64_le(target, val);
            ++report.rela_applied;
        } else if (type == kRAarch64Abs64 || type == kRAarch64GlobDat || type == kRAarch64JumpSlot) {
            uint64_t sym_addr = 0;
            if (symtab_off != 0 && strtab_off != 0) {
                uint64_t sym_file_off = symtab_off + static_cast<uint64_t>(sym_idx) * sizeof(Elf64Sym);
                if (sym_file_off + sizeof(Elf64Sym) <= img.trampoline_offset) {
                    Elf64Sym sym{};
                    std::memcpy(&sym, img.mapped_base + sym_file_off, sizeof(sym));
                    if (sym.st_shndx != 0) {
                        sym_addr = base_addr + sym.st_value;
                        ++report.symbols_resolved;
                    } else if (strtab_off + sym.st_name < img.trampoline_offset) {
                        const char* name = reinterpret_cast<const char*>(img.mapped_base + strtab_off + sym.st_name);
                        if (resolver) {
                            sym_addr = resolver(name);
                        }
                        if (sym_addr != 0) {
                            ++report.symbols_resolved;
                        } else {
                            ++report.symbols_unresolved;
                            report.unresolved_names.emplace_back(name);
                        }
                    }
                }
            }
            if (sym_addr != 0) {
                write_u64_le(target, static_cast<uint64_t>(static_cast<int64_t>(sym_addr) + rela.r_addend));
            }
            if (is_plt) {
                ++report.jmp_slots_applied;
            } else {
                ++report.rela_applied;
            }
        }
    }
    return true;
}

bool link_nso_mod0(NsoImage& img, const SymbolResolver& resolver,
                   LinkReport& report, std::string& err) {
    if (!parse_mod0_header(img, report.mod0, err)) return false;
    if (!report.mod0.found) return true;

    uint64_t dyn_off = report.mod0.dynamic_offset;
    if (dyn_off >= img.trampoline_offset) {
        err = "MOD0 dynamic_offset out of bounds";
        return false;
    }

    uint64_t strtab_off = 0, symtab_off = 0;
    uint64_t rela_off = 0, rela_sz = 0, rela_ent = sizeof(Elf64Rela);
    uint64_t jmprel_off = 0, pltrel_sz = 0;
    std::vector<uint64_t> needed_offsets;

    for (uint64_t cur = dyn_off; cur + sizeof(Elf64Dyn) <= img.trampoline_offset; cur += sizeof(Elf64Dyn)) {
        Elf64Dyn d{};
        std::memcpy(&d, img.mapped_base + cur, sizeof(d));
        if (d.d_tag == kDtNull) break;

        switch (d.d_tag) {
            case kDtNeeded:   needed_offsets.push_back(d.d_val); break;
            case kDtStrTab:   strtab_off = d.d_val; break;
            case kDtSymTab:   symtab_off = d.d_val; break;
            case kDtRela:     rela_off = d.d_val; break;
            case kDtRelaSz:   rela_sz = d.d_val; break;
            case kDtRelaEnt:  rela_ent = d.d_val; break;
            case kDtJmpRel:   jmprel_off = d.d_val; break;
            case kDtPltRelSz: pltrel_sz = d.d_val; break;
            default: break;
        }
    }

    if (strtab_off != 0) {
        for (uint64_t noff : needed_offsets) {
            if (strtab_off + noff < img.trampoline_offset) {
                report.needed_libs.emplace_back(reinterpret_cast<const char*>(img.mapped_base + strtab_off + noff));
            }
        }
    }

    if (!apply_rela_table(img, rela_off, rela_sz, rela_ent, symtab_off, strtab_off,
                          resolver, report, false)) {
        err = "Failed to apply DT_RELA relocations";
        return false;
    }

    if (!apply_rela_table(img, jmprel_off, pltrel_sz, sizeof(Elf64Rela), symtab_off, strtab_off,
                          resolver, report, true)) {
        err = "Failed to apply DT_JMPREL relocations";
        return false;
    }

    return true;
}
