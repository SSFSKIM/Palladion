#include "slant.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace palladion::reference {

using area::operator+;
using area::operator*;

namespace {

constexpr int kSide = 32;    // cells along a side of a tile
constexpr int kLargest = 3;  // the largest are 2^3 pixels wide

template <std::size_t N>
std::array<double, N> parabola(const std::array<std::array<double, N>, 3>& v, double s) {
  std::array<double, N> m;
  for (std::size_t k = 0; k < N; ++k) m[k] = v[0][k] * (1 - s) * (1 - 2 * s) + v[1][k] * 4 * s * (1 - s) + v[2][k] * s * (2 * s - 1);
  return m;
}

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

struct Slant::Square {
  static constexpr std::size_t kBytes = std::size_t(kSide) * kSide * sizeof(Rgba);
  std::once_flag once;
  area::Tile drawn;
  std::atomic<std::uint64_t> used = 0;
};

// Of the shutter: the cells that lie on the frame of its middle.
struct Slant::Part {
  Stance stance;
  std::int64_t serial = 0;  // no two share one
  std::unique_ptr<area::Cells> cells;  // a pixel's size at level 0
  mutable area::Tiles<Square> tiles;

  std::shared_ptr<Square> tile(int level, std::int64_t tx, std::int64_t ty) const {
    return tiles.get({level, tx, ty}, [&](Square& s) { cells->draw(s.drawn, level, tx * kSide, ty * kSide, kSide); });
  }
};

Slant::Slant(std::shared_ptr<const area::Ready> picture, const Plane& plane, int width, int height, bool plus)
    : picture_(std::move(picture)), plane_(plane), plus_(plus) {
  moves_ = !(plane.seen[0] == plane.seen[1] && plane.seen[1] == plane.seen[2]);
  if (!(plane.focus > 0) || !(plane.lens >= 0)) throw Refused("a layer on a plane before a lens that is none");
  if (!(plane.fades[0] > 0 && plane.fades[1] >= plane.fades[0])) throw Refused("a layer on a plane that nothing hides where it reaches the eye");
  // Points of the frame, and past its edges as far as a disc reaches, at which it is looked at.
  constexpr int kGrid = 20;
  const double past = std::isfinite(plane.most) ? 0.5 * plane.most : 0;
  std::vector<P2>& grid = grid_;
  for (int b = 0; b <= kGrid; ++b)
    for (int a = 0; a <= kGrid; ++a) grid.push_back({-past + (width + 2 * past) * a / kGrid, -past + (height + 2 * past) * b / kGrid});
  const double nearest = plane.fades[0];
  const auto in_sight = [&](const Stance& s, P2 p) { return this->in_sight(s, p); };
  int count = 1;
  if (moves_) {
    constexpr int steps = 32;
    // How far what is seen goes, in steps of half a pixel, or of a sixth of a wide disc.
    std::vector<std::optional<Stance>> at;
    for (int k = 0; k <= steps; ++k) at.push_back(Stance::at(plane, double(k) / steps));
    for (P2 p : grid)
      for (int k = 0; k < steps && p.x >= 0 && p.y >= 0 && p.x <= width && p.y <= height; ++k) {
        if (!at[std::size_t(k)] || !at[std::size_t(k) + 1] || !in_sight(*at[std::size_t(k)], p)) continue;
        const P2 u = on(at[std::size_t(k)]->back, p);
        if (reference::at(row_of(at[std::size_t(k) + 1]->to, 2), u) <= nearest) continue;
        const P2 q = on(at[std::size_t(k) + 1]->to, u);
        const double disc = 2 * std::min(std::fabs(reference::at(at[std::size_t(k)]->radius, p)), at[std::size_t(k)]->most);
        steps_ = std::max(steps_, steps * std::hypot(q.x - p.x, q.y - p.y) / std::max(0.5, disc / 6));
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
  for (int k = 0; k < count; ++k) {
    const auto stance = Stance::at(plane, (k + 0.5) / count);
    // From its edge there is nothing of it, but there may be at a moment beside this.
    parts_.push_back(stance ? part(*stance) : nullptr);
  }
  if (std::all_of(parts_.begin(), parts_.end(), [](const auto& p) { return p == nullptr; })) parts_.clear();
}

bool Slant::in_sight(const Stance& s, P2 p) const {
  const double n = reference::at(s.nearness, p);
  return n > 0 && n * plane_.fades[0] < 1;
}

std::shared_ptr<Slant::Part> Slant::part(const Stance& stance) const {
  const auto to_picture = inverse(plane_.drawing);
  if (!to_picture) return nullptr;
  auto out = std::make_shared<Part>();
  out->stance = stance;
  auto through = std::make_shared<area::Window::Through>();
  through->forth = product(stance.to, plane_.drawing);
  through->back = product(*to_picture, stance.back);
  // How large the picture is on the frame at most, where it is in sight.
  double large = 0;
  for (P2 p : grid_)
    if (const double least = in_sight(stance, p) ? stretches(through->back, p)[1] : 0; least > 0) large = std::max(large, 1 / least);
  if (large == 0) large = 1;
  const double clip = 0.4 * plane_.fades[0];
  const Row shown = row_of(plane_.drawing, 2), distance = row_of(through->forth, 2);
  const Row ahead{distance[0] - clip * shown[0], distance[1] - clip * shown[1], distance[2] - clip * shown[2]};
  const Nine forth = through->forth;
  const auto lay = [shown, ahead, forth](std::vector<P2>& q) {
    if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(shown, p) > 0; })) cut(q, shown);
    if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(ahead, p) >= 0; })) cut(q, ahead);
    for (P2& p : q) p = on(forth, p);
  };
  static std::atomic<std::int64_t> serial{0};
  out->serial = ++serial;
  // At a quarter of a pixel a chord lies as near its curve as a flat drawing's, and an integral is as near.
  constexpr double kLarge = 1 << kLargest;
  out->cells = std::make_unique<area::Cells>(picture_, P2{kLarge, kLarge}, area::chord_tolerance(0), plus_ ? area::Means::LayerWithPlus : area::Means::Layer, 0.25,
                                             through, lay, 1.5 * large, kLargest + 2);
  return out;
}

