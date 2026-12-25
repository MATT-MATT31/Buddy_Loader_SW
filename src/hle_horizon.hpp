#pragma once

#include <cstdint>
#include <string>

// Full caller-saved register frame pushed by patched AArch64 trampolines.
// Layout matches the STP/LDP sequence emitted in aarch64_patcher.cpp.
struct alignas(16) GuestCpuContext {
    uint64_t x[19] = {};     // x0..x18 (offset 0x00..0x90)
    uint64_t fp = 0;         // x29 (offset 0x98)
    uint64_t lr = 0;         // x30 (offset 0xA0)
    uint64_t reserved = 0;   // padding to 16-byte alignment (offset 0xA8)
    uint8_t  v[8][16] = {};  // q0..q7 (offset 0xB0..0x12F)
};

static_assert(sizeof(GuestCpuContext) == 0x130, "GuestCpuContext size mismatch with trampoline asm");

struct alignas(16) GuestThreadState {
    uint8_t tls_buffer[0x200] = {}; // Horizon OS per-thread TLS slot (IPC/command buffer)
    uint64_t tpidr_el0 = 0;         // Guest-private TPIDR_EL0 shadow register
    uint32_t thread_handle = 0x1001;
    int32_t priority = 44;
    uint64_t thread_id = 1;
};

struct HorizonMemoryInfo {
    uint64_t addr = 0;
    uint64_t size = 0;
    uint32_t type = 0;
    uint32_t attr = 0;
    uint32_t perm = 0;
    uint32_t device_ref_count = 0;
    uint32_t ipc_ref_count = 0;
    uint32_t padding = 0;
};

// Returns the active thread's emulated TLS pointer (isolated from Android Bionic's TLS).
extern "C" uint64_t hle_tls_read(uint16_t is_ro);

// User-space Horizon OS SVC dispatcher invoked by patched full-context trampolines.
extern "C" void hle_svc_dispatch(GuestCpuContext* ctx, uint16_t svc_imm);

// Accessor for the current thread's guest state.
GuestThreadState& current_guest_thread();

// Minimal handle table & heap management helpers.
uint32_t horizon_alloc_handle(const std::string& name);
bool horizon_close_handle(uint32_t handle);
std::string horizon_lookup_handle(uint32_t handle);
uint64_t horizon_heap_base();
uint64_t horizon_heap_size();
