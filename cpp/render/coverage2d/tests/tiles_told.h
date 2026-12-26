// What paint_tiles tells of a paint's tiles, against each of their pixels.
#pragma once
#include <gtest/gtest.h>

#include "palladion/render/coverage2d/paint_tiles.h"

namespace palladion::render::coverage2d {

struct Told {
  std::array<int, 3> told{}, are{};  // tiles, by InTile
  void look(const Paint& paint, const Paints& of, int width, int height) {
    const auto tiles = paint_tiles(paint, of, {0, 0, width / 16, height / 16});
    for (int y = 0; y < height / 16; ++y)
      for (int x = 0; x < width / 16; ++x) {
        bool nothing = true, whole = paint.blend() == BLEND_NORMAL;
        for (int k = 0; k < 256; ++k) {
          const C4 c = colour_at(paint, of, 16 * x + k % 16, 16 * y + k / 16);
          nothing = nothing && c == C4{}, whole = whole && c[3] == 1u << 24;
        }
        const InTile is = tiles ? tiles->at(x, y) : InTile::Some;
        ++told[size_t(is)], ++are[nothing ? 1 : whole ? 2 : 0];
        if (is == InTile::Nothing) EXPECT_TRUE(nothing) << x << ", " << y;
        if (is == InTile::Whole) EXPECT_TRUE(whole) << x << ", " << y;
      }
  }
};

}  // namespace palladion::render::coverage2d
