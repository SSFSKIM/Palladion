// Plane maps and boxes, for what paints with a picture.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "palladion/scene/description.h"

namespace palladion::render::coverage2d::maps {

using scene::Affine2d;
using Box = std::array<double, 4>;

inline Affine2d after(const Affine2d& m, const Affine2d& n) {  // m of n
  return {m[0] * n[0] + m[2] * n[1], m[1] * n[0] + m[3] * n[1], m[0] * n[2] + m[2] * n[3], m[1] * n[2] + m[3] * n[3],
          m[0] * n[4] + m[2] * n[5] + m[4], m[1] * n[4] + m[3] * n[5] + m[5]};
}
inline std::optional<Affine2d> inverse(const Affine2d& m) {
  const double det = m[0] * m[3] - m[1] * m[2], k = 1 / det;
  if (det == 0 || !std::isfinite(k)) return std::nullopt;
  const Affine2d r{m[3] * k, -m[1] * k, -m[2] * k, m[0] * k, (m[2] * m[5] - m[3] * m[4]) * k, (m[1] * m[4] - m[0] * m[5]) * k};
  if (!std::ranges::all_of(r, [](double v) { return std::isfinite(v); })) return std::nullopt;
  return r;
}
inline Box mapped(const Affine2d& m, const Box& b) {
  Box r{INFINITY, INFINITY, -INFINITY, -INFINITY};
  for (const double x : {b[0], b[2]})
    for (const double y : {b[1], b[3]}) {
      const double u = m[0] * x + m[2] * y + m[4], v = m[1] * x + m[3] * y + m[5];
      r = {std::min(r[0], u), std::min(r[1], v), std::max(r[2], u), std::max(r[3], v)};
    }
  return r;
}
inline void join(std::optional<Box>& to, const Box& b) {
  if (!to) to = b;
  else to = Box{std::min((*to)[0], b[0]), std::min((*to)[1], b[1]), std::max((*to)[2], b[2]), std::max((*to)[3], b[3])};
}
inline Box widened(const Box& b, double x, double y) { return {b[0] - x, b[1] - y, b[2] + x, b[3] + y}; }
inline Affine2d widen(const scene::Affine2& m) { return {m[0], m[1], m[2], m[3], m[4], m[5]}; }

// The widths of a blur under a map: the wide side and the narrow one.
inline std::array<double, 2> widths(double a, double b, double c, double d) {  // of a circle under (a, b), (c, d)
  const double A = a * a + c * c, C = b * b + d * d, B = a * b + c * d, h = std::hypot((A - C) / 2, B);
  return {std::sqrt((A + C) / 2 + h), std::sqrt(std::max(0., (A + C) / 2 - h))};
}

}  // namespace palladion::render::coverage2d::maps
