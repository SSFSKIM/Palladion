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
  out.drawing = plane.drawing[1];
  if (plane.drawing[0] != plane.drawing[1] || plane.drawing[1] != plane.drawing[2]) {
    out.drawing = parabola(plane.drawing, s);
    std::array<Nine, 3> whole;
    for (std::size_t k = 0; k < 3; ++k) whole[k] = product(plane.seen[k], plane.drawing[k]);
    if (const auto undone = inverse(out.drawing)) out.to = product(parabola(whole, s), *undone);
  }
  const auto back = inverse(out.to);
  if (!back) return std::nullopt;
  out.back = *back;
  if (const auto undone = inverse(out.drawing)) out.from = product(*undone, out.back);
  out.nearness = row_of(out.back, 2);  // the plane's (u, v, 1) is the distance times this map of (x, y, 1)
  const double half = 0.5 * plane.lens;
  out.radius = {-half * out.nearness[0], -half * out.nearness[1], half * (1 / plane.focus - out.nearness[2])};
  if (const double g = out.steep(); g > 0.9)
  {
    out.part = 0.9 / g;
    for (double& v : out.radius) v *= out.part;
  }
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
  std::vector<std::optional<Stance>> stances;  // of each sheet
  std::int64_t serial = 0;  // no two share one
  std::unique_ptr<area::Cells> cells;  // a pixel's size at level 0
  mutable area::Tiles<Square> tiles;

  std::shared_ptr<Square> tile(int level, std::int64_t tx, std::int64_t ty) const {
    return tiles.get({level, tx, ty}, [&](Square& s) { cells->draw(s.drawn, level, tx * kSide, ty * kSide, kSide); });
  }
};

namespace {
// Points of the frame, and past its edges as far as a disc reaches, at which a plane is looked at.
std::vector<P2> looked_at(const Plane& plane, int width, int height) {
  constexpr int kGrid = 20;
  const double past = std::isfinite(plane.most) ? 0.5 * plane.most : 0;
  std::vector<P2> grid;
  for (int b = 0; b <= kGrid; ++b)
    for (int a = 0; a <= kGrid; ++a) grid.push_back({-past + (width + 2 * past) * a / kGrid, -past + (height + 2 * past) * b / kGrid});
  return grid;
}
bool sees(const Plane& plane, const Stance& s, P2 p) {
  const double n = reference::at(s.nearness, p);
  return n > 0 && n * plane.fades[0] < 1;
}
// How large the picture is on the frame at most, where it is in sight; 0 where it isn't.
double largest_of(const Plane& plane, const Stance& stance, const std::vector<P2>& grid) {
  double large = 0;
  for (P2 p : grid)
    if (const double least = sees(plane, stance, p) ? stretches(*stance.from, p)[1] : 0; least > 0) large = std::max(large, 1 / least);
  return large;
}
}  // namespace

double Slant::largest(const Plane& plane, int width, int height) {
  const std::vector<P2> grid = looked_at(plane, width, height);
  double large = 1;
  for (int k = 0; k <= 8; ++k)
    if (const auto stance = Stance::at(plane, k / 8.0); stance && stance->from) large = std::max(large, largest_of(plane, *stance, grid));
  return large;
}

