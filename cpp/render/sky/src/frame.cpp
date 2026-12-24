#include "frame.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <stdexcept>

namespace palladion::render::sky {
namespace {

#include "../../shadows/src/points.inc"

using D3 = std::array<double, 3>;
D3 cross(const D3& a, const D3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double dot(const D3& a, const D3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
D3 of(const float (&v)[3]) { return {v[0], v[1], v[2]}; }

struct Box {
  D3 lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
  void take(const D3& p) {
    for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k]), hi[k] = std::max(hi[k], p[k]);
  }
};
MoverBox upright(const Box& b, float felt) {
  MoverBox out{};
  for (int k = 0; k < 3; ++k) {
    out.row[k][k] = 1;
    out.row[k][3] = float(-(b.lo[k] + b.hi[k]) / 2);
    out.half[k] = float((b.hi[k] - b.lo[k]) / 2);
  }
  out.felt = felt;
  return out;
}

// A place in a 1024-cell cube round everything, its digits in turn.
std::uint32_t curve(const D3& p, const Box& all) {
  std::uint32_t out = 0;
  for (int k = 0; k < 3; ++k) {
    const double wide = all.hi[k] - all.lo[k];
    const auto v = std::uint32_t(std::clamp(wide > 0 ? (p[k] - all.lo[k]) / wide * 1024 : 0.0, 0.0, 1023.0));
    for (std::uint32_t b = 0; b < 10; ++b) out |= (v >> b & 1u) << (3 * b + std::uint32_t(k));
  }
  return out;
}

}  // namespace

std::uint32_t moments_of(std::uint32_t step, std::uint32_t steps, bool whole) {
  std::uint32_t mask = 0;
  for (std::uint32_t m = 0; m < kMoments; ++m)
    if (whole || rays::moment_step(m, steps) == step) mask |= 1u << m;
  return mask;
}

// So many times over at most: a surface is then asked about what covers a thousandth of its half sphere (around.slang, kFelt).
constexpr float kMostFelt = 100;

std::vector<MoverBox> boxes_at(const scene::FrameDescription& d, std::uint32_t step) {
  struct Thing {
    D3 middle;
    std::array<D3, 3> half;  // its box's half axes
    Box world;
    float felt;
  };
  // Of what has no end nobody can say that it is far.
  constexpr float kEverywhere = 1e12f;
  std::vector<Thing> things;
  Box all;
  for (const scene::Around::Box& b : d.around->moving) {
    const scene::Draw3& w = d.scene3->draws.at(b.draw);
    if (!rays::Casters::blocks(w, true)) continue;
    const auto& m = w.model.at(w.model.size() == 1 ? 0 : step);
    Thing t{{m[12], m[13], m[14]}, {}, {}, 1 / std::max(b.loose, 1 / kMostFelt)};
    for (int a = 0; a < 3; ++a) {
      const double middle = (double(b.lo[a]) + b.hi[a]) / 2, half = (double(b.hi[a]) - b.lo[a]) / 2;
      for (int k = 0; k < 3; ++k) t.middle[k] += m[4 * a + k] * middle, t.half[a][k] = m[4 * a + k] * half;
    }
    D3 aside{};
    for (const D3& h : t.half)
      for (int k = 0; k < 3; ++k) aside[k] += std::abs(h[k]);
    D3 lo, hi;
    for (int k = 0; k < 3; ++k) lo[k] = t.middle[k] - aside[k], hi[k] = t.middle[k] + aside[k];
    if (!std::isfinite(dot(lo, lo) + dot(hi, hi)) || dot(aside, aside) > double(kEverywhere) * kEverywhere)
      return {upright({{-kEverywhere, -kEverywhere, -kEverywhere}, {kEverywhere, kEverywhere, kEverywhere}}, t.felt)};
    t.world.take(lo), t.world.take(hi), all.take(lo), all.take(hi);
    things.push_back(t);
  }
  std::vector<MoverBox> out;
  if (things.size() > kBoxes) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> order;
    for (std::uint32_t i = 0; i < things.size(); ++i) order.emplace_back(curve(things[i].middle, all), i);
    std::ranges::sort(order);
    for (std::size_t k = 0; k < kBoxes; ++k) {
      Box some;
      float felt = 1;
      for (std::size_t i = k * order.size() / kBoxes; i < (k + 1) * order.size() / kBoxes; ++i)
        some.take(things[order[i].second].world.lo), some.take(things[order[i].second].world.hi), felt = std::max(felt, things[order[i].second].felt);
      out.push_back(upright(some, felt));
    }
    return out;
  }
  for (const Thing& t : things) {
    std::array<double, 3> size;
    for (int a = 0; a < 3; ++a) size[a] = std::sqrt(dot(t.half[a], t.half[a]));
    const double most = std::max({size[0], size[1], size[2]});
    // A flat one has two axes, which say the third; one that is sheared is taken by its world box.
    std::array<D3, 3> axis;
    int flat = -1, thin = 0;
    for (int a = 0; a < 3; ++a) {
      if (size[a] > 1e-9 * most) for (int k = 0; k < 3; ++k) axis[a][k] = t.half[a][k] / size[a];
      else flat = a, ++thin;
    }
    if (!(most > 0) || thin > 1) {
      out.push_back(upright(t.world, t.felt));
      continue;
    }
    if (thin == 1) axis[flat] = cross(axis[(flat + 1) % 3], axis[(flat + 2) % 3]);
    if (std::max({std::abs(dot(axis[0], axis[1])), std::abs(dot(axis[1], axis[2])), std::abs(dot(axis[2], axis[0]))}) > 1e-3) {
      out.push_back(upright(t.world, t.felt));
      continue;
    }
    MoverBox b{};
    for (int a = 0; a < 3; ++a) {
      for (int k = 0; k < 3; ++k) b.row[a][k] = float(axis[a][k]);
      b.row[a][3] = float(-dot(axis[a], t.middle));
      b.half[a] = float(size[a]);
    }
    b.felt = t.felt;
    out.push_back(b);
  }
  return out;
}

