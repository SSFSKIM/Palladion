// Palladion S3 spike — what the Vulkan backend shares with its video-encode file (rhi_vk_video.cpp).
#pragma once
#include "../rhi.h"

#include <vulkan/vulkan.h>

#include <mutex>

namespace rhi::vkx {

struct VideoContext {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice phys = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    uint32_t graphicsFamily = 0;
    uint32_t encodeFamily = ~0u;
    VkQueue encodeQueue = VK_NULL_HANDLE;    // this encoder's queue (possibly shared with other encoders): submit under queueMutex
    std::mutex* queueMutex = nullptr;
    VkSemaphore timeline = VK_NULL_HANDLE;   // the device's completion timeline: value = SubmitSerial
    const VkPhysicalDeviceMemoryProperties* memProps = nullptr;
    VkBuffer (*nativeBuffer)(Buffer*) = nullptr;
};

// Defined in rhi_vk_video.cpp. Null (with a message on stderr) when the codec or the size is not supported.
VideoEncoder* createVideoEncoder(const VideoContext&, const VideoEncoderDesc&);

} // namespace rhi::vkx
