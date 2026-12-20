#include "metal_hooks.h"

#include "../../src/metal/test_hooks.h"

namespace battery::metal_hooks {

size_t commandBuffersHeld(Device& d) { return metal::test::commandBuffersHeld(d); }
AllocatorRule allocatorRule(Device& d) {
    const auto r = metal::test::allocatorRule(d);
    return {r.on, r.pooledWithLive, r.takenWithLive, r.waited, r.waiting};
}
bool holdCommandBuffers(Device& d, bool on) { return metal::test::holdCommandBuffers(d, on); }
bool poolAllocatorBeforeItsCommandBuffers(Device& d) { return metal::test::poolAllocatorBeforeItsCommandBuffers(d); }
std::vector<std::pair<double, double>> pieceTimes(Device& d, SubmitSerial s) { return metal::test::pieceTimes(d, s); }
double committedAt(Device& d, SubmitSerial s) { return metal::test::committedAt(d, s); }
uint32_t commitsReported(Device& d, SubmitSerial s) { return metal::test::commitsReported(d, s); }
int tableOutcome(Device& d, SubmitSerial s) { return metal::test::tableOutcome(d, s); }
bool setPieceTimes(Device& d, SubmitSerial s, std::span<const std::pair<double, double>> t, bool arrived) {
    return metal::test::setPieceTimes(d, s, t, arrived);
}
double queuedWaitHolds() { return metal::test::queuedWaitHolds(); }
void loseFeedbackFrom(Device& d, SubmitSerial s, std::chrono::milliseconds wait) {
    metal::test::loseFeedbackFrom(d, s, wait);
}

}  // namespace battery::metal_hooks
