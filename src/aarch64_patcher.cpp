#include "aarch64_patcher.hpp"
#include "hle_horizon.hpp"
#include "nso_loader.hpp"

#include <algorithm>
#include <cstring>
#include <thread>

namespace {

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

void write_u32_le(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

void write_u64_le(uint8_t* p, uint64_t v) {
    std::memcpy(p, &v, sizeof(v));
}

constexpr uint32_t enc_nop() { return 0xD503201Fu; }
constexpr uint32_t enc_sub_sp(uint32_t imm12) { return 0xD10003FFu | ((imm12 & 0xFFFu) << 10); }
constexpr uint32_t enc_add_sp(uint32_t imm12) { return 0x910003FFu | ((imm12 & 0xFFFu) << 10); }
constexpr uint32_t enc_mov_x0_sp() { return 0x910003E0u; }
constexpr uint32_t enc_movz_x(uint8_t rd, uint16_t imm16) {
    return 0xD2800000u | (static_cast<uint32_t>(imm16) << 5) | (rd & 0x1Fu);
}
constexpr uint32_t enc_mov_x(uint8_t rd, uint8_t rm) {
    return 0xAA0003E0u | (static_cast<uint32_t>(rm & 0x1Fu) << 16) | (rd & 0x1Fu);
}
constexpr uint32_t enc_blr(uint8_t rn) {
    return 0xD63F0000u | (static_cast<uint32_t>(rn & 0x1Fu) << 5);
}
constexpr uint32_t enc_stp_x_sp(uint8_t rt, uint8_t rt2, uint32_t byte_off) {
    return 0xA90003E0u | (((byte_off / 8) & 0x7Fu) << 15) |
           (static_cast<uint32_t>(rt2 & 0x1Fu) << 10) | (rt & 0x1Fu);
}
constexpr uint32_t enc_ldp_x_sp(uint8_t rt, uint8_t rt2, uint32_t byte_off) {
    return 0xA94003E0u | (((byte_off / 8) & 0x7Fu) << 15) |
           (static_cast<uint32_t>(rt2 & 0x1Fu) << 10) | (rt & 0x1Fu);
}
constexpr uint32_t enc_str_x_sp(uint8_t rt, uint32_t byte_off) {
    return 0xF90003E0u | (((byte_off / 8) & 0xFFFu) << 10) | (rt & 0x1Fu);
}
constexpr uint32_t enc_ldr_x_sp(uint8_t rt, uint32_t byte_off) {
    return 0xF94003E0u | (((byte_off / 8) & 0xFFFu) << 10) | (rt & 0x1Fu);
}
constexpr uint32_t enc_stp_q_sp(uint8_t qt, uint8_t qt2, uint32_t byte_off) {
    return 0xAD0003E0u | (((byte_off / 16) & 0x7Fu) << 15) |
           (static_cast<uint32_t>(qt2 & 0x1Fu) << 10) | (qt & 0x1Fu);
}
constexpr uint32_t enc_ldp_q_sp(uint8_t qt, uint8_t qt2, uint32_t byte_off) {
    return 0xAD4003E0u | (((byte_off / 16) & 0x7Fu) << 15) |
           (static_cast<uint32_t>(qt2 & 0x1Fu) << 10) | (qt & 0x1Fu);
}
constexpr uint32_t enc_ldr_x_lit(uint8_t rt, int32_t byte_delta) {
    return 0x58000000u | (static_cast<uint32_t>((byte_delta >> 2) & 0x7FFFF) << 5) | (rt & 0x1Fu);
}

// Full-context SVC stub (192 B) vs. compact fast-path TLS stub (64 B — saves 128 B & skips NEON spills).
constexpr size_t kSvcFullStubSize = 192;
constexpr size_t kTlsFastStubSize = 64;

void emit_save_context(uint8_t* dst, size_t& cur) {
    write_u32_le(dst + cur, enc_sub_sp(sizeof(GuestCpuContext))); cur += 4;
    for (uint8_t r = 0; r < 18; r += 2) {
        write_u32_le(dst + cur, enc_stp_x_sp(r, r + 1, static_cast<uint32_t>(r) * 8));
        cur += 4;
    }
    write_u32_le(dst + cur, enc_str_x_sp(18, 0x90)); cur += 4;
    write_u32_le(dst + cur, enc_stp_x_sp(29, 30, 0x98)); cur += 4;
    for (uint8_t q = 0; q < 8; q += 2) {
        write_u32_le(dst + cur, enc_stp_q_sp(q, q + 1, 0xB0 + static_cast<uint32_t>(q) * 16));
        cur += 4;
    }
}

void emit_restore_context(uint8_t* dst, size_t& cur) {
    for (uint8_t q = 0; q < 8; q += 2) {
        write_u32_le(dst + cur, enc_ldp_q_sp(q, q + 1, 0xB0 + static_cast<uint32_t>(q) * 16));
        cur += 4;
    }
    write_u32_le(dst + cur, enc_ldp_x_sp(29, 30, 0x98)); cur += 4;
    write_u32_le(dst + cur, enc_ldr_x_sp(18, 0x90)); cur += 4;
    for (uint8_t r = 0; r < 18; r += 2) {
        write_u32_le(dst + cur, enc_ldp_x_sp(r, r + 1, static_cast<uint32_t>(r) * 8));
        cur += 4;
    }
    write_u32_le(dst + cur, enc_add_sp(sizeof(GuestCpuContext))); cur += 4;
}

bool emit_full_svc_trampoline(uint8_t* dst, uint64_t stub_addr, uint64_t return_addr,
                              uint16_t svc_imm, uint64_t target_fn) {
    std::memset(dst, 0, kSvcFullStubSize);
    size_t cur = 0;
    emit_save_context(dst, cur);

    write_u32_le(dst + cur, enc_mov_x0_sp()); cur += 4;
    write_u32_le(dst + cur, enc_movz_x(1, svc_imm)); cur += 4;
    size_t ldr_pos = cur;
    cur += 4;
    write_u32_le(dst + cur, enc_blr(16)); cur += 4;

    emit_restore_context(dst, cur);

    uint32_t branch_back = 0;
    if (!encode_aarch64_branch(stub_addr + cur, return_addr, branch_back)) return false;
    write_u32_le(dst + cur, branch_back); cur += 4;

    if (cur % 8 != 0) {
        write_u32_le(dst + cur, enc_nop());
        cur += 4;
    }
    size_t lit_pos = cur;
    write_u64_le(dst + lit_pos, target_fn);

    int32_t lit_delta = static_cast<int32_t>(lit_pos) - static_cast<int32_t>(ldr_pos);
    write_u32_le(dst + ldr_pos, enc_ldr_x_lit(16, lit_delta));
    return (lit_pos + 8) <= kSvcFullStubSize;
}

// Compact fast-path TLS trampoline (64 bytes):
// Only spills x29/x30 + x0 (if rt != 0), skips spilling x1..x18 and q0..q7 completely.
bool emit_fast_tls_trampoline(uint8_t* dst, uint64_t stub_addr, uint64_t return_addr,
                              uint16_t is_ro, uint8_t rt, uint64_t target_fn) {
    std::memset(dst, 0, kTlsFastStubSize);
    size_t cur = 0;

    write_u32_le(dst + cur, enc_sub_sp(32)); cur += 4;
    write_u32_le(dst + cur, enc_stp_x_sp(29, 30, 0)); cur += 4;
    write_u32_le(dst + cur, enc_str_x_sp(0, 16)); cur += 4;

    write_u32_le(dst + cur, enc_movz_x(0, is_ro)); cur += 4;
    size_t ldr_pos = cur;
    cur += 4; // LDR x16, [pc, #delta]
    write_u32_le(dst + cur, enc_blr(16)); cur += 4;

    // Move result in x0 to original destination register `rt` if rt != 0.
    write_u32_le(dst + cur, (rt == 0 || rt == 31) ? enc_nop() : enc_mov_x(rt, 0)); cur += 4;
    // Restore original x0 only if rt != 0.
    write_u32_le(dst + cur, (rt == 0) ? enc_nop() : enc_ldr_x_sp(0, 16)); cur += 4;
    write_u32_le(dst + cur, enc_ldp_x_sp(29, 30, 0)); cur += 4;
    write_u32_le(dst + cur, enc_add_sp(32)); cur += 4;

    uint32_t branch_back = 0;
    if (!encode_aarch64_branch(stub_addr + cur, return_addr, branch_back)) return false;
    write_u32_le(dst + cur, branch_back); cur += 4;

    if (cur % 8 != 0) {
        write_u32_le(dst + cur, enc_nop());
        cur += 4;
    }
    size_t lit_pos = cur;
    write_u64_le(dst + lit_pos, target_fn);

    int32_t lit_delta = static_cast<int32_t>(lit_pos) - static_cast<int32_t>(ldr_pos);
    write_u32_le(dst + ldr_pos, enc_ldr_x_lit(16, lit_delta));
    return (lit_pos + 8) <= kTlsFastStubSize;
}

} // namespace

bool encode_aarch64_branch(uint64_t from_addr, uint64_t to_addr, uint32_t& out_insn) {
    int64_t delta = static_cast<int64_t>(to_addr) - static_cast<int64_t>(from_addr);
    if ((delta & 3) != 0) return false;
    int64_t imm26 = delta >> 2;
    if (imm26 < -(1 << 25) || imm26 >= (1 << 25)) return false;
    out_insn = 0x14000000u | (static_cast<uint32_t>(imm26) & 0x03FFFFFFu);
    return true;
}

static PatchReport scan_range(const uint8_t* text, size_t start, size_t end) {
    PatchReport report;
    for (size_t off = start; off + 4 <= end; off += 4) {
        uint32_t insn = read_u32_le(text + off);

        if ((insn & 0xFFE0001Fu) == 0xD4000001u) {
            PatchSite site;
            site.offset = static_cast<uint32_t>(off);
            site.raw_insn = insn;
            site.kind = PatchKind::Svc;
            site.svc_imm = static_cast<uint16_t>((insn >> 5) & 0xFFFFu);
            report.sites.push_back(site);
            ++report.svc_count;
        } else if ((insn & 0xFFFFFFE0u) == 0xD53BD040u || (insn & 0xFFFFFFE0u) == 0xD53BD060u) {
            PatchSite site;
            site.offset = static_cast<uint32_t>(off);
            site.raw_insn = insn;
            site.kind = ((insn & 0x20u) == 0) ? PatchKind::TlsReadTpidrEl0
                                              : PatchKind::TlsReadTpidrroEl0;
            site.rt = static_cast<uint8_t>(insn & 0x1Fu);
            report.sites.push_back(site);
            ++report.tls_count;
        }
    }
    return report;
}

PatchReport scan_text_for_patches(const uint8_t* text, size_t size) {
    constexpr size_t kParallelThreshold = 256 * 1024;
    unsigned hw = std::thread::hardware_concurrency();
    if (size < kParallelThreshold || hw <= 1) {
        return scan_range(text, 0, size);
    }

    size_t threads = static_cast<size_t>(hw);
    if (threads > 8) threads = 8;
    size_t total_insns = size / 4;
    size_t chunk_insns = (total_insns + threads - 1) / threads;

    std::vector<PatchReport> partials(threads);
    std::vector<std::thread> workers;
    workers.reserve(threads);

    for (size_t t = 0; t < threads; ++t) {
        size_t s = t * chunk_insns * 4;
        size_t e = std::min(size, (t + 1) * chunk_insns * 4);
        if (s >= e) break;
        workers.emplace_back([&, t, s, e]() {
            partials[t] = scan_range(text, s, e);
        });
    }
    for (auto& w : workers) w.join();

    PatchReport merged;
    for (const auto& p : partials) {
        merged.sites.insert(merged.sites.end(), p.sites.begin(), p.sites.end());
        merged.svc_count += p.svc_count;
        merged.tls_count += p.tls_count;
    }
    return merged;
}

size_t estimate_trampoline_bytes(const PatchReport& report) {
    return report.svc_count * kSvcFullStubSize + report.tls_count * kTlsFastStubSize;
}

bool apply_aarch64_patches(NsoImage& img, PatchReport& report, std::string& err) {
    if (!img.mapped_base) {
        err = "NSO image must be mapped before patching";
        return false;
    }

    size_t needed = estimate_trampoline_bytes(report);
    if (needed > img.trampoline_capacity) {
        err = "Trampoline island too small for discovered patch sites";
        return false;
    }

    uint8_t* text_base = img.mapped_base + img.text_info.memory_offset;
    uint8_t* tramp_base = img.mapped_base + img.trampoline_offset;

    uint64_t svc_fn = reinterpret_cast<uint64_t>(&hle_svc_dispatch);
    uint64_t tls_fn = reinterpret_cast<uint64_t>(&hle_tls_read);

    size_t used = 0;
    size_t saved = 0;
    for (const auto& site : report.sites) {
        uint8_t* patch_ptr = text_base + site.offset;
        uint8_t* stub_ptr = tramp_base + used;

        uint64_t patch_addr = reinterpret_cast<uint64_t>(patch_ptr);
        uint64_t stub_addr = reinterpret_cast<uint64_t>(stub_ptr);
        uint64_t ret_addr = patch_addr + 4;

        bool ok = false;
        size_t stub_size = 0;
        if (site.kind == PatchKind::Svc) {
            stub_size = kSvcFullStubSize;
            ok = emit_full_svc_trampoline(stub_ptr, stub_addr, ret_addr, site.svc_imm, svc_fn);
        } else {
            stub_size = kTlsFastStubSize;
            saved += (kSvcFullStubSize - kTlsFastStubSize);
            uint16_t is_ro = (site.kind == PatchKind::TlsReadTpidrroEl0) ? 1 : 0;
            ok = emit_fast_tls_trampoline(stub_ptr, stub_addr, ret_addr, is_ro, site.rt, tls_fn);
        }
        if (!ok) {
            err = "Failed to emit trampoline stub";
            return false;
        }

        uint32_t branch_to_stub = 0;
        if (!encode_aarch64_branch(patch_addr, stub_addr, branch_to_stub)) {
            err = "Patch site branch out of +/-128 MiB range";
            return false;
        }
        write_u32_le(patch_ptr, branch_to_stub);

        used += stub_size;
        ++report.trampolines_emitted;
    }

    report.trampoline_bytes_used = used;
    report.fast_path_bytes_saved = saved;
    return true;
}
