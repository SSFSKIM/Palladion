#include "frame.h"
#include "palladion/render/rows/rows.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>
#include <stdexcept>
#include <vector>

#include "../../shadows/src/frame.h"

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
MoverBox upright(const Box& b) {
  MoverBox out{};
  for (int k = 0; k < 3; ++k) {
    out.row[k][k] = 1;
    out.row[k][3] = float(-(b.lo[k] + b.hi[k]) / 2);
    out.half[k] = float((b.hi[k] - b.lo[k]) / 2);
  }
  out.there = 1;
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

// A thing's box at one time.
struct Thing {
  bool there = false, endless = false;  // the second: nobody can say how much it hides
  D3 middle{};
  std::array<D3, 3> half{};  // its half axes
  Box world;
};
constexpr double kEnd = 1e12;
Thing thing_at(const scene::Draw3& w, std::uint32_t step, const scene::Around::Moving::At& at, const scene::Vec3d& origin) {
  Thing t;
  if (!rays::Casters::blocks(w)) return t;
  const scene::Mat4 m = seen_from(w.model.at(w.model.size() == 1 ? 0 : step), origin);
  t.there = true, t.middle = {m[12], m[13], m[14]};
  D3 aside{};
  for (int a = 0; a < 3; ++a) {
    const double middle = (double(at.lo[a]) + at.hi[a]) / 2, half = (double(at.hi[a]) - at.lo[a]) / 2;
    for (int k = 0; k < 3; ++k) t.middle[k] += m[4 * a + k] * middle, t.half[a][k] = m[4 * a + k] * half, aside[k] += std::abs(t.half[a][k]);
  }
  for (int k = 0; k < 3; ++k) t.world.lo[k] = t.middle[k] - aside[k], t.world.hi[k] = t.middle[k] + aside[k];
  if (!std::isfinite(dot(t.world.lo, t.world.lo) + dot(t.world.hi, t.world.hi)) || dot(aside, aside) > kEnd * kEnd)
    t.endless = true, t.middle = {}, t.half = {}, t.world = {};
  return t;
}
MoverBox box_of(const Thing& t) {
  if (!t.there) return {};
  if (t.endless) return MoverBox{{}, {}, 2};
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
  if (!(most > 0) || thin > 1) return upright(t.world);
  if (thin == 1) axis[flat] = cross(axis[(flat + 1) % 3], axis[(flat + 2) % 3]);
  if (std::max({std::abs(dot(axis[0], axis[1])), std::abs(dot(axis[1], axis[2])), std::abs(dot(axis[2], axis[0]))}) > 1e-3) return upright(t.world);
  MoverBox b{};
  for (int a = 0; a < 3; ++a) {
    for (int k = 0; k < 3; ++k) b.row[a][k] = float(axis[a][k]);
    b.row[a][3] = float(-dot(axis[a], t.middle));
    b.half[a] = float(size[a]);
  }
  b.there = 1;
  return b;
}
}  // namespace

std::uint32_t moments_of(std::uint32_t step, std::uint32_t steps, bool whole) {
  std::uint32_t mask = 0;
  for (std::uint32_t m = 0; m < kMoments; ++m)
    if (whole || rays::moment_step(m, steps) == step) mask |= 1u << m;
  return mask;
}

std::size_t most_boxes(const scene::FrameDescription& d) { return (3 * sizeof(MoverBox) + sizeof(MoverWay)) * std::min<std::size_t>(d.around->moving.size() + d.around->beside.size(), kMostBoxes); }

std::vector<MoverWay> ways_of(std::span<const MoverBox> boxes) {
  const std::size_t n = boxes.size() / 3;
  std::vector<MoverWay> out(n);
  for (std::size_t i = 0; i < n; ++i) {
    MoverWay& w = out[i];
    std::array<std::array<D3, 8>, 3> corner;  // from the middle
    std::array<float*, 3> middle{w.middle0, w.middle1, w.middle2};
    w.known = 1;
    for (std::size_t k = 0; k < 3; ++k) {
      const MoverBox& b = boxes[k * n + i];
      if (b.there != 1) w.known = 0;
      double size = 0;
      for (int a = 0; a < 3; ++a) {
        size += double(b.half[a]) * b.half[a];
        middle[k][a] = -(b.row[0][a] * b.row[0][3] + b.row[1][a] * b.row[1][3] + b.row[2][a] * b.row[2][3]);
      }
      w.size = std::max(w.size, float(std::sqrt(size)));
      for (int c = 0; c < 8; ++c)
        for (int a = 0; a < 3; ++a) {
          corner[k][c][a] = 0;
          for (int r = 0; r < 3; ++r) corner[k][c][a] += (c >> r & 1 ? 1 : -1) * double(b.half[r]) * b.row[r][a];
        }
    }
    // A thing's axes keep their order from one time to another, so that corner answers corner; where one came upright and
    // another not, they do not, and the way is longer than it is.
    double turns = 0;
    for (std::size_t k = 0; k < 3; ++k)
      for (int c = 0; c < 8; ++c) {
        double d = 0;
        for (int a = 0; a < 3; ++a) d += std::pow(corner[k][c][a] - corner[(k + 1) % 3][c][a], 2);
        turns = std::max(turns, d);
      }
    w.turns = float(std::sqrt(turns));
  }
  return out;
}

