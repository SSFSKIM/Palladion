// C12 N5, X1: a draw's last map, for a fill's path and a stroke's finished
// outline alike (the design's *The last map*; rule 5a of the below-package
// design). The one definition the oracle, P and G share.
//
//   px = M (p - about) + at        binary32, the subtraction first
//
// Deep in a zoom, M p and the translation are both large and cancel, and
// their rounding shows as edges that tremble. About a point in view, what
// is left to round is as small as the picture.
#pragma once
#include <array>
#include <cmath>

#include "palladion/curve/path.h"

namespace palladion::render::coverage2d {

struct LastMap {
  float a = 1, b = 0, c = 0, d = 1;  // as curve::Affine
  curve::Point about, at;            // a point of the path's space, and its image in px

  curve::Point apply(curve::Point p) const {
    const float x = p.x - about.x, y = p.y - about.y;
    return {a * x + c * y + at.x, b * x + d * y + at.y};
  }
  friend bool operator==(const LastMap&, const LastMap&) = default;
};

// Bit for bit what `m` does itself.
inline LastMap plain_map(const curve::Affine& m) { return {m.a, m.b, m.c, m.d, {}, {m.e, m.f}}; }

// `plain`: the draw's map to px as binary32 holds it. `exact`: the same map
// (a, b, c, d, e, f) before any rounding to binary32. Every draw of a frame
// with one map gets one result, whatever its path, so edges that two paths
// share stay shared.
inline LastMap last_map(const curve::Affine& plain, const std::array<double, 6>& exact, int width, int height) {
  constexpr float kPlain = 4096;  // px; to here the plain map's rounding is below the grid's
  if (std::fabs(plain.e) <= kPlain && std::fabs(plain.f) <= kPlain) return plain_map(plain);
  const auto& [a, b, c, d, e, f] = exact;
  // The point that lands on the view's middle, as binary32 holds it. The
  // exact map gives its image, so that rounding costs nothing.
  const double u = .5 * width - e, v = .5 * height - f, det = a * d - b * c;
  const curve::Point about{float((d * u - c * v) / det), float((a * v - b * u) / det)};
  // A map that is all but flat may have no such point near, only one whose
  // terms cancel as badly as the plain map's.
  const double x = about.x, y = about.y, reach = 4 * (std::fabs(u) + std::fabs(v));
  if (!(std::fabs(a * x) + std::fabs(c * y) + std::fabs(b * x) + std::fabs(d * y) <= reach)) return plain_map(plain);
  return {plain.a, plain.b, plain.c, plain.d, about, {float(a * x + c * y + e), float(b * x + d * y + f)}};
}

}  // namespace palladion::render::coverage2d