Slant::Slant(std::vector<Sheet> sheets, int width, int height, bool through) : sheets_(std::move(sheets)), through_(through) {
  std::vector<std::shared_ptr<const area::Ready>> pictures;
  for (const Sheet& sheet : sheets_) {
    const Plane& plane = sheet.plane;
    moves_ = moves_ || !(plane.seen[0] == plane.seen[1] && plane.seen[1] == plane.seen[2] && plane.drawing[0] == plane.drawing[1] && plane.drawing[1] == plane.drawing[2]);
    if (!(plane.focus > 0) || !(plane.lens >= 0)) throw Refused("a layer on a plane before a lens that is none");
    if (!(plane.fades[0] > 0 && plane.fades[1] >= plane.fades[0])) throw Refused("a layer on a plane that nothing hides where it reaches the eye");
    fades_ = {std::min(fades_[0], plane.fades[0]), std::max(fades_[1], plane.fades[1])};
    pictures.push_back(sheet.picture);
  }
  picture_ = pictures.size() == 1 ? pictures.front() : std::make_shared<const area::Ready>(std::move(pictures));
  grid_ = looked_at(sheets_.front().plane, width, height);
  int count = 1;
  if (moves_) {
    constexpr int steps = 32;
    // How far what is seen goes, in steps of half a pixel, or of a sixth of a wide disc.
    for (const Sheet& sheet : sheets_) {
      const Plane& plane = sheet.plane;
      std::vector<std::optional<Stance>> at;
      for (int k = 0; k <= steps; ++k) at.push_back(Stance::at(plane, double(k) / steps));
      for (P2 p : grid_)
        for (int k = 0; k < steps && p.x >= 0 && p.y >= 0 && p.x <= width && p.y <= height; ++k) {
          const auto &now = at[std::size_t(k)], &next = at[std::size_t(k) + 1];
          if (!now || !next || !sees(plane, *now, p) || !now->from) continue;
          if (reference::at(row_of(next->to, 2), on(now->back, p)) <= plane.fades[0]) continue;
          const P2 q = on(product(next->laid(), *now->from), p);
          const double disc = 2 * std::min(std::fabs(reference::at(now->radius, p)), now->most);
          steps_ = std::max(steps_, steps * std::hypot(q.x - p.x, q.y - p.y) / std::max(0.5, disc / 6));
        }
    }
    // The parts of the shutter that one moment's frame serves: in each no size in sight, nor distance, is far from its.
    constexpr int most = 64;
    const auto alike = [&](const Plane& plane, const Stance& from, const Stance& to) {
      if (!from.from) return true;
      const Nine m = product(to.laid(), *from.from);
      for (P2 p : grid_) {
        if (!sees(plane, from, p)) continue;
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
      for (const Sheet& sheet : sheets_)
        for (int k = 0; k < count && fine; ++k) {
          const auto middle = Stance::at(sheet.plane, (k + 0.5) / count);
          for (double e : {0.0, 0.25, 0.75, 1.0}) {
            const auto there = Stance::at(sheet.plane, (k + e) / count);
            fine = fine && middle && there && alike(sheet.plane, *there, *middle);
          }
        }
      if (fine) break;
    }
  }
  // From its edge there is nothing of it, but there may be at a moment beside this.
  for (int k = 0; k < count; ++k) parts_.push_back(part((k + 0.5) / count, !moves_));
  if (std::all_of(parts_.begin(), parts_.end(), [](const auto& p) { return p == nullptr; })) parts_.clear();
}

double Slant::largest(const Plane& plane, const Stance& stance, int width, int height) { return largest_of(plane, stance, looked_at(plane, width, height)); }

area::Stack::Sheet Slant::on_frame(const Sheet& of, const Stance& stance, const Stance& first, double large, P2 w, Disc disc) {
  area::Stack::Sheet sheet;
  // Where the lens's place lays a point p of the frame that its middle sees: p + w r(p), which is linear in p.
  const Row& r = first.radius;
  const double held = disc == Disc::Largest ? first.most : -first.most;
  const Nine lens = disc == Disc::Sloped ? Nine{1 + w.x * r[0], w.x * r[1], w.x * r[2], w.y * r[0], 1 + w.y * r[1], w.y * r[2], 0, 0, 1}
                                         : Nine{1, 0, w.x * held, 0, 1, w.y * held, 0, 0, 1};
  const Nine undo = *inverse(lens), laid = stance.laid();
  sheet.forth = product(lens, laid);
  sheet.back = product(*stance.from, undo);
  sheet.nearness = product(first.nearness, undo);
  sheet.large = 1.5 * (large == 0 ? 1 : large) * (1 + first.steep());
  sheet.opacity = of.opacity, sheet.brightness = of.brightness, sheet.blend = of.blend, sheet.fades = of.plane.fades;
  sheet.means = of.plus ? area::Means::LayerWithPlus : area::Means::Layer;
  const double clip = 0.4 * of.plane.fades[0];
  const Row shown = row_of(stance.drawing, 2), distance = row_of(laid, 2);
  const Row ahead{distance[0] - clip * shown[0], distance[1] - clip * shown[1], distance[2] - clip * shown[2]};
  // Nor farther off the frame than any disc reaches: where a drawing ends short of what its rays never meet it goes on for ever.
  constexpr double kFar = 1e6;
  std::array<Row, 4> sides;
  for (std::size_t k = 0; k < 4; ++k)
    for (std::size_t c = 0; c < 3; ++c) sides[k][c] = kFar * laid[6 + c] + (k & 1 ? 1 : -1) * laid[3 * (k >> 1) + c];
  std::vector<Row> disc_ends;  // on the frame
  if (std::isfinite(first.most) && (w.x != 0 || w.y != 0)) {
    if (disc != Disc::Least) disc_ends.push_back(disc == Disc::Largest ? Row{r[0], r[1], r[2] - first.most} : Row{-r[0], -r[1], first.most - r[2]});
    if (disc != Disc::Largest) disc_ends.push_back(disc == Disc::Least ? Row{-r[0], -r[1], -first.most - r[2]} : Row{r[0], r[1], r[2] + first.most});
  }
  sheet.lay = [shown, ahead, laid, sides, disc_ends, lens](std::vector<P2>& q) {
    const auto keep = [&](const Row& side) {
      if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(side, p) >= 0; })) cut(q, side);
    };
    if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(shown, p) > 0; })) cut(q, shown);
    keep(ahead);
    for (const Row& side : sides) keep(side);
    for (P2& p : q) p = on(laid, p);
    for (const Row& side : disc_ends) keep(side);
    for (P2& p : q) p = on(lens, p);
  };
  return sheet;
}

