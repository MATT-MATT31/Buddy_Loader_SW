#include "nso_loader.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sys/mman.h>
#include <unistd.h>

namespace {

uint32_t read_u32_le(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

size_t page_align_up(size_t value, size_t page_size) {
    return (value + page_size - 1) & ~(page_size - 1);
}

} // namespace

NsoImage::~NsoImage() {
    if (mapped_base != nullptr && mapped_size > 0) {
        munmap(mapped_base, mapped_size);
        mapped_base = nullptr;
        mapped_size = 0;
    }
}

NsoImage::NsoImage(NsoImage&& other) noexcept
    : module_name(std::move(other.module_name)),
      text_info(other.text_info),
      rodata_info(other.rodata_info),
      data_info(other.data_info),
      bss_size(other.bss_size),
      text(std::move(other.text)),
      rodata(std::move(other.rodata)),
      data(std::move(other.data)),
      mapped_base(other.mapped_base),
      mapped_size(other.mapped_size),
      trampoline_offset(other.trampoline_offset),
      trampoline_capacity(other.trampoline_capacity) {
    other.mapped_base = nullptr;
    other.mapped_size = 0;
}

NsoImage& NsoImage::operator=(NsoImage&& other) noexcept {
    if (this != &other) {
        if (mapped_base != nullptr && mapped_size > 0) {
            munmap(mapped_base, mapped_size);
        }
        module_name = std::move(other.module_name);
        text_info = other.text_info;
        rodata_info = other.rodata_info;
        data_info = other.data_info;
        bss_size = other.bss_size;
        text = std::move(other.text);
        rodata = std::move(other.rodata);
        data = std::move(other.data);
        mapped_base = other.mapped_base;
        mapped_size = other.mapped_size;
        trampoline_offset = other.trampoline_offset;
        trampoline_capacity = other.trampoline_capacity;
        other.mapped_base = nullptr;
        other.mapped_size = 0;
    }
    return *this;
}

bool lz4_block_decompress(const uint8_t* src, size_t src_size,
                          uint8_t* dst, size_t dst_capacity) {
    if (dst_capacity == 0) return src_size == 0;
    if (!src || !dst) return false;
    size_t sp = 0;
    size_t dp = 0;

    while (sp < src_size) {
        uint8_t token = src[sp++];
        size_t lit_len = (token >> 4) & 0x0F;
        if (lit_len == 15) {
            uint8_t s = 255;
            while (s == 255) {
                if (sp >= src_size) return false;
                s = src[sp++];
                lit_len += s;
            }
        }

        if (sp + lit_len > src_size || dp + lit_len > dst_capacity) return false;
        std::memcpy(dst + dp, src + sp, lit_len);
        sp += lit_len;
        dp += lit_len;

        if (sp >= src_size) break; // End of block

        if (sp + 2 > src_size) return false;
        uint16_t offset = static_cast<uint16_t>(src[sp]) |
                          (static_cast<uint16_t>(src[sp + 1]) << 8);
        sp += 2;
        if (offset == 0 || offset > dp) return false;

        size_t match_len = (token & 0x0F) + 4;
        if ((token & 0x0F) == 15) {
            uint8_t s = 255;
            while (s == 255) {
                if (sp >= src_size) return false;
                s = src[sp++];
                match_len += s;
            }
        }

        if (dp + match_len > dst_capacity) return false;
        if (offset >= 8) {
            // Fast non-overlapping 8-byte copy path
            while (match_len >= 8) {
                std::memcpy(dst + dp, dst + dp - offset, 8);
                dp += 8;
                match_len -= 8;
            }
        }
        // Remainder or overlapping match copy
        for (size_t i = 0; i < match_len; ++i) {
            dst[dp] = dst[dp - offset];
            ++dp;
        }
    }

    return dp == dst_capacity;
}

static bool extract_segment(const std::vector<uint8_t>& raw,
                            const NsoSegmentInfo& info,
                            std::vector<uint8_t>& out,
                            std::string& err) {
    size_t read_size = info.compressed ? info.compressed_size : info.decompressed_size;
    if (info.file_offset + read_size > raw.size()) {
        err = "Segment extends past end of NSO file";
        return false;
    }

    out.resize(info.decompressed_size);
    if (info.compressed) {
        if (!lz4_block_decompress(raw.data() + info.file_offset, read_size,
                                  out.data(), out.size())) {
            err = "LZ4 block decompression failed";
            return false;
        }
    } else if (read_size > 0) {
        std::memcpy(out.data(), raw.data() + info.file_offset, read_size);
    }
    return true;
}

bool load_nso_from_buffer(const std::vector<uint8_t>& raw, NsoImage& out, std::string& err) {
    if (raw.size() < 0x100) {
        err = "Buffer too small for NSO0 header";
        return false;
    }
    if (std::memcmp(raw.data(), "NSO0", 4) != 0) {
        err = "Invalid magic (expected unencrypted NSO0)";
        return false;
    }

    uint32_t flags = read_u32_le(raw.data() + 0x0C);

    out.text_info.file_offset       = read_u32_le(raw.data() + 0x10);
    out.text_info.memory_offset     = read_u32_le(raw.data() + 0x14);
    out.text_info.decompressed_size = read_u32_le(raw.data() + 0x18);
    out.text_info.compressed        = (flags & (1u << 0)) != 0;
    out.text_info.compressed_size   = read_u32_le(raw.data() + 0x60);

    uint32_t mod_name_off  = read_u32_le(raw.data() + 0x1C);
    uint32_t mod_name_size = read_u32_le(raw.data() + 0x2C);
    if (mod_name_size > 0 && static_cast<size_t>(mod_name_off) + mod_name_size <= raw.size()) {
        out.module_name.assign(reinterpret_cast<const char*>(raw.data() + mod_name_off),
                               mod_name_size);
    }

    out.rodata_info.file_offset       = read_u32_le(raw.data() + 0x20);
    out.rodata_info.memory_offset     = read_u32_le(raw.data() + 0x24);
    out.rodata_info.decompressed_size = read_u32_le(raw.data() + 0x28);
    out.rodata_info.compressed        = (flags & (1u << 1)) != 0;
    out.rodata_info.compressed_size   = read_u32_le(raw.data() + 0x64);

    out.data_info.file_offset       = read_u32_le(raw.data() + 0x30);
    out.data_info.memory_offset     = read_u32_le(raw.data() + 0x34);
    out.data_info.decompressed_size = read_u32_le(raw.data() + 0x38);
    out.data_info.compressed        = (flags & (1u << 2)) != 0;
    out.data_info.compressed_size   = read_u32_le(raw.data() + 0x68);

    out.bss_size = read_u32_le(raw.data() + 0x3C);

    if (!extract_segment(raw, out.text_info, out.text, err)) return false;
    if (!extract_segment(raw, out.rodata_info, out.rodata, err)) return false;
    if (!extract_segment(raw, out.data_info, out.data, err)) return false;

    return true;
}

bool load_nso_from_file(const std::string& path, NsoImage& out, std::string& err) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        err = "Failed to open file: " + path;
        return false;
    }
    std::vector<uint8_t> raw((std::istreambuf_iterator<char>(ifs)),
                              std::istreambuf_iterator<char>());
    return load_nso_from_buffer(raw, out, err);
}

