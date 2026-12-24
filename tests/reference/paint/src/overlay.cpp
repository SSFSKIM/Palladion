#include "palladion/reference/overlay.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <iterator>
#include <mutex>
#include <thread>

#include "mix.h"
#include "outline.h"

namespace palladion::reference {
namespace {

using outline::Edge;

// What a level is: the chords' distance from their curves, and what an integral may be off by, of 1.
double chord_tolerance(int level) { return 0.002 * std::pow(0.25, level); }
double integral_tolerance(int level) { return 1e-4 * std::pow(0.25, level); }

template <class F>
void parallel_for(int n, int threads, F&& fn) {  // each index writes its own output
  if (threads <= 0) threads = std::max(1, int(std::thread::hardware_concurrency()) / 4);
  std::atomic<int> next{0};
  std::exception_ptr failed;
  std::mutex mutex;
  auto work = [&] {
    try {
      for (int i; (i = next.fetch_add(1)) < n;) fn(i);
    } catch (...) {
      std::scoped_lock lock(mutex);
      failed = std::current_exception();
      next = n;
    }
  };
  std::vector<std::thread> pool;
  for (int t = 1; t < std::min(threads, n); ++t) pool.emplace_back(work);
  work();
  for (auto& t : pool) t.join();
  if (failed) std::rethrow_exception(failed);
}

double x_at(const Edge& e, double y) {
  if (y <= e.ya) return e.xa;
  if (y >= e.yb) return e.xb;
  return e.xa + (y - e.ya) * ((e.xb - e.xa) / (e.yb - e.ya));
}

// The edges of one region, by the rows of the frame they reach.
struct Outline {
  std::vector<Edge> edges;
  int row0 = 0, row1 = 0;
  std::vector<std::uint32_t> start, list;  // list[start[r]..start[r + 1]) for row row0 + r

