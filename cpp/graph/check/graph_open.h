// How graph-check and graph-cost open a device (frame_pool.h): testkit's options with the frame pool pinned, and one
// line at open naming the pool. Only in the binaries that link pld_gpu_testkit.
#pragma once
#include <cstdio>
#include <cstdlib>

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

inline bool framePoolOverridden() {
  const char* text = std::getenv(kFramePoolEnv);
  return text && *text;
}

// Every device graph-check and graph-cost open starts from these: testkit::options() with the frame pool pinned. An
// arm sets what else it needs on the copy, and a budget it sets is its own.
inline gpu::DeviceOptions graphCheckOptions() { return pinFramePool(gpu::testkit::options(), graphCheckFramePool()); }

inline void printFramePool(gpu::Device& d) {
  std::printf("%s\n", framePoolLine(d, graphCheckFramePool(), framePoolOverridden()).c_str());
  std::fflush(stdout);
}

}  // namespace palladion::graph::check

// PLD_GPU_OPEN, then the device's frame-pool line.
#define PLD_GRAPH_OPEN(dev, opts) \
  PLD_GPU_OPEN(dev, opts);        \
  ::palladion::graph::check::printFramePool(*dev)