bool map_nso_image(NsoImage& img, size_t trampoline_bytes, std::string& err) {
    size_t page_size = static_cast<size_t>(sysconf(_SC_PAGESIZE));

    size_t end_offset = 0;
    end_offset = std::max(end_offset, static_cast<size_t>(img.text_info.memory_offset) + img.text.size());
    end_offset = std::max(end_offset, static_cast<size_t>(img.rodata_info.memory_offset) + img.rodata.size());
    end_offset = std::max(end_offset, static_cast<size_t>(img.data_info.memory_offset) + img.data.size() + img.bss_size);

    size_t image_span = page_align_up(end_offset, page_size);
    size_t tramp_span = page_align_up(trampoline_bytes, page_size);
    size_t total_size = image_span + tramp_span;
    if (total_size == 0) total_size = page_size;

    void* ptr = mmap(nullptr, total_size, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (ptr == MAP_FAILED) {
        err = "mmap failed for NSO image";
        return false;
    }

    img.mapped_base = static_cast<uint8_t*>(ptr);
    img.mapped_size = total_size;
    img.trampoline_offset = image_span;
    img.trampoline_capacity = tramp_span;

    if (!img.text.empty()) {
        std::memcpy(img.mapped_base + img.text_info.memory_offset,
                    img.text.data(), img.text.size());
    }
    if (!img.rodata.empty()) {
        std::memcpy(img.mapped_base + img.rodata_info.memory_offset,
                    img.rodata.data(), img.rodata.size());
    }
    if (!img.data.empty()) {
        std::memcpy(img.mapped_base + img.data_info.memory_offset,
                    img.data.data(), img.data.size());
    }
    // BSS is already zero-filled by MAP_ANONYMOUS.
    return true;
}

bool finalize_nso_permissions(NsoImage& img, std::string& err) {
    if (!img.mapped_base) {
        err = "Image not mapped";
        return false;
    }
    size_t page_size = static_cast<size_t>(sysconf(_SC_PAGESIZE));

#if defined(__aarch64__)
    // Flush instruction cache for patched .text and generated trampoline island.
    __builtin___clear_cache(
        reinterpret_cast<char*>(img.mapped_base + img.text_info.memory_offset),
        reinterpret_cast<char*>(img.mapped_base + img.text_info.memory_offset + img.text.size())
    );
    __builtin___clear_cache(
        reinterpret_cast<char*>(img.mapped_base + img.trampoline_offset),
        reinterpret_cast<char*>(img.mapped_base + img.trampoline_offset + img.trampoline_capacity)
    );
#endif

    // Note: on x86_64 host dry-runs we still apply mprotect to verify page alignment.
    size_t text_len = page_align_up(img.text.size(), page_size);
    if (text_len > 0) {
        if (mprotect(img.mapped_base + img.text_info.memory_offset, text_len, PROT_READ | PROT_EXEC) != 0) {
            err = "mprotect RX failed for .text";
            return false;
        }
    }

    size_t ro_len = page_align_up(img.rodata.size(), page_size);
    if (ro_len > 0) {
        if (mprotect(img.mapped_base + img.rodata_info.memory_offset, ro_len, PROT_READ) != 0) {
            err = "mprotect R failed for .rodata";
            return false;
        }
    }

    if (img.trampoline_capacity > 0) {
        if (mprotect(img.mapped_base + img.trampoline_offset, img.trampoline_capacity, PROT_READ | PROT_EXEC) != 0) {
            err = "mprotect RX failed for trampoline island";
            return false;
        }
    }

    return true;
}