  void index(int height) {
    if (edges.empty()) return;
    double lo = INFINITY, hi = -INFINITY;
    for (const Edge& e : edges) {
      lo = std::min(lo, e.ya);
      hi = std::max(hi, e.yb);
    }
    row0 = int(std::clamp(std::floor(lo), 0.0, double(height)));
    row1 = int(std::clamp(std::ceil(hi), double(row0), double(height)));
    start.assign(std::size_t(row1 - row0) + 1, 0);
    const auto each = [&](const Edge& e, auto&& fn) {
      const int a = int(std::clamp(std::floor(e.ya), double(row0), double(row1)));
      const int b = int(std::clamp(std::ceil(e.yb), double(row0), double(row1)));
      for (int j = a; j < b; ++j) fn(std::size_t(j - row0));
    };
    for (const Edge& e : edges) each(e, [&](std::size_t r) { ++start[r + 1]; });
    for (std::size_t r = 1; r < start.size(); ++r) start[r] += start[r - 1];
    list.resize(start.back());
    std::vector<std::uint32_t> at(start.begin(), start.end() - 1);
    for (std::uint32_t k = 0; k < edges.size(); ++k) each(edges[k], [&](std::size_t r) { list[at[r]++] = k; });
  }
  std::span<const std::uint32_t> row(int j) const {
    if (j < row0 || j >= row1) return {};
    const std::size_t r = std::size_t(j - row0);
    return {list.data() + start[r], list.data() + start[r + 1]};
  }
};

constexpr std::uint32_t kSeam = 0xFFFFFFFFu;

// A piece of an edge inside one pixel, y0 <= y1.
struct Cut {
  double x0, y0, x1, y1;
  int dir;
  std::uint32_t region;  // kSeam: it bounds no region, only a paint's smooth part
};
struct ColumnCut {
  int column;
  Cut cut;
};

// How a region winds along a pixel's left side: a step of `by` at each y, sums taken downwards.
struct Carry {
  std::uint32_t region = 0;
  std::vector<std::pair<double, int>> steps;
  void add(double y0, double y1, int dir) {
    steps.emplace_back(y0, dir);
    steps.emplace_back(y1, -dir);
  }
  void settle() {
    std::sort(steps.begin(), steps.end());
    std::size_t n = 0;
    for (std::size_t i = 0; i < steps.size();) {
      const double y = steps[i].first;
      int by = 0;
      for (; i < steps.size() && steps[i].first == y; ++i) by += steps[i].second;
      if (by != 0) steps[n++] = {y, by};
    }
    steps.resize(n);
  }
};

struct Trapezoid {
  double y0, y1;          // its band
  double l0, l1, r0, r1;  // its left and right side at y0 and y1
  double area() const { return 0.5 * ((r0 - l0) + (r1 - l1)) * (y1 - y0); }
};

struct Rule {
  int n;
  std::array<double, 6> x, w;  // on [0, 1]
};
Rule gauss(int n) {
  Rule r{n, {}, {}};
  for (int i = 0; i < n; ++i) {
    double x = std::cos(3.14159265358979323846 * (i + 0.75) / (n + 0.5)), d = 0;
    for (int k = 0; k < 60; ++k) {
      double p0 = 1, p1 = x;
      for (int q = 2; q <= n; ++q) {
        const double p2 = ((2 * q - 1) * x * p1 - (q - 1) * p0) / q;
        p0 = p1;
        p1 = p2;
      }
      d = n * (x * p1 - p0) / (x * x - 1);
      const double step = p1 / d;
      x -= step;
      if (std::fabs(step) < 1e-16) break;
    }
    r.x[std::size_t(i)] = 0.5 * (1 - x);
    r.w[std::size_t(i)] = 1 / ((1 - x * x) * d * d);
  }
  return r;
}
const Rule& rule(int n) {
  static const std::array<Rule, 7> rules{gauss(1), gauss(1), gauss(2), gauss(3), gauss(4), gauss(5), gauss(6)};
  return rules[std::size_t(n)];
}

Rgba operator+(const Rgba& a, const Rgba& b) { return {a.r + b.r, a.g + b.g, a.b + b.b, a.a + b.a}; }
Rgba operator*(double k, const Rgba& a) { return {k * a.r, k * a.g, k * a.b, k * a.a}; }
double apart(const Rgba& a, const Rgba& b) {
  return std::max({std::fabs(a.r - b.r), std::fabs(a.g - b.g), std::fabs(a.b - b.b), std::fabs(a.a - b.a)});
}

template <class F>
Rgba by_rule(const Trapezoid& t, const Rule& q, F&& f) {
  Rgba sum;
  const double h = t.y1 - t.y0;
  for (int i = 0; i < q.n; ++i) {
    const double v = q.x[std::size_t(i)], y = t.y0 + v * h;
    const double l = t.l0 + v * (t.l1 - t.l0), w = t.r0 + v * (t.r1 - t.r0) - l;
    for (int k = 0; k < q.n; ++k)
      sum = sum + (h * w * q.w[std::size_t(i)] * q.w[std::size_t(k)]) * f(l + q.x[std::size_t(k)] * w, y);
  }
  return sum;
}
// The trapezoid is cut where the two rules differ most, until what they differ by adds up to the
// level's tolerance. Where no cutting resolves a paint (stripes without end about a radial gradient's
// focus) the count of parts ends it, and the difference between levels says what is left.
template <class F>
Rgba integral(const Trapezoid& whole, int level, F&& f) {
  struct Part {
    double off;
    Trapezoid t;
    Rgba value;
    bool operator<(const Part& o) const { return off < o.off; }
  };
  // Once the whole has been cut there is a jump or a bend in it, for which few points do as well as many.
  const auto part = [&](const Trapezoid& t, int n) {
    const Rgba fine = by_rule(t, rule(n + 1), f);
    return Part{apart(fine, by_rule(t, rule(n), f)), t, fine};
  };
  Part first = part(whole, std::min(2 + level, 5));
  const double enough = integral_tolerance(level);
  if (first.off <= enough) return first.value;
  std::vector<Part> parts{first};
  double off = first.off;
  const std::size_t most = std::size_t(250) << std::min(level, 5);
  while (off > enough && parts.size() < most) {
    std::pop_heap(parts.begin(), parts.end());
    const Part p = parts.back();
    parts.pop_back();
    off -= p.off;
    const Trapezoid& t = p.t;
    const double ym = 0.5 * (t.y0 + t.y1), lm = 0.5 * (t.l0 + t.l1), rm = 0.5 * (t.r0 + t.r1);
    const double m0 = 0.5 * (t.l0 + t.r0), mm = 0.5 * (lm + rm), m1 = 0.5 * (t.l1 + t.r1);
    for (const Trapezoid& q : {Trapezoid{t.y0, ym, t.l0, lm, m0, mm}, Trapezoid{t.y0, ym, m0, mm, t.r0, rm},
                               Trapezoid{ym, t.y1, lm, t.l1, mm, m1}, Trapezoid{ym, t.y1, mm, m1, rm, t.r1}}) {
      parts.push_back(part(q, 2));
      off += parts.back().off;
      std::push_heap(parts.begin(), parts.end());
    }
  }
  Rgba sum;
  for (const Part& p : parts) sum = sum + p.value;
  return sum;
}

}  // namespace

struct Overlay::Impl {
  Picture picture;
  OverlayOptions options;
  std::vector<mix::Shader> shaders;
  std::vector<std::vector<std::uint32_t>> draws_of;  // by region: the draws it is the shape of
  struct Level {
    std::vector<Outline> outlines;  // by region
  };
  mutable std::mutex mutex;
  mutable std::map<int, std::unique_ptr<Level>> levels;

