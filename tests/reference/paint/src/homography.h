// A map of a plane by nine numbers, row by row, of (x, y, 1): the third is what the first two are divided by.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference {

using Nine = std::array<double, 9>;
using Row = std::array<double, 3>;  // a x + b y + c

inline double at(const Row& r, P2 p) { return r[0] * p.x + r[1] * p.y + r[2]; }
inline Row row_of(const Nine& m, std::size_t k) { return {m[3 * k], m[3 * k + 1], m[3 * k + 2]}; }
inline P2 on(const Nine& m, P2 p) {
  const double w = at(row_of(m, 2), p);
  return {at(row_of(m, 0), p) / w, at(row_of(m, 1), p) / w};
}
inline Nine product(const Nine& p, const Nine& q) {
  Nine out{};
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 3; ++j)
      for (std::size_t k = 0; k < 3; ++k) out[3 * i + j] += p[3 * i + k] * q[3 * k + j];
  return out;
}
inline Row product(const Row& r, const Nine& m) {
  Row out{};
  for (std::size_t j = 0; j < 3; ++j)
    for (std::size_t k = 0; k < 3; ++k) out[j] += r[k] * m[3 * k + j];
  return out;
}
/// Nothing where it has none, to what its digits tell.
inline std::optional<Nine> inverse(const Nine& m) {
  const Nine c{m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
               m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
               m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3]};
  const double det = m[0] * c[0] + m[1] * c[3] + m[2] * c[6];
  const double size = std::fabs(m[0] * c[0]) + std::fabs(m[1] * c[3]) + std::fabs(m[2] * c[6]);
  if (!(std::fabs(det) > 1e-13 * size) || !std::isfinite(det)) return std::nullopt;
  Nine out;
  for (std::size_t k = 0; k < 9; ++k) out[k] = c[k] / det;
  return out;
}
/// How much it stretches a length at `p`, along where it does so most and least.
inline std::array<double, 2> stretches(const Nine& m, P2 p) {
  const double w = at(row_of(m, 2), p);
  const P2 q = on(m, p);
  const double a = (m[0] - m[6] * q.x) / w, b = (m[3] - m[6] * q.y) / w, c = (m[1] - m[7] * q.x) / w, d = (m[4] - m[7] * q.y) / w;
  const double s = std::hypot(a + d, b - c), t = std::hypot(a - d, b + c);
  return {0.5 * (s + t), 0.5 * std::fabs(s - t)};
}
/// As it is next to `p`: a straight map, in SVG order.
inline std::array<double, 6> next_to(const Nine& m, P2 p) {
  const double w = at(row_of(m, 2), p);
  const P2 q = on(m, p);
  const double a = (m[0] - m[6] * q.x) / w, b = (m[3] - m[6] * q.y) / w, c = (m[1] - m[7] * q.x) / w, d = (m[4] - m[7] * q.y) / w;
  return {a, b, c, d, q.x - a * p.x - c * p.y, q.y - b * p.x - d * p.y};
}
/// How much larger, at most, it lays down what is shown of it in a frame; 1 at least.
inline double largest(const Nine& back, int width, int height) {
  constexpr int kGrid = 20;
  double large = 1;
  for (int k = 0; k < (kGrid + 1) * (kGrid + 1); ++k) {
    const P2 p{double(width) * (k % (kGrid + 1)) / kGrid, double(height) * (k / (kGrid + 1)) / kGrid};
    if (at(row_of(back, 2), p) > 0) large = std::max(large, 1 / std::max(stretches(back, p)[1], 1e-300));
  }
  return large;
}
/// What of a polygon lies where `side` isn't below 0. An edge that two polygons share, run through in opposite
/// directions, is cut at the same point in both.
inline void cut(std::vector<P2>& q, const Row& side) {
  std::vector<P2> kept;
  for (std::size_t k = 0; k < q.size(); ++k) {
    P2 a = q[k], b = q[(k + 1) % q.size()];
    const double va = at(side, a), vb = at(side, b);
    if (va >= 0) kept.push_back(a);
    if ((va >= 0) == (vb >= 0)) continue;
    double s = va, t = vb;
    if (b.x < a.x || (b.x == a.x && b.y < a.y)) std::swap(a, b), std::swap(s, t);
    kept.push_back(a + (s / (s - t)) * (b - a));
  }
  q = std::move(kept);
}

}  // namespace palladion::reference
