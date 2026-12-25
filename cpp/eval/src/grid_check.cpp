#include "palladion/eval/grid_check.h"

#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>
#include <vector>

namespace palladion::eval {
namespace {
using V3 = std::array<double, 3>;
double dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 less(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double length(const V3& a) { return std::sqrt(dot(a, a)); }
V3 stood(const Stand& s, const V3& p) {
  V3 o;
  for (std::size_t r = 0; r < 3; ++r) o[r] = s[r] * p[0] + s[3 + r] * p[1] + s[6 + r] * p[2] + s[9 + r];
  return o;
}
}  // namespace

double longest(const Stand& s) {
  // The root of the greatest eigenvalue of its square, a symmetric matrix of 3 x 3, in closed form.
  double m[3][3];
  for (std::size_t i = 0; i < 3; ++i)
    for (std::size_t j = 0; j < 3; ++j) m[i][j] = s[3 * i] * s[3 * j] + s[3 * i + 1] * s[3 * j + 1] + s[3 * i + 2] * s[3 * j + 2];
  const double q = (m[0][0] + m[1][1] + m[2][2]) / 3, off = m[0][1] * m[0][1] + m[0][2] * m[0][2] + m[1][2] * m[1][2];
  const double a = m[0][0] - q, b = m[1][1] - q, c = m[2][2] - q, p = std::sqrt((a * a + b * b + c * c + 2 * off) / 6);
  if (!(p > 0)) return std::sqrt(std::max(q, 0.));
  const double det = a * (b * c - m[1][2] * m[1][2]) - m[0][1] * (m[0][1] * c - m[1][2] * m[0][2]) + m[0][2] * (m[0][1] * m[1][2] - b * m[0][2]);
  return std::sqrt(q + 2 * p * std::cos(std::acos(std::clamp(det / (2 * p * p * p), -1., 1.)) / 3)) * (1 + 1e-9);
}

GridCheck check_grid(const Program& surface, const Misses& m, double time, std::span<const double> reads, const std::array<double, 4>& domain,
                     std::array<std::uint32_t, 2> cells, const Stand& stand, const Eye& eye, double enough) {
  if (m.outputs() != 3 || surface.output_count() != 3 || !cells[0] || !cells[1]) throw std::invalid_argument("a grid of cells on a surface of three numbers");
  const double du = (domain[1] - domain[0]) / cells[0], dv = (domain[3] - domain[2]) / cells[1], scale = longest(stand);
  const std::array inside{std::min(domain[0], domain[1]), std::max(domain[0], domain[1]), std::min(domain[2], domain[3]), std::max(domain[2], domain[3])};
  Misses::Instant now;
  m.at(time, reads, now);
  GridCheck out;

  // Tiles of whole cells; the one whose edges may be furthest off is taken apart, down to the edges of a cell, until it is
  // hardly worse than what was found.
  struct Tile {
    double most;
    std::uint32_t x, y, w, h;
    bool edges;   // of one cell, by its own edges
    bool operator<(const Tile& o) const { return most < o.most; }
  };
  std::priority_queue<Tile> open;
  const auto pixels = [&](double off, double far) { return off / (eye.pixel * (eye.perspective ? far : 1)); };
  const auto at = [&](double u, double v) {
    const double uv[] = {u, v};
    V3 p;
    surface.evaluate(Point{time, uv, reads}, std::span<double>(p));
    return stood(stand, p);
  };
  // What the surface is off the edge from (u, v) to (u + a, v + b), at some places of it.
  const auto look = [&](double u, double v, double a, double b) {
    const V3 q = at(u, v), r = at(u + a, v + b);
    for (int k = 1; k < 8; ++k) {
      const double t = k / 8.;
      const V3 p = at(u + a * t, v + b * t), way = less(p, eye.at);
      const double far = length(way);
      if (!std::isfinite(far) || (eye.perspective && !(far > 0 && std::acos(std::clamp(dot(way, eye.ahead) / far, -1., 1.)) <= eye.corner))) continue;
      const double off = pixels(length({p[0] - std::lerp(q[0], r[0], t), p[1] - std::lerp(q[1], r[1], t), p[2] - std::lerp(q[2], r[2], t)}), far);
      if (off > out.found) out.found = off, out.u = u + a * t, out.v = v + b * t;
    }
  };
  std::vector<Tile> fresh;
  std::vector<MissTile> asked;
  std::vector<float> e;
  std::vector<Interval> held;
  const auto put = [&] {
    asked.clear();
    for (const Tile& t : fresh) {
      const double u0 = domain[0] + du * t.x, u1 = domain[0] + du * (t.x + t.w), v0 = domain[2] + dv * t.y, v1 = domain[2] + dv * (t.y + t.h), u = .5 * (u0 + u1), v = .5 * (v0 + v1);
      if (!t.edges) asked.push_back({u0, u1, v0, v1, du, dv, inside});
      else asked.insert(asked.end(), {{u, u, v0, v0, du, 0, inside}, {u, u, v1, v1, du, 0, inside}, {u0, u0, v, v, 0, dv, inside}, {u1, u1, v, v, 0, dv, inside}, {u, u, v, v, du, dv, inside}});
    }
    e.resize(Misses::place(3, asked.size(), 0, 0, 0)), held.resize(3 * asked.size());
    m.bound(now, asked, e, held);
    std::size_t next = 0;
    for (Tile& t : fresh) {
      const std::size_t first = next;
      next += t.edges ? 5 : 1;
      bool seen = false;
      for (std::size_t i = first; i < next; ++i) {
        const Interval* const p = &held[3 * i];
        // A ball round what it holds, seen from the eye.
        double far = 0;
        if (std::all_of(p, p + 3, [](const Interval& x) { return std::isfinite(x.lo) && std::isfinite(x.hi); })) {
          const V3 way = less(stood(stand, {.5 * (p[0].lo + p[0].hi), .5 * (p[1].lo + p[1].hi), .5 * (p[2].lo + p[2].hi)}), eye.at);
          const double round = .5 * scale * std::hypot(p[0].hi - p[0].lo, p[1].hi - p[1].lo, p[2].hi - p[2].lo), l = length(way);
          far = std::max(l - round, 0.);
          if (eye.perspective && l > round && std::acos(std::clamp(dot(way, eye.ahead) / l, -1., 1.)) - std::asin(std::min(1., round / l)) > eye.corner) continue;  // out of the picture
        }
        seen = true;
        for (int w = 0; w < Misses::kWays; ++w) {
          const double off = std::hypot(double(e[Misses::place(3, i, 0, w, 0)]), double(e[Misses::place(3, i, 1, w, 0)]), double(e[Misses::place(3, i, 2, w, 0)]));
          if (off > 0) t.most = std::max(t.most, pixels(scale * off, far));
        }
      }
      if (!seen) continue;
      if (t.most > 0) open.push(t);
      const double u = domain[0] + du * (t.x + t.w / 2), v = domain[2] + dv * (t.y + t.h / 2);
      look(u, v, du, dv);
      if (t.edges) look(u, v, du, 0), look(u, v, 0, dv), look(u, v + dv, du, 0), look(u + du, v, 0, dv);
    }
    fresh.clear();
  };
  const std::uint32_t nx = std::min(cells[0], 16u), ny = std::min(cells[1], 16u);
  for (std::uint32_t y = 0; y < ny; ++y)
    for (std::uint32_t x = 0; x < nx; ++x) {
      const auto from = [](std::uint64_t k, std::uint64_t n, std::uint64_t of) { return std::uint32_t(k * n / of); };
      Tile t{};
      t.x = from(x, cells[0], nx), t.w = from(x + 1, cells[0], nx) - t.x, t.y = from(y, cells[1], ny), t.h = from(y + 1, cells[1], ny) - t.y;
      fresh.push_back(t);
    }
  put();
  for (int step = 0; step < 1024 && !open.empty(); ++step) {
    if (open.top().most <= std::max(out.found * 1.15, enough)) break;
    // A few at a time, as the bound takes sixteen for little more than one.
    while (fresh.size() < 16 && !open.empty() && open.top().most > out.found * 1.15) {
      const Tile t = open.top();
      if (t.edges) break;
      open.pop();
      if (t.w == 1 && t.h == 1) {
        Tile c{};
        c.x = t.x, c.y = t.y, c.w = c.h = 1, c.edges = true;
        fresh.push_back(c);
        continue;
      }
      const std::uint32_t w = (t.w + 1) / 2, h = (t.h + 1) / 2;
      for (int k = 0; k < 4; ++k) {
        Tile c{};
        c.x = t.x + (k & 1 ? w : 0), c.w = k & 1 ? t.w - w : w, c.y = t.y + (k & 2 ? h : 0), c.h = k & 2 ? t.h - h : h;
        if (c.w && c.h) fresh.push_back(c);
      }
    }
    if (fresh.empty()) break;
    put();
  }
  out.at_most = open.empty() ? out.found : std::max(open.top().most, out.found);
  return out;
}

double times_finer(const Program& surface, const Misses& m, double time, std::span<const double> reads, const std::array<double, 4>& domain,
                   std::array<std::uint32_t, 2> cells, const Stand& stand, const Eye& eye, double tolerance) {
  const auto found = [&](double times) {
    const auto of = [&](std::uint32_t n) { return std::uint32_t(std::clamp(std::ceil(n * times), 1., 1e9)); };
    return check_grid(surface, m, time, reads, domain, {of(cells[0]), of(cells[1])}, stand, eye, tolerance).found;
  };
  // From an error to the next: as a bend goes, or a tenth more at least.
  double times = 1;
  for (double off = found(1); off > tolerance; off = found(times)) {
    if (times >= 64) return INFINITY;
    times = std::min(times * std::clamp(std::sqrt(off / tolerance), 1.1, 8.), 64.);
  }
  return times;
}

}  // namespace palladion::eval
