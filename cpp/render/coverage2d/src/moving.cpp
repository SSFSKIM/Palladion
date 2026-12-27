// The scalar definition of moving.h. Binary32 without contraction, so that a kernel can take the same decisions.
#include "palladion/render/coverage2d/moving.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "denorm.h"
#include "palladion/curve/flatten.h"
#include "palladion/render/coverage2d/oracle.h"
#include "palladion/render/coverage2d/transfer.h"
#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {
namespace {

using curve::Point;
constexpr float kSlack = 16;  // 2^-10 px: more than the rounding of any bound here

Point flushed(Point p) { return {flush_denormal(p.x), flush_denormal(p.y)}; }

// Chord end i of k, off the curve so that the chords take its area (oracle.cpp's chord_end).
Point chord_end(const Point* q, int npts, int i, int k) {
  const float t = float(i) / float(k), s = 1.f - t, n = float(k), over = k < 4 ? (4.f * n) * n : (6.f * n) * (n - 1.f), c = 1.f / over;
  const auto second = [&](int j) { return Point{(q[j].x - 2.f * q[j + 1].x) + q[j + 2].x, (q[j].y - 2.f * q[j + 1].y) + q[j + 2].y}; };
  const Point a = second(0);
  if (npts == 3) {
    const float u = s * s, v = 2 * s * t, w = t * t;
    return {u * q[0].x + v * q[1].x + w * q[2].x - c * a.x, u * q[0].y + v * q[1].y + w * q[2].y - c * a.y};
  }
  const Point b = second(1);
  const float u = s * s * s, v = 3 * s * s * t, w = 3 * s * t * t, z = t * t * t, d = 3.f * c;
  return {u * q[0].x + v * q[1].x + w * q[2].x + z * q[3].x - d * (s * a.x + t * b.x),
          u * q[0].y + v * q[1].y + w * q[2].y + z * q[3].y - d * (s * a.y + t * b.y)};
}
// Whether a curve is walked from its end, so that two borders which share it have the same chords.
bool reversed(const Point* from, const Point* to, int npts) {
  for (const Point* q : {from, to})
    for (int i = 0; i < npts; ++i) {
      const Point f{tiny_to_zero(q[i].x), tiny_to_zero(q[i].y)}, r{tiny_to_zero(q[npts - 1 - i].x), tiny_to_zero(q[npts - 1 - i].y)};
      if (r.x < f.x || (r.x == f.x && r.y < f.y)) return true;
      if (!(r == f)) return false;
    }
  return false;
}
std::array<int32_t, 2> grid(Point p) {
  const double x = std::nearbyint(double(p.x) * kGrid), y = std::nearbyint(double(p.y) * kGrid);
  if (!(std::fabs(x) <= 0x1p26 && std::fabs(y) <= 0x1p26)) throw std::range_error("coverage2d: a moving border too far from the frame");
  return {int32_t(x), int32_t(y)};
}

struct Local {  // about a pixel's corner, 2^-10 px
  float sx, sy, ex, ey, wsx, wsy, wex, wey;
};
Local local(const MovingPiece& p, int x, int y) {
  const int32_t X = x * kGrid, Y = y * kGrid;
  return {float(p.mid[0] - X), float(p.mid[1] - Y), float(p.mid[2] - X), float(p.mid[3] - Y),
          float(p.way[0]),     float(p.way[1]),     float(p.way[2]),     float(p.way[3])};
}
float cross(float ax, float ay, float bx, float by) { return ax * by - ay * bx; }

// What piece `l` crosses of the ray that goes left from (x, y) at time w: +1 where it goes down.
int crossing(const Local& l, float x, float y, float w) {
  const float sx = l.sx + w * l.wsx, sy = l.sy + w * l.wsy, ex = l.ex + w * l.wex, ey = l.ey + w * l.wey;
  const bool a = sy <= y, b = ey <= y;
  if (a == b) return 0;
  const float f = (x - sx) * (ey - sy) - (y - sy) * (ex - sx);
  return a ? (f > 0 ? 1 : 0) : (f < 0 ? -1 : 0);
}
// How often the end (px, py), of way (wx, wy), comes from below the ray to above it left of the pixel, less how often it
// goes back, while the ray goes from the corner in the middle of the step to the corner at time w and down to y.
int passes(float px, float py, float wx, float wy, float y, float w) {
  const float ax = px + w * wx, ay = py + w * wy;
  int n = ax < 0 && ay > 0 && ay <= y ? 1 : 0;
  const bool was = py <= 0, is = ay <= 0;
  // It passes the corner's height where x is px - py wx / wy.
  if (was != is && (wy > 0 ? px * wy < py * wx : px * wy > py * wx)) n += is ? 1 : -1;
  return n;
}

float time_of(int k) { return float(2 * kPointRank[k] - 63) * 0x1p-7f; }
float place_x(int k) { return float(8 * kG2SampleX[k]); }
float place_y(int k) { return float(8 * kG2SampleY[k]); }

}  // namespace

