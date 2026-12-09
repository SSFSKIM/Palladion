// The Metal backend's test hooks (src/metal/test_hooks.h) for the battery's C++ cases, through metal_hooks_mtl.mm.
// Metal only.
#pragma once

#include "palladion/rhi/rhi.h"

#include <span>
#include <utility>
#include <vector>

namespace battery::metal_hooks {

using namespace palladion::rhi;

size_t spareCommandBuffers(Device&);
std::vector<std::pair<double, double>> pieceTimes(Device&, SubmitSerial);
bool setPieceTimes(Device&, SubmitSerial, std::span<const std::pair<double, double>>);

}  // namespace battery::metal_hooks