  Impl(Picture p, OverlayOptions o) : picture(std::move(p)), options(o) {
    shaders.reserve(picture.draws.size());
    draws_of.resize(picture.regions.size());
    for (std::uint32_t d = 0; d < picture.draws.size(); ++d) {
      shaders.emplace_back(picture.draws[d]);
      draws_of[picture.draws[d].region].push_back(d);
    }
  }

  const Level& level(int k) const {
    std::scoped_lock lock(mutex);
    auto& at = levels[k];
    if (!at) {
      auto made = std::make_unique<Level>();
      made->outlines.resize(picture.regions.size());
      parallel_for(int(picture.regions.size()), options.threads, [&](int r) {
        Outline& o = made->outlines[std::size_t(r)];
        o.edges = outline::edges(picture.regions[std::size_t(r)], chord_tolerance(k));
        o.index(picture.height);
      });
      at = std::move(made);
    }
    return *at;
  }

  struct Work {  // of one row
    explicit Work(const Impl& i) : mixer(i.picture, i.shaders) {}
    mix::Mixer mixer;
    std::vector<ColumnCut> cuts;
    std::vector<Carry> carries;
    std::vector<Cut> cell;
    std::vector<double> ys, crossings;
    std::vector<std::uint32_t> candidates, covering;
    std::map<std::uint32_t, int> wind;
    std::vector<mix::Shader::Line> lines;
    std::vector<mix::Shader::Circle> circles;
  };

  bool filled(std::uint32_t region, int wind) const {
    const Region& r = picture.regions[region];
    return r.even_odd && !r.stroke ? wind % 2 != 0 : wind != 0;
  }

