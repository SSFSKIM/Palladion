#pragma once
#include <cstdint>

namespace palladion::render::view3d::abi {

// Per recording only. Handles follow pointers and scalars in both Slang targets.
// raster.slang: draw is the original mesh draw index, or 6 * first_glyph for cards.
struct Raster {
  std::uint64_t step, draws, vertices, indices;
  std::uint32_t draw, double_sided;
  std::uint64_t glyphs, curves, words;
  std::uint64_t heads, counter, nodes;
  std::uint64_t opaque_depth, opaque_draw;
};
static_assert(sizeof(Raster) == 104);

// resolve.slang: entities is zero without an ID output. Diagnostics: max layers,
// truncated walk. Each pass has a separate 16-byte guarded pool header with the
// capacity in words; neither the nodes nor the Y10 edge store include a sentinel.
struct Resolve {
  std::uint64_t step, draws, heads, nodes, entities, diagnostics, counter, store;
  std::uint64_t opaque_color, opaque_draw, opaque_depth;
  std::uint64_t ow, s, edge, entity, depth;
};
static_assert(sizeof(Resolve) == 128);

}  // namespace palladion::render::view3d::abi
