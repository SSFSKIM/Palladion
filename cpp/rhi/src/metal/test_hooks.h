// Test-only hooks into the Metal backend. They are not part of the native seam (C1 FD7, palladion/rhi/metal/native.h):
// only the conformance battery includes this header, and nothing in the engine may.
#pragma once
#import <Metal/Metal.h>

#include "palladion/rhi/rhi.h"

#include <span>
#include <utility>
#include <vector>

namespace palladion::rhi::metal::test {

// Encodes a wait for `event` to reach `value` on the device's queue, so every later submission waits on the GPU until
// the CPU signals it (handoff_test.cpp's early hand-off control). It goes around the RHI's submission accounting:
// test-only.
void waitOnQueue(Device&, id<MTLSharedEvent> event, uint64_t value);

// Makes the next `n` argument tables a pass asks for under the debug layer fail to allocate (the pass is refused).
void failArgumentTables(Device&, uint32_t n);

// The command buffers the device keeps for reuse (at most kSpareCommandBuffers once a submission is made).
size_t spareCommandBuffers(Device&);

// A completed submission's command buffers' GPU start and end times (seconds), a piece per timestamp plus the last, as
// readTimestamps' bracket check reads them (empty for a submission without timestamps, or whose times expired).
// setPieceTimes replaces them, as many as there are (false otherwise), so the check can be shown times the GPU does
// not produce on demand.
std::vector<std::pair<double, double>> pieceTimes(Device&, SubmitSerial);
bool setPieceTimes(Device&, SubmitSerial, std::span<const std::pair<double, double>>);

}  // namespace palladion::rhi::metal::test
