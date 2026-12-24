#include "palladion/reference/overlay.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <map>
#include <functional>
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

// Whether any edge of the regions may run in a box. Level ones are not in the lists: one that crosses the box shows in how
// the region winds along the box's left side.
bool crossed(const std::vector<std::vector<Edge>>& regions, P2 low, P2 high) {
  Carry left;
  for (const auto& edges : regions) {
    left.steps.clear();
    for (const Edge& e : edges) {
      if (e.yb <= low.y || e.ya >= high.y || std::min(e.xa, e.xb) >= high.x) continue;
      if (std::max(e.xa, e.xb) > low.x) return true;
      left.add(std::max(e.ya, low.y), std::min(e.yb, high.y), e.dir);
    }
    left.settle();
    for (const auto& [y, by] : left.steps)
      if (y > low.y && y < high.y) return true;
  }
  return false;
}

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
constexpr double kMostPeriods = 12;  // of stripes in a pixel; with more its error is not known

// The trapezoid is cut where the two rules differ most, until what they differ by adds up to the
// level's tolerance. Where no cutting resolves a paint (stripes without end about a radial gradient's
// focus) the count of parts ends it, and the difference between levels says what is left.
// `periods`: of the finest detail to the pixel's side; `points`: the fewer of the first two rules' along a side.
template <class F>
Rgba integral(const Trapezoid& whole, int level, F&& f, double periods, int points) {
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
  const double enough = integral_tolerance(level);
  std::vector<Part> parts;
  double off = 0;
  // Few points can agree on a stripe that they all miss: parts of a fifth of a period, before anything is compared.
  const auto parts_of = [&](double length) { return std::max(1, int(std::ceil(5 * std::min(periods, kMostPeriods) * std::min(length, 1.0)))); };
  const int across = parts_of(std::max(whole.r0 - whole.l0, whole.r1 - whole.l1));
  const int down = parts_of(whole.y1 - whole.y0 + std::max(std::fabs(whole.l1 - whole.l0), std::fabs(whole.r1 - whole.r0)));
  if (across > 1 || down > 1) {
    const auto side = [&](double u, double v) {
      const double l = whole.l0 + v * (whole.l1 - whole.l0), r = whole.r0 + v * (whole.r1 - whole.r0);
      return l + u * (r - l);
    };
    for (int b = 0; b < down; ++b)
      for (int a = 0; a < across; ++a) {
        const double v0 = double(b) / down, v1 = double(b + 1) / down, u0 = double(a) / across, u1 = double(a + 1) / across;
        const double h = whole.y1 - whole.y0;
        parts.push_back(part({whole.y0 + v0 * h, whole.y0 + v1 * h, side(u0, v0), side(u0, v1), side(u1, v0), side(u1, v1)}, 2));
        off += parts.back().off;
      }
    std::make_heap(parts.begin(), parts.end());
  } else {
    parts.push_back(part(whole, points));
    off = parts.front().off;
    if (off <= enough) return parts.front().value;
  }
  const std::size_t most = parts.size() + (std::size_t(250) << std::min(level, 5));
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

// A picture made ready to be drawn: its shaders, and its outlines at each level, in its own coordinates.
struct Ready {
  Picture picture;
  std::vector<mix::Shader> shaders;
  std::vector<std::vector<std::uint32_t>> draws_of;  // by region: the draws it is the shape of
  explicit Ready(Picture p) : picture(std::move(p)) {
    shaders.reserve(picture.draws.size());
    draws_of.resize(picture.regions.size());
    for (std::uint32_t d = 0; d < picture.draws.size(); ++d) {
      shaders.emplace_back(picture.draws[d]);
      draws_of[picture.draws[d].region].push_back(d);
    }
  }
};

double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
// Premultiplied encoded colour as premultiplied light, and back.
Rgba as_light(const Rgba& c) {
  if (c.a <= 0 && c.r <= 0 && c.g <= 0 && c.b <= 0) return {};
  if (std::max({c.r, c.g, c.b}) > c.a + 1e-5) throw Refused("a blur in linear light over light that Plus laid without alpha");
  if (!(c.a > 0)) return {};  // what a blur's cubic leaves about nothing
  const auto one = [&](double v) { return c.a * decoded(std::clamp(v / c.a, 0.0, 1.0)); };
  return {one(c.r), one(c.g), one(c.b), c.a};
}
Rgba from_light(const Rgba& c) {
  if (!(c.a > 0)) return {};
  const auto one = [&](double v) { return c.a * encoded(std::clamp(v / c.a, 0.0, 1.0)); };
  return {one(c.r), one(c.g), one(c.b), c.a};
}

}  // namespace

