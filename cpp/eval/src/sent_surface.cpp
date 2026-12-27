#include "sent_surface.h"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace palladion::eval {

using namespace rays;

namespace {
float size(V3 v) { return std::sqrt(dot(v, v)); }
std::array<float, 3> three(V3 v) { return {v.x, v.y, v.z}; }
}  // namespace

SentSurface::SentSurface(std::shared_ptr<const ShaderSays> says, const Of& of) : says_(std::move(says)), of_(of), parts_(of.alone ? 64 : 1) {
  const Shape& s = *of.shape;
  const V3 box = s.box.any() ? s.box.hi - s.box.lo : V3{};
  side_ = std::max({size(of.to_world.way({box.x, 0, 0})), size(of.to_world.way({0, box.y, 0})), size(of.to_world.way({0, 0, box.z}))}) / kLongest;
  if (!(side_ > 0) || !std::isfinite(side_)) side_ = 0;
  // With more triangles than patches, those that lie in one cell of space and face one way are one patch.
  constexpr std::size_t kFine = 6 * 64 * 64 / 4;
  if (side_ == 0 || !of.alone || s.triangles.size() <= kFine) return;
  using Cell = std::tuple<std::int32_t, std::int32_t, std::int32_t, std::uint32_t>;
  std::vector<std::pair<Cell, std::uint32_t>> all;
  all.reserve(s.triangles.size());
  const V3 low = of.to_world.way(s.box.lo);
  for (std::uint32_t t = 0; t < s.triangles.size(); ++t) {
    const auto& [i, j, k] = s.triangles[t];
    const V3 at = of.to_world.way((s.points[i] + s.points[j] + s.points[k]) * (1.f / 3)) - low, n = cross(s.points[j] - s.points[i], s.points[k] - s.points[i]);
    const auto cell = [&](float v) { return std::isfinite(v) ? std::int32_t(std::clamp(std::floor(v / side_), -1e6f, 1e6f)) : 0; };
    const float x = std::fabs(n.x), y = std::fabs(n.y), z = std::fabs(n.z);
    const std::uint32_t axis = x >= y && x >= z ? 0 : y >= z ? 1 : 2, way = 2 * axis + ((axis == 0 ? n.x : axis == 1 ? n.y : n.z) < 0);
    all.push_back({{cell(at.x), cell(at.y), cell(at.z), way}, t});
  }
  std::ranges::sort(all);
  patch_.resize(s.triangles.size()), members_.reserve(all.size());
  for (std::size_t n = 0; n < all.size(); ++n) {
    if (!n || all[n].first != all[n - 1].first) first_.push_back(std::uint32_t(n));
    patch_[all[n].second] = std::uint32_t(first_.size() - 1), members_.push_back(all[n].second);
  }
  first_.push_back(std::uint32_t(all.size()));
}

std::uint32_t SentSurface::parts(std::uint32_t triangle) const {
  if (side_ == 0) return 1;
  const auto& [i, j, k] = of_.shape->triangles[triangle];
  const V3 a = of_.shape->points[i], ab = of_.to_world.way(of_.shape->points[j] - a), ac = of_.to_world.way(of_.shape->points[k] - a);
  const float longest = std::max({size(ab), size(ac), size(ac - ab)}) / side_;
  return std::isfinite(longest) ? std::uint32_t(std::clamp(std::ceil(longest - 1e-3f), 1.f, 255.f)) : 1;
}

const std::optional<ShaderSays::Look>& SentSurface::at(std::uint32_t triangle, float b, float c) const {
  const std::uint32_t n = parts(triangle);
  const bool with_others = n == 1 && !patch_.empty();
  std::uint32_t i = 0, j = 0;
  bool upper = false;
  if (n > 1) {
    const float x = std::clamp(b, 0.f, 1.f) * float(n), y = std::clamp(c, 0.f, 1.f) * float(n);
    i = std::min(std::uint32_t(x), n - 1), j = std::min(std::uint32_t(y), n - 1);
    if (i + j > n - 1) (i > j ? i : j) = n - 1 - std::min(i, j);  // past the third side by what rounding left
    upper = (x - float(i)) + (y - float(j)) > 1 && i + j < n - 1;
  }
  const std::uint64_t key = with_others ? std::uint64_t(1) << 63 | patch_[triangle] : std::uint64_t(triangle) << 24 | i << 9 | j << 1 | std::uint32_t(upper);
  Part& part = parts_[(key ^ key >> 7 ^ key >> 24) % parts_.size()];
  {
    const std::lock_guard hold(part.lock);
    if (const auto had = part.had.find(key); had != part.had.end()) return had->second;  // what is in there stays where it is
  }
  auto now = with_others ? asked(patch_[triangle]) : asked(triangle, n, i, j, upper);  // two who come at once both ask, and are told the same
  const std::lock_guard hold(part.lock);
  return part.had.try_emplace(key, std::move(now)).first->second;
}

namespace {
struct Mean {
  ShaderSays::Look sum{.opacity = 0};
  float many = 0;
  void add(const std::optional<ShaderSays::Look>& o) {
    if (!o) return;
    ++many;
    // Of what it covers with, colour and roughness; of its light all, as that is seen as it is.
    for (std::size_t c = 0; c < 3; ++c) sum.color[c] += o->color[c], sum.light[c] += o->light[c];
    sum.metal += o->metal, sum.roughness += o->roughness, sum.opacity += o->opacity;
  }
  std::optional<ShaderSays::Look> mean() const {
    if (!(many > 0)) return std::nullopt;
    ShaderSays::Look out = sum;
    for (std::size_t c = 0; c < 3; ++c) out.color[c] /= many, out.light[c] /= many;
    out.metal /= many, out.roughness /= many, out.opacity /= many;
    return out;
  }
};
}  // namespace

