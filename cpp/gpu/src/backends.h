// The backends a Device is made over (Device::create).
#pragma once

#include "core.h"

#include <memory>
#include <string>

namespace palladion::gpu::detail {

// Vulkan 1.3 or later (cpp/gpu/vulkan): the L4, KosmicKrisp on macOS, a CPU driver. Null, with `error`.
std::unique_ptr<BackendImpl> makeVulkanBackend(const DeviceOptions&, std::string* error);
// Metal 4 on an Apple GPU (cpp/gpu/metal; macOS only). Null, with `error`.
std::unique_ptr<BackendImpl> makeMetalBackend(const DeviceOptions&, std::string* error);

// For the battery's native validation control (testkit.h): the Vulkan objects a native pass records against.
struct VulkanHandles {
    void* instance = nullptr;        // VkInstance
    void* physicalDevice = nullptr;  // VkPhysicalDevice
    void* device = nullptr;          // VkDevice
    uint32_t queueFamily = 0;
};

}  // namespace palladion::gpu::detail
