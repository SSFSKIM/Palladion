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

// The backend's primitives for template recording (FramePack, src/common/template.cpp): passes whose synchronisation
// the template stamped, so the backend derives nothing for them and joins nothing at submit (frame memory is owned).
struct ListBase : CommandList {
    // A barrier at this point between passes (Vulkan: one vkCmdPipelineBarrier2; Metal: an intra-encoder barrier when
    // a compute encoder is open, else a queue barrier on the next encoder).
    virtual void stampBarrier(const Dep&) = 0;
    // A compute pass with no derivation: the caller fills ComputePass::addresses itself.
    virtual ComputePass* beginComputeStamped(const char* label) = 0;
    virtual void copyStamped(Texture* src, Arena* dst, uint64_t dstOffset, uint32_t bytesPerRow) = 0;
    virtual void copyStamped(Arena* src, uint64_t srcOffset, Arena* dst, uint64_t dstOffset, uint64_t size) = 0;
    // GPU writes made visible to the host at the end of the list (Vulkan; nothing on Metal).
    virtual void hostBarrier() = 0;
};

// ComputePass::addresses for a PassDesc: a Region's first byte; a texture's storage handle when the use writes, else
// its sampled handle. Backends call it when a pass begins.
void fillAddresses(const PassDesc&, std::vector<uint64_t>& out);

}  // namespace palladion::gpu::detail
