#include "slant.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace palladion::reference {

using area::operator+;
using area::operator*;

namespace {

constexpr int kSide = 32;  // cells along a side of a tile

template <std::size_t N>
std::array<double, N> parabola(const std::array<std::array<double, N>, 3>& v, double s) {
  std::array<double, N> m;
  for (std::size_t k = 0; k < N; ++k) m[k] = v[0][k] * (1 - s) * (1 - 2 * s) + v[1][k] * 4 * s * (1 - s) + v[2][k] * s * (2 * s - 1);
  return m;
}
Nine shifted(P2 by) { return {1, 0, by.x, 0, 1, by.y, 0, 0, 1}; }

}  // namespace

std::optional<Stance> Stance::at(const Plane& plane, double s) {
  Stance out;
  out.to = parabola(plane.seen, s);
  const auto back = inverse(out.to);
  if (!back) return std::nullopt;
  out.back = *back;
  out.nearness = row_of(out.back, 2);  // the plane's (u, v, 1) is the distance times this map of (x, y, 1)
  const double half = 0.5 * plane.lens;
  out.radius = {-half * out.nearness[0], -half * out.nearness[1], half * (1 / plane.focus - out.nearness[2])};
  if (const double g = out.steep(); g > 0.9)
    for (double& v : out.radius) v *= 0.9 / g;
  out.most = 0.5 * plane.most;
  return out;
}

P2 Stance::source(P2 q, P2 w) const {
  double r = reference::at(radius, q) / (1 + radius[0] * w.x + radius[1] * w.y);
  if (std::fabs(r) > most) r = std::copysign(most, r);
  return q - r * w;
}

// A tile of cells: each row's sums from the left, of the cells and of the cells times their middle's place in the tile.
struct Slant::Sums {
  static constexpr std::size_t kBytes = std::size_t(kSide) * (kSide + 1) * 8 * sizeof(double);
  std::once_flag once;
  std::vector<double> v;  // kSide rows of kSide + 1 by eight; empty where all are `same`
  Rgba same;
  std::atomic<std::uint64_t> used = 0;
};

// Of the shutter: the cells that lie on the frame of its middle.
struct Slant::Part {
  Stance stance;
  std::int64_t serial = 0;  // no two share one
  std::unique_ptr<area::Cells> cells;  // a pixel's size at level 0
  mutable area::Tiles<Sums> tiles;

  std::shared_ptr<Sums> tile(int level, std::int64_t tx, std::int64_t ty) const {
    return tiles.get({level, tx, ty}, [&](Sums& s) {
      area::Tile drawn;
      cells->draw(drawn, level, tx * kSide, ty * kSide, kSide);
      s.same = drawn.same;
      if (drawn.v.empty()) return;
      s.v.assign(std::size_t(kSide) * (kSide + 1) * 8, 0);
      for (std::size_t y = 0; y < std::size_t(kSide); ++y)
        for (std::size_t x = 0; x < std::size_t(kSide); ++x) {
          const Rgba& c = drawn.v[y * kSide + x];
          const double q[4] = {c.r, c.g, c.b, c.a};
          double* v = &s.v[(y * (kSide + 1) + x) * 8];
          for (std::size_t k = 0; k < 4; ++k) v[8 + k] = v[k] + q[k], v[12 + k] = v[4 + k] + (double(x) + 0.5) * q[k];
        }
    });
  }
};

// What the lens gathers about a point of the frame, in the cells of a level, from the cell that `centre` lies in on.
struct Slant::Spot {
  // An ellipse of the plane of cells: its height's half, its width's half at the middle, how far that goes along x with y.
  struct Ellipse {
    double x = 0, y = 0, high = 0, wide = 0, lean = 0;
    double side() const { return std::fabs(lean) * high + wide; }
  };
  // What counts at a point: `by` over the cube of `below`, on the side where `cut`, times `sign`, isn't below 0.
  struct Lobe {
    Ellipse e;
    Row below{};
    double by = 0, sign = 0;
  };
  P2 q;                      // the point, on the frame
  P2 centre;                 // where it lies, in cells
  bool point = false;        // so small that it is one cell's
  bool apart = false;        // no ellipse holds it: by points of the lens
  std::array<Lobe, 2> lobes;
  int count = 0;
  Row cut{};                 // of both lobes
  Row far{}, near{};         // the distance is `far` over `near`
  P2 low, high;
};

