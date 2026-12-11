// What both backends share beyond the derivation: the base objects that carry a resource's synchronisation state, and
// the device base the legacy binder hangs from. Internal to spikes/gpulayer.
#pragma once

#include <memory>

#include "palladion/gpu/gpu.h"
#include "palladion/gpu/legacy.h"
#include "sync.h"

namespace palladion::gpu::detail {

struct RegionBase : Region {
    ResourceSync sync;
    bool readback = false;  // in a Readback arena: a list that writes it records a host barrier at its end (Vulkan)
};

struct TextureBase : Texture {
    ResourceSync sync;
};

// The ResourceSync of a declared use (mergeUses).
inline ResourceSync* resourceOf(const Use& u) {
    if (u.region) return &static_cast<RegionBase*>(u.region)->sync;
    if (u.texture) return &static_cast<TextureBase*>(u.texture)->sync;
    return nullptr;
}

class DeviceBase : public Device {
public:
    virtual legacy::Binder& binder() = 0;
};

// Backend entry points (absent backends return null with the reason on stderr).
std::unique_ptr<Device> createVulkanDevice(const DeviceOptions&);
std::unique_ptr<Device> createMetalDevice(const DeviceOptions&);

}  // namespace palladion::gpu::detail

namespace palladion::gpu::detail {

// ComputePass::addresses for a PassDesc: a Region's first byte; a texture's storage handle when the use writes, else
// its sampled handle. Backends call it when a pass begins.
void fillAddresses(const PassDesc&, std::vector<uint64_t>& out);

}  // namespace palladion::gpu::detail
