#include "hle_horizon.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

std::mutex g_kernel_mu;
uint32_t g_next_handle = 0x10000;
std::unordered_map<uint32_t, std::string> g_handles;
std::vector<uint8_t> g_heap;
constexpr uint64_t kFakeHeapBase = 0x0000002000000000ull;

} // namespace

GuestThreadState& current_guest_thread() {
    thread_local GuestThreadState state;
    return state;
}

uint32_t horizon_alloc_handle(const std::string& name) {
    std::lock_guard<std::mutex> lk(g_kernel_mu);
    uint32_t h = g_next_handle++;
    g_handles[h] = name;
    return h;
}

bool horizon_close_handle(uint32_t handle) {
    std::lock_guard<std::mutex> lk(g_kernel_mu);
    return g_handles.erase(handle) > 0;
}

std::string horizon_lookup_handle(uint32_t handle) {
    std::lock_guard<std::mutex> lk(g_kernel_mu);
    auto it = g_handles.find(handle);
    return (it == g_handles.end()) ? "" : it->second;
}

uint64_t horizon_heap_base() {
    return g_heap.empty() ? kFakeHeapBase : reinterpret_cast<uint64_t>(g_heap.data());
}

uint64_t horizon_heap_size() {
    return static_cast<uint64_t>(g_heap.size());
}

extern "C" uint64_t hle_tls_read(uint16_t is_ro) {
    auto& state = current_guest_thread();
    return is_ro ? reinterpret_cast<uint64_t>(state.tls_buffer) : state.tpidr_el0;
}

extern "C" void hle_svc_dispatch(GuestCpuContext* ctx, uint16_t svc_imm) {
    auto& t = current_guest_thread();
    switch (svc_imm) {
        case 0x01: { // SetHeapSize(out_addr, size)
            uint64_t size = ctx->x[1];
            std::lock_guard<std::mutex> lk(g_kernel_mu);
            if (size <= (512ull * 1024 * 1024)) {
                g_heap.resize(size, 0);
                ctx->x[0] = 0;
                ctx->x[1] = reinterpret_cast<uint64_t>(g_heap.data());
            } else {
                ctx->x[0] = 0xD001; // OutOfMemory
                ctx->x[1] = 0;
            }
            break;
        }
        case 0x03: // SetMemoryAttribute
            ctx->x[0] = 0;
            break;
        case 0x06: { // QueryMemory(mem_info_ptr, out_page_info, addr)
            auto* info = reinterpret_cast<HorizonMemoryInfo*>(ctx->x[0]);
            uint64_t addr = ctx->x[2];
            if (info) {
                *info = HorizonMemoryInfo{};
                info->addr = addr & ~0xFFFull;
                info->size = 0x1000;
                info->type = 3; // CodeStatic placeholder
                info->perm = 5; // R-X
            }
            ctx->x[0] = 0;
            ctx->x[1] = 0;
            break;
        }
        case 0x07: // ExitProcess
            std::printf("[HLE] svc ExitProcess\n");
            std::exit(0);
        case 0x0B: // SleepThread(ns)
            if (ctx->x[0] > 0) {
                std::this_thread::sleep_for(std::chrono::nanoseconds(
                    ctx->x[0] > 50'000'000ull ? 50'000'000ull : ctx->x[0]));
            }
            ctx->x[0] = 0;
            break;
        case 0x0C: // GetThreadPriority
            ctx->x[0] = 0;
            ctx->x[1] = static_cast<uint64_t>(t.priority);
            break;
        case 0x16: // CloseHandle(handle)
            ctx->x[0] = horizon_close_handle(static_cast<uint32_t>(ctx->x[0])) ? 0 : 0xE401;
            break;
        case 0x1F: { // ConnectToNamedPort(out_handle, name_ptr)
            const char* name = ctx->x[1] ? reinterpret_cast<const char*>(ctx->x[1]) : "sm:";
            ctx->x[0] = 0;
            ctx->x[1] = horizon_alloc_handle(name);
            break;
        }
        case 0x21: // SendSyncRequest(handle)
            ctx->x[0] = 0;
            break;
        case 0x25: // GetThreadId(out_id, handle)
            ctx->x[0] = 0;
            ctx->x[1] = t.thread_id;
            break;
        case 0x27: { // OutputDebugString(ptr, size)
            const char* s = reinterpret_cast<const char*>(ctx->x[0]);
            size_t len = static_cast<size_t>(ctx->x[1]);
            if (s && len > 0) {
                std::printf("[GUEST] %.*s\n", static_cast<int>(len), s);
            }
            ctx->x[0] = 0;
            break;
        }
        case 0x29: { // GetInfo(out_val, info_type, handle, info_sub_id)
            uint32_t info_type = static_cast<uint32_t>(ctx->x[1]);
            ctx->x[0] = 0;
            switch (info_type) {
                case 0: ctx->x[1] = 0xF; break;                     // CoreMask (4 cores)
                case 2: ctx->x[1] = 0x0000000008000000ull; break;   // AliasRegionAddress
                case 3: ctx->x[1] = 0x0000000100000000ull; break;   // AliasRegionSize
                case 4: ctx->x[1] = horizon_heap_base(); break;     // HeapRegionAddress
                case 5: ctx->x[1] = 0x0000000100000000ull; break;   // HeapRegionSize
                case 6: ctx->x[1] = 0x0000000100000000ull; break;   // TotalMemorySize (4 GiB)
                case 7: ctx->x[1] = horizon_heap_size(); break;     // UsedMemorySize
                default: ctx->x[1] = 0; break;
            }
            break;
        }
        default:
            std::printf("[HLE] Unimplemented svc %#x\n", svc_imm);
            ctx->x[0] = 0xCA01;
            break;
    }
}
