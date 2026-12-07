// Test-only hooks into the Metal backend. They are not part of the native seam (C1 FD7, palladion/rhi/metal/native.h):
// only the conformance battery includes this header, and nothing in the engine may.
#pragma once
#import <Metal/Metal.h>

#include "palladion/rhi/rhi.h"

namespace palladion::rhi::metal::test {

// Encodes a wait for `event` to reach `value` on the device's queue, so every later submission waits on the GPU until
// the CPU signals it (handoff_test.cpp's early hand-off control). It goes around the RHI's submission accounting:
// test-only.
void waitOnQueue(Device&, id<MTLSharedEvent> event, uint64_t value);

}  // namespace palladion::rhi::metal::test