std::vector<MoverBox> boxes_of(const scene::FrameDescription& d, std::uint32_t step) {
  using At = scene::Around::Moving::At;
  std::vector<std::array<Thing, 3>> things;
  Box all;
  for (const scene::Around::Moving& m : d.around->moving) {
    std::array<Thing, 3> t;
    // Nobody knows how far copies reach: around.slang goes by what the two key views say.
    const auto put = [&](std::size_t k, const At& at, const scene::Scene3& s, std::uint32_t of) {
      if (at.draw != scene::KeyView::kNotThere && !s.draw(at.draw).copied) t[k] = thing_at(s.draw(at.draw), of, at, d.scene3->origin);
    };
    put(0, m.now, *d.scene3, step);
    for (std::size_t k = 0; k < d.around->keys.size() && k < 2; ++k) put(k + 1, m.then[k], *d.around->keys[k].seen->scene3, 0);
    if (d.around->keys.size() == 1) t[2] = t[1];
    if (std::ranges::none_of(t, &Thing::there)) continue;
    for (const Thing& x : t)
      if (x.there && !x.endless) all.take(x.world.lo), all.take(x.world.hi);
    things.push_back(t);
  }
  for (const At& b : d.around->beside)
    if (const auto& w = d.scene3->draw(b.draw); !w.copied)
      if (const Thing t = thing_at(w, step, b, d.scene3->origin); t.there && !t.endless) things.push_back({t, t, t});
  const std::size_t n = std::min<std::size_t>(things.size(), kMostBoxes);
  std::vector<MoverBox> box(3 * n);
  if (things.size() == n) {
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t k = 0; k < 3; ++k) box[k * n + i] = box_of(things[i][k]);
    return box;
  }
  // One box for several that go each its own way says nothing of how they pass, but only that something does.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> order;
  for (std::uint32_t i = 0; i < things.size(); ++i) order.emplace_back(curve(std::ranges::find_if(things[i], &Thing::there)->middle, all), i);
  std::ranges::sort(order);
  for (std::size_t g = 0; g < n; ++g) {
    const std::size_t first = g * order.size() / n, end = (g + 1) * order.size() / n;
    for (std::size_t k = 0; k < 3; ++k) {
      MoverBox& to = box[k * n + g];
      if (end - first == 1) {
        to = box_of(things[order[first].second][k]);
        continue;
      }
      Box some;
      bool any = false, endless = false;
      for (std::size_t i = first; i < end; ++i)
        if (const Thing& t = things[order[i].second][k]; t.there) {
          if (t.endless) endless = true;
          else some.take(t.world.lo), some.take(t.world.hi), any = true;
        }
      if (endless) to.there = 2;
      else if (any) to = upright(some), to.there = 3;
    }
  }
  return box;
}

namespace {
/// Whether the draw's copies have other places in the key view: other rows, or others of their parts.
bool elsewhere(const scene::Draw3& w, std::uint32_t step, const scene::Draw3& there) {
  if (!w.copied) return false;
  const auto& below = w.copied->below;
  return w.copied->places->hash != there.copied->places->hash || w.copied->places->steps > 1 || !(below.at(below.size() == 1 ? 0 : step) == there.copied->below.at(0));
}
}  // namespace

std::vector<CopiedIn> copied_there(const scene::FrameDescription& d, std::uint32_t step) {
  std::vector<CopiedIn> out;
  for (std::uint32_t k = 0; k < d.around->keys.size(); ++k) {
    const scene::KeyView& key = d.around->keys[k];
    d.scene3->each_draw([&](std::uint32_t i, const scene::Draw3& w) {
      if (key.draw[i] == scene::KeyView::kNotThere) return;
      const scene::Draw3& there = key.seen->scene3->draw(key.draw[i]);
      if (!elsewhere(w, step, there)) return;
      CopiedIn& c = out.emplace_back();
      const scene::Mat4 space = seen_from(there.model.at(0), d.scene3->origin), &below = there.copied->below.at(0);
      for (int row = 0; row < 3; ++row)
        for (int at = 0; at < 4; ++at) c.there.space[row][at] = float(space[4 * at + row]), c.there.below[row][at] = float(below[4 * at + row]);
      c.there.child = there.copied->child, c.there.rows = rows::layout_of(*there.copied->places).rows;
      c.key = k, c.rows = there.copied->places;
    });
  }
  return out;
}

std::vector<Carried> carried(const scene::FrameDescription& d, std::uint32_t step) {
  std::vector<Carried> out;
  std::uint32_t copies = 0;
  out.reserve(d.around->keys.size() * d.scene3->draw_count);
  for (const scene::KeyView& key : d.around->keys)
    d.scene3->each_draw([&](std::uint32_t i, const scene::Draw3& w) {
      Carried& c = out.emplace_back();
      if (key.draw[i] == scene::KeyView::kNotThere) return;
      const scene::Draw3& there = key.seen->scene3->draw(key.draw[i]);
      if (elsewhere(w, step, there)) return void((c.there = 2, c.copied = copies++));
      const scene::Pose &a = w.model.at(w.model.size() == 1 ? 0 : step), &b = there.model.at(0);
      const float same[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
      std::memcpy(c.row, same, sizeof same);
      c.there = a == b || shadows::carry(seen_from(a, d.scene3->origin), seen_from(b, d.scene3->origin), c.row);
    });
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
    for (std::uint32_t at = 0; at < d.model.size(); ++at) {
      const scene::Mat4 m = seen_from(d.model.at(at), s.origin);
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
