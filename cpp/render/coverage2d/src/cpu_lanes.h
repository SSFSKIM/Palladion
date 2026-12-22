// The 64 sample lanes of a pixel (cpux): the windings of one draw at the pixel's 64 samples, held as int32 lanes,
// and their mask. AVX2 on x86 hosts that have it, plain loops elsewhere; both compute the same integers.
#pragma once
#include <cstdint>

namespace palladion::render::coverage2d::cpu {

inline constexpr int kLanes = 64;

// One edge meeting the pixel, for the side tests: sample k (within lanes [ka, kb], the sample rows the edge spans)
// is right of it when G_k = sx_k * dy - sy_k * dx > nF, with nF = -F, F = (Xp0 - xt) dy - (Yp0 - yt) dx; all = 1:
// every lane in range is right of it (F decides alone).
struct LaneEdge {
  int32_t nF, dy, dx, dir, ka, kb, all;
};

struct Lanes {
  // acc[k] += v for k in [ka, kb]
  void (*add_range)(int32_t* acc, int ka, int kb, int32_t v);
  // the mask of the windings acc + the side tests of `n` edges under the fill rule (1: even-odd)
  uint64_t (*mask)(const int32_t* acc, const LaneEdge* e, int n, int rule);
};

// Immutable after first use, shared by all worker teams.
const Lanes& lanes();

}  // namespace palladion::render::coverage2d::cpu
