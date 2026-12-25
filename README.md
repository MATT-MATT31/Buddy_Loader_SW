# Switch-to-Android Multi-Layer Native Runtime Starter

An architecture-complete C++20 starter framework for running unencrypted **AArch64 Switch executables (`NSO0`)** natively on **Android (`arm64-v8a`)** using in-memory binary patching instead of CPU recompilation.

## Implemented Layers
1. **NSO0 Loader (`src/nso_loader.{hpp,cpp}`):** Zero-dependency LZ4 block decompressor, segment mapper (`mmap`), `.bss` zero-fill, page-aligned `mprotect` permissions, and AArch64 I-cache flush.
2. **MOD0 / ELF64 Dynamic Linker (`src/mod0_linker.{hpp,cpp}`):** Parses `MOD0` headers and `DT_*` entries, applies `R_AARCH64_RELATIVE`, `ABS64`, `GLOB_DAT`, and `JUMP_SLOT` relocations, and resolves imports against the `nnSdk` hook registry.
3. **Full-Context AArch64 Binary Patcher (`src/aarch64_patcher.{hpp,cpp}`):** Rewrites `SVC #imm16` and `MRS Xt, TPIDR_EL0 / TPIDRRO_EL0` with relative `B <trampoline>` jumps into stubs that save/restore `x0`–`x18`, `x29`, `x30`, and `q0`–`q7`.
4. **Horizon OS Kernel HLE (`src/hle_horizon.{hpp,cpp}`):** Isolated per-thread guest TLS (`GuestThreadState`), handle table, guest heap allocator, and core SVC dispatch (`SetHeapSize`, `QueryMemory`, `ExitProcess`, `SleepThread`, `GetThreadPriority`, `CloseHandle`, `ConnectToNamedPort`, `SendSyncRequest`, `GetThreadId`, `OutputDebugString`, `GetInfo`).
5. **`nn::*` SDK Hook Registry (`src/hle_nnsdk.{hpp,cpp}`):** Symbol registry with baseline stubs for `nn::diag`, `nn::oe`, `nn::fs`, `nn::hid`, and `nn::vi`.
6. **Maxwell → SPIR-V 1.3 Shader Translator (`src/gpu_maxwell_spirv.{hpp,cpp}`):** Binary SPIR-V module emitter and Maxwell SASS packet decoder (handles scheduling control words, `NOP`, and `EXIT`).
7. **NVN → Vulkan Backend (`src/gfx_vulkan.{hpp,cpp}`):** Clean lifecycle and shader/frame submission abstraction (`HAVE_VULKAN=1` on Android NDK, dry-run mode on headless hosts).
8. **Audio & Input (`src/platform_audio_input.{hpp,cpp}`):** Lock-free SPSC PCM16 ring buffer (for AAudio/Oboe) and thread-safe Switch `NpadButton` / dual-stick `InputHub`.

## Build & Self-Test (Linux Host)
```bash
g++ -std=c++20 -Wall -Wextra -Wpedantic -Isrc \
    src/*.cpp -o switch_loader
./switch_loader --self-test
```

## Build for Android NDK (`arm64-v8a`)
```bash
cmake -B build-android \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-26 \
  -DANDROID=ON
cmake --build build-android
```

## Scope Note
This is a **working architectural foundation** rather than a drop-in commercial game runtime. Booting real commercial titles requires substantially expanding Maxwell shader opcode lowering (ALU/texture/control flow), implementing the full NVN API over Vulkan, adding full Horizon OS IPC service serialization, and hooking `nnSdk`/AAudio/Android `Surface` + `InputEvent` via JNI.

## Desktop GUI Launcher
```bash
python3 tools/switch_gui.py
```
Opens a friendly graphical window where you can pick a `main.nso` file, select the `helio-g100` (Tecno Pova 7) preset, run the loader (auto-compiling if needed), view live logs, and save the output.

## All-in-One Launcher & Static Recompiler Exporter
```bash
python3 tools/switch_launcher.py
```
Provides a single-window game library (`games/` folder), phone preset picker (defaulting to Tecno Pova 7 / Helio G100 / Mali-G57), one-click auto-build & run (`switch_loader`), and an optional **Export Static C (.c)** button powered by `tools/static_recomp_c.py`.
