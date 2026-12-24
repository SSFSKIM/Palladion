// N5 G.2: P6 reads the bins in bin_layout.h and the standard pattern. It is
// these passes: tileRecords, a lane a tile, writes every record of
// motion.overlay.v2 and the values of the tiles that have one; coverage2d_tile
// over R_TLIST, coverage2d_batch over what that left in R_DENSE and
// coverage2d_fine over what that left at K_HARD, all indirect, store the
// others' pixels. With ids, flatIds writes those of the first kind. `hard`: the
// last kernel reads that list, and otherwise every nonempty tile. A step with
// groups has more passes before them (bin_layout.h), and `cover` then.
#pragma once
#include <stdexcept>
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/sample_layout.h"
#include "palladion/render/tier0/pattern.h"

namespace palladion::render::coverage2d::bin {
struct FinePush {
  uint64_t constants, draws, work, report, pixels, tiles, pattern, cover;
  uint32_t width, height, hard, fault, write_ids, zero;
  uint64_t ids;
};
static_assert(sizeof(FinePush) == 96);
inline std::array<uint32_t,65> fine_pattern() {
  std::array<uint32_t,65> out{};
  const auto& pattern = tier0::standard_pattern();
  constexpr int kBits[] = {8,24,40,56};  // the tile kernel names them too
  for (size_t i=0; i<64; ++i)
    if (pattern.x[i]*128 != kG2SampleX[i] || pattern.y[i]*128 != kG2SampleY[i] || pattern.bits[i%4] != kBits[i%4])
      throw std::logic_error("coverage2d: the tile kernel holds another sample pattern");
  for (size_t i=0; i<64; ++i)
    out[i] = uint32_t(pattern.x[i]*G2_GRID) | (uint32_t(pattern.y[i]*G2_GRID)<<16);
  for (size_t i=0; i<4; ++i) out[64] |= uint32_t(pattern.bits[i]) << (8*i);
  return out;
}
}  // namespace palladion::render::coverage2d::bin
