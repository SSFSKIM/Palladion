#include <cstdio>
#include <cstdlib>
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
// A way to move, from where things are in the frame to where they are in each key view.
struct Alike {
  bool known = false;  // else of one thing alone, which isn't there at all three
  std::array<std::array<D3, 3>, 2> turn{};  // where the axes go
  std::array<D3, 2> to{};
  std::size_t count = 0;

  D3 at(std::size_t k, const D3& p) const {
    D3 o = to[k];
    for (int a = 0; a < 3; ++a)
      for (int c = 0; c < 3; ++c) o[c] += turn[k][a][c] * p[a];
    return o;
  }
  static Alike of(const std::array<Thing, 3>& t) {
    Alike g;
    const auto& h = t[0].half;
    const D3 x = cross(h[1], h[2]), y = cross(h[2], h[0]), z = cross(h[0], h[1]);
    const double volume = dot(h[0], x);
    g.known = std::ranges::all_of(t, [](const Thing& x) { return x.there && !x.endless; }) && std::abs(volume) > 1e-9 * std::pow(dot(h[0], h[0]) + dot(h[1], h[1]) + dot(h[2], h[2]), 1.5);
    if (!g.known) return g;
    for (std::size_t k = 0; k < 2; ++k) {
      for (int a = 0; a < 3; ++a)
        for (int c = 0; c < 3; ++c) g.turn[k][a][c] = (x[a] * t[k + 1].half[0][c] + y[a] * t[k + 1].half[1][c] + z[a] * t[k + 1].half[2][c]) / volume;
      g.to[k] = {};
      const D3 there = g.at(k, t[0].middle);
      for (int c = 0; c < 3; ++c) g.to[k][c] = t[k + 1].middle[c] - there[c];
    }
    return g;
  }
  /// Whether it goes where this says, but for a fiftieth of its size.
  bool takes(const std::array<Thing, 3>& t) const {
    if (!known || !std::ranges::all_of(t, [](const Thing& x) { return x.there && !x.endless; })) return false;
    double size = 0;
    for (const D3& h : t[0].half) size += dot(h, h);
    const auto near = [&](const D3& a, const D3& b) {
      double d = 0;
      for (int c = 0; c < 3; ++c) d += (a[c] - b[c]) * (a[c] - b[c]);
      return d <= size / 2500;
    };
    for (std::size_t k = 0; k < 2; ++k) {
      if (!near(at(k, t[0].middle), t[k + 1].middle)) return false;
      for (int a = 0; a < 3; ++a) {
        D3 tip = t[0].middle, there = t[k + 1].middle;
        for (int c = 0; c < 3; ++c) tip[c] += t[0].half[a][c], there[c] += t[k + 1].half[a][c];
        if (!near(at(k, tip), there)) return false;
      }
    }
    return true;
  }
  Thing then(std::size_t k, const Box& b) const {
    Thing t;
    t.there = true;
    D3 middle;
    for (int c = 0; c < 3; ++c) middle[c] = (b.lo[c] + b.hi[c]) / 2;
    t.middle = at(k, middle);
    for (int a = 0; a < 3; ++a)
      for (int c = 0; c < 3; ++c) t.half[a][c] = turn[k][a][c] * (b.hi[a] - b.lo[a]) / 2;
    for (int c = 0; c < 3; ++c) {
      const double aside = std::abs(t.half[0][c]) + std::abs(t.half[1][c]) + std::abs(t.half[2][c]);
      t.world.lo[c] = t.middle[c] - aside, t.world.hi[c] = t.middle[c] + aside;
    }
    return t;
  }
};
/// Whether what it hides goes evenly from the one key view to the other for all that is near it: it moves by less than so much
/// of its size, of which the light between the two is wrong by an eighth of the square.
const double kHardly = std::getenv("SKYHARDLY") ? std::atof(std::getenv("SKYHARDLY")) : .15;
bool hardly_moves(const std::array<Thing, 3>& t) {
  if (!std::ranges::all_of(t, [](const Thing& x) { return x.there && !x.endless; })) return false;
  double size = 0;
  for (const D3& h : t[0].half) size += dot(h, h);
  const auto near = [&](const Thing& a, const Thing& b) {
    for (int corner = 0; corner < 8; ++corner) {
      double d = 0;
      for (int c = 0; c < 3; ++c) {
        double v = b.middle[c] - a.middle[c];
        for (int k = 0; k < 3; ++k) v += (corner >> k & 1 ? 1 : -1) * (b.half[k][c] - a.half[k][c]);
        d += v * v;
      }
      if (d > size * kHardly * kHardly) return false;
    }
    return true;
  };
  return near(t[1], t[2]) && near(t[1], t[0]) && near(t[0], t[2]);
}
}  // namespace

