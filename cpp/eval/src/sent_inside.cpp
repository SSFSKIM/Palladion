#include "sent_inside.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace palladion::eval {

SentInside::SentInside(std::shared_ptr<const ShaderSays> says, const Place& low, const Place& high, std::shared_ptr<const BodyDepth> depth)
    : says_(std::move(says)), depth_(std::move(depth)), low_(low) {
  side_ = std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2], 0.f}) / float(kLongest);
  for (std::size_t a = 0; a < 3 && side_ > 0; ++a) count_[a] = std::clamp(std::uint32_t(std::ceil((high[a] - low[a]) / side_ - 1e-3f)), 1u, kLongest);
}

SentInside::Sent SentInside::at(const Place& place) const {
  std::array<std::uint32_t, 3> cell{};
  for (std::size_t a = 0; a < 3 && side_ > 0; ++a) cell[a] = std::uint32_t(std::clamp((place[a] - low_[a]) / side_, 0.f, float(count_[a] - 1)));
  const std::uint32_t key = (cell[2] * kLongest + cell[1]) * kLongest + cell[0];
  Part& part = parts_[key % parts_.size()];
  {
    const std::lock_guard hold(part.lock);
    if (const auto had = part.had.find(key); had != part.had.end()) return had->second;
  }
  const Sent now = asked(cell);  // two who come at once both ask, and are told the same
  const std::lock_guard hold(part.lock);
  return part.had.try_emplace(key, now).first->second;
}

SentInside::Sent SentInside::asked(const std::array<std::uint32_t, 3>& cell) const {
  // Every other corner of a cube in its middle, half as wide: any two of them differ along two axes.
  struct Point {
    Place at;
    double depth = 0;
  };
  std::array<Point, 4> points;
  bool any = false;
  for (std::uint32_t k = 0; k < 4; ++k) {
    const std::array<bool, 3> far = {(k & 1) != 0, (k & 2) != 0, ((k ^ k >> 1) & 1) == 0};
    for (std::size_t a = 0; a < 3; ++a) points[k].at[a] = low_[a] + (float(cell[a]) + (far[a] ? .75f : .25f)) * side_;
    if (depth_) points[k].depth = depth_->at({points[k].at[0], points[k].at[1], points[k].at[2]}), any = any || points[k].depth >= 0;
  }
  Sent out;
  int many = 0;
  for (const Point& p : points) {
    if (any && !(p.depth >= 0)) continue;  // it lies outside, where nothing is
    const ShaderSays::Sent s = says_->inside(p.at, side_ / 2, float(std::max(p.depth, 0.)));
    ++many;
    if (s.color) ++out.colors;
    if (s.light) ++out.lights;
    for (std::size_t c = 0; c < 3; ++c) out.color[c] += s.color ? (*s.color)[c] : 0, out.light[c] += s.light ? (*s.light)[c] : 0;
  }
  const float each = 1 / float(many);
  out.colors *= each, out.lights *= each;
  for (std::size_t c = 0; c < 3; ++c) out.color[c] *= each, out.light[c] *= each;
  return out;
}

}  // namespace palladion::eval