// Draws a window of a picture: `width` by `height` cells of `cell`, the first at `corner`.
struct Overlay::Impl {
  std::shared_ptr<const Ready> ready;
  const Picture& picture;
  const std::vector<mix::Shader>& shaders;
  const std::vector<std::vector<std::uint32_t>>& draws_of;
  OverlayOptions options;
  int width, height;
  P2 corner{0, 0}, cell_size{1, 1};
  bool light = false;  // the means are of light
  bool pixels = true;  // the cells are the picture's own pixels
  struct Level {
    std::vector<Outline> outlines;  // by region, in cells
  };
  mutable std::mutex mutex;
  mutable std::map<int, std::unique_ptr<Level>> levels;

  Impl(std::shared_ptr<const Ready> r, OverlayOptions o)
      : ready(std::move(r)), picture(ready->picture), shaders(ready->shaders), draws_of(ready->draws_of), options(o),
        width(picture.width), height(picture.height) {}
  P2 place(double x, double y) const { return {corner.x + x * cell_size.x, corner.y + y * cell_size.y}; }

  const Level& level(int k) const {
    std::scoped_lock lock(mutex);
    auto& at = levels[k];
    if (!at) {
      auto made = std::make_unique<Level>();
      made->outlines.resize(picture.regions.size());
      parallel_for(int(picture.regions.size()), options.threads, [&](int r) {
        Outline& o = made->outlines[std::size_t(r)];
        o.edges = outline::edges(picture.regions[std::size_t(r)], chord_tolerance(k), {{-1.0, -1.0, width + 1.0, height + 1.0}});
        o.index(height);
      });
      at = std::move(made);
    }
    return *at;
  }

  struct Work {  // of one row
    explicit Work(const Impl& i) : mixer(i.picture, i.shaders, i.pixels) {}
    mix::Mixer mixer;
    std::vector<ColumnCut> cuts;
    std::vector<Carry> carries;
    std::vector<Cut> cell;
    std::vector<double> ys, crossings;
    std::vector<std::uint32_t> candidates, covering;
    std::map<std::uint32_t, int> wind;
    std::vector<std::pair<std::uint32_t, double>> detail;  // the draws whose paint has detail that no seams name: its periods
    bool unresolved = false;  // a pixel had detail too fine to be sure of
    std::vector<mix::Shader::Line> lines;
    std::vector<mix::Shader::Circle> circles;
  };

  // The cells of a blurred picture are many to a sigma, and their Gaussian mean is what counts.
  int points(int level) const { return pixels ? std::min(2 + level, 5) : 1; }

  bool filled(std::uint32_t region, int wind) const {
    const Region& r = picture.regions[region];
    return r.even_odd && !r.stroke ? wind % 2 != 0 : wind != 0;
  }

