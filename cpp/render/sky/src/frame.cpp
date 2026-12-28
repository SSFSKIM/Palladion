#include "frame.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>
#include <stdexcept>
#include <vector>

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

std::uint32_t moments_by(std::uint32_t step, std::uint32_t steps) {
  if (const std::uint32_t mask = moments_of(step, steps, false)) return mask;
  std::uint32_t next = 0;
  for (std::uint32_t m = 1; m < kMoments; ++m)
    if (std::abs(double(rays::moment_step(m, steps)) - step) < std::abs(double(rays::moment_step(next, steps)) - step)) next = m;
  return 1u << next;
}

// So many times over at most: a surface is then asked about what covers a thousandth of its half sphere (around.slang, kFelt).
constexpr float kMostFelt = 100;

std::vector<MoverBox> boxes_at(const scene::FrameDescription& d, std::uint32_t step, bool whole) {
  struct Thing {
    D3 middle;
    std::array<D3, 3> half;  // its box's half axes
    Box world;
    float felt;
  };
  // Makes it hold all of those, along its own axes, or the scene's where it has none.
  const auto swept = [](Thing& t, const std::vector<Thing>& those) {
    std::array<D3, 3> axis{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}}, own;
    bool has = true;
    for (int a = 0; a < 3; ++a) {
      const double size = std::sqrt(dot(t.half[a], t.half[a]));
      has = has && size > 0;
      for (int k = 0; k < 3; ++k) own[a][k] = t.half[a][k] / std::max(size, 1e-300);
    }
    if (has && std::max({std::abs(dot(own[0], own[1])), std::abs(dot(own[1], own[2])), std::abs(dot(own[2], own[0]))}) < 1e-3) axis = own;
    Thing out = t;
    out.middle = {};
    for (int a = 0; a < 3; ++a) {
      double lo = INFINITY, hi = -INFINITY;
      for (const Thing& of : those) {
        const double at = dot(of.middle, axis[a]), half = std::abs(dot(of.half[0], axis[a])) + std::abs(dot(of.half[1], axis[a])) + std::abs(dot(of.half[2], axis[a]));
        lo = std::min(lo, at - half), hi = std::max(hi, at + half);
      }
      for (int k = 0; k < 3; ++k) out.middle[k] += axis[a][k] * (lo + hi) / 2, out.half[a][k] = axis[a][k] * (hi - lo) / 2;
    }
    t = out;
  };
  // Of what has no end nobody can say that it is far.
  constexpr float kEverywhere = 1e12f;
  std::vector<Thing> things;
  Box all;
  for (const scene::Around::Box& b : d.around->moving) {
    const scene::Draw3& w = d.scene3->draw(b.draw);
    if (!rays::Casters::blocks(w)) continue;
    const auto placed = [&](const scene::Pose& pose) {
      const scene::Mat4 m = seen_from(pose, d.scene3->origin);
      Thing t{{m[12], m[13], m[14]}, {}, {}, 1 / std::max(b.loose, 1 / kMostFelt)};
      for (int a = 0; a < 3; ++a) {
        const double middle = (double(b.lo[a]) + b.hi[a]) / 2, half = (double(b.hi[a]) - b.lo[a]) / 2;
        for (int k = 0; k < 3; ++k) t.middle[k] += m[4 * a + k] * middle, t.half[a][k] = m[4 * a + k] * half;
      }
      return t;
    };
    Thing t = placed(w.model.at(w.model.size() == 1 ? 0 : step));
    if (whole && w.model.size() > 1) {
      std::vector<Thing> all_of;
      const rays::Places places(w, d.scene3->middle);
      for (std::uint32_t k = 0; k < kMoments; ++k)
        if (!k || places.number(k) != places.number(k - 1)) all_of.push_back(placed(places.at(k)));
      swept(t, all_of);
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

namespace {
// parts.slang's opensAlong.
constexpr std::size_t kSums = 8;
std::array<double, kSums> opens_along(const std::array<double, 3>& w) {
  const auto [x, y, z] = w;
  const double r = std::numbers::sqrt2, third = 5 * z * z - 1;
  return {r * .28209479177387814, r * .4886025119029199 * x, r * .4886025119029199 * y, r * .31539156525252 * (3 * z * z - 1),
          r * .5462742152960396 * (x * x - y * y), r * 1.0925484305920792 * x * y, r * .45704579946446577 * x * third, r * .45704579946446577 * y * third};
}
// The weights nearest to those of a sum over the half sphere, a low way's no more than 20, that give the functions' own sums:
// all of the first's, none of the others'.
void weigh(std::span<SkyPoint> of, std::span<const std::array<double, 3>> ways) {
  std::vector<std::array<double, kSums>> says(of.size());
  std::vector<double> start(of.size());
  std::array<std::array<double, kSums + 1>, kSums> m{};  // what is asked of each function's multiple
  m[0][kSums] = 2 * std::numbers::pi * opens_along({0, 0, 1})[0];
  for (std::size_t k = 0; k < of.size(); ++k) {
    says[k] = opens_along(ways[k]);
    start[k] = std::min(std::numbers::pi / std::max(ways[k][2], 1e-6), 20.);
    for (std::size_t a = 0; a < kSums; ++a) {
      m[a][kSums] -= says[k][a] * start[k] / double(of.size());
      for (std::size_t b = 0; b < kSums; ++b) m[a][b] += says[k][a] * says[k][b] * start[k] / double(of.size());
    }
  }
  for (std::size_t a = 0; a < kSums; ++a) {  // positive definite: no row need be looked for
    for (std::size_t b = 0; b < kSums; ++b) {
      if (b == a) continue;
      const double by = m[b][a] / m[a][a];
      for (std::size_t c = a; c <= kSums; ++c) m[b][c] -= by * m[a][c];
    }
  }
  for (std::size_t k = 0; k < of.size(); ++k) {
    double more = 0;
    for (std::size_t a = 0; a < kSums; ++a) more += says[k][a] * m[a][kSums] / m[a][a];
    of[k].weight = float(start[k] * (1 + more));
  }
}
std::array<SkyPoint, kPoints> points() {
  static_assert(std::size(kPoints4) == kPoints);
  std::array<SkyPoint, kPoints> out{};
  std::array<std::array<double, 3>, kPoints> ways;
  for (std::uint32_t k = 0; k < kPoints; ++k) {
    const auto part = [&](int i) { return double(kPoints4[k][i]) / (1 << 24); };
    // The unit square onto the disc, neighbours staying so (Shirley and Chiu), and up from there: by the cosine.
    const double x = 2 * part(0) - 1, y = 2 * part(1) - 1;
    constexpr double kQuarter = std::numbers::pi / 4;
    const bool wide = std::abs(x) > std::abs(y);
    const double r = wide ? x : y, turn = x == 0 && y == 0 ? 0 : wide ? kQuarter * (y / x) : 2 * kQuarter - kQuarter * (x / y);
    ways[k] = {r * std::cos(turn), r * std::sin(turn), std::sqrt(std::max(1 - r * r, 0.0))};
    SkyPoint& p = out[k];
    for (int a = 0; a < 3; ++a) p.way[a] = float(ways[k][a]);
    p.x = float(part(2) - .5), p.y = float(part(3) - .5);
    p.moment = std::min(std::uint32_t(part(4) * kMoments), kMoments - 1);
  }
  constexpr std::size_t kEach = 64;
  for (std::size_t k = 0; k < kPoints; k += kEach) weigh(std::span(out).subspan(k, kEach), std::span(ways).subspan(k, kEach));
  return out;
}
}  // namespace

void put_points(Frame& f) {
  static const auto all = points();
  std::ranges::copy(all, f.point);
}

void put_glass(const view3d::FrameData& view, Frame& f) {
  constexpr double kFar = 1e30;
  std::ranges::fill(f.glass_lo, float(kFar)), std::ranges::fill(f.glass_hi, float(-kFar));
  const scene::Scene3& s = *view.source->scene3;
  for (std::uint32_t i = 0; i < s.draw_count; ++i) {
    const scene::Draw3& d = s.draw(i);
    if ((!d.translucent && !scene::has_holes(d)) || !rays::Casters::blocks(d)) continue;
    regions::Box local;  // of a formula surface's reach the CPU knows nothing
    local.lo.fill(float(-kFar)), local.hi.fill(float(kFar));
    if (d.kind == scene::Draw3::Kind::Mesh) local = view.mesh(i).bounds;
    std::vector<scene::Pose> poses;
    for (std::uint32_t at = 0; at < d.model.size(); ++at) poses.push_back(d.model.at(at));
    if (f.flags & kOverShutter && poses.size() > 1) {
      const rays::Places places(d, s.middle);
      for (std::uint32_t k = 0; k < kMoments; ++k) poses.push_back(places.at(k));
    }
    for (const scene::Pose& pose : poses) {
      const scene::Mat4 m = seen_from(pose, s.origin);
      for (int r = 0; r < 3; ++r) {
        double lo = m[12 + r], hi = lo;
        for (int k = 0; k < 3; ++k) {
          const double a = m[4 * k + r] * local.lo[k], b = m[4 * k + r] * local.hi[k];
          lo += std::min(a, b), hi += std::max(a, b);
        }
        // What a ray's floats and the device's own are out by, and never without a thickness.
        const double more = 1e-4 * std::max({std::abs(lo), std::abs(hi), hi - lo}) + 1e-6;
        f.glass_lo[r] = std::min(f.glass_lo[r], float(std::max(lo - more, -kFar))), f.glass_hi[r] = std::max(f.glass_hi[r], float(std::min(hi + more, kFar)));
      }
    }
  }
}

view3d::Takes taken_by(const scene::Scene3& s) {
  return view3d::takes_of(s, rays::Casters::blocks);
}

}  // namespace palladion::render::sky