MovingDraw moving_draw(const curve::Path& from, const LastMap& at_from, const curve::Path& to, const LastMap& at_to, float tolerance) {
  if (from.verbs() != to.verbs()) throw std::invalid_argument("coverage2d: the two shapes of a moving path differ in their verbs");
  MovingDraw out;
  const Point *p = from.points().data(), *q = to.points().data();
  using At = std::array<int32_t, 4>;  // at the begin, at the end
  At start{}, cur{};
  Point a, b;  // `cur` before the grid
  Point a0, b0;
  bool open = false;
  const auto at = [&](Point u, Point v) {
    const auto g = grid(u), h = grid(v);
    return At{g[0], g[1], h[0], h[1]};
  };
  const auto line = [&](const At& n) {
    if (n == cur) return;
    const auto mid = [](int32_t u, int32_t v) { return (u + v) >> 1; };
    if (!open) out.contours.push_back(uint32_t(out.pieces.size())), open = true;
    out.pieces.push_back({{mid(cur[0], cur[2]), mid(cur[1], cur[3]), mid(n[0], n[2]), mid(n[1], n[3])},
                          {cur[2] - cur[0], cur[3] - cur[1], n[2] - n[0], n[3] - n[1]}});
    cur = n;
  };
  const auto finish = [&] { line(start), open = false, a = a0, b = b0; };
  for (const curve::Verb v : from.verbs()) {
    switch (v) {
      case curve::Verb::Move:
        finish();
        a = a0 = at_from.apply(flushed(*p++)), b = b0 = at_to.apply(flushed(*q++));
        start = cur = at(a, b);
        break;
      case curve::Verb::Line:
        a = at_from.apply(flushed(*p++)), b = at_to.apply(flushed(*q++));
        line(at(a, b));
        break;
      case curve::Verb::Quad:
      case curve::Verb::Cubic: {
        const int np = curve::verb_points(v) + 1;
        Point u[4]{a}, w[4]{b};
        for (int k = 1; k < np; ++k) u[k] = at_from.apply(flushed(*p++)), w[k] = at_to.apply(flushed(*q++));
        a = u[np - 1], b = w[np - 1];
        const bool back = reversed(u, w, np);
        if (back) std::reverse(u, u + np), std::reverse(w, w + np);
        const double n = std::max(curve::curve_steps(u, np, tolerance), curve::curve_steps(w, np, tolerance));
        if (!(n <= curve::kMaxCurveSteps)) throw std::range_error("coverage2d: a moving curve of too many chords");
        for (int k = int(n), i = 1; i < k; ++i) {
          const int j = back ? k - i : i;
          line(at(chord_end(u, np, j, k), chord_end(w, np, j, k)));
        }
        line(at(a, b));
        break;
      }
      case curve::Verb::Close: finish(); break;
    }
  }
  finish();
  return out;
}

float across(const MovingPiece& p, int x, int y) {
  const Local l = local(p, x, y);
  const float dx = l.ex - l.sx, dy = l.ey - l.sy, square = dx * dx + dy * dy;
  if (square == 0) return std::sqrt(std::max(l.wsx * l.wsx + l.wsy * l.wsy, l.wex * l.wex + l.wey * l.wey)) * (1.f / kGrid);
  const float s = std::clamp(((float(kGrid / 2) - l.sx) * dx + (float(kGrid / 2) - l.sy) * dy) / square, 0.f, 1.f);
  const float a = cross(dx, dy, l.wsx, l.wsy), b = cross(dx, dy, l.wex, l.wey);
  return std::fabs(a + s * (b - a)) / std::sqrt(square) * (1.f / kGrid);
}

