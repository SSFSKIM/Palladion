// graph-check's frame pool (C12 N3): every device graph-check and graph-cost open has a frame budget that does not
// depend on the host. A device's default frame budget is half its memory (the heap's size on Vulkan, the recommended
// working set on Metal), and its bound follows what the system leaves (VK_EXT_memory_budget), which a co-tenant growing
// on the same machine lowers within a run: on the mini a KosmicKrisp budget fell from 6.57 GB to 3.08 GB. A pinned pool
// makes an admission's answer the graph's, not the host's.
//
// The pool is kGraphCheckFramePool unless PALLADION_GRAPH_CHECK_FRAME_POOL is set: then it names the pool in bytes
// (0: the device's default), and anything else, the empty string included, stops the process. The override is for a GPU bisection of the figure only: no job sets it, and run_graph_check.sh's clearing
// leaves it (it clears neither a PALLADION_GRAPH_CHECK_* name nor this one), so a bisection can pass it through the
// script. Every device prints one line at open naming its pool and where the pool came from, so an override, or an
// inherited one, is never silent.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>

#include "palladion/gpu/gpu.h"

namespace palladion::graph::check {

// For now; the final figure is decided on the GPU.
inline constexpr std::uint64_t kGraphCheckFramePool = std::uint64_t(3) << 30;  // 3 GiB, 3,221,225,472 bytes
inline constexpr const char* kFramePoolEnv = "PALLADION_GRAPH_CHECK_FRAME_POOL";

// The pool from the override's text: unset (null), kGraphCheckFramePool; decimal bytes (0: the device's default).
// Anything else is no pool (nullopt), the empty string too: a bisection's typo, or a value its script left empty,
// fails loudly instead of running at the default.
inline std::optional<std::uint64_t> framePoolFrom(const char* text) {
  if (!text) return kGraphCheckFramePool;
  if (!*text) return std::nullopt;
  std::uint64_t v = 0;
  for (const char* c = text; *c; ++c) {
    if (*c < '0' || *c > '9') return std::nullopt;
    const std::uint64_t d = std::uint64_t(*c - '0');
    if (v > (UINT64_MAX - d) / 10) return std::nullopt;
    v = v * 10 + d;
  }
  return v;
}

// `o` with its frame budget pinned to `pool`, unless it already names one (an arm's own frame budget, and every other
// budget, is kept).
inline gpu::DeviceOptions pinFramePool(gpu::DeviceOptions o, std::uint64_t pool) {
  if (o.budgets.frame == 0) o.budgets.frame = pool;
  return o;
}

// The line a device prints at open: its frame budget's limit, as the device holds it, and its source.
inline std::string framePoolLine(gpu::Device& d, std::uint64_t pool, bool overridden) {
  const std::uint64_t asked = d.options().budgets.frame;
  const std::string source = asked == 0 ? "the device's default (half its memory budget)"
                             : asked == pool ? (overridden ? std::string("pinned by ") + kFramePoolEnv
                                                           : std::string("pinned (kGraphCheckFramePool)"))
                                             : std::string("the arm's own");
  return "[graph-check] frame pool " + std::to_string(d.frameBudget().limit()) + " bytes: " + source;
}

}  // namespace palladion::graph::check
