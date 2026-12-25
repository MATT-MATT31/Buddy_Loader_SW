#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct NsoImage;

enum class PatchKind {
    Svc,
    TlsReadTpidrEl0,
    TlsReadTpidrroEl0,
};

struct PatchSite {
    uint32_t offset = 0;   // offset inside .text
    uint32_t raw_insn = 0;
    PatchKind kind = PatchKind::Svc;
    uint16_t svc_imm = 0;  // valid for PatchKind::Svc
    uint8_t rt = 0;        // destination register for TLS reads
};

struct PatchReport {
    std::vector<PatchSite> sites;
    size_t svc_count = 0;
    size_t tls_count = 0;
    size_t trampolines_emitted = 0;
    size_t trampoline_bytes_used = 0;
    size_t fast_path_bytes_saved = 0; // saved vs. full-context stubs on every TLS read
};

// Scans .text for AArch64 instructions that conflict with Android's Linux/Bionic runtime.
PatchReport scan_text_for_patches(const uint8_t* text, size_t size);

// Estimates trampoline island bytes needed (192 B per SVC, 64 B fast-path per TLS read).
size_t estimate_trampoline_bytes(const PatchReport& report);

// Rewrites each discovered site with a relative branch `B <trampoline>` and emits:
//  - Full-context save/restore stubs (192 B) for SVC sites
//  - Compact zero-NEON-spill fast-path stubs (64 B) for hot TLS register reads
bool apply_aarch64_patches(NsoImage& img, PatchReport& report, std::string& err);

// Encodes an AArch64 unconditional relative branch `B imm26`.
// Returns false if the delta exceeds +/-128 MiB.
bool encode_aarch64_branch(uint64_t from_addr, uint64_t to_addr, uint32_t& out_insn);