  // Every edge of row j, cut at the pixels' sides; column -1 for what lies left of the frame.
  void cut_row(const Level& at, int j, std::vector<ColumnCut>& out) const {
    out.clear();
    const double top = j, bottom = j + 1, width = picture.width;
    for (std::uint32_t r = 0; r < at.outlines.size(); ++r) {
      const Outline& o = at.outlines[r];
      for (std::uint32_t k : o.row(j)) {
        const Edge& e = o.edges[k];
        const double y0 = std::max(e.ya, top), y1 = std::min(e.yb, bottom);
        if (!(y0 < y1)) continue;
        const double x0 = x_at(e, y0), x1 = x_at(e, y1);
        double x = x0, y = y0;
        const auto to = [&](double nx, double ny) {
          ny = std::clamp(ny, y, y1);
          const double middle = 0.5 * (x + nx);
          if (middle < 0)
            out.push_back({-1, {x, y, nx, ny, e.dir, r}});
          else if (middle < width)
            out.push_back({int(middle), {x, y, nx, ny, e.dir, r}});
          x = nx;
          y = ny;
        };
        const auto y_of = [&](double m) { return y0 + (m - x0) / (x1 - x0) * (y1 - y0); };
        if (x0 < x1) {
          for (double m = std::max(0.0, std::floor(x0) + 1); m < x1 && m <= width; ++m) to(m, y_of(m));
        } else if (x0 > x1) {
          for (double m = std::min(width, std::ceil(x0) - 1); m > x1 && m >= 0; --m) to(m, y_of(m));
        }
        to(x1, y1);
      }
    }
    std::stable_sort(out.begin(), out.end(), [](const ColumnCut& a, const ColumnCut& b) { return a.column < b.column; });
  }

  // The draws whose shape is among `regions` (one flag each in `wind`), ascending.
  void find_covering(Work& w) const {
    w.covering.clear();
    for (std::uint32_t d : w.candidates) {
      const Draw& draw = picture.draws[d];
      const auto in = [&](std::uint32_t r) {
        const auto it = w.wind.find(r);
        return it != w.wind.end() && filled(r, it->second);
      };
      if (in(draw.region) && std::all_of(draw.clips.begin(), draw.clips.end(), in)) w.covering.push_back(d);
    }
  }
  void find_candidates(Work& w) const {
    w.candidates.clear();
    for (const auto& [r, n] : w.wind) w.candidates.insert(w.candidates.end(), draws_of[r].begin(), draws_of[r].end());
    std::sort(w.candidates.begin(), w.candidates.end());
  }
  bool constant(const std::vector<std::uint32_t>& draws) const {
    return std::all_of(draws.begin(), draws.end(), [&](std::uint32_t d) { return shaders[d].constant(); });
  }