std::uint32_t moments_of(std::uint32_t step, std::uint32_t steps, bool whole) {
  std::uint32_t mask = 0;
  for (std::uint32_t m = 0; m < kMoments; ++m)
    if (whole || rays::moment_step(m, steps) == step) mask |= 1u << m;
  return mask;
}

std::uint32_t put_boxes(const scene::FrameDescription& d, std::uint32_t step, std::span<MoverBox> box) {
  using At = scene::Around::Moving::At;
  // Nobody knows how far copies reach: takenAt goes by what the two key views say.
  std::vector<std::array<Thing, 3>> things;
  Box all;
  for (const scene::Around::Moving& m : d.around->moving) {
    std::array<Thing, 3> t;
    const auto put = [&](std::size_t k, const At& at, const scene::Scene3& s, std::uint32_t of) {
      if (at.draw != scene::KeyView::kNotThere && !s.draw(at.draw).copied && rays::Casters::blocks(s.draw(at.draw))) t[k] = thing_at(s.draw(at.draw), of, at, d.scene3->origin);
    };
    put(0, m.now, *d.scene3, step);
    for (std::size_t k = 0; k < d.around->keys.size() && k < 2; ++k) put(k + 1, m.then[k], *d.around->keys[k].seen->scene3, 0);
    if (std::ranges::none_of(t, &Thing::there)) continue;
    if (hardly_moves(t)) continue;
    for (const Thing& x : t)
      if (x.there && !x.endless) all.take(x.world.lo), all.take(x.world.hi);
    things.push_back(t);
  }
  if (things.size() <= kBoxes) {
    for (std::size_t i = 0; i < things.size(); ++i)
      for (std::size_t k = 0; k < 3; ++k) box[k * kBoxes + i] = box_of(things[i][k]);
    return std::uint32_t(things.size());
  }
  static const bool say = std::getenv("SKYBOXES");
  // One box for several has to move as they do, or it says that nothing changes where they pass. So what moves alike is
  // together, and as many boxes as are left over part the larger of such groups by where the things are.
  std::vector<Alike> groups;
  std::vector<std::uint32_t> group(things.size());
  for (std::size_t i = 0; i < things.size(); ++i) {
    const auto& t = things[i];
    const auto it = std::ranges::find_if(groups, [&](const Alike& g) { return g.takes(t); });
    group[i] = std::uint32_t(it - groups.begin());
    if (it == groups.end()) groups.push_back(Alike::of(t));
    ++groups[group[i]].count;
  }
  std::vector<std::array<std::uint32_t, 3>> order;  // by group, and then by where
  for (std::uint32_t i = 0; i < things.size(); ++i) order.push_back({group[i], curve(std::ranges::find_if(things[i], &Thing::there)->middle, all), i});
  std::ranges::sort(order);
  std::uint32_t n = 0;
  const auto put = [&](std::size_t first, std::size_t end, const Alike* alike) {
    std::array<Box, 3> some;
    std::array<bool, 3> any{}, endless{};
    for (std::size_t i = first; i < end; ++i)
      for (std::size_t k = 0; k < 3; ++k)
        if (const Thing& t = things[order[i][2]][k]; t.there) {
          if (t.endless) endless[k] = true;
          else some[k].take(t.world.lo), some[k].take(t.world.hi), any[k] = true;
        }
    for (std::size_t k = 0; k < 3; ++k)
      box[k * kBoxes + n] = endless[k] ? MoverBox{{}, {}, 2} : !any[k] ? MoverBox{} : k && alike && alike->known ? box_of(alike->then(k - 1, some[0])) : upright(some[k]);
    ++n;
  };
  if (say) std::fprintf(stderr, "boxes: %zu things, %zu ways\n", things.size(), groups.size());
  if (groups.size() <= kBoxes) {
    const std::size_t spare = kBoxes - groups.size(), more = std::max<std::size_t>(things.size() - groups.size(), 1);
    for (std::size_t at = 0; at < order.size();) {
      const Alike& g = groups[order[at][0]];
      const std::size_t parts = 1 + spare * (g.count - 1) / more;
      for (std::size_t k = 0; k < parts; ++k) put(at + k * g.count / parts, at + (k + 1) * g.count / parts, &g);
      at += g.count;
    }
    return n;
  }
  // Too many that go each its own way: those near one another together, whatever they do.
  std::ranges::sort(order, {}, [](const auto& o) { return std::pair(o[1], o[2]); });
  for (std::size_t g = 0; g < kBoxes; ++g) put(g * order.size() / kBoxes, (g + 1) * order.size() / kBoxes, nullptr);
  return kBoxes;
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

view3d::Takes taken_by(const scene::Scene3& s) {
  return view3d::takes_of(s, rays::Casters::blocks);
}

}  // namespace palladion::render::sky