Slant::Slant(std::shared_ptr<const area::Ready> picture, const Plane& plane, int width, int height, bool plus) : plane_(plane) {
  moves_ = !(plane.seen[0] == plane.seen[1] && plane.seen[1] == plane.seen[2]);
  if (!(plane.focus > 0) || !(plane.lens >= 0)) throw Refused("a layer on a plane before a lens that is none");
  if (!(plane.fades[0] > 0 && plane.fades[1] >= plane.fades[0])) throw Refused("a layer on a plane that nothing hides where it reaches the eye");
  // Points of the frame, and past its edges as far as a disc reaches, at which it is looked at.
  constexpr int kGrid = 16;
  const double past = std::isfinite(plane.most) ? 0.5 * plane.most : 0;
  std::vector<P2> grid;
  for (int b = 0; b <= kGrid; ++b)
    for (int a = 0; a <= kGrid; ++a) grid.push_back({-past + (width + 2 * past) * a / kGrid, -past + (height + 2 * past) * b / kGrid});
  const double nearest = plane.fades[0];
  const auto in_sight = [&](const Stance& s, P2 p) {
    const double n = reference::at(s.nearness, p);
    return n > 0 && n * nearest < 1;
  };
  int count = 1;
  if (moves_) {
    constexpr int steps = 32;
    // How far what is in sight goes.
    std::vector<std::optional<Stance>> at;
    for (int k = 0; k <= steps; ++k) at.push_back(Stance::at(plane, double(k) / steps));
    for (P2 p : grid)
      for (int k = 0; k < steps; ++k) {
        if (!at[std::size_t(k)] || !at[std::size_t(k) + 1] || !in_sight(*at[std::size_t(k)], p)) continue;
        const P2 u = on(at[std::size_t(k)]->back, p);
        if (reference::at(row_of(at[std::size_t(k) + 1]->to, 2), u) <= nearest) continue;
        const P2 q = on(at[std::size_t(k) + 1]->to, u);
        way_ = std::max(way_, steps * std::hypot(q.x - p.x, q.y - p.y));
      }
    // The parts of the shutter that one moment's frame serves: in each no size in sight, nor distance, is far from its.
    constexpr int most = 64;
    const auto alike = [&](const Stance& from, const Stance& to) {
      const Nine m = product(to.to, from.back);
      for (P2 p : grid) {
        if (!in_sight(from, p)) continue;
        const P2 u = on(from.back, p);
        const double ratio = reference::at(row_of(to.to, 2), u) * reference::at(from.nearness, p);
        if (!(ratio > 0.6 && ratio < 1.7)) return false;
        const auto s = stretches(m, p);
        if (!(s[1] > 0.6 && s[0] < 1.7)) return false;
      }
      return true;
    };
    for (; count < most; count *= 2) {
      bool fine = true;
      for (int k = 0; k < count && fine; ++k) {
        const auto middle = Stance::at(plane, (k + 0.5) / count);
        for (double e : {0.0, 0.25, 0.75, 1.0}) {
          const auto there = Stance::at(plane, (k + e) / count);
          fine = fine && middle && there && alike(*there, *middle);
        }
      }
      if (fine) break;
    }
  }
  const double clip = 0.4 * nearest;
  for (int k = 0; k < count; ++k) {
    auto part = std::make_shared<Part>();
    const auto stance = Stance::at(plane, (k + 0.5) / count);
    const auto to_picture = inverse(plane.drawing);
    if (!to_picture) return;
    if (!stance) {  // from its edge: nothing of it, but what stands beside this moment is as near to nothing
      if (count == 1) return;
      parts_.push_back(nullptr);
      continue;
    }
    part->stance = *stance;
    auto through = std::make_shared<area::Window::Through>();
    through->forth = product(stance->to, plane.drawing);
    through->back = product(*to_picture, stance->back);
    // How large the picture is on the frame at most, where it is in sight.
    double large = 0;
    for (P2 p : grid)
      if (const double least = in_sight(*stance, p) ? stretches(through->back, p)[1] : 0; least > 0) large = std::max(large, 1 / least);
    if (large == 0) large = 1;
    const Row shown = row_of(plane.drawing, 2), distance = row_of(through->forth, 2);
    const Row ahead{distance[0] - clip * shown[0], distance[1] - clip * shown[1], distance[2] - clip * shown[2]};
    const Nine forth = through->forth;
    const auto lay = [shown, ahead, forth](std::vector<P2>& q) {
      if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(shown, p) > 0; })) cut(q, shown);
      if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(ahead, p) >= 0; })) cut(q, ahead);
      for (P2& p : q) p = on(forth, p);
    };
    static std::atomic<std::int64_t> serial{0};
    part->serial = ++serial;
    // At a quarter of a pixel, level 2, a chord lies as near its curve as a flat drawing's, and an integral is as near.
    part->cells = std::make_unique<area::Cells>(picture, P2{1, 1}, 16 * area::chord_tolerance(0), plus ? area::Means::LayerWithPlus : area::Means::Layer,
                                                4, through, lay, 1.5 * large);
    parts_.push_back(std::move(part));
  }
  if (std::all_of(parts_.begin(), parts_.end(), [](const auto& p) { return p == nullptr; })) parts_.clear();
}