  // The paints' seams in pixel (i, j) as cuts of no region.
  void add_seams(Work& w, int i, int j, int level) const {
    w.lines.clear();
    for (std::uint32_t d : w.candidates) {
      const mix::Shader& shader = shaders[d];
      w.circles.clear();
      shader.seams(i, j, w.lines, w.circles);
      for (const auto& c : w.circles) {
        // The circle in the frame is an ellipse c + cos u + sin v; chords of it, where they meet the pixel.
        const P2 o = shader.to_pixels(c.centre);
        const P2 u = shader.to_pixels({c.centre.x + c.radius, c.centre.y}) - o;
        const P2 v = shader.to_pixels({c.centre.x, c.centre.y + c.radius}) - o;
        arcs(w, i, j, o, u, v, 0, 2 * 3.14159265358979323846, chord_tolerance(level), 0);
      }
    }
    for (const auto& l : w.lines) {
      // Its ends on the pixel's sides.
      std::vector<P2> on;
      for (int side = 0; side < 2; ++side) {
        if (l.b != 0) {
          const double y = (l.c - l.a * (i + side)) / l.b;
          if (y >= j && y <= j + 1) on.push_back({double(i + side), y});
        }
        if (l.a != 0) {
          const double x = (l.c - l.b * (j + side)) / l.a;
          if (x >= i && x <= i + 1) on.push_back({x, double(j + side)});
        }
      }
      if (on.size() < 2) continue;
      const auto order = [](P2 a, P2 b) { return a.y < b.y || (a.y == b.y && a.x < b.x); };
      const auto [a, b] = std::minmax_element(on.begin(), on.end(), order);
      w.cell.push_back({a->x, a->y, b->x, b->y, 0, kSeam});
    }
  }
  void arcs(Work& w, int i, int j, P2 o, P2 u, P2 v, double a0, double a1, double tolerance, int depth) const {
    const auto on = [&](double a) { return o + std::cos(a) * u + std::sin(a) * v; };
    const P2 p = on(a0), q = on(a1);
    const double half = 0.5 * (a1 - a0), reach = std::hypot(std::hypot(u.x, u.y), std::hypot(v.x, v.y));
    const double bulge = reach * (half >= 1.5 ? 2 : 1 - std::cos(half));  // the arc lies this near to its chord
    if (std::max(p.x, q.x) + bulge < i || std::min(p.x, q.x) - bulge > i + 1 || std::max(p.y, q.y) + bulge < j ||
        std::min(p.y, q.y) - bulge > j + 1)
      return;
    if (bulge > tolerance && depth < 40) {
      const double m = 0.5 * (a0 + a1);
      arcs(w, i, j, o, u, v, a0, m, tolerance, depth + 1);
      arcs(w, i, j, o, u, v, m, a1, tolerance, depth + 1);
      return;
    }
    // Cut to the pixel (Liang and Barsky).
    double t0 = 0, t1 = 1;
    const P2 d = q - p;
    const double sides[4][2] = {{-d.x, p.x - i}, {d.x, i + 1 - p.x}, {-d.y, p.y - j}, {d.y, j + 1 - p.y}};
    for (const auto& s : sides) {
      if (s[0] == 0) {
        if (s[1] < 0) return;
      } else if (s[0] < 0) {
        t0 = std::max(t0, s[1] / s[0]);
      } else {
        t1 = std::min(t1, s[1] / s[0]);
      }
    }
    if (!(t0 < t1)) return;
    P2 a = p + t0 * d, b = p + t1 * d;
    if (a.y > b.y) std::swap(a, b);
    w.cell.push_back({std::clamp(a.x, double(i), i + 1.0), std::clamp(a.y, double(j), j + 1.0),
                      std::clamp(b.x, double(i), i + 1.0), std::clamp(b.y, double(j), j + 1.0), 0, kSeam});
  }

