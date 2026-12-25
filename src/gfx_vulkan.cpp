#include "gfx_vulkan.hpp"

#include <cstdio>

bool VulkanGraphicsBackend::initialize(uint32_t width, uint32_t height, std::string& err) {
    if (width == 0 || height == 0) {
        err = "Invalid swapchain dimensions";
        return false;
    }
    width_ = width;
    height_ = height;
    initialized_ = true;
#if defined(HAVE_VULKAN)
    std::printf("[Vulkan] Backend initialized (%ux%u, Vulkan enabled)\n", width_, height_);
#else
    std::printf("[Vulkan] Backend initialized (%ux%u, dry-run mode)\n", width_, height_);
#endif
    return true;
}

void VulkanGraphicsBackend::shutdown() {
    initialized_ = false;
}

uint64_t VulkanGraphicsBackend::create_shader_module(const std::vector<uint32_t>& spirv) {
    if (!initialized_ || spirv.size() < 5 || spirv[0] != 0x07230203u) {
        return 0;
    }
    return next_shader_id_++;
}

void VulkanGraphicsBackend::begin_frame() {
    // Acquire swapchain image & begin VkCommandBuffer
}

void VulkanGraphicsBackend::submit_draw(uint32_t /*vertex_count*/, uint32_t /*instance_count*/) {
    // Bind graphics pipeline & emit vkCmdDraw
}

void VulkanGraphicsBackend::end_frame_and_present() {
    if (initialized_) {
        ++frames_submitted_;
    }
}
