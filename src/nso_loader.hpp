#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct NsoSegmentInfo {
    uint32_t file_offset = 0;
    uint32_t memory_offset = 0;
    uint32_t decompressed_size = 0;
    uint32_t compressed_size = 0;
    bool compressed = false;
};

struct NsoImage {
    std::string module_name;
    NsoSegmentInfo text_info;
    NsoSegmentInfo rodata_info;
    NsoSegmentInfo data_info;
    uint32_t bss_size = 0;

    std::vector<uint8_t> text;
    std::vector<uint8_t> rodata;
    std::vector<uint8_t> data;

    // Populated by map_image()
    uint8_t* mapped_base = nullptr;
    size_t mapped_size = 0;
    size_t trampoline_offset = 0;
    size_t trampoline_capacity = 0;

    ~NsoImage();
    NsoImage() = default;
    NsoImage(const NsoImage&) = delete;
    NsoImage& operator=(const NsoImage&) = delete;
    NsoImage(NsoImage&& other) noexcept;
    NsoImage& operator=(NsoImage&& other) noexcept;
};

// Minimal zero-dependency LZ4 block decompressor (matches NSO0 segment compression).
bool lz4_block_decompress(const uint8_t* src, size_t src_size,
                          uint8_t* dst, size_t dst_capacity);

// Loads an unencrypted NSO0 file from disk or memory buffer.
bool load_nso_from_buffer(const std::vector<uint8_t>& raw, NsoImage& out, std::string& err);
bool load_nso_from_file(const std::string& path, NsoImage& out, std::string& err);

// Maps the loaded NSO segments + BSS + an adjacent trampoline island into virtual memory.
// Initially mapped RW so patching can proceed; call finalize_memory_permissions() afterwards.
bool map_nso_image(NsoImage& img, size_t trampoline_bytes, std::string& err);

// Sets .text + trampolines to RX, .rodata to R, .data/.bss to RW, and flushes I-cache on AArch64.
bool finalize_nso_permissions(NsoImage& img, std::string& err);
