// The Vulkan 1.4 backend of palladion/gpu/gpu.h (placeholder until the backend lands).
#include <cstdio>

#include "common/base.h"

namespace palladion::gpu::detail {
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions&) {
    std::fprintf(stderr, "gpu: the Vulkan backend is not built yet\n");
    return nullptr;
}
}  // namespace palladion::gpu::detail
