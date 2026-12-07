// The battery's pass with variants, battery.resolve (K2.c, C1 FD8): what its variants share, and the variants that
// reach a backend's own API through the native seam (beginNativePass).
#pragma once

#include "palladion/rhi/preset.h"
#include "palladion/rhi/rhi.h"

#include <memory>

namespace battery {

using namespace palladion::rhi;

constexpr uint32_t kResolveSize = 64;

// What every variant of battery.resolve reads and writes. The scene group (group 0 of variants.slang) is per frame;
// `out` is the single-sample result, a storage texture shared by the frames.
struct ResolveScene {
    ShaderModule* module = nullptr;
    BindGroupLayout* sceneLayout = nullptr;
    BindGroupLayout* resolveLayout = nullptr;
    Buffer* tris = nullptr;
    uint32_t vertexCount = 0;
    RenderPipeline* scenePipeline = nullptr;  // 4x RGBA8
    Texture* ms = nullptr;                    // 4x RGBA8, for the variants that store the samples
    Texture* out = nullptr;
    BindGroup* resolveGroup = nullptr;  // ms and out
};

// The scene through the interface, into scene.ms (stored).
void renderSceneToSamples(CommandEncoder*, const ResolveScene&, BindGroup* sceneGroup);

class ResolveVariant {
public:
    virtual ~ResolveVariant() = default;
    // Records the frame's scene and its resolve into scene.out. The scene group holds the frame's uniform and the
    // triangles, which are passed too for the native declarations.
    virtual void record(CommandEncoder*, BindGroup* sceneGroup, Buffer* uniform) = 0;
};

// battery.resolve's variants: "shared" (any backend), "tile" (Metal 4 tile memory: the samples never leave the tile)
// and "native_cs" (Vulkan: the resolve dispatched through the native seam), and the battery's preference lines.
void registerResolveVariants(VariantRegistry&);
std::unique_ptr<ResolveVariant> makeResolveVariant(std::string_view variant, Device&, const ResolveScene&);

// Test control: the tile variant skips the consumer barrier its declaration derived (metal::beginEncoder), as a
// native pass that forgot it would; the identity with oracle mode must catch it.
inline bool dropNativeBarrier = false;

// Native variants, each in its backend's file (null where the backend is another).
std::unique_ptr<ResolveVariant> makeTileResolve(Device&, const ResolveScene&);
std::unique_ptr<ResolveVariant> makeNativeComputeResolve(Device&, const ResolveScene&);

// A Metal 4 tile producer through the native seam (the differential generator): a render pass whose tile kernel writes
// kSide x kSide words into a buffer from the tile stage, slowly, as differential.slang's csWrite does. Null on another
// backend or without tile memory.
class TileWriter {
public:
    virtual ~TileWriter() = default;
    // `uniforms` holds differential.slang's DiffUniforms. With !runs, the pass declares the write and dispatches
    // nothing. False if the pass was refused.
    virtual bool record(CommandEncoder*, Buffer* uniforms, Buffer* target, bool runs) = 0;
};
std::unique_ptr<TileWriter> makeTileWriter(Device&);

// A native pass on `d`'s backend (vkCmdCopyBuffer; a Metal blit) that copies `size` bytes within `b` from `srcOffset`
// to `dstOffset`, declared as one Write use at the copy stage (which lets it read as well). False if refused.
bool nativeCopyWithin(Device& d, CommandEncoder*, Buffer* b, uint64_t srcOffset, uint64_t dstOffset, uint64_t size);
#ifdef __APPLE__
bool nativeCopyWithinMetal(CommandEncoder*, Buffer*, uint64_t srcOffset, uint64_t dstOffset, uint64_t size);
#endif

}  // namespace battery