std::optional<Slant::Now> Slant::at(double s) const {
  const auto stance = Stance::at(plane_, s);
  if (!stance || parts_.empty()) return std::nullopt;
  Now now{*stance, moves_ ? part(*stance) : parts_.front(), nullptr, {}, {}};
  if (moves_) {
    now.shared = parts_[std::min(parts_.size() - 1, std::size_t(s * double(parts_.size())))];
    if (now.shared) {
      now.to = product(now.shared->stance.to, stance->back);
      if (const auto from = inverse(now.to); from)
        now.from = *from;
      else
        now.shared = nullptr;
    }
  }
  return now;
}

namespace {

// What of a disc of radius r about (0, 0) lies where x and y are less than these: its area, and the integrals of x and y.
struct Corner {
  double area, x, y;
};
Corner corner(double x, double y, double r) {
  x = std::clamp(x, -r, r), y = std::clamp(y, -r, r);
  const double r2 = r * r, s = std::sqrt(r2 - x * x), t = std::sqrt(r2 - y * y);
  const auto half = [&](double v) {  // the integral of sqrt(r^2 - v^2) from 0
    return 0.5 * (v * std::sqrt(std::max(0.0, r2 - v * v)) + r2 * std::asin(std::clamp(v / r, -1.0, 1.0)));
  };
  // Rows within s of the middle end at x, those beyond it at the rim, or have nothing.
  const double from = std::min(y, -s), to = std::clamp(y, -s, s), past = std::max(y, s);
  Corner c;
  c.area = x * (to + s) + half(to) - half(-s);
  if (x > 0) c.area += 2 * (half(from) - half(-r)) + 2 * (half(past) - half(s));
  const auto moment = [&](double at, double lo, double hi) { return 0.5 * ((at * at - r2) * (hi - lo) + (hi * hi * hi - lo * lo * lo) / 3); };
  c.x = moment(x, -s, to);
  c.y = moment(y, -t, std::clamp(x, -t, t));
  return c;
}

// The integral over the pixel's square, whose middle lies at `d` from a point of the plane, of what each of its points has
// of that point's light: 1 + (its way from there, in radii) . slope, over the disc's area.
double share(P2 d, double r, P2 slope) {
  const double ax = std::fabs(d.x), ay = std::fabs(d.y), r2 = r * r;
  const double near_x = std::max(ax - 0.5, 0.0), near_y = std::max(ay - 0.5, 0.0);
  if (near_x * near_x + near_y * near_y >= r2) return 0;
  if ((ax + 0.5) * (ax + 0.5) + (ay + 0.5) * (ay + 0.5) <= r2) return (1 + (slope.x * d.x + slope.y * d.y) / r) / (std::numbers::pi * r2);
  if (ax + r <= 0.5 && ay + r <= 0.5) return 1;
  const Corner a = corner(d.x + 0.5, d.y + 0.5, r), b = corner(d.x - 0.5, d.y + 0.5, r), c = corner(d.x + 0.5, d.y - 0.5, r), e = corner(d.x - 0.5, d.y - 0.5, r);
  const double area = a.area - b.area - c.area + e.area, x = a.x - b.x - c.x + e.x, y = a.y - b.y - c.y + e.y;
  return std::max(0.0, area + (slope.x * x + slope.y * y) / r) / (std::numbers::pi * r2);
}

}  // namespace

