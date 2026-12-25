#pragma once

#include "aarch64_patcher.hpp"

#include <cstdint>
#include <string>

// Computes a 64-bit FNV-1a hash of a .text buffer to key cached patch-site tables.
uint64_t hash_text_segment(const uint8_t* text, size_t size);

// Saves discovered PatchSites for a game binary so subsequent launches skip O(text_size) scanning.
bool save_patch_cache(const std::string& path, uint64_t text_hash, size_t text_size,
                      const PatchReport& report, std::string& err);

// Loads cached PatchSites if the file exists and matches both text_hash and text_size.
bool load_patch_cache(const std::string& path, uint64_t expected_hash, size_t expected_size,
                      PatchReport& out_report, std::string& err);
