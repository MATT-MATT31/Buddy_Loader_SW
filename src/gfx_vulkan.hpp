#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Thin NVN-to-Vulkan backend abstraction.
// Compiles cleanly on headless hosts (dry-run mode) and enables native Vulkan
// when built with the Android NDK and -DHAVE_VULKAN=1.
class VulkanGraphicsBackend {
public:
    bool initialize(uint32_t width, uint32_t height, std::string& err);
    void shutdown();

    // Creates a Vulkan shader module from SPIR-V words produced by gpu_maxwell_spirv.
    uint64_t create_shader_module(const std::vector<uint32_t>& spirv);

    // Records and submits a minimal clear+draw frame boundary.
    void begin_frame();
    void submit_draw(uint32_t vertex_count, uint32_t instance_count);
    void end_frame_and_present();

    bool is_initialized() const { return initialized_; }
    uint64_t frames_submitted() const { return frames_submitted_; }
    uint64_t shaders_created() const { return next_shader_id_ - 1; }

private:
    bool initialized_ = false;
    uint32_t width_ = 1280;
    uint32_t height_ = 720;
    uint64_t next_shader_id_ = 1;
    uint64_t frames_submitted_ = 0;
};