  // Every edge of row j, cut at the pixels' sides; column -1 for what lies left of the frame.
  void cut_row(const Level& at, int j, std::vector<ColumnCut>& out) const {
    out.clear();
    const double top = j, bottom = j + 1, width = this->width;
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
    w.detail.clear();
    for (std::uint32_t d : w.candidates) {
      const mix::Shader& shader = shaders[d];
      if (pixels && shader.by_pixel()) {
        if (!shader.known()) w.detail.emplace_back(d, INFINITY);
        continue;
      }
      w.circles.clear();
      if (const double periods = shader.seams(place(i, j), place(i + 1, j + 1), w.lines, w.circles); periods > 0)
        w.detail.emplace_back(d, periods);
      for (const auto& c : w.circles) {
        // The circle in the frame is an ellipse c + cos u + sin v; chords of it, where they meet the pixel.
        const auto cells = [&](P2 g) {
          const P2 q = shader.to_pixels(g) - corner;
          return P2{q.x / cell_size.x, q.y / cell_size.y};
        };
        const P2 o = cells(c.centre);
        const P2 u = cells({c.centre.x + c.radius, c.centre.y}) - o;
        const P2 v = cells({c.centre.x, c.centre.y + c.radius}) - o;
        arcs(w, i, j, o, u, v, 0, 2 * 3.14159265358979323846, chord_tolerance(level), 0);
      }
    }
    for (const auto& in : w.lines) {
      const mix::Shader::Line l{in.a * cell_size.x, in.b * cell_size.y, in.c - in.a * corner.x - in.b * corner.y};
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

  // The integral over a trapezoid that the same draws cover, where some are images of squares: over each part of it that
  // is in one square of each.
  template <class Mix>
  Rgba by_squares(Work& w, const Trapezoid& t, int level, Mix&& mix, double periods) const {
    std::vector<mix::Shader::Lines> lines;
    bool flat = true;  // each of the draws has one colour in a part
    for (std::uint32_t d : w.covering) {
      if (shaders[d].squares())
        for (const auto& l : shaders[d].between_squares())  // in cells
          lines.push_back({l.a * cell_size.x, l.b * cell_size.y, l.c + l.a * corner.x + l.b * corner.y, l.first, l.last});
      else
        flat = flat && (shaders[d].constant() || (pixels && shaders[d].by_pixel()));
    }
    Rgba sum;
    const auto whole = [&](const std::vector<P2>& q) {
      // About its first corner, for the digits.
      double area = 0;
      P2 middle{0, 0};
      for (std::size_t k = 1; k + 1 < q.size(); ++k) {
        const P2 u = q[k] - q[0], v = q[k + 1] - q[0];
        const double part = 0.5 * cross(u, v);
        area += part;
        middle = middle + (part / 3) * (u + v);
      }
      if (area == 0) return;
      if (flat) {
        const P2 c = q[0] + (1 / area) * middle;
        sum = sum + std::fabs(area) * mix(c.x, c.y);
        return;
      }
      std::vector<double> ys;
      for (P2 p : q) ys.push_back(p.y);
      std::sort(ys.begin(), ys.end());
      for (std::size_t k = 0; k + 1 < ys.size(); ++k) {
        if (!(ys[k] < ys[k + 1])) continue;
        double side[2][2] = {{INFINITY, INFINITY}, {-INFINITY, -INFINITY}};
        for (std::size_t e = 0; e < q.size(); ++e) {
          P2 a = q[e], b = q[(e + 1) % q.size()];
          if (a.y > b.y) std::swap(a, b);
          if (!(a.y <= ys[k] && b.y >= ys[k + 1])) continue;
          for (std::size_t end = 0; end < 2; ++end) {
            const double y = ys[k + end], x = y == a.y ? a.x : y == b.y ? b.x : a.x + (y - a.y) * ((b.x - a.x) / (b.y - a.y));
            side[0][end] = std::min(side[0][end], x);
            side[1][end] = std::max(side[1][end], x);
          }
        }
        const Trapezoid part{ys[k], ys[k + 1], side[0][0], side[0][1], side[1][0], side[1][1]};
        if (part.area() > 0) sum = sum + integral(part, level, mix, periods, points(level));
      }
    };
    const std::function<void(std::vector<P2>, std::size_t)> cut = [&](std::vector<P2> q, std::size_t n) {
      if (n == lines.size()) return whole(q);
      const auto& l = lines[n];
      const auto value = [&](P2 p) { return l.a * p.x + l.b * p.y + l.c; };
      double lo = INFINITY, hi = -INFINITY;
      for (P2 p : q) lo = std::min(lo, value(p)), hi = std::max(hi, value(p));
      for (double k = std::max(std::floor(lo) + 1, l.first); k < std::min(hi, l.last + 0.5); ++k) {
        std::vector<P2> below, above;
        for (std::size_t e = 0; e < q.size(); ++e) {
          const P2 a = q[e], b = q[(e + 1) % q.size()];
          const double va = value(a) - k, vb = value(b) - k;
          if (va <= 0) below.push_back(a);
          if (va >= 0) above.push_back(a);
          if (va * vb < 0) {
            const P2 on = a + (va / (va - vb)) * (b - a);
            below.push_back(on);
            above.push_back(on);
          }
        }
        if (below.size() > 2) cut(std::move(below), n + 1);
        q = std::move(above);
        if (q.size() < 3) return;
      }
      cut(std::move(q), n + 1);
    };
    cut({{t.l0, t.y0}, {t.r0, t.y0}, {t.r1, t.y1}, {t.l1, t.y1}}, 0);
    return sum;
  }

  // The mean over pixel (i, j) from the cuts in w.cell.
  Rgba pixel(Work& w, int i, int j, int level, bool ground) const {
    w.unresolved = false;
    const double left = i, right = i + 1;
    const auto mix = [&](double x, double y) {
      const P2 p = place(x, y);
      const Rgba v = w.mixer(w.covering, p.x, p.y, ground, level);
      return light ? as_light(v) : v;
    };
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
            double periods = 0;
            for (const auto& [d, n] : w.detail)
              if (std::binary_search(w.covering.begin(), w.covering.end(), d)) periods = std::max(periods, n);
            const bool known = periods <= kMostPeriods;
            if (!known) w.unresolved = true, periods = 2;  // its value need not take long
            const bool squares = known && std::any_of(w.covering.begin(), w.covering.end(), [&](std::uint32_t d) { return shaders[d].squares(); });
            sum = sum + (constant(w.covering) ? t.area() * mix(0, 0)
                         : squares            ? by_squares(w, t, level, mix, periods)
                                              : integral(t, level, mix, periods, points(level)));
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
    for (int i = 0; i < width; ++i) {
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

  void row(Work& w, int k, int j, bool ground, const std::uint8_t* wanted, Rgba* out,
           const std::function<void(int)>& unsure = {}) const {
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
          w.detail.clear();
          if (!plain) {
            std::erase_if(w.candidates, [&](std::uint32_t d) { return shaders[d].nothing(place(i, j), place(i + 1, j + 1)); });
            add_seams(w, i, j, k);
          }
          out[i] = flat = pixel(w, i, j, k, ground);
          if (w.unresolved && unsure) unsure(i);
          plain = plain && !edges;
        });
  }

  // For points: each row as runs of pixels covered alike, and pixels with edges.
  struct Run {
    int first = 0;                         // it goes on to the next one's
    std::vector<std::uint32_t> draws;      // that cover all of it; of a pixel with edges, that may cover a point
    std::vector<Cut> cell;                 // of a pixel with edges, or with a level edge along the whole run
  };
  mutable std::once_flag indexed;
  mutable std::vector<std::vector<Run>> rows;
  const std::vector<Run>& runs(int j) const {
    std::call_once(indexed, [&] {
      level(1);
      std::vector<std::vector<Run>> made(static_cast<std::size_t>(height));
      parallel_for(height, options.threads, [&](int y) {
        Work w(*this);
        auto& out = made[std::size_t(y)];
        walk(w, 1, y, nullptr, [](int) { return true; }, [&](int i, bool edges) {
          // One draw covers all of the pixel, and of those after it, only where every region winds alike all down its side.
          const bool whole = std::all_of(w.cell.begin(), w.cell.end(), [&](const Cut& c) { return c.y0 == y && c.y1 == y + 1; });
          if (edges || !whole) {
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
    if (i < 0 || j < 0 || i >= width || j >= height) return nullptr;
    const auto& r = runs(j);
    return &*std::prev(std::upper_bound(r.begin(), r.end(), i, [](int v, const Run& q) { return v < q.first; }));
  }
};

Overlay::Overlay(Picture picture, OverlayOptions options)
    : impl_(std::make_unique<Impl>(std::make_shared<const Ready>(std::move(picture)), options)) {}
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
  std::vector<std::uint8_t> wanted(pixels, 1), unsure(pixels, 0);
  if (only != nullptr) std::copy_n(only, pixels, wanted.begin());
  const auto pass = [&](int k, bool all, auto&& take) {
    m.level(k);
    parallel_for(height, m.options.threads, [&](int j) {
      const std::size_t at = std::size_t(j) * std::size_t(width);
      const std::uint8_t* want = wanted.data() + at;
      if (!all && std::none_of(want, want + width, [](std::uint8_t v) { return v != 0; })) return;
      Impl::Work w(m);
      std::vector<Rgba> line(static_cast<std::size_t>(width));
      m.row(w, k, j, ground, all ? nullptr : want, line.data(), [&](int i) { unsure[at + std::size_t(i)] = 1; });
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
      const float* e = &out.error[p * 4];
      const bool fine = std::all_of(e, e + 4, [&](float v) { return double(v) <= m.options.tolerance_codes; });  // no NaN is
      wanted[p] = !fine && unsure[p] == 0 && (only == nullptr || only[p] != 0);
      more |= wanted[p] != 0;
    }
    if (!more) break;
    if (k > 1) {  // a level is large; the two that `at` and a next draw want first stay
      std::scoped_lock lock(m.mutex);
      m.levels.erase(k);
    }
  }
  for (std::size_t p = 0; p < pixels; ++p) {
    if (unsure[p] != 0) std::fill_n(&out.error[p * 4], 4, 255.0F);
    for (std::size_t q = 0; q < 4; ++q)
      if (std::isnan(out.error[p * 4 + q])) out.error[p * 4 + q] = 255;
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
  mix::Mixer mixer(m.picture, m.shaders, true);
  if (run.cell.empty()) return mixer(run.draws, x, y, false, 1);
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
  return covering.empty() ? Rgba{} : mixer(covering, x, y, false, 1);
}

bool Overlay::nothing(int x, int y) const {
  const Impl::Run* run = impl_->run(x, y);
  return run == nullptr || run->draws.empty();
}

// ---- a picture spread by a Gaussian ----------------------------------------------------------------------
namespace soft {
namespace {

constexpr int kTile = 128;            // cells along a side of a tile; a spread one has one or two more for the cubic
constexpr int kSide = kTile + 3;
constexpr double kReach = 5;          // sigmas; past them lies 6e-7 of the Gaussian, which the rest makes up for
constexpr std::size_t kKept = 3000;   // tiles of each kind; one is half a megabyte

struct Tile {
  std::once_flag once;
  std::vector<Rgba> v;  // a square; empty where all are `same`
  Rgba same;
  std::atomic<std::uint64_t> used = 0;
};
// Tiles by level and place, the oldest half dropped when there are too many.
struct Tiles {
  std::mutex mutex;
  std::map<std::array<std::int64_t, 3>, std::shared_ptr<Tile>> held;
  std::uint64_t clock = 0;
  template <class Make>
  std::shared_ptr<Tile> get(const std::array<std::int64_t, 3>& key, Make&& make) {
    std::shared_ptr<Tile> t;
    {
      std::scoped_lock lock(mutex);
      auto& at = held[key];
      if (!at) at = std::make_shared<Tile>();
      t = at;
      t->used = ++clock;
      if (held.size() > kKept) {
        std::vector<std::uint64_t> ages;
        for (const auto& [k, v] : held) ages.push_back(v->used);
        std::nth_element(ages.begin(), ages.begin() + std::ptrdiff_t(ages.size() / 2), ages.end());
        const std::uint64_t old = ages[ages.size() / 2];
        std::erase_if(held, [&](const auto& e) { return e.second->used < old; });
      }
    }
    std::call_once(t->once, [&] { make(*t); });
    return t;
  }
};

}  // namespace

struct Field::Impl {
  std::shared_ptr<const Ready> ready;
  std::array<double, 2> sigma;
  bool light;
  bool plain;            // each of the source's draws has one colour
  std::uint64_t serial;  // no two fields share one
  struct Edges {
    std::once_flag once;
    std::vector<std::vector<Edge>> of;  // by region, in the source's coordinates
  };
  mutable std::array<Edges, 9> edges;
  mutable std::once_flag bounded;
  mutable P2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};  // all edges'
  mutable Tiles drawn, spread;  // the source's cells, and what the Gaussian makes of them

  static int cells(int level) { return 8 << level; }  // a sigma
  // One of so many cells, along x and y, is worked out: at an eighth of a sigma apart, less from level 2 on, the cubic
  // between them is off by 0.002 codes at most, which no level tells.
  static int stride(int level) { return 1 << ((level + 1) / 2); }

  // The source's edges at a level.
  const std::vector<std::vector<Edge>>& edges_at(int level) const {
    Edges& e = edges[std::size_t(level)];
    std::call_once(e.once, [&] {
      e.of.resize(ready->picture.regions.size());
      const double near = 2e-4 * std::pow(0.25, level) * std::min(sigma[0], sigma[1]);
      for (std::size_t r = 0; r < e.of.size(); ++r) e.of[r] = outline::edges(ready->picture.regions[r], near, std::nullopt);
    });
    return e.of;
  }

  // The source on `side` by `side` cells of a level, the first of them (cx, cy), by exact area.
  void draw(Tile& tile, int level, std::int64_t cx, std::int64_t cy, int side) const {
    const auto& source = edges_at(level);
    OverlayOptions options;
    options.threads = 1;
    Overlay::Impl window(ready, options);
    window.width = window.height = side;
    window.cell_size = {sigma[0] / cells(level), sigma[1] / cells(level)};
    window.corner = {double(cx) * window.cell_size.x, double(cy) * window.cell_size.y};
    window.light = light;
    window.pixels = false;
    auto made = std::make_unique<Overlay::Impl::Level>();
    made->outlines.resize(source.size());
    for (std::size_t r = 0; r < source.size(); ++r) {
      for (Edge q : source[r]) {
        q.xa = (q.xa - window.corner.x) / window.cell_size.x;
        q.xb = (q.xb - window.corner.x) / window.cell_size.x;
        q.ya = (q.ya - window.corner.y) / window.cell_size.y;
        q.yb = (q.yb - window.corner.y) / window.cell_size.y;
        if (q.yb <= 0 || q.ya >= side || std::min(q.xa, q.xb) >= side || !(q.ya < q.yb)) continue;
        made->outlines[r].edges.push_back(q);
      }
      made->outlines[r].index(side);
    }
    window.levels[level] = std::move(made);
    const auto unsure = [](int) { throw Refused("stripes or a blur too fine to be sure of, in a blurred picture"); };
    Overlay::Impl::Work work(window);
    if (plain && !crossed(source, window.corner, window.place(side, side))) {  // all of it is alike
      window.width = 1;
      window.row(work, level, 0, false, nullptr, &tile.same);
      return;
    }
    tile.v.resize(std::size_t(side) * std::size_t(side));
    for (int j = 0; j < side; ++j) window.row(work, level, j, false, nullptr, &tile.v[std::size_t(j) * std::size_t(side)], unsure);
    if (std::all_of(tile.v.begin(), tile.v.end(), [&](const Rgba& c) { return c == tile.v.front(); })) {
      tile.same = tile.v.front();
      tile.v = {};
    }
  }

  // The tile whose first value is of the cell before its first, spread.
  void make(Tile& tile, int level, std::int64_t tx, std::int64_t ty) const {
    const int per = cells(level), reach = int(std::ceil(kReach * per)), step = stride(level);
    const int side = (kSide - 1) * step + 1 + 2 * reach;
    // The drawn tiles that its cells and those within reach of them lie in.
    const int around = (reach + step + kTile - 1) / kTile, first = around * kTile - step - reach, n = (first + side - 1) / kTile + 1;
    const std::int64_t cx = (tx * step - around) * kTile, cy = (ty * step - around) * kTile;  // the first of those tiles' cells
    if (const P2 cell{sigma[0] / per, sigma[1] / per}, low{double(cx + first) * cell.x, double(cy + first) * cell.y};
        plain && !crossed(edges_at(level), low, low + P2{side * cell.x, side * cell.y})) {
      draw(tile, level, cx + first, cy + first, 1);  // all of it is alike
      return;
    }
    std::vector<std::shared_ptr<Tile>> source;
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x) {
        const std::array<std::int64_t, 3> key{level, tx * step - around + x, ty * step - around + y};
        source.push_back(drawn.get(key, [&](Tile& t) { draw(t, level, key[1] * kTile, key[2] * kTile, kTile); }));
      }
    if (std::all_of(source.begin(), source.end(), [&](const auto& t) { return t->v.empty() && t->same == source.front()->same; })) {
      tile.same = source.front()->same;
      return;
    }

    std::vector<double> weight(std::size_t(2 * reach + 1));
    double sum = 0;
    for (int k = -reach; k <= reach; ++k) {
      const double a = (k - 0.5) / per / std::sqrt(2.0), b = (k + 0.5) / per / std::sqrt(2.0);
      sum += weight[std::size_t(k + reach)] = 0.5 * (std::erf(b) - std::erf(a));
    }
    for (double& w : weight) w /= sum;

    // Row by row: along x into kSide columns, and each row's share into the rows it reaches.
    std::vector<Rgba> line(static_cast<std::size_t>(side)), across(kSide);
    tile.v.resize(std::size_t(kSide) * kSide);
    for (int j = 0; j < side; ++j) {
      const int row = (first + j) / kTile, in_row = (first + j) % kTile;
      for (int i = 0; i < side; ++i) {
        const Tile& t = *source[std::size_t(row * n + (first + i) / kTile)];
        line[std::size_t(i)] = t.v.empty() ? t.same : t.v[std::size_t(in_row * kTile + (first + i) % kTile)];
      }
      if (std::all_of(line.begin(), line.end(), [](const Rgba& v) { return v == Rgba{}; })) continue;
      for (int i = 0; i < kSide; ++i) {
        Rgba v;
        for (int k = 0; k <= 2 * reach; ++k) {
          const double w = weight[std::size_t(k)];
          const Rgba& c = line[std::size_t(i * step + k)];
          v.r += w * c.r;
          v.g += w * c.g;
          v.b += w * c.b;
          v.a += w * c.a;
        }
        across[std::size_t(i)] = v;
      }
      for (int y = std::max(0, (j - 2 * reach + step - 1) / step); y <= std::min(kSide - 1, j / step); ++y) {
        const double w = weight[std::size_t(j - y * step)];
        for (int i = 0; i < kSide; ++i) {
          Rgba& o = tile.v[std::size_t(y) * kSide + std::size_t(i)];
          o = o + w * across[std::size_t(i)];
        }
      }
    }
  }

  std::shared_ptr<Tile> tile(int level, std::int64_t tx, std::int64_t ty) const {
    // The last few that this thread read.
    struct Last {
      std::uint64_t serial = 0;
      std::array<std::int64_t, 3> key{};
      std::shared_ptr<Tile> tile;
    };
    thread_local std::array<Last, 4> last;
    const std::array<std::int64_t, 3> key{level, tx, ty};
    Last& mine = last[std::size_t((tx & 1) + 2 * (ty & 1))];
    if (mine.serial == serial && mine.key == key) return mine.tile;
    auto t = spread.get(key, [&](Tile& made) { make(made, level, tx, ty); });
    mine = {serial, key, t};
    return t;
  }
};

Field::Field(std::shared_ptr<const Picture> source, std::array<double, 2> sigma, bool light) : impl_(std::make_unique<Impl>()) {
  static std::atomic<std::uint64_t> serial{0};
  impl_->ready = std::make_shared<const Ready>(*source);
  impl_->sigma = sigma;
  impl_->light = light;
  impl_->plain = std::all_of(impl_->ready->shaders.begin(), impl_->ready->shaders.end(), [](const mix::Shader& s) { return s.constant(); });
  impl_->serial = ++serial;
}
Field::~Field() = default;

double Field::sigmas(P2 low, P2 high) const {
  const auto& s = impl_->sigma;
  const double most = std::max((high.x - low.x) / s[0], (high.y - low.y) / s[1]);
  if (!(most > 2) || !impl_->plain) return most;
  // Farther than this from every edge the blurred picture is as its source.
  const P2 reach{(kReach + 1) * s[0], (kReach + 1) * s[1]};
  return crossed(impl_->edges_at(0), low - reach, high + reach) ? most : 0;
}

bool Field::reaches(P2 low, P2 high) const {
  const Impl& m = *impl_;
  std::call_once(m.bounded, [&] {
    for (const auto& region : m.edges_at(0))
      for (const Edge& e : region) {
        m.low = {std::min({m.low.x, e.xa, e.xb}), std::min(m.low.y, e.ya)};
        m.high = {std::max({m.high.x, e.xa, e.xb}), std::max(m.high.y, e.yb)};
      }
  });
  // A cell or two more for the cubic and for the chords.
  const P2 reach{(kReach + 1) * m.sigma[0], (kReach + 1) * m.sigma[1]};
  return high.x > m.low.x - reach.x && low.x < m.high.x + reach.x && high.y > m.low.y - reach.y && low.y < m.high.y + reach.y;
}

Rgba Field::at(P2 p, int level) const {
  const Impl& m = *impl_;
  level = std::min(level, 8);
  const int per = Impl::cells(level), step = Impl::stride(level);
  // From the centre of cell 0, in units of the cells that are worked out.
  const double u = (p.x / m.sigma[0] * per - 0.5) / step, v = (p.y / m.sigma[1] * per - 0.5) / step;
  if (!(std::fabs(u) < 1e15 && std::fabs(v) < 1e15)) return {};
  const std::int64_t i = std::int64_t(std::floor(u)), j = std::int64_t(std::floor(v));
  const auto down = [](std::int64_t a) { return a >= 0 ? a / kTile : -((-a + kTile - 1) / kTile); };
  const std::int64_t tx = down(i), ty = down(j);
  const auto tile = m.tile(level, tx, ty);
  if (tile->v.empty()) return m.light ? from_light(tile->same) : tile->same;
  // Lagrange's cubic through cells -1, 0, 1 and 2.
  const auto cubic = [](double t) {
    return std::array<double, 4>{-t * (t - 1) * (t - 2) / 6, (t + 1) * (t - 1) * (t - 2) / 2, -(t + 1) * t * (t - 2) / 2,
                                 (t + 1) * t * (t - 1) / 6};
  };
  const auto wx = cubic(u - double(i)), wy = cubic(v - double(j));
  const std::size_t x0 = std::size_t(i - tx * kTile), y0 = std::size_t(j - ty * kTile);
  Rgba sum;
  for (std::size_t b = 0; b < 4; ++b)
    for (std::size_t a = 0; a < 4; ++a) sum = sum + (wx[a] * wy[b]) * tile->v[(y0 + b) * kSide + x0 + a];
  return m.light ? from_light(sum) : sum;
}

}  // namespace soft

}  // namespace palladion::reference
