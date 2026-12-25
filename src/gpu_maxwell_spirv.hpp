#pragma once

#include <cstdint>
#include <string>
#include <vector>

enum class ShaderStage {
    Vertex,
    Fragment,
    Compute,
};

struct MaxwellTranslateResult {
    bool ok = false;
    std::vector<uint32_t> spirv_words;
    size_t instructions_decoded = 0;
    size_t instructions_stubbed = 0;
    std::string error;
};

// Minimal Maxwell-to-SPIR-V 1.3 translator.
// Decodes 64-bit Maxwell SASS instructions (skipping scheduling control words)
// and emits a structurally valid SPIR-V module ready for VkShaderModule creation.
MaxwellTranslateResult translate_maxwell_to_spirv(const uint8_t* bytecode,
                                                  size_t size,
                                                  ShaderStage stage);
