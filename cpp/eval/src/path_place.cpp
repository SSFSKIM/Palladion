#include "palladion/eval/path_place.h"

#include <bit>
#include <cstdint>

namespace palladion::eval {

Place place_of(const schema::Affine2d& m) {
  const auto* v = m.m();
  return {v->Get(0), v->Get(1), v->Get(2), v->Get(3), v->Get(4), v->Get(5)};
}

bool identity_place(const Place& m) {
  constexpr Place identity = {1, 0, 0, 1, 0, 0};
  for (std::size_t k = 0; k < 6; ++k)
    if (std::bit_cast<std::uint64_t>(m[k]) != std::bit_cast<std::uint64_t>(identity[k])) return false;
  return true;
}

void place_points(std::span<const double> in, const Place& m, std::span<double> out) {
  const double a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5];
  for (std::size_t k = 0; k + 1 < in.size(); k += 2) {
    const double x = in[k], y = in[k + 1];
    // Each product, sum and offset rounded by itself (path_place.h): no operation is fused.
    const double ax = a * x, cy = c * y, bx = b * x, dy = d * y;
    const double sx = ax + cy, sy = bx + dy;
    out[k] = sx + e;
    out[k + 1] = sy + f;
  }
}

EvaluatedPath placed_path(const schema::PathData& data, const Place& m) {
  EvaluatedPath p;
  if (data.verbs()) p.verbs.assign(data.verbs()->begin(), data.verbs()->end());
  if (data.widths()) p.widths.assign(data.widths()->begin(), data.widths()->end());
  if (const auto* pts = data.points()) {
    if (identity_place(m)) {
      p.points.assign(pts->begin(), pts->end());
      return p;
    }
    p.points.resize(pts->size());
    place_points(std::span<const double>(pts->data(), pts->size()), m, p.points);
  }
  return p;
}

}  // namespace palladion::eval