bool sweeps(const MovingPiece& p, int x, int y) {
  const Local l = local(p, x, y);
  constexpr float G = kGrid;
  const float hx = .5f * std::max(std::fabs(l.wsx), std::fabs(l.wex)) + kSlack, hy = .5f * std::max(std::fabs(l.wsy), std::fabs(l.wey)) + kSlack;
  if (std::max(l.sx, l.ex) < -hx || std::min(l.sx, l.ex) > G + hx || std::max(l.sy, l.ey) < -hy || std::min(l.sy, l.ey) > G + hy) return false;
  const float dx = l.ex - l.sx, dy = l.ey - l.sy;
  if (dx == 0 && dy == 0) return true;
  // The line in the middle against the pixel grown both ways, and against the pixel grown across the line alone.
  const float far = std::fabs((.5f * G - l.sx) * dy - (.5f * G - l.sy) * dx), size = std::fabs(dx) + std::fabs(dy);
  if (far > (.5f * G + hx) * std::fabs(dy) + (.5f * G + hy) * std::fabs(dx) + kSlack * size) return false;
  const float stray = .5f * std::max(std::fabs(cross(dx, dy, l.wsx, l.wsy)), std::fabs(cross(dx, dy, l.wex, l.wey)));
  return far <= (.5f * G + kSlack) * size + stray;
}

std::array<int, 64> windings(std::span<const MovingPiece> pieces, int x, int y) {
  std::array<int, 64> out{};
  for (const MovingPiece& p : pieces) {
    const Local l = local(p, x, y);
    for (int k = 0; k < 64; ++k) out[size_t(k)] += crossing(l, place_x(k), place_y(k), time_of(k));
  }
  return out;
}

int corner_winding(std::span<const MovingPiece> pieces, int x, int y) {
  const int64_t X = int64_t(x) * kGrid, Y = int64_t(y) * kGrid;
  int n = 0;
  for (const auto& [m, way] : pieces) {
    if ((m[1] <= Y) == (m[3] <= Y)) continue;
    const int64_t f = (X - m[0]) * (m[3] - m[1]) - (Y - m[1]) * (m[2] - m[0]);
    n += m[1] <= Y ? f > 0 : -int(f < 0);
  }
  return n;
}

std::array<int, 64> windings(int corner, std::span<const MovingPiece> sweeping, int x, int y) {
  std::array<int, 64> out;
  out.fill(corner);
  for (const MovingPiece& p : sweeping) {
    const Local l = local(p, x, y);
    const int before = corner_winding({&p, 1}, x, y);
    for (int k = 0; k < 64; ++k) {
      const float w = time_of(k), py = place_y(k);
      out[size_t(k)] += crossing(l, place_x(k), py, w) - before - passes(l.sx, l.sy, l.wsx, l.wsy, py, w) + passes(l.ex, l.ey, l.wex, l.wey, py, w);
    }
  }
  return out;
}

