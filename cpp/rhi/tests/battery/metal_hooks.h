// The Metal backend's test hooks (src/metal/test_hooks.h) for the battery's C++ cases, through metal_hooks_mtl.mm.
// Metal only.
#pragma once

#include "palladion/rhi/rhi.h"

#include <chrono>
#include <span>
#include <utility>
#include <vector>

namespace battery::metal_hooks {

using namespace palladion::rhi;

size_t commandBuffersHeld(Device&);
std::vector<std::pair<double, double>> pieceTimes(Device&, SubmitSerial);
double committedAt(Device&, SubmitSerial);
uint32_t commitsReported(Device&, SubmitSerial);
int tableOutcome(Device&, SubmitSerial);  // 0 pending, 1 succeeded, 2 failed (detail::confirmTables)
bool setPieceTimes(Device&, SubmitSerial, std::span<const std::pair<double, double>>, bool arrived = true);
double queuedWaitHolds();
void loseFeedbackFrom(Device&, SubmitSerial, std::chrono::milliseconds wait);

}  // namespace battery::metal_hooks
