// H1's CPU model: the per-pixel accumulation the rasteriser performs, item by item in paint order, from the
// pieces of geom.h drawn as spans to the right (each piece covers columns max(j0, 0) .. right of its pixel row:
// production's per-sample test in [j0, j1], its full sample range beyond), resolved per pixel with production's
// mirror arithmetic (simple float in simple 4 x 4 tiles, 2^-24 fixed-point fragments in complex ones). It
// proves the function before the GPU exists: its overlay must equal production mask64's mirror bit for bit.
#pragma once
#include <cstdint>

#include "geom.h"
#include "palladion/render/tier0/resolve.h"

namespace tier0n::h1 {

struct ModelStats {
  uint64_t fragments = 0;        // span fragments (= ordered interlock entries on the GPU)
  uint64_t fragments_bbox = 0;   // the same with spans running to the item's frame-clamped right edge instead
  uint64_t tested = 0;           // fragments in [j0, j1] (per-sample edge test; the rest add a sample range)
  uint64_t item_pixels = 0;      // (item, pixel) pairs with fragments (= item transitions at pixels)
  uint64_t applied = 0;          // of those, with a non-empty coverage (composited)
  uint64_t complex_px = 0;       // applications in complex 4 x 4 tiles
  uint64_t overflows = 0;        // fragment merges
  int max_abs_winding = 0;
};

void model_resolve(const FrameGeom& g, t0::Overlay& out, ModelStats& st);

}  // namespace tier0n::h1
