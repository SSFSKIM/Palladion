// The backend-independent parts of palladion/gpu/gpu.h.
#include <cstdio>

#include "base.h"

namespace palladion::gpu {

const char* backendName(Backend b) { return b == Backend::Metal ? "metal" : "vulkan"; }

uint32_t bytesPerTexel(Format f) {
    switch (f) {
        case Format::R8Unorm: return 1;
        case Format::RG8Unorm: case Format::R16Float: return 2;
        case Format::RGBA8Unorm: case Format::BGRA8Unorm: case Format::RG16Float: case Format::R32Uint:
        case Format::R32Float: case Format::Depth32Float: return 4;
        case Format::RGBA16Float: case Format::RG32Float: return 8;
        case Format::RGBA32Float: return 16;
        case Format::Undefined: return 0;
    }
    return 0;
}

std::unique_ptr<Device> createDevice(Backend b, const DeviceOptions& o) {
#ifdef __APPLE__
    return b == Backend::Metal ? detail::createMetalDevice(o) : detail::createVulkanDevice(o);
#else
    if (b == Backend::Metal) {
        std::fprintf(stderr, "gpu: Metal exists on macOS only\n");
        return nullptr;
    }
    return detail::createVulkanDevice(o);
#endif
}

namespace legacy {
Binder& binder(Device& d) { return static_cast<detail::DeviceBase&>(d).binder(); }
}  // namespace legacy

}  // namespace palladion::gpu

namespace palladion::gpu::detail {
void fillAddresses(const PassDesc& d, std::vector<uint64_t>& out) {
    out.clear();
    for (const Use& u : d.uses) {
        if (u.region) out.push_back(u.region->arena->gpu + u.region->offset);
        else if (u.texture) out.push_back(u.access == Access::Read ? u.texture->sampled : u.texture->storage);
        else out.push_back(0);
    }
}
}  // namespace palladion::gpu::detail
