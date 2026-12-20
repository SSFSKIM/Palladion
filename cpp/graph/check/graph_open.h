// How graph-check and graph-cost open a device (frame_pool.h): testkit's options with the frame pool pinned, and one
// line at open naming the pool. Only in the binaries that link pld_gpu_testkit. check_opens.sh (a ctest) refuses a
// device open under cpp/graph/check that does not come through here.
#pragma once
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "frame_pool.h"
#include "palladion/gpu/testkit.h"

namespace palladion::graph::check {

// The process's pool: kGraphCheckFramePool, or PALLADION_GRAPH_CHECK_FRAME_POOL's. A malformed override stops the
// process before any device opens.
inline std::uint64_t graphCheckFramePool() {
  static const std::uint64_t pool = [] {
    const char* text = std::getenv(kFramePoolEnv);
    const std::optional<std::uint64_t> p = framePoolFrom(text);
    if (!p) {
      std::fprintf(stderr, "graph-check: %s is not a byte count: %s\n", kFramePoolEnv, text);
      std::exit(2);
    }
    return *p;
  }();
  return pool;
}

inline bool framePoolOverridden() { return std::getenv(kFramePoolEnv) != nullptr; }

// For an arm that opens no Palladion device (the raw Metal arms): a malformed override stops it all the same.
inline void validateFramePoolOverride() { (void)graphCheckFramePool(); }

// What every graph-check and graph-cost device opens with: `o` with its frame budget pinned, unless `o` names its own.
// PLD_GRAPH_OPEN and the comparisons below apply it themselves, so no caller can hand a device unpinned options.
inline gpu::DeviceOptions pinnedOptions(gpu::DeviceOptions o) { return pinFramePool(std::move(o), graphCheckFramePool()); }
// testkit's options, pinned: what an arm starts from, and sets what else it needs on the copy (a budget it sets is its
// own).
inline gpu::DeviceOptions graphCheckOptions() { return pinnedOptions(gpu::testkit::options()); }

inline void printFramePool(gpu::Device& d) {
  std::printf("%s\n", framePoolLine(d, graphCheckFramePool(), framePoolOverridden()).c_str());
  std::fflush(stdout);
}

// A case printing each device's line as it starts on it.
inline gpu::testkit::Case framePoolCase(gpu::testkit::Case c) {
  return [c = std::move(c)](gpu::Device& d) {
    printFramePool(d);
    return c(d);
  };
}

// testkit's two comparisons, which open their own devices: on `base` pinned, each device printing its line.
inline ::testing::AssertionResult pinnedDerivedEqualsOracle(gpu::testkit::Case c,
                                                            gpu::DeviceOptions base = graphCheckOptions()) {
  return gpu::testkit::derivedEqualsOracle(framePoolCase(std::move(c)), pinnedOptions(std::move(base)));
}
inline ::testing::AssertionResult pinnedPoisonRuns(gpu::testkit::Case c, bool& equal,
                                                   gpu::DeviceOptions base = graphCheckOptions()) {
  return gpu::testkit::poisonRuns(framePoolCase(std::move(c)), equal, pinnedOptions(std::move(base)));
}

}  // namespace palladion::graph::check

// PLD_GPU_OPEN on the options pinned (PLD_GRAPH_OPEN(d, {}) opens pinned too), then the device's frame-pool line.
#define PLD_GRAPH_OPEN(dev, ...)                                                  \
  PLD_GPU_OPEN(dev, ::palladion::graph::check::pinnedOptions(__VA_ARGS__));       \
  ::palladion::graph::check::printFramePool(*dev)