MovingStep moving_step(int width, int height, std::span<const MovingDraw> draws, const C4& ground, int mixings, tier0::ThreadPool& pool) {
  if (mixings < 1 || mixings > 64 || 64 % mixings) throw std::invalid_argument("coverage2d: mixings that don't divide the places");
  if (ground[3] != t0::kFixedOne) throw std::invalid_argument("coverage2d: a ground that isn't opaque");
  // As at the middle.
  std::vector<curve::Path> paths(draws.size());
  std::vector<Paint> colours;
  t0::DisplayList list{width, height, {}};
  for (size_t d = 0; d < draws.size(); ++d) {
    const auto& [pieces, contours, even_odd, c] = draws[d];
    size_t next = 0;
    const auto point = [](int32_t x, int32_t y) { return Point{float(x) * (1.f / kGrid), float(y) * (1.f / kGrid)}; };
    for (size_t i = 0; i < pieces.size(); ++i) {
      const auto& m = pieces[i].mid;
      if (next < contours.size() && contours[next] == i) paths[d].move_to(point(m[0], m[1])), ++next;
      paths[d].line_to(point(m[2], m[3]));
    }
    const std::array<float, 4> f{float(c[0]) * 0x1p-24f, float(c[1]) * 0x1p-24f, float(c[2]) * 0x1p-24f, float(c[3]) * 0x1p-24f};
    list.draws.push_back({&paths[d], {}, f, even_odd ? t0::FillRule::EvenOdd : t0::FillRule::NonZero, uint32_t(d) + 1});
    colours.push_back({f, uint32_t(d) + 1});
  }
  Paints paints(colours);
  paints.base = ground;
  Output still;
  Model(pool).render(list, still, {}, kCurveTolerance, {}, &paints);

  MovingStep out;
  const size_t size = size_t(width) * size_t(height);
  out.light.resize(size), out.timed.assign(size, 0);
  struct Meets {
    uint32_t pixel, draw, piece;
    auto operator<=>(const Meets&) const = default;
  };
  std::vector<Meets> all;
  for (uint32_t d = 0; d < draws.size(); ++d)
    for (uint32_t i = 0; i < draws[d].pieces.size(); ++i) {
      const MovingPiece& p = draws[d].pieces[i];
      const auto reach = [&](size_t a, size_t b, int most) {
        const int32_t h = std::max(std::abs(p.way[a]), std::abs(p.way[b])) / 2 + 32;
        return std::array{std::max((std::min(p.mid[a], p.mid[b]) - h) >> kGridBits, 0), std::min((std::max(p.mid[a], p.mid[b]) + h) >> kGridBits, most - 1)};
      };
      const auto xs = reach(0, 2, width), ys = reach(1, 3, height);
      for (int y = ys[0]; y <= ys[1]; ++y)
        for (int x = xs[0]; x <= xs[1]; ++x)
          if (sweeps(p, x, y)) {
            const uint32_t at = uint32_t(y * width + x);
            all.push_back({at, d, i});
            if (across(p, x, y) > kStill) out.timed[at] = 1;
          }
    }
  std::erase_if(all, [&](const Meets& m) { return !out.timed[m.pixel]; });
  std::ranges::sort(all);
  pool.parallel_for(height, [&](int y, int) {
    const size_t row = size_t(y) * size_t(width);
    auto at = std::ranges::lower_bound(all, uint32_t(row), {}, &Meets::pixel);
    std::vector<MovingPiece> met;
    for (int x = 0; x < width; ++x) {
      C4& to = out.light[row + size_t(x)];
      if (!out.timed[row + size_t(x)]) {
        const Y5& v = still.pixels[row + size_t(x)];
        const auto channel = [&](uint32_t word, int shift) { return uint32_t(from_half(uint16_t(word >> shift)) * 0x1p24f); };
        to = to_linear({channel(v[0], 0), channel(v[0], 16), channel(v[1], 0), t0::kFixedOne});
        continue;
      }
      std::array<C4, 64> places;
      places.fill(ground);
      for (uint32_t d = 0; d < draws.size(); ++d) {
        met.clear();
        for (; at != all.end() && at->pixel == row + size_t(x) && at->draw == d; ++at) met.push_back(draws[d].pieces[at->piece]);
        const int corner = corner_winding(draws[d].pieces, x, y);
        const auto n = windings(corner, met, x, y);
        for (size_t k = 0; k < 64; ++k)
          if (draws[d].even_odd ? n[k] & 1 : n[k] != 0) t0::blend_fixed(places[k].data(), C4(places[k]).data(), draws[d].color.data());
      }
      std::array<uint64_t, 4> light{};
      const uint32_t each = 64 / uint32_t(mixings);
      for (uint32_t g = 0; g < uint32_t(mixings); ++g) {
        C4 sum{};
        for (size_t k = 0; k < 64; ++k)
          if (uint32_t(kPointRank[k]) / each == g)
            for (size_t c = 0; c < 4; ++c) sum[c] += places[k][c];
        for (uint32_t& c : sum) c = (c + each / 2) / each;
        sum = to_linear(sum);
        for (size_t c = 0; c < 4; ++c) light[c] += sum[c];
      }
      for (size_t c = 0; c < 4; ++c) to[c] = uint32_t((light[c] + uint32_t(mixings) / 2) / uint32_t(mixings));
    }
  });
  return out;
}

}  // namespace palladion::render::coverage2d
