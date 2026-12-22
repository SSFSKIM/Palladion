// X1's rules for binning and the guard band, shared by the reference and production executors.
#pragma once
#include <algorithm>
#include <cstdint>

#include "palladion/render/coverage2d/record.h"

namespace palladion::render::coverage2d {

constexpr int kGridLimit = 1 << (24 - kGridBits);  // px, a frame's largest width or height

// The first tile, along one axis, whose closed extent reaches the lower end lo/den (den > 0) of an edge's
// range, in grid units. An end exactly on a tile boundary also belongs to the tile before it, because the
// pixels there test their closed boxes. The last tile is floor(hi / (den * tile)). Not clamped to the frame.
constexpr int64_t first_closed_tile(int64_t lo, int64_t den = 1) {
  const int64_t size = den * kTile * kGrid, q = (lo - 1) / size;
  return (lo - 1) % size < 0 ? q - 1 : q;
}

// How far beyond the frame (px) an edge may end before it is cut, for a frame aligned to 64x4 and at most
// kGridLimit each way: up to 1024, less as the frame nears 2^24 grid units. Never below 4, which leaves the
// largest frame room for the 2 px where edges left of it collapse; its ends then pass 2^24 by 2^12.
constexpr float guard_band(int aligned_width, int aligned_height) {
  return float(std::max(4, std::min(1024, kGridLimit - 1 - std::max(aligned_width, aligned_height))));
}

}  // namespace palladion::render::coverage2d