  // The mean over pixel (i, j) from the cuts in w.cell.
  Rgba pixel(Work& w, int i, int j, int level, bool ground) const {
    const double left = i, right = i + 1;
    const auto mix = [&](double x, double y) { return w.mixer(w.covering, x, y, ground); };
    w.ys.assign({double(j), double(j + 1)});
    for (const Cut& c : w.cell) {
      w.ys.push_back(c.y0);
      w.ys.push_back(c.y1);
    }
    std::sort(w.ys.begin(), w.ys.end());
    w.ys.erase(std::unique(w.ys.begin(), w.ys.end()), w.ys.end());
    struct Side {
      double x0, x1;
      const Cut* cut;
    };
    std::vector<Side> sides;
    const auto x_of = [](const Cut& c, double y) {
      if (y <= c.y0) return c.x0;
      if (y >= c.y1) return c.x1;
      return c.x0 + (y - c.y0) * ((c.x1 - c.x0) / (c.y1 - c.y0));
    };
    Rgba sum;
    for (std::size_t b = 0; b + 1 < w.ys.size(); ++b) {
      const double y0 = w.ys[b], y1 = w.ys[b + 1];
      sides.clear();
      for (const Cut& c : w.cell)
        if (c.y0 <= y0 && c.y1 >= y1) sides.push_back({x_of(c, y0), x_of(c, y1), &c});
      std::sort(sides.begin(), sides.end(),
                [](const Side& p, const Side& q) { return p.x0 < q.x0 || (p.x0 == q.x0 && p.x1 < q.x1); });
      w.crossings.assign({y0, y1});
      bool crossed = false;
      for (std::size_t k = 1; k < sides.size(); ++k) crossed |= sides[k].x1 < sides[k - 1].x1;
      if (crossed)
        for (std::size_t p = 0; p < sides.size(); ++p)
          for (std::size_t q = p + 1; q < sides.size(); ++q) {
            const double d0 = sides[q].x0 - sides[p].x0, d1 = sides[q].x1 - sides[p].x1;
            if (d0 > 0 && d1 < 0) {
              const double y = y0 + (y1 - y0) * (d0 / (d0 - d1));
              if (y > y0 && y < y1) w.crossings.push_back(y);
            }
          }
      std::sort(w.crossings.begin(), w.crossings.end());
      w.crossings.erase(std::unique(w.crossings.begin(), w.crossings.end()), w.crossings.end());
      for (std::size_t s = 0; s + 1 < w.crossings.size(); ++s) {
        const double s0 = w.crossings[s], s1 = w.crossings[s + 1];
        if (crossed) {
          for (Side& side : sides) {
            side.x0 = x_of(*side.cut, s0);
            side.x1 = x_of(*side.cut, s1);
          }
          std::sort(sides.begin(), sides.end(), [](const Side& p, const Side& q) { return p.x0 + p.x1 < q.x0 + q.x1; });
        }
        for (auto& [r, n] : w.wind) n = 0;
        double l0 = left, l1 = left;
        for (std::size_t k = 0; k <= sides.size(); ++k) {
          const double r0 = k < sides.size() ? sides[k].x0 : right, r1 = k < sides.size() ? sides[k].x1 : right;
          const Trapezoid t{s0, s1, l0, l1, std::max(l0, r0), std::max(l1, r1)};
          if (t.area() > 0) {
            find_covering(w);
            sum = sum + (constant(w.covering) ? t.area() * mix(0, 0) : integral(t, level, mix));
          }
          if (k == sides.size()) break;
          if (sides[k].cut->region != kSeam) w.wind[sides[k].cut->region] += sides[k].cut->dir;
          l0 = t.r0;
          l1 = t.r1;
        }
      }
    }
    return sum;
  }

  // Row j at a level, pixel by pixel: `cell(i, edges)` with w.cell, w.wind and w.candidates made for pixel i, `edges`
  // whether an edge runs in it. Left out are pixels that `wanted` doesn't name (null: none), and one that is covered
  // like the pixel before it, neither having an edge, where `like_before(i)` takes it.
  template <class Like, class Cell>
  void walk(Work& w, int k, int j, const std::uint8_t* wanted, Like&& like_before, Cell&& cell) const {
    cut_row(level(k), j, w.cuts);
    w.carries.clear();
    std::size_t next = 0;
    const auto carry = [&](const Cut& c) {
      if (!(c.y0 < c.y1)) return;
      auto it = std::find_if(w.carries.begin(), w.carries.end(), [&](const Carry& q) { return q.region == c.region; });
      if (it == w.carries.end()) it = w.carries.insert(w.carries.end(), Carry{c.region, {}});
      it->add(c.y0, c.y1, c.dir);
    };
    const auto settle = [&] {
      for (Carry& c : w.carries) c.settle();
      std::erase_if(w.carries, [](const Carry& c) { return c.steps.empty(); });
    };
    for (; next < w.cuts.size() && w.cuts[next].column < 0; ++next) carry(w.cuts[next].cut);
    settle();
    bool still = false;  // since a pixel that was made, no edge
    for (int i = 0; i < picture.width; ++i) {
      const std::size_t first = next;
      while (next < w.cuts.size() && w.cuts[next].column == i) ++next;
      const bool edges = next > first;
      if ((wanted == nullptr || wanted[i] != 0) && (edges || !still || !like_before(i))) {
        w.cell.clear();
        w.wind.clear();
        for (std::size_t c = first; c < next; ++c) {
          w.cell.push_back(w.cuts[c].cut);
          w.wind[w.cuts[c].cut.region] = 0;
        }
        for (const Carry& c : w.carries) {
          w.wind[c.region] = 0;
          int n = 0;
          for (std::size_t s = 0; s + 1 < c.steps.size(); ++s) {
            n += c.steps[s].second;
            if (n != 0) w.cell.push_back({double(i), c.steps[s].first, double(i), c.steps[s + 1].first, n, c.region});
          }
        }
        find_candidates(w);
        cell(i, edges);
        still = !edges;
      }
      if (edges) {
        still = false;
        for (std::size_t c = first; c < next; ++c) carry(w.cuts[c].cut);
        settle();
      }
    }
  }