KeyPlace key_place(const scene::KeyView& key, std::uint32_t width, std::uint32_t height) {
  KeyPlace out = place_of(view3d::surface_camera(key.seen->view->steps.at(0), width, height));
  for (int k = 0; k < 3; ++k) out.from[k] = float(double(out.camera.origin[k]) - key.origin[k]);
  return out;
}
KeyPlace place_of(const view3d::SurfaceCamera& camera) {
  KeyPlace out{};
  out.camera = camera;
  std::ranges::copy(camera.origin, out.from);
  // A point is origin + ahead d + across x + down y, the last two times d in perspective: the inverse of the three.
  const D3 a = of(out.camera.across), b = of(out.camera.down), c = of(out.camera.ahead);
  const D3 x = cross(b, c), y = cross(c, a), z = cross(a, b);
  const double whole = dot(a, x);
  if (!(std::abs(whole) > 0)) throw std::invalid_argument("sky: a view's camera has no extent");
  for (int k = 0; k < 3; ++k) out.x[k] = float(x[k] / whole), out.y[k] = float(y[k] / whole), out.ahead[k] = float(z[k] / whole);
  return out;
}

view3d::SurfaceCamera every(std::uint32_t by, view3d::SurfaceCamera c, std::uint32_t width, std::uint32_t height) {
  // A pixel p + .5 is another's by p + .5.
  const float aside = float(by - 1) / 2;
  for (int k = 0; k < 3; ++k) {
    (c.perspective != 0 ? c.ahead : c.origin)[k] -= aside * (c.across[k] + c.down[k]);
    c.across[k] *= float(by), c.down[k] *= float(by);
  }
  c.pixel *= float(by), c.width = width, c.height = height;
  return c;
}

void put_points(Frame& f) {
  static_assert(std::size(kPoints4) == kPoints);
  for (std::uint32_t k = 0; k < kPoints; ++k) {
    const auto part = [&](int i) { return double(kPoints4[k][i]) / (1 << 24); };
    // The unit square onto the disc, neighbours staying so (Shirley and Chiu), and up from there: by the cosine.
    const double x = 2 * part(0) - 1, y = 2 * part(1) - 1;
    constexpr double kQuarter = std::numbers::pi / 4;
    const bool wide = std::abs(x) > std::abs(y);
    const double r = wide ? x : y, turn = x == 0 && y == 0 ? 0 : wide ? kQuarter * (y / x) : 2 * kQuarter - kQuarter * (x / y);
    SkyPoint& p = f.point[k];
    p = {};
    p.way[0] = float(r * std::cos(turn)), p.way[1] = float(r * std::sin(turn)), p.way[2] = float(std::sqrt(std::max(1 - r * r, 0.0)));
    p.x = float(part(2) - .5), p.y = float(part(3) - .5);
  }
}

std::vector<std::uint32_t> taken_by(const scene::Scene3& s) {
  const auto glass = [](const scene::Draw3& d) { return d.translucent && rays::Casters::blocks(d, true); };
  if (std::ranges::none_of(s.draws, glass)) return {};
  constexpr double kHalf = 1 << 20, kAll = 1 << 30;
  std::vector<std::uint32_t> out;
  for (const scene::Draw3& d : s.draws) {
    const double by = 1 - std::clamp(double(d.material.base_color[3]), 0., 1.);
    out.push_back(!glass(d) ? 0 : by > 0 ? std::uint32_t(std::min(std::round(-std::log2(by) * kHalf), kAll)) : std::uint32_t(kAll));
  }
  return out;
}

}  // namespace palladion::render::sky
