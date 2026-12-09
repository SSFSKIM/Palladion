// The Vulkan drivers stay loaded for the process (rhi.h, createDevice): devices created and destroyed one at a time,
// with none alive in between, all succeed. Without the backend's pinned instance, NVIDIA's driver on the L4 ran out
// of static TLS at the 27th. Its own process: no other device may be alive (a GPU test; skips without a Vulkan
// device unless PALLADION_REQUIRE_GPU=1, which off macOS requires one; on macOS it runs on KosmicKrisp when
// VK_DRIVER_FILES names it).
#include "palladion/rhi/rhi.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {

using namespace palladion::rhi;

TEST(DriverPin, FortyDevicesOneAtATime) {
    double firstMs = 0, laterMs = 0;
    for (int i = 0; i < 40; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        std::unique_ptr<Device> d = createDevice(Backend::Vulkan, {});
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (!d) {
#ifdef __APPLE__
            // Vulkan on macOS is KosmicKrisp, found only through VK_DRIVER_FILES (the battery's pre-flight).
            if (i == 0) GTEST_SKIP() << "no Vulkan device here (KosmicKrisp needs VK_DRIVER_FILES)";
#else
            if (i == 0 && !std::getenv("PALLADION_REQUIRE_GPU")) GTEST_SKIP() << "no Vulkan device here";
#endif
            FAIL() << "device " << i + 1 << " of 40 was not created";
        }
        (i ? laterMs : firstMs) += ms;
    }
    std::printf("first device %.1f ms, later devices %.1f ms each\n", firstMs, laterMs / 39);
}

}  // namespace