  void row(Work& w, int k, int j, bool ground, const std::uint8_t* wanted, Rgba* out) const {
    bool plain = false;
    Rgba flat;
    walk(
        w, k, j, wanted,
        [&](int i) {
          if (plain) out[i] = flat;
          return plain;
        },
        [&](int i, bool edges) {
          plain = constant(w.candidates);
          if (!plain) add_seams(w, i, j, k);
          out[i] = flat = pixel(w, i, j, k, ground);
          plain = plain && !edges;
        });
  }

  // For points: each row as runs of pixels covered alike, and pixels with edges.
  struct Run {
    int first = 0;                         // it goes on to the next one's
    std::vector<std::uint32_t> draws;      // that cover all of it; of a pixel with edges, that may cover a point
    std::vector<Cut> cell;                 // of a pixel with edges
  };
  mutable std::once_flag indexed;
  mutable std::vector<std::vector<Run>> rows;
  const std::vector<Run>& runs(int j) const {
    std::call_once(indexed, [&] {
      level(1);
      std::vector<std::vector<Run>> made(static_cast<std::size_t>(picture.height));
      parallel_for(picture.height, options.threads, [&](int y) {
        Work w(*this);
        auto& out = made[std::size_t(y)];
        walk(w, 1, y, nullptr, [](int) { return true; }, [&](int i, bool edges) {
          if (edges) {
            out.push_back({i, w.candidates, w.cell});
            return;
          }
          for (auto& [r, n] : w.wind) n = 0;
          for (const Cut& c : w.cell) w.wind[c.region] = c.dir;
          find_covering(w);
          out.push_back({i, w.covering, {}});
        });
      });
      rows = std::move(made);
    });
    return rows[std::size_t(j)];
  }
  // The run that a pixel lies in; null outside the picture.
  const Run* run(int i, int j) const {
    if (i < 0 || j < 0 || i >= picture.width || j >= picture.height) return nullptr;
    const auto& r = runs(j);
    return &*std::prev(std::upper_bound(r.begin(), r.end(), i, [](int v, const Run& q) { return v < q.first; }));
  }
};

Overlay::Overlay(Picture picture, OverlayOptions options) : impl_(std::make_unique<Impl>(std::move(picture), options)) {}
Overlay::Overlay(Overlay&&) noexcept = default;
Overlay& Overlay::operator=(Overlay&&) noexcept = default;
Overlay::~Overlay() = default;
const Picture& Overlay::picture() const { return impl_->picture; }

OverlayImage Overlay::draw(Ground on, const std::uint8_t* only) const {
  const Impl& m = *impl_;
  const int width = m.picture.width, height = m.picture.height;
  const bool ground = on == Ground::Background;
  const std::size_t pixels = std::size_t(width) * std::size_t(height);
  OverlayImage out;
  out.width = width;
  out.height = height;
  out.rgba.resize(pixels * 4);
  out.error.assign(pixels * 4, 0);
  out.level.assign(pixels, 1);
  std::vector<Rgba> value(pixels);
  std::vector<std::uint8_t> wanted(pixels, 1);
  if (only != nullptr) std::copy_n(only, pixels, wanted.begin());
  const auto pass = [&](int k, bool all, auto&& take) {
    m.level(k);
    parallel_for(height, m.options.threads, [&](int j) {
      const std::size_t at = std::size_t(j) * std::size_t(width);
      const std::uint8_t* want = wanted.data() + at;
      if (!all && std::none_of(want, want + width, [](std::uint8_t v) { return v != 0; })) return;
      Impl::Work w(m);
      std::vector<Rgba> line(static_cast<std::size_t>(width));
      m.row(w, k, j, ground, all ? nullptr : want, line.data());
      for (int i = 0; i < width; ++i)
        if (all || want[i] != 0) take(at + std::size_t(i), line[std::size_t(i)]);
    });
  };
  pass(0, only == nullptr, [&](std::size_t p, const Rgba& v) { value[p] = v; });
  for (int k = 1; k <= std::max(1, m.options.max_level); ++k) {
    pass(k, k == 1 && only == nullptr, [&](std::size_t p, const Rgba& v) {
      const Rgba &a = v, &b = value[p];
      const double d[4] = {a.r - b.r, a.g - b.g, a.b - b.b, a.a - b.a};
      for (std::size_t q = 0; q < 4; ++q) out.error[p * 4 + q] = float(255 * std::fabs(d[q]));
      out.level[p] = std::uint8_t(k);
      value[p] = v;
    });
    bool more = false;
    for (std::size_t p = 0; p < pixels; ++p) {
      wanted[p] = double(*std::max_element(&out.error[p * 4], &out.error[p * 4] + 4)) > m.options.tolerance_codes;
      more |= wanted[p] != 0;
    }
    if (!more) break;
    if (k > 1) {  // a level is large; the two that `at` and a next draw want first stay
      std::scoped_lock lock(m.mutex);
      m.levels.erase(k);
    }
  }
  for (std::size_t p = 0; p < pixels; ++p) {
    const double v[4] = {value[p].r, value[p].g, value[p].b, value[p].a};
    std::copy_n(v, 4, &out.rgba[p * 4]);
  }
  return out;
}

Rgba Overlay::at(double x, double y) const {
  const Impl& m = *impl_;
  const double i = std::floor(x), j = std::floor(y);
  if (!(i >= 0 && j >= 0 && i < m.picture.width && j < m.picture.height)) return {};
  const Impl::Run& run = *m.run(int(i), int(j));
  if (run.draws.empty()) return {};
  mix::Mixer mixer(m.picture, m.shaders);
  if (run.cell.empty()) return mixer(run.draws, x, y, false);
  // How often each region winds about the point: what lies to its left.
  std::vector<std::pair<std::uint32_t, int>> wind;
  for (const Cut& c : run.cell) {
    if (!(c.y0 <= y && y < c.y1) || (c.x0 > x && c.x1 > x)) continue;
    if (c.x0 + (y - c.y0) * ((c.x1 - c.x0) / (c.y1 - c.y0)) > x) continue;
    const auto it = std::find_if(wind.begin(), wind.end(), [&](const auto& w) { return w.first == c.region; });
    if (it == wind.end())
      wind.emplace_back(c.region, c.dir);
    else
      it->second += c.dir;
  }
  const auto in = [&](std::uint32_t r) {
    return std::any_of(wind.begin(), wind.end(), [&](const auto& w) { return w.first == r && m.filled(r, w.second); });
  };
  std::vector<std::uint32_t> covering;
  for (std::uint32_t d : run.draws) {
    const Draw& draw = m.picture.draws[d];
    if (in(draw.region) && std::all_of(draw.clips.begin(), draw.clips.end(), in)) covering.push_back(d);
  }
  return covering.empty() ? Rgba{} : mixer(covering, x, y, false);
}

bool Overlay::nothing(int x, int y) const {
  const Impl::Run* run = impl_->run(x, y);
  return run == nullptr || run->draws.empty();
}

}  // namespace palladion::reference
