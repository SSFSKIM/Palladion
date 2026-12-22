// The encoder's own memory as a Surface (C12 N2, NX5; the plan's "Encoder surfaces"): on Metal the planes of an
// IOSurface of VideoToolbox's pool, written by a frame and read by the encoder with no copy between. Vulkan's surfaces
// go the other way, out of our memory (export.h, which takes this header in once it lands).
//
// Who holds it when is Surface's (gpu.h), unchanged. A HandOff records nothing on Metal: a completed submission's writes
// are visible outside the GPU. The consumer therefore touches the IOSurface only after give() on its Surface answered
// true, and calls released() when the IOSurface is its own to hand out again (VideoToolbox: when the session's pool hands
// it out, or, for an IOSurface the consumer made itself, when its picture is out and IOSurfaceIsInUse says no); the layer
// never calls it.
#pragma once

#include "palladion/gpu/gpu.h"

#include <memory>
#include <string>

#if defined(__APPLE__)
#include <IOSurface/IOSurfaceRef.h>

namespace palladion::gpu {

// The Surface over `memory`, an IOSurface of 8-bit bi-planar 4:2:0 ('420v' or '420f'): plane 0 the luma (R8Unorm, the
// IOSurface's extent), plane 1 the chroma (RG8Unorm, half of it), each a texture over the IOSurface's own bytes.
//
// One IOSurface is one Surface: while a Surface over an IOSurface of this IOSurfaceID lives, importing it again answers
// that Surface, in whatever state it is (the label is the first import's). So a pool's few IOSurfaces are imported as
// they are first met, and an owner that keeps the Surfaces it was given finds each again by importing.
//
// The surface budget is charged the IOSurface's allocation (IOSurfaceGetAllocSize) while the Surface lives. Its memory is
// not the device's: the Surface keeps the IOSurface alive and lets go of it, and nothing is freed for a waiter of the
// device's. It does not mark the IOSurface in use (IOSurfaceIncrementUseCount): the owner keeps what does, the pool's
// CVPixelBuffer, until the consumer has it.
//
// `surface` is null exactly when refused: `refused` Wait (the surface budget: whenRoom) or Never, with `what` saying why
// where it was no budget (a device that is not Metal's, no IOSurface, another pixel format or planes that are not
// its, a plane the device cannot take). From any thread that is not delivering or recording: it makes textures.
struct ImportedSurface {
    std::shared_ptr<Surface> surface;
    Refusal refused;
    std::string what;
};
ImportedSurface importSurface(Device& d, IOSurfaceRef memory, std::string label);

}  // namespace palladion::gpu
#endif
