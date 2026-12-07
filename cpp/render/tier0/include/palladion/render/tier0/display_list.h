// Tier 0's input in C1 M1: an overlay's draws, back to front (C1 K5, execution decisions).
//
// K1.a's overlay tables of Y3 fill this form, or replace it, without changing the strip buffer;
// until then the PDL importer (perf/tools/pdl/) fills it. Strokes arrive expanded to fills
// (curve::stroke), and the overlay is one isolation group composited over a transparent base.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/curve/path.h"

namespace palladion::render::tier0 {

enum class FillRule : uint8_t { NonZero = 0, EvenOdd = 1 };

struct Draw {
  const curve::Path* path = nullptr;  // borrowed: outlives the build
  curve::Affine transform;            // path units to device pixels; pixel (i, j) covers [i, i+1) x [j, j+1)
  // Premultiplied and sRGB-encoded, draw and group opacity folded in: 0 <= r, g, b <= a <= 1.
  std::array<float, 4> color{};
  FillRule rule = FillRule::NonZero;
  uint32_t entity = 0;  // FD5: index into the package's entity table, 0 for none
};

struct DisplayList {
  int width = 0, height = 0;  // device pixels
  std::vector<Draw> draws;    // paint order, back to front
};

}  // namespace palladion::render::tier0
