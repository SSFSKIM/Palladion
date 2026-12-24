#include "lit.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "image.h"

namespace palladion::reference::lit {
namespace {

using Affine = std::array<double, 6>;
using mix::after;
using mix::held;
using mix::on;
using Piece = Paint::Form::Piece;
constexpr double kLeast = 0x1p-20;  // of an edge's width, as the page has it

struct Read {
  double v;
  P2 slope;     // by cells, at the nearest place that is read
  bool x, y;    // whether that is the point itself, along each axis
};
// A channel at a point given in cells.
Read spline(const Numbers& n, int channel, P2 p) {
  const auto axis = [](double at, int size, int& first, std::array<double, 3>& w, std::array<double, 3>& d) {
    const double u = std::clamp(at, 1.0, size - 1.0);
    first = std::min(int(u), size - 2) - 1;
    const double f = u - (first + 1.5);  // from the middle cell's centre
    w = {0.5 * (0.5 - f) * (0.5 - f), 0.75 - f * f, 0.5 * (0.5 + f) * (0.5 + f)};
    d = {f - 0.5, -2 * f, f + 0.5};
    return u == at;
  };
  int x, y;
  std::array<double, 3> wx, dx, wy, dy;
  Read r{0, {0, 0}, axis(p.x, n.width, x, wx, dx), axis(p.y, n.height, y, wy, dy)};
  for (std::size_t j = 0; j < 3; ++j)
    for (std::size_t i = 0; i < 3; ++i) {
      const std::size_t at = ((std::size_t(y) + j) * std::size_t(n.width) + std::size_t(x) + i) * std::size_t(n.channels) + std::size_t(channel);
      const double v = n.v[at] / 65535.0;
      r.v += wx[i] * wy[j] * v;
      r.slope = r.slope + v * P2{dx[i] * wy[j], wx[i] * dy[j]};
    }
  return r;
}

// A slope over what `m` gives, as one over what it is given.
P2 back_through(const double* m, P2 s) { return {m[0] * s.x + m[1] * s.y, m[2] * s.x + m[3] * s.y}; }

double shifted(double t, double strength, double g) { return std::fabs(t) < 0.5 ? t + strength * (g - 0.5) * (1 - 4 * t * t) : t; }

Affine inverse(const Affine& m) {
  const double det = m[0] * m[3] - m[1] * m[2];
  const Affine l{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, 0, 0};
  const P2 o = on(l, {m[4], m[5]});
  return {l[0], l[1], l[2], l[3], -o.x, -o.y};
}

}  // namespace

Reader::Reader(const Paint& paint, bool above_white) : paint_(paint), above_white_(above_white), back_(inverse(paint.from_rest)) {
  if (paint.net) net_.emplace(*paint.net);
  const auto ramp = [&](const std::vector<Paint::Stop>& stops, Paint::Space space, bool premultiplied) {
    ramps_.emplace_back(stops, space, premultiplied);
    auto& bends = bends_.emplace_back();
    for (const Paint::Stop& p : stops) bends.push_back(p.place);
  };
  if (paint.kind == Paint::Kind::Field) {
    ramp(paint.stops, paint.space, paint.premultiplied);
  } else {
    for (const auto& l : paint.form->lights) ramp(l.stops, l.space, l.premultiplied);
  }
}

// ---- a form ------------------------------------------------------------------------------------------
Reader::Where Reader::where(std::uint32_t k, P2 now, P2 rest) const {
  const Affine& f = paint_.from_rest;
  Where w{on(f, now), on(f, rest)};
  if (net_) {
    const Affine m = after(f, after(net_->map(k), back_));
    w.turn = {m[0], m[1], m[2], m[3]};
  }
  return w;
}

Reader::Height Reader::height(const Where& w) const {
  const Paint::Form& form = *paint_.form;
  const P2 p = w.now;
  Height sum;
  bool any = false;
  for (const Piece& c : form.pieces) {
    if (c.shape == Piece::Shape::Swell) {
      const P2 q = p - P2{c.from[0], c.from[1]};
      const double r2 = c.from[3] * c.from[3], k = 1 - dot(q, q) / r2;
      if (!any || !(k > 0)) continue;
      sum.h += c.from[2] * k * k * k;
      sum.slope = sum.slope + (-6 * c.from[2] * k * k / r2) * q;
      continue;
    }
    Height v;
    if (c.shape == Piece::Shape::Picture) {
      const Read r = spline(*c.picture, c.channel, on(c.to_picture, w.rest));
      const P2 cells{r.x ? r.slope.x : 0, r.y ? r.slope.y : 0};
      v = {c.from[2] + c.low + r.v * (c.high - c.low), (c.high - c.low) * back_through(w.turn.data(), back_through(c.to_picture.data(), cells))};
    } else {
      const P2 a{c.from[0], c.from[1]}, b{c.to[0], c.to[1]};
      const double most = std::max(c.from[3], c.to[3]), length = std::hypot(b.x - a.x, b.y - a.y);
      double z, r;
      P2 dz, dr, off;  // off: from the nearest point of the line
      if (length <= 1e-6 * most) {
        const auto& m = c.to[2] + c.flat * c.to[3] > c.from[2] + c.flat * c.from[3] ? c.to : c.from;
        z = m[2], r = m[3];
        off = p - P2{m[0], m[1]};
      } else {
        const P2 e = (1 / length) * (b - a);
        const double u = dot(p - a, e), round = std::max(std::min(most, length / 2), length / 1000);
        const auto rounded = [&](double v) { return v <= -round ? std::pair(0.0, 0.0) : v < round ? std::pair((v + round) * (v + round) / (4 * round), (v + round) / (2 * round)) : std::pair(v, 1.0); };
        auto [s, ds] = u <= length / 2 ? rounded(u) : rounded(length - u);
        if (u > length / 2) s = length - s;
        off = p - (a + std::clamp(u, 0.0, length) * e);
        z = c.from[2] + s / length * (c.to[2] - c.from[2]);
        r = c.from[3] + s / length * (c.to[3] - c.from[3]);
        dz = (ds / length * (c.to[2] - c.from[2])) * e;
        dr = (ds / length * (c.to[3] - c.from[3])) * e;
      }
      static const double kFall = 2.25, kPast = std::sqrt(1 + kFall * kFall);
      const double d = std::sqrt(dot(off, off));
      if (d < kFall / kPast * r) {
        const double root = std::sqrt(r * r - d * d);
        v = {z + c.flat * root, dz + (c.flat / root) * (r * dr - off)};
      } else {
        v = {z + c.flat * (kPast * r - kFall * d), dz + c.flat * (kPast * dr - (d > 0 ? kFall / d : 0) * off)};
      }
    }
    if (!any) {
      any = true;
      sum = v;
      continue;
    }
    const double apart = sum.h - v.h, m = form.melt;
    Height top = apart >= 0 ? sum : v;
    if (const double in = m - std::fabs(apart); in > 0) {
      const P2 fall = (apart >= 0 ? 1 : -1) * (sum.slope - v.slope);
      top.h += in * in / (4 * m);
      top.slope = top.slope - (in / (2 * m)) * fall;
    }
    sum = top;
  }
  return sum;
}

std::array<double, 3> Reader::normal(const Where& w) const {
  const P2 s = height(w).slope;
  const double l = std::sqrt(1 + dot(s, s));
  return {-s.x / l, -s.y / l, 1 / l};
}

// ---- the image beside it -------------------------------------------------------------------------------
Beside Reader::from(const Rgba& c, std::uint32_t k, P2 p) const {
  Beside out;
  if (paint_.kind == Paint::Kind::Field) {
    out.grain = (c.r + c.g + c.b) / 3;
    return out;
  }
  out.grain = c.b;
  const Paint::Form& f = *paint_.form;
  if (f.stroke_share == 0) return out;
  const auto one = [&](double v) { return f.stroke_reach * (255 * v - 128) / 127; };
  const P2 way{one(c.r), one(c.g)};
  out.middle = normal(where(k, p + (net_ ? net_->way_now(k, way) : way), rest(k, p) + way));
  for (double& v : out.middle) v *= f.stroke_share;
  return out;
}
Affine Reader::to_image(P2 p, const Affine& m) const {
  return after(paint_.to_image, net_ && paint_.kind == Paint::Kind::Form ? after(net_->map(triangle(p)), m) : m);
}
Beside Reader::beside(P2 p) const {
  if (!paint_.image) return {};
  const std::uint32_t k = triangle(p);
  const P2 lies = paint_.kind == Paint::Kind::Form ? rest(k, p) : p;
  return from(image::Reader(*paint_.image, paint_.wrap, false, paint_.to_image).at(on(paint_.to_image, lies)), k, p);
}
Beside Reader::of_pixel(double x, double y, const Affine& m, int level) const {
  const P2 p = on(m, {x, y});
  const Affine to = to_image(p, m);
  return from(image::Reader(*paint_.image, paint_.wrap, false, to).of_pixel(on(to, {x, y}), level), triangle(p), p);
}
bool Reader::known(P2 centre, const Affine& m) const {
  return !paint_.image || image::Reader(*paint_.image, paint_.wrap, false, to_image(on(m, centre), m)).known();
}

// ---- at a point ----------------------------------------------------------------------------------------
double Reader::field(P2 p, const Beside& beside) const {
  const Paint::Field& f = *paint_.field;
  const P2 q = on(paint_.from_rest, rest(triangle(p), p));
  double d = f.offset, s = f.softness, slopes = 0;
  P2 slope;
  for (const auto& set : f.sets) {
    const Numbers& n = *set.picture;
    const P2 per{n.width / f.width, -n.height / f.height}, cell{q.x * per.x, n.height + q.y * per.y};
    const Read r = spline(n, set.distance, cell);
    d += set.weight * (set.low + r.v * (set.high - set.low));
    const P2 g = (set.weight * (set.high - set.low)) * P2{r.slope.x * per.x, r.slope.y * per.y};
    slope = slope + g;
    slopes += std::sqrt(dot(g, g));
    if (set.softness >= 0) s += std::fabs(set.weight) * spline(n, set.softness, cell).v * set.softness_high;
  }
  constexpr double e = 0x1p-10;
  const double r = f.sets.size() < 2 || !f.keeps_width ? 1 : std::clamp((std::sqrt(dot(slope, slope)) + e) / (slopes + e), 0.125, 1.0);
  const double t = shifted(d / std::max(std::max(s, 0.0) * r, kLeast), f.grain, beside.grain);
  return (t - f.from) / (f.to - f.from);
}

void Reader::states(P2 p, const Beside& beside, std::vector<State>& out) const {
  out.clear();
  if (paint_.kind == Paint::Kind::Field) {
    out.push_back({field(p, beside), 1, 1});
    return;
  }
  const Paint::Form& f = *paint_.form;
  const std::uint32_t k = triangle(p);
  const Where w = where(k, p, rest(k, p));
  const Height h = height(w);
  const double own = (paint_.image ? 1 - f.stroke_share : 1) / std::sqrt(1 + dot(h.slope, h.slope));
  const std::array<double, 3> n{beside.middle[0] - own * h.slope.x, beside.middle[1] - own * h.slope.y, beside.middle[2] + own};
  for (const auto& l : f.lights) {
    std::array<double, 3> to = l.lamp;
    double fall = 1;
    if (!l.far) {
      to = {to[0] - w.now.x, to[1] - w.now.y, to[2] - h.h};
      const double far = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
      if (l.reach > 0) fall = 1 / (1 + (far / l.reach) * (far / l.reach));
      for (double& v : to) v = far > 0 ? v / far : 0;
    }
    const double q = n[0] * to[0] + n[1] * to[1] + n[2] * to[2];
    const double t = shifted((l.at - q) / std::max(l.softness, kLeast), l.grain, beside.grain);
    out.push_back({(t - l.from) / (l.to - l.from), l.gain * fall - l.cut,
                   l.rim_from == 0 && l.rim_to == 0 ? 1 : (1 - n[2] - l.rim_from) / (l.rim_to - l.rim_from)});
  }
}

Rgba Reader::at(P2 p, const Beside& beside) const {
  thread_local std::vector<State> now;
  states(p, beside, now);
  if (paint_.kind == Paint::Kind::Field) {
    const auto [v, a] = ramps_[0].at(now[0].place);
    return {v[0] * a, v[1] * a, v[2] * a, a};
  }
  const double base = held(paint_.color[3]);
  Rgba c{held(paint_.color[0]) * base, held(paint_.color[1]) * base, held(paint_.color[2]) * base, base};
  for (std::size_t k = 0; k < now.size(); ++k) {
    const double share = held(now[k].strength) * held(now[k].rim);
    if (share == 0) continue;
    const auto [v, alpha] = ramps_[k].at(now[k].place);
    const double a = alpha * share;
    if (paint_.form->lights[k].add) {
      const double white = above_white_ ? INFINITY : 1;
      c = {std::min(c.r + a * v[0], white), std::min(c.g + a * v[1], white), std::min(c.b + a * v[2], white), c.a};
    } else {
      c = {a * v[0] + (1 - a) * c.r, a * v[1] + (1 - a) * c.g, a * v[2] + (1 - a) * c.b, a + (1 - a) * c.a};
    }
  }
  return c;
}

// The outlines and axes of what is thin against the box and in it: none of a few points need fall on it.
void Reader::outline_small(P2 low, P2 high, const Affine& m, int level, std::vector<std::pair<P2, P2>>& chords, double& many) const {
  const Affine to = after(paint_.from_rest, m), back = inverse(to);
  const P2 centre = on(to, 0.5 * (low + high));
  const double wide = high.x - low.x, high_ = high.y - low.y;
  const double reach = 0.5 * std::hypot(std::fabs(to[0]) * wide + std::fabs(to[2]) * high_, std::fabs(to[1]) * wide + std::fabs(to[3]) * high_);
  static const double kRound = 2.25 / std::sqrt(1 + 2.25 * 2.25);  // of a radius: past it a capsule falls evenly
  struct Small {
    P2 a, b;
    double ra, rb;
  };
  std::vector<Small> small;
  double thinnest = INFINITY;
  for (const Piece& c : paint_.form->pieces) {
    if (c.shape == Piece::Shape::Picture) continue;
    const bool swell = c.shape == Piece::Shape::Swell;
    const P2 a{c.from[0], c.from[1]}, b = swell ? a : P2{c.to[0], c.to[1]}, e = b - a;
    const double ra = c.from[3], rb = swell ? ra : c.to[3], most = std::max(ra, rb), l2 = dot(e, e);
    if (!(most > 0) || most > 2 * reach) continue;
    const P2 off = centre - (a + (l2 > 0 ? std::clamp(dot(centre - a, e) / l2, 0.0, 1.0) : 0.0) * e);
    if (std::sqrt(dot(off, off)) > most + reach) continue;
    const double k = swell ? 1 : kRound;
    small.push_back({a, b, k * ra, k * rb});
    thinnest = std::min(thinnest, std::max(most, 1e-9 * reach));
  }
  constexpr std::size_t kMost = 6;
  if (small.size() > kMost) {  // points among so many, unless they are too fine for that
    const double ratio = reach / thinnest;
    many = std::max(many, ratio > 10 ? INFINITY : std::max(ratio, 1.0));
    return;
  }
  const auto chord = [&](P2 p, P2 q) { chords.emplace_back(on(back, p), on(back, q)); };
  for (const Small& c : small) {
    const P2 e = c.b - c.a;
    const double length = std::sqrt(dot(e, e));
    const P2 along = length > 0 ? (1 / length) * e : P2{1, 0}, n{-along.y, along.x};
    for (const double side : {-1.0, -0.5, 0.0, 0.5, 1.0}) chord(c.a - c.ra * along + side * c.ra * n, c.b + c.rb * along + side * c.rb * n);
    const int parts = 8 << std::min(level, 3);
    for (const auto& [at, radius] : {std::pair(c.a, c.ra), std::pair(c.b, c.rb)}) {
      const auto point = [&](int q) {
        const double t = 2 * std::numbers::pi * q / parts;
        return at + radius * P2{std::cos(t), std::sin(t)};
      };
      for (int q = 0; q < parts; ++q) chord(point(q), point(q + 1));
      if (length == 0) {
        chord(at - radius * n, at + radius * n);
        break;
      }
    }
  }
}

double Reader::detail(P2 low, P2 high, const Affine& m, int level, const Beside* given, std::vector<std::pair<P2, P2>>& chords) const {
  const P2 centre = on(m, 0.5 * (low + high));
  const auto look = [&](P2 p, std::vector<State>& out) { states(p, given != nullptr ? *given : beside(p), out); };
  const auto place = [&](double u, double v) { return P2{low.x + u * (high.x - low.x), low.y + v * (high.y - low.y)}; };
  using Grid = std::vector<std::vector<State>>;
  const auto grid_of = [&](std::size_t n) {
    Grid grid((n + 1) * (n + 1));
    for (std::size_t k = 0; k < grid.size(); ++k) look(on(m, place(double(k % (n + 1)) / double(n), double(k / (n + 1)) / double(n))), grid[k]);
    return grid;
  };
  const Grid nine = grid_of(2);  // of the box, to its sides

  // Where a light passes one of its stops, or its share 0 or 1, its colour bends or jumps.
  struct Bend {
    std::size_t light;
    double State::*of;
    double at;
  };
  std::vector<Bend> bends;
  double many = 0;
  if (paint_.form && !paint_.form->lights.empty()) outline_small(low, high, m, level, chords, many);
  for (std::size_t l = 0; l < nine[0].size(); ++l) {
    bool uneven = false;
    const auto range = [&](double State::*of, double much) {
      std::array<double, 9> v;
      for (std::size_t k = 0; k < 9; ++k) v[k] = nine[k][l].*of;
      const auto [lo, hi] = std::minmax_element(v.begin(), v.end());
      const double wide = *hi - *lo;
      for (std::size_t k = 0; k < 3; ++k)
        uneven |= std::max(std::fabs(v[k] - 2 * v[k + 3] + v[k + 6]), std::fabs(v[3 * k] - 2 * v[3 * k + 1] + v[3 * k + 2])) > std::max(0.3 * wide, much);
      return std::pair(*lo - 0.1 * wide, *hi + 0.1 * wide);
    };
    const auto strength = range(&State::strength, 0.05), rim = range(&State::rim, 0.05);
    if (strength.second <= 0 || rim.second <= 0) continue;
    const auto stops = range(&State::place, 0.05);
    const auto& at = bends_[l];
    const auto within = [](std::pair<double, double> r, double v) { return r.first < v && r.second > v; };
    if (uneven && stops.second > at.front() && stops.first < at.back()) many = std::max(many, 1.0);
    // Where it goes so slowly that the bend is slight, a few points do: the integral sees what they miss.
    constexpr double kSlow = 0.2;
    const auto slow = [&](std::pair<double, double> r) { return r.second - r.first < kSlow; };
    for (const double v : {0.0, 1.0}) {
      if (within(strength, v) && !slow(strength)) bends.push_back({l, &State::strength, v});
      if (within(rim, v) && !slow(rim)) bends.push_back({l, &State::rim, v});
    }
    constexpr double kStep = 1e4;  // of all its stops: so much narrower than the box it is a step
    if (stops.second - stops.first > kStep * (at.back() - at.front())) {
      if (stops.second > at.front() && stops.first < at.back()) bends.push_back({l, &State::place, 0.5 * (at.front() + at.back())});
    } else {
      for (std::size_t k = 0; k < at.size(); ++k)
        if (!(slow(stops) && (k == 0 || at[k] - at[k - 1] > kSlow) && (k + 1 == at.size() || at[k + 1] - at[k] > kSlow)) && within(stops, at[k]) && (k == 0 || at[k] != at[k - 1])) bends.push_back({l, &State::place, at[k]});
    }
  }
  constexpr std::size_t kMost = 12;
  if (bends.size() > kMost) {
    many = std::max(many, double(bends.size()) / 4);
  } else if (!bends.empty()) {
    // Chords of those curves between the sides of small squares, twice as many of them at each level.
    const std::size_t n = std::size_t(8) << std::min(level, 3);
    const Grid grid = grid_of(n);
    std::vector<State> here;
    const double step = 1.0 / double(n);
    for (const Bend& b : bends) {
      const auto value = [&](const std::vector<State>& s) { return s[b.light].*b.of - b.at; };
      // Where it crosses the side from corner (x, y) to the next along x, or along y.
      const auto crossing = [&](std::size_t x, std::size_t y, bool down) -> std::optional<P2> {
        const std::size_t k = y * (n + 1) + x;
        double f0 = value(grid[k]), f1 = value(grid[k + (down ? n + 1 : 1)]), a = 0, c = 1;
        if ((f0 < 0) == (f1 < 0)) return std::nullopt;
        const auto at = [&](double t) { return down ? place(double(x) * step, (double(y) + t) * step) : place((double(x) + t) * step, double(y) * step); };
        double t = f0 / (f0 - f1);
        for (int k2 = 0; k2 < 40; ++k2) {
          look(on(m, at(t)), here);
          const double f = value(here);
          if (f == 0) break;
          const bool left = (f < 0) == (f0 < 0);
          (left ? a : c) = t;
          (left ? f0 : f1) = f;
          double next = a + (c - a) * (f0 / (f0 - f1));
          if (k2 % 3 == 2) next = 0.5 * (a + c);  // where it jumps the other goes nowhere
          if (std::fabs(next - t) < 1e-7 || c - a < 1e-7) break;
          t = next;
        }
        return at(t);
      };
      std::vector<std::optional<P2>> across(n * (n + 1)), down((n + 1) * n);
      for (std::size_t y = 0; y <= n; ++y)
        for (std::size_t x = 0; x < n; ++x) across[y * n + x] = crossing(x, y, false), down[x * (n + 1) + y] = crossing(y, x, true);
      for (std::size_t y = 0; y < n; ++y)
        for (std::size_t x = 0; x < n; ++x) {
          std::array<P2, 4> found;
          std::size_t count = 0;
          for (const auto& s : {across[y * n + x], down[y * (n + 1) + x + 1], across[(y + 1) * n + x], down[y * (n + 1) + x]})
            if (s) found[count++] = *s;
          for (std::size_t q = 0; q + 1 < count; q += 2) chords.emplace_back(found[q], found[q + 1]);
        }
    }
  }
  // A picture's cells that are smaller than the box.
  const Affine to = after(paint_.from_rest, net_ ? after(net_->map(triangle(centre)), m) : m);
  const auto cells = [&](const Affine& c) {
    const Affine a = after(c, to);
    const double half = 0.5 * std::max(std::fabs(a[0]) * (high.x - low.x) + std::fabs(a[2]) * (high.y - low.y), std::fabs(a[1]) * (high.x - low.x) + std::fabs(a[3]) * (high.y - low.y));
    if (half > 0.5) many = std::max(many, half);
  };
  if (paint_.field)
    for (const auto& s : paint_.field->sets) cells({s.picture->width / paint_.field->width, 0, 0, -s.picture->height / paint_.field->height, 0, 0});
  if (paint_.form)
    for (const Piece& c : paint_.form->pieces)
      if (c.shape == Piece::Shape::Picture) cells(c.to_picture);
  // The image that each point reads for itself, as a smoothed one: two and a half of its pixels are a period.
  if (paint_.image && given == nullptr) {
    const Affine a = to_image(centre, m);
    const double half = 0.5 * std::max(std::fabs(a[0]) * (high.x - low.x) + std::fabs(a[2]) * (high.y - low.y), std::fabs(a[1]) * (high.x - low.x) + std::fabs(a[3]) * (high.y - low.y));
    if (half > 0.5) many = std::max(many, half / 1.25);
  }
  return many;
}

}  // namespace palladion::reference::lit