Rgba Slant::mean(const Stance& now, double s, int i, int j, int cells, int points) const {
  if (parts_.empty()) return {};
  const Part* part = parts_[std::min(parts_.size() - 1, std::size_t(s * double(parts_.size())))].get();
  if (part == nullptr) return {};
  const P2 middle{i + 0.5, j + 0.5};
  const double about = 2 * std::min(std::fabs(reference::at(now.radius, middle)), now.most);
  const int coarse = about < 1.4 ? 2 : about < 12 ? 1 : 0, level = coarse + cells;
  int n = (about < 2 ? 4 : about < 6 ? 2 : 1) << points;
  if (about < 2) n = std::max(n, 1 << level);  // points as near as the cells: of what is sharp and still each is read once
  if (level > 8) throw Refused("a layer on a plane that takes smaller cells than there are");
  const double size = 1.0 / (1 << level);
  const Nine to = product(part->stance.to, now.back);              // this moment's frame to the part's
  const auto from = inverse(to);
  if (!from) return {};
  const double turned = [&] {  // the determinant's size, for the mean's weights: any factor will do, as long as it is one
    const Nine& m = *from;
    return std::fabs(m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]));
  }();
  const double steep = now.steep();
  const auto fades = plane_.fades;
  const auto left_at = [&](double far, double near) {  // of its opacity, at the distance far / near
    if (!(near > 0)) return near * far < 0 ? 0.0 : 1.0;
    const double z = far / near;
    return z <= fades[0] ? 0.0 : z >= fades[1] ? 1.0 : (z - fades[0]) / (fades[1] - fades[0]);
  };

  thread_local std::vector<Spot> spots;
  spots.clear();
  P2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
  for (int b = 0; b < n; ++b)
    for (int a = 0; a < n; ++a) {
      const P2 q{i + (a + 0.5) / n, j + (b + 0.5) / n};
      Spot spot;
      spot.q = q;
      const double w = reference::at(row_of(to, 2), q);
      const double near = reference::at(now.nearness, q);
      double r = reference::at(now.radius, q);
      Row g{now.radius[0], now.radius[1], 0};
      if (r < 0) r = -r, g = {-g[0], -g[1], 0};
      const double least = std::min(r / (1 + steep), now.most), largest = std::min(r / (1 - steep), now.most);
      if (!(w * reference::at(row_of(to, 2), middle) > 0)) {
        spot.apart = true;
        spots.push_back(spot);
        continue;
      }
      const P2 there = on(to, q);
      spot.centre = (1 / size) * there;
      if (!(std::fabs(spot.centre.x) < 1e12 && std::fabs(spot.centre.y) < 1e12)) continue;
      // The part's cells, from `centre`, to this moment's frame, from `q`.
      Nine back = product(product(shifted({-q.x, -q.y}), *from), product(shifted(there), {size, 0, 0, 0, size, 0, 0, 0, 1}));
      if (back[8] < 0)
        for (double& v : back) v = -v;
      const Row x = row_of(back, 0), y = row_of(back, 1), one = row_of(back, 2);
      spot.far = one;
      for (std::size_t k = 0; k < 3; ++k) spot.near[k] = near * one[k] + now.nearness[0] * x[k] + now.nearness[1] * y[k];
      Row along;  // the disc's radius, times `one`
      for (std::size_t k = 0; k < 3; ++k) along[k] = r * one[k] + g[0] * x[k] + g[1] * y[k];
      // x^2 + y^2 <= c^2, as an ellipse.
      const auto add = [&](const Row& c, double by, const Row& below, double sign) {
        const auto of = [&](std::size_t k, std::size_t l) { return x[k] * x[l] + y[k] * y[l] - c[k] * c[l]; };
        const double aa = of(0, 0), ab = of(0, 1), bb = of(1, 1), ac = of(0, 2), bc = of(1, 2), cc = of(2, 2), det = aa * bb - ab * ab;
        Spot::Lobe& l = spot.lobes[std::size_t(spot.count++)];
        l.by = by, l.below = below, l.sign = sign;
        if (!(aa > 0) || !(det > 0)) {
          spot.apart = true;
          return;
        }
        l.e.y = (ab * ac - aa * bc) / det;
        l.e.x = (ab * bc - bb * ac) / det;
        l.e.lean = -ab / aa;
        const double h = (ac * ac - aa * cc) / det + l.e.y * l.e.y;
        l.e.high = std::sqrt(std::max(h, 0.0));
        l.e.wide = std::sqrt(det) / aa * l.e.high;
      };
      if (largest < now.most || steep == 0) {
        add(steep == 0 ? Row{least * one[0], least * one[1], least * one[2]} : along, steep == 0 ? turned / (least * least) : r * turned,
            steep == 0 ? one : along, 0);
      } else {
        const Row held{now.most * one[0], now.most * one[1], now.most * one[2]};
        for (std::size_t k = 0; k < 3; ++k) spot.cut[k] = held[k] - along[k];
        const bool whole = r - steep * now.most >= now.most;  // all of its disc is held
        if (!whole) add(along, r * turned, along, 1);
        add(held, turned / (now.most * now.most), one, whole ? 0 : -1);
      }
      spot.point = !(largest > 0);
      double reach = 0;
      for (int k = 0; k < spot.count; ++k) reach = std::max({reach, spot.lobes[std::size_t(k)].e.high, spot.lobes[std::size_t(k)].e.side()});
      if (reach < 1e-3) spot.point = true, spot.apart = false;
      if (spot.apart) {
        spots.push_back(spot);
        continue;
      }
      if (spot.point) {
        spot.low = spot.high = spot.centre;
      } else {
        spot.low = {INFINITY, INFINITY}, spot.high = {-INFINITY, -INFINITY};
        for (int k = 0; k < spot.count; ++k) {
          const Spot::Ellipse& e = spot.lobes[std::size_t(k)].e;
          const P2 c = spot.centre + P2{e.x, e.y};
          spot.low = {std::min(spot.low.x, c.x - e.side()), std::min(spot.low.y, c.y - e.high)};
          spot.high = {std::max(spot.high.x, c.x + e.side()), std::max(spot.high.y, c.y + e.high)};
        }
      }
      low = {std::min(low.x, spot.low.x), std::min(low.y, spot.low.y)};
      high = {std::max(high.x, spot.high.x), std::max(high.y, spot.high.y)};
      spots.push_back(spot);
    }

  // The tiles about them, most often those about the pixel before.
  const auto tile_of = [](double v) { return std::int64_t(std::floor(v / kSide)); };
  struct Around {
    std::array<std::int64_t, 6> key{};
    std::vector<std::shared_ptr<Sums>> held;
    bool alike = true;
  };
  thread_local Around around;
  std::int64_t x0 = 0, y0 = 0;
  std::size_t across = 0;
  if (low.x <= high.x) {
    const std::int64_t x1 = tile_of(high.x), y1 = tile_of(high.y);
    x0 = tile_of(low.x), y0 = tile_of(low.y);
    across = std::size_t(x1 - x0 + 1);
    if (!(double(x1 - x0) * double(y1 - y0) < 1e6)) throw Refused("a layer on a plane whose blur takes too many cells");
    if (const std::array<std::int64_t, 6> key{part->serial, level, x0, x1, y0, y1}; around.key != key) {
      around.key = {};
      around.held.clear();
      around.alike = true;
      for (std::int64_t y = y0; y <= y1; ++y)
        for (std::int64_t x = x0; x <= x1; ++x) {
          around.held.push_back(part->tile(level, x, y));
          around.alike = around.alike && around.held.back()->v.empty() && around.held.back()->same == around.held.front()->same;
        }
      around.key = key;
    }
  }
  const auto& held = around.held;
  const auto read = [&](P2 p) {  // the cell that p lies in
    const std::int64_t tx = tile_of(p.x), ty = tile_of(p.y);
    const auto t = tx >= x0 && std::size_t(tx - x0) < across && ty >= y0 && std::size_t(ty - y0) * across < held.size() ? held[std::size_t(ty - y0) * across + std::size_t(tx - x0)]
                                                                                                                          : part->tile(level, tx, ty);
    if (t->v.empty()) return t->same;
    const std::size_t cx = std::size_t(std::clamp(std::floor(p.x) - double(tx * kSide), 0.0, kSide - 1.0)), cy = std::size_t(std::clamp(std::floor(p.y) - double(ty * kSide), 0.0, kSide - 1.0));
    const double* v = &t->v[(cy * (kSide + 1) + cx) * 8];
    return Rgba{v[8] - v[0], v[9] - v[1], v[10] - v[2], v[11] - v[3]};
  };

  Rgba total;
  const double enough = 1e-3 / (1 << (2 * std::min(cells, 5)));  // what a weight may be off a straight line by, of itself
  for (const Spot& spot : spots) {
    if (spot.apart) {  // by points of the lens
      const int many = 256 << (2 * std::min(points, 4));
      Rgba sum;
      for (int k = 0; k < many; ++k) {
        const double r = std::sqrt((k + 0.5) / many), a = k * std::numbers::pi * (3 - std::sqrt(5.0));
        const P2 p = now.source(spot.q, {r * std::cos(a), r * std::sin(a)});
        const double near = reference::at(now.nearness, p);
        if (!(near > 0)) continue;
        if (const P2 c = (1 / size) * on(to, p); std::fabs(c.x) < 1e12 && std::fabs(c.y) < 1e12) sum = sum + left_at(1, near) * read(c);
      }
      total = total + (1.0 / many) * sum;
      continue;
    }
    if (spot.point) {
      total = total + left_at(spot.far[2], spot.near[2]) * read(spot.centre);
      continue;
    }
    // Where the drawing fades near the lens, what counts at a point is less than its weight.
    bool fading = false;
    for (int k = 0; k < 4; ++k) {
      const P2 c{(k & 1 ? spot.high.x : spot.low.x) - spot.centre.x, (k >> 1 ? spot.high.y : spot.low.y) - spot.centre.y};
      fading = fading || left_at(reference::at(spot.far, c), reference::at(spot.near, c)) < 1;
    }
    if (around.alike && (!fading || held.front()->same == Rgba{})) {
      total = total + held.front()->same;
      continue;
    }
    double sum[4] = {}, weights = 0;
    for (int which = 0; which < spot.count; ++which) {
      const Spot::Lobe& l = spot.lobes[std::size_t(which)];
      const auto weight = [&](double x, double y) {
        const double v = reference::at(l.below, {x, y});
        return l.by / (v * v * v);
      };
      // Between two places of a row, whose weights are these: by straight lines between weights.
      const auto stretch = [&](auto&& self, std::int64_t row, double y, double height, double from, double f0, double to, double f1, int depth) -> void {
        if (depth < 24 && to - from > 0.5) {
          const double m = 0.5 * (from + to), w = weight(m, y);
          const double part_of = fading ? left_at(reference::at(spot.far, {m, y}), reference::at(spot.near, {m, y})) : 1;
          const double ends = fading ? left_at(reference::at(spot.far, {from, y}), reference::at(spot.near, {from, y})) +
                                           left_at(reference::at(spot.far, {to, y}), reference::at(spot.near, {to, y}))
                                     : 2;
          if (std::fabs(w - 0.5 * (f0 + f1)) > enough * w || std::fabs(part_of - 0.5 * ends) > enough) {
            self(self, row, y, height, from, f0, m, w, depth + 1);
            self(self, row, y, height, m, w, to, f1, depth + 1);
            return;
          }
        }
        weights += height * 0.5 * (f0 + f1) * (to - from);
        if (fading) {
          f0 *= left_at(reference::at(spot.far, {from, y}), reference::at(spot.near, {from, y}));
          f1 *= left_at(reference::at(spot.far, {to, y}), reference::at(spot.near, {to, y}));
        }
        if (f0 == 0 && f1 == 0) return;
        const double slope = (f1 - f0) / (to - from) * height, start = from + spot.centre.x, stop = to + spot.centre.x;
        const std::int64_t ty = std::int64_t(std::floor(double(row) / kSide));
        const int line = int(row - ty * kSide);
        for (std::int64_t t = tile_of(start); double(t) * kSide < stop; ++t) {
          const Sums& tile = *held[std::size_t(ty - y0) * across + std::size_t(t - x0)];
          const double origin = double(t) * kSide, a = std::max(start - origin, 0.0), b = std::min(stop - origin, double(kSide));
          if (!(a < b)) continue;
          const double base = height * f0 + slope * (origin - start);  // the weight at the tile's left side
          if (tile.v.empty()) {
            const double w = base * (b - a) + 0.5 * slope * (b * b - a * a);
            sum[0] += w * tile.same.r, sum[1] += w * tile.same.g, sum[2] += w * tile.same.b, sum[3] += w * tile.same.a;
            continue;
          }
          const double* v = &tile.v[std::size_t(line) * (kSide + 1) * 8];
          const int ka = std::min(int(a), kSide - 1), kb = std::min(int(b), kSide - 1);
          const double *va = v + ka * 8, *vb = v + kb * 8;
          for (int q = 0; q < 4; ++q) {
            const double ca = va[8 + q] - va[q], cb = vb[8 + q] - vb[q];
            const double whole = vb[q] + (b - kb) * cb - va[q] - (a - ka) * ca;
            const double turned = vb[4 + q] + 0.5 * (b * b - double(kb) * kb) * cb - va[4 + q] - 0.5 * (a * a - double(ka) * ka) * ca;
            sum[q] += base * whole + slope * turned;
          }
        }
      };
      const auto quarter = [](double t) {  // the integral of sqrt(1 - t^2) from 0
        t = std::clamp(t, -1.0, 1.0);
        return 0.5 * (t * std::sqrt(1 - t * t) + std::asin(t));
      };
      const double cy = spot.centre.y + l.e.y, end = cy + l.e.high;
      double top = cy - l.e.high, before = quarter(-1);
      while (top < end) {
        const double line = std::floor(top), bottom = std::min(line + 1, end);
        const double upto = bottom == end ? quarter(1) : quarter((bottom - cy) / l.e.high);
        const double half = l.e.wide * l.e.high * (upto - before) / (bottom - top);  // on average in this row
        const double y = 0.5 * (top + bottom), x = l.e.x + l.e.lean * (y - cy), dy = y - spot.centre.y;
        double from = x - half, to = x + half;
        if (l.sign != 0) {  // what the line leaves of it
          const double a = l.sign * spot.cut[0], c = l.sign * (spot.cut[1] * dy + spot.cut[2]);
          if (a > 0) from = std::max(from, -c / a);
          if (a < 0) to = std::min(to, -c / a);
          if (a == 0 && c < 0) to = from;
        }
        if (from < to) stretch(stretch, std::int64_t(line), dy, bottom - top, from, weight(from, dy), to, weight(to, dy), 0);
        top = bottom;
        before = upto;
      }
    }
    if (weights > 0) total = total + Rgba{sum[0] / weights, sum[1] / weights, sum[2] / weights, sum[3] / weights};
  }
  return (1.0 / (n * n)) * total;
}

}  // namespace palladion::reference