Rgba Slant::mean(const Now& moment, int i, int j, int halved) const {
  const Stance& now = moment.stance;
  const P2 middle{i + 0.5, j + 0.5};
  const double steep = now.steep(), here = std::fabs(reference::at(now.radius, middle));
  // Cells of a quarter of a pixel, or a sixteenth of a wider disc.
  const int coarse = std::clamp(int(std::floor(std::log2(std::max(2 * std::min(here, now.most), 1e-9) / 16))), -2, kLargest);
  const int level = kLargest - coarse + halved;
  if (level >= area::Cells::kLevels) throw Refused("a layer on a plane that takes smaller cells than there are");
  const double size = std::ldexp(1.0, coarse - halved);
  // What is sharp or nearly is taken from cells that lie on this moment's own frame, a whole number to the pixel: from
  // others only very small ones would tell the pixel's sides.
  const bool same = moment.shared == nullptr || 2 * here < 2;
  const Part* part = same ? moment.own.get() : moment.shared.get();
  if (part == nullptr) return {};
  const Nine to = same ? Nine{1, 0, 0, 0, 1, 0, 0, 0, 1} : moment.to;  // this moment's frame to the part's
  const auto fades = plane_.fades;
  const auto left_at = [&](double nearness) {  // of its opacity
    if (!(nearness > 0)) return 0.0;
    const double z = 1 / nearness;
    return z <= fades[0] ? 0.0 : z >= fades[1] ? 1.0 : (z - fades[0]) / (fades[1] - fades[0]);
  };

  // The points whose light comes to the pixel lie in this box about it; and where that is among the cells.
  const double reach = 0.5 + std::min((here + 0.71 * steep) / (1 - steep), now.most) + (same ? 0 : size);
  P2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
  double least = INFINITY, most = -INFINITY;
  for (int k = 0; k < 4; ++k) {
    const P2 p{middle.x + (k & 1 ? reach : -reach), middle.y + (k >> 1 ? reach : -reach)};
    const double w = reference::at(row_of(to, 2), p);
    least = std::min(least, w), most = std::max(most, w);
    const P2 q = on(to, p);
    low = {std::min(low.x, q.x / size), std::min(low.y, q.y / size)}, high = {std::max(high.x, q.x / size), std::max(high.y, q.y / size)};
  }
  const auto tile_of = [](double v) { return std::int64_t(std::floor(v / kSide)); };
  if (!(least * most > 0) || !((high.x - low.x) * (high.y - low.y) < 1e7)) {
    // The part's own horizon runs through it: by points of the pixel and the lens, evenly spread over both.
    const int many = 1024 << (2 * halved);
    constexpr double kGolden = 1.1673039782614187;
    Rgba sum;
    for (int k = 0; k < many; ++k) {
      double u[4], step = 1;
      for (double& v : u) step /= kGolden, v = 0.5 + (k + 1.0) * step, v -= std::floor(v);
      const double r = std::sqrt(u[2]), a = 2 * std::numbers::pi * u[3];
      const P2 p = now.source({i + u[0], j + u[1]}, {r * std::cos(a), r * std::sin(a)});
      const double f = left_at(reference::at(now.nearness, p));
      const P2 c = (1 / size) * on(to, p);
      if (f == 0 || !(std::fabs(c.x) < 1e12 && std::fabs(c.y) < 1e12)) continue;
      const auto t = part->tile(level, tile_of(c.x), tile_of(c.y));
      const std::size_t x = std::size_t(std::clamp(std::floor(c.x) - double(tile_of(c.x) * kSide), 0.0, kSide - 1.0));
      const std::size_t y = std::size_t(std::clamp(std::floor(c.y) - double(tile_of(c.y) * kSide), 0.0, kSide - 1.0));
      sum = sum + f * (t->drawn.v.empty() ? t->drawn.same : t->drawn.v[y * kSide + x]);
    }
    return (1.0 / many) * sum;
  }

  // The tiles there, most often those about the pixel before.
  struct Around {
    std::array<std::int64_t, 6> key{};
    std::vector<std::shared_ptr<Square>> held;
    bool alike = true;
  };
  thread_local Around around;
  const std::int64_t x0 = tile_of(low.x), y0 = tile_of(low.y), x1 = tile_of(high.x), y1 = tile_of(high.y);
  if (const std::array<std::int64_t, 6> key{part->serial, level, x0, x1, y0, y1}; around.key != key) {
    around.key = {};
    around.held.clear();
    around.alike = true;
    for (std::int64_t y = y0; y <= y1; ++y)
      for (std::int64_t x = x0; x <= x1; ++x) {
        around.held.push_back(part->tile(level, x, y));
        const area::Tile &last = around.held.back()->drawn, &first = around.held.front()->drawn;
        around.alike = around.alike && last.v.empty() && last.same == first.same;
      }
    around.key = key;
  }
  double nearest = -INFINITY;  // where it fades, if at all
  for (int k = 0; k < 4; ++k) nearest = std::max(nearest, reference::at(now.nearness, {middle.x + (k & 1 ? reach : -reach), middle.y + (k >> 1 ? reach : -reach)}));
  const bool fading = nearest * fades[1] > 1;
  if (around.alike && (!fading || around.held.front()->drawn.same == Rgba{})) return around.held.front()->drawn.same;

  Rgba sum;
  double weights = 0;
  const P2 slope{now.radius[0], now.radius[1]};
  const double blunt = same ? 0 : size * size / std::numbers::pi;  // a cell that lies askew counts as a disc of its area
  const auto first_x = std::int64_t(std::floor(low.x)), last_x = std::int64_t(std::floor(high.x));
  const auto first_y = std::int64_t(std::floor(low.y)), last_y = std::int64_t(std::floor(high.y));
  for (std::int64_t y = first_y; y <= last_y; ++y) {
    const std::int64_t ty = std::int64_t(std::floor(double(y) / kSide));
    for (std::int64_t tx = x0; tx <= x1; ++tx) {
      const area::Tile& tile = around.held[std::size_t((ty - y0) * (x1 - x0 + 1) + tx - x0)]->drawn;
      const Rgba* line = tile.v.empty() ? nullptr : &tile.v[std::size_t((y - ty * kSide) * kSide)];
      for (std::int64_t x = std::max(first_x, tx * kSide); x <= std::min(last_x, tx * kSide + kSide - 1); ++x) {
        P2 p{(double(x) + 0.5) * size, (double(y) + 0.5) * size};
        double w = 1;
        if (!same) {
          const double by = 1 / reference::at(row_of(moment.from, 2), p);
          p = {reference::at(row_of(moment.from, 0), p) * by, reference::at(row_of(moment.from, 1), p) * by};
          w = std::fabs(by * by * by);  // times what is the same for all
        }
        const P2 d = middle - p;
        double r = reference::at(now.radius, p);
        P2 g = slope;
        if (r < 0) r = -r, g = {-g.x, -g.y};
        if (r > now.most) r = now.most, g = {0, 0};
        if (blunt > 0) r = std::sqrt(r * r + blunt);
        if (r < 1e-6)
          w = std::fabs(d.x) < 0.5 && std::fabs(d.y) < 0.5 ? w : 0;
        else
          w *= share(d, r, g);
        if (w == 0) continue;
        weights += w;
        if (fading) w *= left_at(reference::at(now.nearness, p));
        const Rgba& c = line == nullptr ? tile.same : line[x - tx * kSide];
        sum.r += w * c.r, sum.g += w * c.g, sum.b += w * c.b, sum.a += w * c.a;
      }
    }
  }
  return weights > 0 ? (1 / weights) * sum : Rgba{};
}

}  // namespace palladion::reference