std::shared_ptr<Slant::Part> Slant::part(double s, bool own) const {
  auto out = std::make_shared<Part>();
  auto stack = std::make_shared<area::Stack>();
  stack->through = through_;
  bool any = false;
  for (const Sheet& of : sheets_) {
    auto stance = Stance::at(of.plane, s);
    if (stance && !stance->from) stance = std::nullopt;
    out->stances.push_back(stance);
    area::Stack::Sheet& sheet = stack->sheets.emplace_back();
    if (!stance) {
      sheet.lay = [](std::vector<P2>& q) { q.clear(); };
      continue;
    }
    any = true;
    sheet = on_frame(of, *stance, *stance, largest_of(of.plane, *stance, grid_), {0, 0}, Disc::Sloped);
    if (!own || sheets_.size() == 1) sheet.nearness = std::nullopt;
  }
  if (!any) return nullptr;
  static std::atomic<std::int64_t> serial{0};
  out->serial = ++serial;
  // At a quarter of a pixel a chord lies as near its curve as a flat drawing's, and an integral is as near.
  constexpr double kLarge = 1 << kLargest;
  out->cells = std::make_unique<area::Cells>(picture_, P2{kLarge, kLarge}, area::chord_tolerance(0), area::Means::Layer, 0.25, std::move(stack), kLargest + 2);
  return out;
}

