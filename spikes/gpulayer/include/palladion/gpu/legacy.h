// Test-only: today's binding model on the GPU layer, so that the binding change can be measured apart from every
// other change (spike B, item 3 of the brief). Not part of the proposal.
//
// A legacy pipeline is made from a module of cpp/rhi's toolchain (tools/shaders: ParameterBlocks, group g at Vulkan
// descriptor set g and at Metal buffer index g as an argument buffer of 8 bytes per field). A legacy dispatch does what
// cpp/rhi does per frame for each bind group (g3 7.2): Vulkan allocates a descriptor set from a pool, writes it and binds
// it, and frees it once the list's submission has completed; Metal writes the argument buffer (a GPU address or a
// resource id per field) into the recorder's Stream memory and binds its address at index g. Synchronisation is
// unchanged: the pass declares its uses as any pass does.
#pragma once

#include <cstdint>
#include <span>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu::legacy {

enum class Kind : uint8_t { Uniform, StorageRead, StorageWrite, StorageTexture, SampledTexture };

struct Group {
    std::span<const Kind> bindings;  // binding b is field b of the ParameterBlock
};

struct PipelineDesc {
    ShaderCode code;              // the module's SPIR-V (descriptor sets) and MSL (argument buffers)
    std::span<const Group> groups;  // group g
    const char* label = "";
};

// One binding's resource: a buffer range (bytes of an arena) or a texture.
struct Entry {
    Arena* arena = nullptr;
    uint64_t offset = 0, size = 0;  // size 0: to the end of the arena
    Texture* texture = nullptr;
};

class Binder {
public:
    virtual ~Binder() = default;
    virtual ComputePipeline* createComputePipeline(const PipelineDesc&) = 0;
    // Makes one group per element of `groups` (each in binding order), binds them and dispatches.
    virtual void dispatch(ComputePass&, ComputePipeline*, std::span<const std::span<const Entry>> groups,
                          uint32_t groupsX, uint32_t groupsY = 1, uint32_t groupsZ = 1) = 0;
};

// The device's binder (owned by the device).
Binder& binder(Device&);

}  // namespace palladion::gpu::legacy
