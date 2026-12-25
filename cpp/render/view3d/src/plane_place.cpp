#include "palladion/render/view3d/plane_place.h"

#include <algorithm>
#include <cmath>

#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {
namespace {
using Row = std::array<double, 3>;
Row cross(const Row& a, const Row& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const Row& a, const Row& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
}  // namespace

PlaneSpot plane_spot(const PlanePlace& p, double px, double py) {
  const auto at = [&](std::size_t r) { return p.to[r] * px + p.to[3 + r] * py + p.to[6 + r]; };
  const double w = at(2);
  PlaneSpot s;
  s.x = at(0) / w, s.y = at(1) / w;
  for (std::size_t axis = 0; axis < 2; ++axis) {
    s.slopes[2 * axis] = (p.to[3 * axis] - s.x * p.to[3 * axis + 2]) / w;
    s.slopes[2 * axis + 1] = (p.to[3 * axis + 1] - s.y * p.to[3 * axis + 2]) / w;
  }
  const Row pixel{px, py, 1};
  s.away = dot(p.away, pixel) / p.det, s.depth = dot(p.depth, pixel) / p.det;
  s.back = p.det < 0;
  s.shows = s.away > 0 && w / p.det > 0;
  return s;
}

PlanePlace between(const PlanePlace& a, const PlanePlace& b, double t) {
  PlanePlace out;
  for (std::size_t k = 0; k < 9; ++k) out.to[k] = std::lerp(a.to[k], b.to[k], t);
  for (std::size_t k = 0; k < 3; ++k) out.away[k] = std::lerp(a.away[k], b.away[k], t), out.depth[k] = std::lerp(a.depth[k], b.depth[k], t);
  out.det = std::lerp(a.det, b.det, t);
  return out;
}

PlanePlace plane_place(const scene::FrameDescription& d, std::uint32_t card, std::uint32_t width, std::uint32_t height, std::uint32_t step) {
  const auto m = card_clip(d, card, width, height, step);
  const auto& steps = d.scene3->cards.at(card).plane;
  const auto& plane = steps[std::min<std::size_t>(step, steps.size() - 1)];
  // Of the drawing's (x, y, 1): the pixel's two places and 1, times the distance and the drawing's own third number.
  const auto row = [&](std::size_t r) { return Row{m[r], m[4 + r], m[12 + r]}; };
  const Row w = row(3), cx = row(0), cy = row(1), depth = row(2), own{plane[3], plane[7], plane[15]};
  Row x, y;
  for (std::size_t k = 0; k < 3; ++k) x[k] = (cx[k] + w[k]) * .5 * width, y[k] = (w[k] - cy[k]) * .5 * height;
  const std::array<Row, 3> back{cross(y, w), cross(w, x), cross(x, y)};
  PlanePlace p;
  p.det = dot(x, back[0]);
  for (std::size_t c = 0; c < 3; ++c) {
    for (std::size_t r = 0; r < 3; ++r) p.to[3 * c + r] = back[c][r];
    p.away[c] = dot(own, back[c]), p.depth[c] = dot(depth, back[c]);
  }
  return p;
}

}  // namespace palladion::render::view3d