std::optional<Slant::Now> Slant::at(double s) const {
  if (parts_.empty()) return std::nullopt;
  const auto own = moves_ ? part(s, true) : parts_.front();
  if (!own) return std::nullopt;
  const auto there = std::size_t(std::ranges::find_if(own->stances, [](const auto& t) { return t.has_value(); }) - own->stances.begin());
  Now now{*own->stances[there], own, nullptr, {}, {}};
  // Where the drawing itself slides on a plane that it is seen on, other parts of it lie past the horizon at each moment.
  const bool one_horizon = std::ranges::all_of(sheets_, [](const Sheet& of) {
    const auto& d = of.plane.drawing;
    return row_of(d[0], 2) == row_of(d[1], 2) && row_of(d[1], 2) == row_of(d[2], 2);
  });
  if (moves_ && one_horizon) {
    now.shared = parts_[std::min(parts_.size() - 1, std::size_t(s * double(parts_.size())))];
    // One map leads from this moment's frame to theirs, if all of them go together.
    for (std::size_t k = 0; now.shared && k < sheets_.size(); ++k) {
      const auto &here = own->stances[k], &of = now.shared->stances[k];
      if (!here && !of) continue;
      if (!here || !of) {
        now.shared = nullptr;
        break;
      }
      const Nine to = product(of->laid(), *here->from);
      if (k == there) {
        now.to = to;
      } else {
        const auto away = [&](P2 p) {
          const P2 a = on(to, p), b = on(now.to, p);
          return !(std::hypot(a.x - b.x, a.y - b.y) < 1e-6);
        };
        if (std::ranges::any_of(grid_, [&](P2 p) { return reference::at(here->nearness, p) > 0 && away(p); })) now.shared = nullptr;
      }
    }
    if (now.shared) {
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

// The mean of that over the points of a cell of side `cell` about `d`: of a disc that isn't wide against its cell the middle
// alone wouldn't tell how much crosses the pixel's side.
double share_of_cell(P2 d, double r, P2 slope, double cell) {
  const double ax = std::fabs(d.x), ay = std::fabs(d.y), half = 0.5 * cell;
  if (ax - half - r >= 0.5 || ay - half - r >= 0.5) return 0;
  if (ax + half + r <= 0.5 && ay + half + r <= 0.5) return 1;
  // Of a point of the disc (u, v) away: how much of the cell it takes into the pixel, a trapezoid's height by u and by v.
  const auto kinks = [&](double at) { return std::array<double, 4>{at - 0.5 - half, at - 0.5 + half, at + 0.5 - half, at + 0.5 + half}; };
  const auto kx = kinks(d.x), ky = kinks(d.y);
  constexpr std::array<double, 4> sign{1, -1, -1, 1};
  std::vector<double> ends{-0.5 * std::numbers::pi, 0.5 * std::numbers::pi};
  for (double k : kx)
    if (std::fabs(k) < r) ends.push_back(std::asin(k / r));
  for (double k : ky)
    if (std::fabs(k) < r) ends.push_back(std::acos(std::fabs(k) / r)), ends.push_back(-ends.back());
  std::sort(ends.begin(), ends.end());
  const area::Rule& rule = area::rule(6);
  double sum = 0;
  for (std::size_t e = 0; e + 1 < ends.size(); ++e) {
    const double wide = ends[e + 1] - ends[e];
    if (wide < 1e-12) continue;
    for (std::size_t n = 0; n < std::size_t(rule.n); ++n) {
      const double a = ends[e] + rule.x[n] * wide, u = r * std::sin(a), h = r * std::cos(a);
      double x = 0, y = 0;
      for (std::size_t k = 0; k < 4; ++k) x += sign[k] * std::max(kx[k] - u, 0.0);
      const double same = 1 + slope.x * u / r, by = slope.y / r;
      for (std::size_t k = 0; k < 4; ++k) {  // the integral of (ky - v) (same + by v) up to there
        const double to = std::min(ky[k], h);
        if (to <= -h) continue;
        const auto up = [&](double v) { return v * (ky[k] * same + v * (0.5 * (ky[k] * by - same) - v * by / 3)); };
        y += sign[k] * (up(to) - up(-h));
      }
      sum += wide * rule.w[n] * h * x * y;
    }
  }
  return std::max(0.0, sum) / (std::numbers::pi * r * r * cell * cell);
}

}  // namespace

Rgba Slant::mean(const Now& moment, P2 middle, double side, int halved, Even* even) const {
  if (even != nullptr) *even = {true, true};
  const Stance& now = moment.stance;
  const double steep = now.steep(), here = std::fabs(reference::at(now.radius, middle));
  // Cells of a quarter of the square, or a sixteenth of a wider disc.
  const int coarse = std::clamp(int(std::floor(std::log2(std::max(2 * std::min(here, now.most), 1e-9) / 16))), int(std::floor(std::log2(side))) - 2, kLargest);
  const int level = kLargest - coarse + halved;
  if (level >= area::Cells::kLevels) throw Refused("a layer on a plane that takes smaller cells than there are");
  const double size = std::ldexp(1.0, coarse - halved);
  // What is sharp or nearly is taken from cells that lie on this moment's own frame, a whole number to the pixel: from
  // others only very small ones would tell the pixel's sides.
  if (moment.own == nullptr) return {};
  bool same = moment.shared == nullptr || 2 * here < 2;
  const auto fades = fades_;
  const bool alone = sheets_.size() == 1;  // several fade each by itself, in the cells of this moment
  const auto left_at = [&](double nearness) {  // of its opacity
    if (!(nearness > 0)) return 0.0;
    const double z = 1 / nearness;
    return z <= fades[0] ? 0.0 : z >= fades[1] ? 1.0 : (z - fades[0]) / (fades[1] - fades[0]);
  };

  // The points whose light comes to the pixel lie in this box about it; and where that is among the cells.
  const double reach = 0.5 * side + std::min((here + 0.71 * side * steep) / (1 - steep), now.most) + size;
  P2 low, high;
  const auto among = [&](const Nine& to) {  // whether they lie in a box of few cells there
    low = {INFINITY, INFINITY}, high = {-INFINITY, -INFINITY};
    double least = INFINITY, most = -INFINITY;
    for (int k = 0; k < 4; ++k) {
      const P2 p{middle.x + (k & 1 ? reach : -reach), middle.y + (k >> 1 ? reach : -reach)};
      const double w = reference::at(row_of(to, 2), p);
      least = std::min(least, w), most = std::max(most, w);
      const P2 q = on(to, p);
      low = {std::min(low.x, q.x / size), std::min(low.y, q.y / size)}, high = {std::max(high.x, q.x / size), std::max(high.y, q.y / size)};
    }
    return least * most > 0 && (high.x - low.x) * (high.y - low.y) < 1e6;
  };
  double nearest = -INFINITY;  // where it fades, if at all
  for (int k = 0; k < 4; ++k) nearest = std::max(nearest, reference::at(now.nearness, {middle.x + (k & 1 ? reach : -reach), middle.y + (k >> 1 ? reach : -reach)}));
  const bool fading = nearest * fades[1] > 1;
  if (fading && !alone) same = true;
  // Where the shared ones' own horizon runs through it, they serve nothing.
  if (!same) same = !among(moment.to);
  if (same) among({1, 0, 0, 0, 1, 0, 0, 0, 1});
  const Part* part = same ? moment.own.get() : moment.shared.get();
  const auto tile_of = [](double v) { return std::int64_t(std::floor(v / kSide)); };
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
  if (around.alike && (!fading || !alone || around.held.front()->drawn.same == Rgba{})) return around.held.front()->drawn.same;

  Rgba sum;
  double weights = 0;
  std::optional<Rgba> met;  // the first cell
  if (even != nullptr && fading) *even = {false, false};
  const P2 slope{now.radius[0], now.radius[1]};
  const double in = 1 / side;  // lengths by it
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
          w = std::fabs(d.x) < 0.5 * side && std::fabs(d.y) < 0.5 * side ? w : 0;
        else if (same && r < 2 * size)
          w = share_of_cell(in * d, in * r, g, in * size);
        else
          w *= share(in * d, in * r, g);
        if (w == 0) continue;
        weights += w;
        if (fading && alone) w *= left_at(reference::at(now.nearness, p));
        const Rgba& c = line == nullptr ? tile.same : line[x - tx * kSide];
        if (even != nullptr) {
          if (!met) met = c;
          const auto off = [](double a, double b) { return std::fabs(a - b) > 1e-7; };
          if (off(c.a, met->a)) even->cover = false;
          if (off(c.r, met->r) || off(c.g, met->g) || off(c.b, met->b)) even->light = false;
        }
        sum.r += w * c.r, sum.g += w * c.g, sum.b += w * c.b, sum.a += w * c.a;
      }
    }
  }
  return weights > 0 ? (1 / weights) * sum : Rgba{};
}

}  // namespace palladion::reference
