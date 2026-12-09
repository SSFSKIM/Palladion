#include "metal_hooks.h"

#include "../../src/metal/test_hooks.h"

namespace battery::metal_hooks {

size_t spareCommandBuffers(Device& d) { return metal::test::spareCommandBuffers(d); }
std::vector<std::pair<double, double>> pieceTimes(Device& d, SubmitSerial s) { return metal::test::pieceTimes(d, s); }
bool setPieceTimes(Device& d, SubmitSerial s, std::span<const std::pair<double, double>> t) {
    return metal::test::setPieceTimes(d, s, t);
}

}  // namespace battery::metal_hooks