std::optional<ShaderSays::Look> SentSurface::asked(std::uint32_t triangle, std::uint32_t parts, std::uint32_t i, std::uint32_t j, bool upper) const {
  // The middles of the four triangles that it is made of, each as wide as half of it.
  Mean all;
  const auto& [p, q, r] = of_.shape->triangles[triangle];
  const V3 a = of_.shape->points[p], ab = of_.to_world.way(of_.shape->points[q] - a), ac = of_.to_world.way(of_.shape->points[r] - a);
  const float wide = std::sqrt(size(cross(ab, ac)) / 2) / float(parts) / 2;
  for (const auto [x, y] : {std::pair{1.f / 6, 1.f / 6}, {4.f / 6, 1.f / 6}, {1.f / 6, 4.f / 6}, {1.f / 3, 1.f / 3}}) {
    const float u = upper ? 1 - x : x, v = upper ? 1 - y : y;
    all.add(point(triangle, (float(i) + u) / float(parts), (float(j) + v) / float(parts), wide));
  }
  return all.mean();
}

std::optional<ShaderSays::Look> SentSurface::asked(std::uint32_t patch) const {
  Mean all;
  const std::uint32_t from = first_[patch], many = first_[patch + 1] - from;
  for (std::uint32_t k = 0; k < std::min(many, kPoints); ++k) all.add(point(members_[from + (many <= kPoints ? k : std::uint64_t(many) * (2 * k + 1) / (2 * kPoints))], 1.f / 3, 1.f / 3, side_ / 2));
  return all.mean();
}

std::optional<ShaderSays::Look> SentSurface::point(std::uint32_t triangle, float b, float c, float wide) const {
  const Shape& s = *of_.shape;
  const auto& [i, j, k] = s.triangles[triangle];
  const V3 pa = s.points[i], ab = s.points[j] - pa, ac = s.points[k] - pa, x = of_.to_world.way(ab), y = of_.to_world.way(ac);
  V3 n = cross(x, y);
  const float twice = size(n);
  if (!(twice > 0) || !std::isfinite(twice)) return std::nullopt;
  n = n * ((of_.inwards ? -1.f : 1.f) / twice);
  // Across the patch, along the first side and square to it: by how much b and c go there.
  const V3 across = x * (wide / size(x)), up = cross(n, across);
  const auto goes = [&](V3 way) {
    const float xx = dot(x, x), xy = dot(x, y), yy = dot(y, y), wx = dot(way, x), wy = dot(way, y), det = twice * twice;
    return std::array{(yy * wx - xy * wy) / det, (xx * wy - xy * wx) / det};
  };
  const std::array<std::array<float, 2>, 2> by{goes(across), goes(up)};
  const auto two = [&](const std::vector<std::array<float, 2>>& of, std::array<float, 2>& at, std::array<float, 2>& at_x, std::array<float, 2>& at_y) {
    if (of.empty()) return;
    for (std::size_t m = 0; m < 2; ++m) {
      const float db = of[j][m] - of[i][m], dc = of[k][m] - of[i][m];
      at[m] = of[i][m] + db * b + dc * c, at_x[m] = db * by[0][0] + dc * by[0][1], at_y[m] = db * by[1][0] + dc * by[1][1];
    }
  };
  ShaderSays::Point at;
  const V3 own = pa + ab * b + ac * c;
  at.position = three(of_.to_world.point(own));
  for (std::size_t m = 0; m < 3; ++m) at.position[m] = float(double(at.position[m]) + of_.origin[m]);
  at.position_x = three(across), at.position_y = three(up);
  at.own = three(own), at.own_x = three(ab * by[0][0] + ac * by[0][1]), at.own_y = three(ab * by[1][0] + ac * by[1][1]);
  at.normal = at.flat = three(n);
  two(s.uvs[0], at.uv, at.uv_x, at.uv_y), two(s.uvs[1], at.uv2, at.uv2_x, at.uv2_y);
  if (of_.colors && !s.colors.empty()) {
    const V3 col = s.colors[i] * (1 - b - c) + s.colors[j] * b + s.colors[k] * c;
    at.color = {col.x, col.y, col.z, 1};
  }
  if (!s.values.empty()) at.value = s.values[i] * (1 - b - c) + s.values[j] * b + s.values[k] * c;
  if (!s.uvs[0].empty()) {  // the way that u grows
    const auto &p = s.uvs[0][i], &q = s.uvs[0][j], &r = s.uvs[0][k];
    const float u1 = q[0] - p[0], v1 = q[1] - p[1], u2 = r[0] - p[0], v2 = r[1] - p[1], det = u1 * v2 - u2 * v1;
    V3 t = (x * v2 - y * v1) * (det < 0 ? -1.f : 1.f);
    t = t - n * dot(t, n);
    if (const float long_ = size(t); long_ > 0 && det != 0 && std::isfinite(long_)) t = t * (1 / long_), at.tangent = {t.x, t.y, t.z, (det < 0) != of_.inwards ? -1.f : 1.f};
  }
  at.base = of_.base, at.frame = of_.frame;
  return says_->surface(at);
}

}  // namespace palladion::eval
