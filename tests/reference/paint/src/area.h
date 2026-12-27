// A window of a picture by exact area: what the frame's pixels, a blurred picture's cells and a layer's are drawn with
// (overlay.h says how). Of the renderer's own files alone.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <span>
#include <thread>
#include <vector>

#include "homography.h"
#include "mix.h"
#include "outline.h"
#include "palladion/reference/overlay.h"

namespace palladion::reference::area {

using outline::Edge;
// What a level is: the chords' distance from their curves, and what an integral may be off by, of 1.
inline double chord_tolerance(int level) { return 0.002 * std::pow(0.25, level); }
inline double integral_tolerance(int level) { return 1e-4 * std::pow(0.25, level); }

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

// The same for the rows of a picture, some that lie together at a time: what they share is worked out once, and threads on
// neighbouring rows would wait for one another.
template <class F>
void parallel_for_rows(int n, int threads, F&& fn) {
  constexpr int together = 24;
  parallel_for((n + together - 1) / together, threads, [&](int c) {
    for (int j = c * together; j < std::min(n, (c + 1) * together); ++j) fn(j);
  });
}

inline double x_at(const Edge& e, double y) {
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

inline constexpr std::uint32_t kSeam = 0xFFFFFFFFu;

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
inline bool crossed(const std::vector<std::vector<Edge>>& regions, P2 low, P2 high) {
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
inline Rule gauss(int n) {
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
inline const Rule& rule(int n) {
  static const std::array<Rule, 7> rules{gauss(1), gauss(1), gauss(2), gauss(3), gauss(4), gauss(5), gauss(6)};
  return rules[std::size_t(n)];
}

inline Rgba operator+(const Rgba& a, const Rgba& b) { return {a.r + b.r, a.g + b.g, a.b + b.b, a.a + b.a}; }
inline Rgba operator*(double k, const Rgba& a) { return {k * a.r, k * a.g, k * a.b, k * a.a}; }
inline double apart(const Rgba& a, const Rgba& b) {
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
// The least and the most of what was met.
struct Span {
  std::array<double, 4> least{INFINITY, INFINITY, INFINITY, INFINITY}, most{-INFINITY, -INFINITY, -INFINITY, -INFINITY};
  void take(const Rgba& c) {
    const std::array<double, 4> v{c.r, c.g, c.b, c.a};
    for (std::size_t q = 0; q < 4; ++q) least[q] = std::min(least[q], v[q]), most[q] = std::max(most[q], v[q]);
  }
  double outside(const Rgba& c) const {
    const std::array<double, 4> v{c.r, c.g, c.b, c.a};
    double out = 0;
    for (std::size_t q = 0; q < 4; ++q) out = std::max({out, least[q] - v[q], v[q] - most[q]});
    return out;
  }
};
// Boole's rule and Simpson's on the same 5 by 5 places, which reach the sides: a jump that runs along beside one, inside or
// just past it, parts the two, where points inside alone would all lie on one side of it.
template <class F>
std::pair<Rgba, Rgba> closed_rules(const Trapezoid& t, F&& f, Span& met) {
  constexpr std::array<double, 5> boole{7 / 90.0, 32 / 90.0, 12 / 90.0, 32 / 90.0, 7 / 90.0}, simpson{1 / 6.0, 0, 4 / 6.0, 0, 1 / 6.0};
  Rgba fine, less;
  const double h = t.y1 - t.y0;
  for (std::size_t i = 0; i < 5; ++i) {
    const double v = double(i) / 4, l = t.l0 + v * (t.l1 - t.l0), w = t.r0 + v * (t.r1 - t.r0) - l;
    for (std::size_t k = 0; k < 5; ++k) {
      const Rgba c = f(l + double(k) / 4 * w, t.y0 + v * h);
      met.take(c);
      fine = fine + (h * w * boole[i] * boole[k]) * c;
      if (i % 2 == 0 && k % 2 == 0) less = less + (h * w * simpson[i] * simpson[k]) * c;
    }
  }
  return {fine, less};
}
inline constexpr double kMostPeriods = 12;  // of stripes in a pixel; with more its error is not known

// The trapezoid is cut where the two rules differ most, until what they differ by adds up to the
// level's tolerance. Where no cutting resolves a paint (stripes without end about a radial gradient's
// focus) the count of parts ends it, and the difference between levels says what is left.
// `periods`: of the finest detail to the pixel's side; `points`: the fewer of the first two rules' along a side; `least`: in
// how many parts each side is looked at whatever its length; `more`: how many it may be cut into, at level 0; `closed`: by the
// closed rules.
template <class F>
Rgba integral(const Trapezoid& whole, int level, F&& f, double periods, int points, double part_of, int least = 1, std::size_t more = 250, bool closed = false) {
  struct Part {
    double off;
    Trapezoid t;
    Rgba value;
    bool operator<(const Part& o) const { return off < o.off; }
  };
  std::vector<Part> parts;
  bool cutting = false;
  std::uint64_t probed = std::uint64_t(level) * 1009;
  // Once the whole has been cut there is a jump or a bend in it, for which few points do as well as many.
  const auto part = [&](const Trapezoid& t, int n) {
    if (closed) {
      Span met;
      const auto [fine, less] = closed_rules(t, f, met);
      double off = apart(fine, less);
      // Code may have a stripe that both rules miss: places off their grid (Roberts' sequence) that show what they didn't meet part it again.
      const int probes = cutting ? 4 : 12;
      for (int k = 0; k < probes; ++k) {
        const double at = double(++probed), u = at * 0.7548776662466927 + 0.31, v = at * 0.5698402909980532 + 0.17, fu = u - std::floor(u), fv = v - std::floor(v);
        const double l = t.l0 + fv * (t.l1 - t.l0), r = t.r0 + fv * (t.r1 - t.r0);
        off = std::max(off, t.area() * met.outside(f(l + fu * (r - l), t.y0 + fv * (t.y1 - t.y0))));
      }
      return Part{off, t, fine};
    }
    const Rgba fine = by_rule(t, rule(n + 1), f);
    return Part{apart(fine, by_rule(t, rule(n), f)), t, fine};
  };
  const double enough = part_of * integral_tolerance(level);
  double off = 0;
  // Few points can agree on a stripe that they all miss: parts of a fifth of a period, before anything is compared.
  const auto parts_of = [&](double length) { return std::max(least, int(std::ceil(5 * std::min(periods, kMostPeriods) * std::min(length, 1.0)))); };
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
    // Curves that crowd a pixel leave slivers by the thousand, each of them small.
    parts.push_back(part(whole, whole.area() < 0.01 ? 1 : points));
    off = parts.front().off;
    if (off <= enough) return parts.front().value;
  }
  const std::size_t most = parts.size() + (more << std::min(level, 5));
  cutting = true;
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
  // Of several pictures that lie on one another: those, from the back. `picture` then has their regions and draws one after
  // another, for their outlines and paints alone; of each draw and region here is whose it is, of each picture its first draw.
  std::vector<std::shared_ptr<const Ready>> pieces;
  std::vector<std::uint32_t> of_draw, of_region, first;
  std::vector<mix::Shader> shaders;
  std::vector<std::vector<std::uint32_t>> draws_of;  // by region: the draws it is the shape of
  struct Tilt {
    Nine to{}, back{};
    double large = 1;                           // how much larger than it is what is shown of it
    std::function<void(std::vector<P2>&)> lay;  // a polygon on the picture
  };
  std::vector<Tilt> tilts;  // of `picture`
  /// `like`: of the same draws elsewhere, whose blurred pictures it takes over.
  /// `near`: how far the chords of a soft edge may lie from its curves at level 0, in the picture's coordinates.
  explicit Ready(Picture p, double near, const Ready* like = nullptr) : picture(std::move(p)) {
    for (const Nine& to : picture.tilts) {
      const auto back = inverse(to);
      if (!back) throw Refused("a drawing that is seen from its edge");
      // Nor farther off the frame than this: past its horizon a drawing would go on for ever.
      constexpr double kFar = 1e6;
      std::array<Row, 4> sides;
      for (std::size_t k = 0; k < 4; ++k)
        for (std::size_t c = 0; c < 3; ++c) sides[k][c] = kFar * to[6 + c] + (k & 1 ? 1 : -1) * to[3 * (k >> 1) + c];
      tilts.push_back({to, *back, 1.5 * largest(*back, picture.width, picture.height), [to, sides](std::vector<P2>& q) {
        for (const Row& side : sides)
          if (!std::all_of(q.begin(), q.end(), [&](P2 p) { return reference::at(side, p) >= 0; })) cut(q, side);
        for (P2& p : q) p = on(to, p);
      }});
    }
    shaders.reserve(picture.draws.size());
    draws_of.resize(picture.regions.size());
    for (std::uint32_t d = 0; d < picture.draws.size(); ++d) {
      const Tilt* tilt = picture.draws[d].tilt < 0 ? nullptr : &tilts.at(std::size_t(picture.draws[d].tilt));
      shaders.emplace_back(picture.draws[d], tilt ? near / tilt->large : near, like ? &like->shaders[d] : nullptr, tilt ? &tilt->back : nullptr);
      draws_of[picture.draws[d].region].push_back(d);
    }
  }
  explicit Ready(std::vector<std::shared_ptr<const Ready>> from) : pieces(std::move(from)) {
    for (std::uint32_t n = 0; n < pieces.size(); ++n) {
      const Ready& p = *pieces[n];
      const auto regions = std::uint32_t(picture.regions.size()), draws = std::uint32_t(picture.draws.size());
      first.push_back(draws);
      const int tilted = int(tilts.size());  // of one that lies on the frame as it is
      tilts.insert(tilts.end(), p.tilts.begin(), p.tilts.end());
      picture.regions.insert(picture.regions.end(), p.picture.regions.begin(), p.picture.regions.end());
      of_region.resize(picture.regions.size(), n);
      for (std::size_t r = regions; tilted > 0 && r < picture.regions.size(); ++r)
        if (picture.regions[r].tilt >= 0) picture.regions[r].tilt += tilted;
      for (Draw d : p.picture.draws) {
        d.region += regions;
        for (std::uint32_t& c : d.clips) c += regions;
        if (d.tilt >= 0) d.tilt += tilted;
        picture.draws.push_back(std::move(d));
      }
      of_draw.resize(picture.draws.size(), n);
      shaders.insert(shaders.end(), p.shaders.begin(), p.shaders.end());
      for (std::vector<std::uint32_t> of : p.draws_of) {
        for (std::uint32_t& d : of) d += draws;
        draws_of.push_back(std::move(of));
      }
    }
  }
};

inline double decoded(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
inline double encoded(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
// What the means of cells are of: the colours, encoded; the linear light they stand for; or what a layer in the world
// gives (world.h), in whose picture there is light that Plus laid beyond its alpha, or none.
enum class Means : std::uint8_t { Encoded, Light, Layer, LayerWithPlus };

// Premultiplied encoded colour as premultiplied light, and back.
inline Rgba as_light(const Rgba& c) {
  if (c.a <= 0 && c.r <= 0 && c.g <= 0 && c.b <= 0) return {};
  if (std::max({c.r, c.g, c.b}) > c.a + 1e-5) throw Refused("a blur in linear light over colour beyond its alpha, which Plus or a brightness above 1 left");
  if (!(c.a > 0)) return {};  // what a blur's cubic leaves about nothing
  const auto one = [&](double v) { return c.a * decoded(std::clamp(v / c.a, 0.0, 1.0)); };
  return {one(c.r), one(c.g), one(c.b), c.a};
}
inline Rgba from_light(const Rgba& c) {
  if (!(c.a > 0)) return {};
  const auto one = [&](double v) { return c.a * encoded(std::clamp(v / c.a, 0.0, 1.0)); };
  return {one(c.r), one(c.g), one(c.b), c.a};
}

// A layer's: its colour may be above its alpha, which is a colour above white or, `plus`, light that was added.
inline Rgba layer_light(const Rgba& c, bool plus) {
  const auto one = [&](double v) {
    v = std::max(v, 0.0);
    const double i = plus ? std::min(v, c.a) : v, own = c.a > 0 ? c.a * decoded(i / c.a) : 0;
    return plus ? own + decoded(v) - decoded(i) : own;
  };
  return {one(c.r), one(c.g), one(c.b), c.a};
}
inline Rgba meant(const Rgba& c, Means means) {
  return means == Means::Encoded ? c : means == Means::Light ? as_light(c) : layer_light(c, means == Means::LayerWithPlus);
}

// Pictures that lie in one plane, from the back, whose cells lie on the frame. At each place each takes what is behind it to
// c + t b, channel by channel; a cell is the mean of what all of them do together.
struct Stack {
  struct Sheet {
    Nine back{}, forth{};  // from the frame to its coordinates, and from there to the frame
    std::function<void(std::vector<P2>&)> lay;  // a polygon of the picture's on the frame
    double large = 1;      // so many times as large there, at most
    double opacity = 1, brightness = 1;
    Blend blend = Blend::Normal;  // Normal, Plus or Multiply
    Means means = Means::Layer;
    std::array<double, 2> fades{0, 0};  // as Plane has them (world.h)
    bool pixels = false;                // it lies on the frame as it is, and is read by the pixels of that; of a window whose cells those are
    std::optional<Row> nearness;        // 1 / distance on the frame, by which it fades; nothing where that is asked for elsewhere
    double left(double nearness) const {  // of its opacity; in a cell whose middle lies past its horizon all that is drawn is far away
      if (!(nearness > 0)) return 1;
      const double z = 1 / nearness;
      return z <= fades[0] ? 0 : z >= fades[1] ? 1 : (z - fades[0]) / (fades[1] - fades[0]);
    }
  };
  std::vector<Sheet> sheets;  // by piece of their Ready
  /// What a sheet makes of what is behind it.
  struct Turn {
    std::array<double, 3> c{0, 0, 0}, t{1, 1, 1};
  };
  /// Of sheets that don't lie in one plane: the light at a place `q` of the cell about `middle`, both on the frame, where each
  /// does what `of` says of it, by piece. The same all over each part of a cell that `divides`, 0 on their lines, leave whole, as
  /// long as the sheets do the same there. In place of `through` and of the order of the pieces.
  std::function<Rgba(P2 middle, P2 q, const std::vector<Turn>& of)> by_ray;
  std::vector<Row> divides;
  /// Whether more changes in a cell than the sheets do and by those lines (null: nowhere).
  std::function<bool(P2 middle)> varies;
  /// Whether nothing comes of a cell in which no sheet lies (null: that isn't known).
  std::function<bool(P2 middle)> nothing;
  bool through = false;       // the three t are asked for, with 1 as alpha; or else c, and one less t, which is then one for all
  bool fades(P2 low, P2 high) const {
    double most = -INFINITY;
    for (const Sheet& s : sheets)
      for (int k = 0; s.nearness && k < 4; ++k) most = std::max(most, s.fades[1] * at(*s.nearness, {k & 1 ? high.x : low.x, k >> 1 ? high.y : low.y}));
    return most > 1;
  }
};

// Draws a window of a picture: `width` by `height` cells of `cell`, the first at `corner`.
struct Window {
  std::shared_ptr<const Ready> ready;
  const Picture& picture;
  const std::vector<mix::Shader>& shaders;
  const std::vector<std::vector<std::uint32_t>>& draws_of;
  OverlayOptions options;
  int width, height;
  P2 corner{0, 0}, cell_size{1, 1};
  Means means = Means::Encoded;
  double enough = 1;   // of what an integral may be off by, the part it may be here; on a plane 20 times it where a cell
                       // has whole periods in it, as its errors there fall out by chance over a pixel's many
  bool pixels = true;  // the cells are the picture's own pixels
  // Or they are parts of this one of its pixels, the first at `corner`, which lie `finer` halvings of a pixel's chords deep in it.
  std::optional<std::array<int, 2>> part_of;
  int finer = 0;
  // The level at which the blurred pictures and images are made that a part of a pixel shows: finer ones than these take the time of
  // all their cells and change it by less than 0.003 codes (kFineInside).
  int deep(int level) const { return finer == 0 ? level : std::min(level + finer, kFineInside); }
  // The pixel that what is read once for one is read for.
  std::array<int, 2> whose(int i, int j) const { return part_of.value_or(std::array{i, j}); }
  // Of a drawing on a plane (slant.h) the cells lie on the frame: from there to the picture's coordinates and back.
  const Stack* stack = nullptr;
  // The edges in a cell from which on `unsure` is told of it in place of making it, as it is of detail too fine for it: smaller
  // cells have fewer each, and the time goes with their number's cube. A pixel of plain colours is made whatever it has.
  std::size_t crowded = std::numeric_limits<std::size_t>::max();
  struct Level {
    std::vector<Outline> outlines;  // by region, in cells
  };
  mutable std::mutex mutex;
  mutable std::map<int, std::unique_ptr<Level>> levels;

  Window(std::shared_ptr<const Ready> r, OverlayOptions o)
      : ready(std::move(r)), picture(ready->picture), shaders(ready->shaders), draws_of(ready->draws_of), options(o),
        width(picture.width), height(picture.height) {}
  std::uint32_t piece(std::uint32_t draw) const { return ready->of_draw.empty() ? 0 : ready->of_draw[draw]; }
  std::size_t pieces() const { return std::max(ready->pieces.size(), std::size_t(1)); }
  // Which box of a cell is said in a draw's coordinates: its piece's or, after those, its tilt's.
  std::size_t boxes() const { return pieces() + ready->tilts.size(); }
  std::size_t box_of(std::uint32_t draw) const {
    const int tilt = picture.draws[draw].tilt;
    return tilt < 0 ? piece(draw) : pieces() + std::size_t(tilt);
  }
  // From the window's coordinates to those, and back; null: they are the same.
  const Nine* back_at(std::size_t box) const { return box >= pieces() ? &ready->tilts[box - pieces()].back : stack != nullptr ? &stack->sheets[box].back : nullptr; }
  const Nine* back_of(std::uint32_t draw) const { return back_at(box_of(draw)); }
  const Nine* forth_of(std::uint32_t draw) const {
    const int tilt = picture.draws[draw].tilt;
    return tilt >= 0 ? &ready->tilts[std::size_t(tilt)].to : stack != nullptr ? &stack->sheets[piece(draw)].forth : nullptr;
  }
  P2 place(double x, double y, std::size_t box = 0) const {
    const P2 q{corner.x + x * cell_size.x, corner.y + y * cell_size.y};
    const Nine* back = back_at(box);
    return back == nullptr ? q : on(*back, q);
  }
  // The box of cell (i, j) in the picture's coordinates; nothing where the plane's horizon runs through the cell.
  std::optional<std::pair<P2, P2>> box(int i, int j, std::size_t which = 0) const {
    const Nine* back = back_at(which);
    if (back == nullptr) return std::pair(place(i, j), place(i + 1, j + 1));
    P2 low{INFINITY, INFINITY}, high{-INFINITY, -INFINITY};
    double least = INFINITY, most = -INFINITY;
    for (int k = 0; k < 4; ++k) {
      const P2 c{double(i + (k & 1)), double(j + (k >> 1))}, q = place(c.x, c.y, which);
      const double w = at(row_of(*back, 2), {corner.x + c.x * cell_size.x, corner.y + c.y * cell_size.y});
      least = std::min(least, w), most = std::max(most, w);
      low = {std::min(low.x, q.x), std::min(low.y, q.y)}, high = {std::max(high.x, q.x), std::max(high.y, q.y)};
    }
    if (!(least * most > 0)) return std::nullopt;
    return std::pair(low, high);
  }

  // Of a region that lies on the frame as it is, or by a tilt.
  std::vector<Edge> own_edges(std::size_t r, int k) const {
    const Region& region = picture.regions[r];
    if (region.tilt < 0) return outline::edges(region, chord_tolerance(k), {{-1.0, -1.0, width + 1.0, height + 1.0}});
    const Ready::Tilt& tilt = ready->tilts[std::size_t(region.tilt)];
    std::array<double, 4> about{INFINITY, INFINITY, -INFINITY, -INFINITY};
    bool ahead = true;  // of the horizon lies all of the frame
    for (int c = 0; c < 4; ++c) {
      const P2 p{c & 1 ? width + 1.0 : -1.0, c >> 1 ? height + 1.0 : -1.0}, q = on(tilt.back, p);
      ahead = ahead && reference::at(row_of(tilt.back, 2), p) > 0;
      about = {std::min(about[0], q.x), std::min(about[1], q.y), std::max(about[2], q.x), std::max(about[3], q.y)};
    }
    return outline::edges(region, chord_tolerance(k) / tilt.large, ahead ? std::optional(about) : std::nullopt, tilt.lay);
  }

  const Level& level(int k) const {
    std::scoped_lock lock(mutex);
    auto& at = levels[k];
    if (!at) {
      auto made = std::make_unique<Level>();
      made->outlines.resize(picture.regions.size());
      parallel_for(int(picture.regions.size()), options.threads, [&](int r) {
        Outline& o = made->outlines[std::size_t(r)];
        o.edges = own_edges(std::size_t(r), k);
        o.index(height);
      });
      at = std::move(made);
    }
    return *at;
  }

  struct Work {  // of one row
    explicit Work(const Window& i) : left(i.pieces(), 1), boxes(i.boxes()), crowded(i.crowded) {
      if (i.ready->pieces.empty()) mixers.emplace_back(i.picture, i.shaders, i.pixels);
      for (const auto& p : i.ready->pieces) mixers.emplace_back(p->picture, p->shaders, i.pixels && i.by_pixel(std::size_t(&p - i.ready->pieces.data())));
    }
    std::vector<mix::Mixer> mixers;  // by piece
    std::vector<double> left;        // and what is left of it in this cell, where they fade
    std::vector<std::optional<std::pair<P2, P2>>> boxes;  // and the cell's box
    std::vector<std::uint32_t> own;
    std::vector<ColumnCut> cuts;
    std::vector<Carry> carries;
    std::vector<Cut> cell;
    std::vector<double> ys, crossings;
    std::vector<std::uint32_t> candidates, covering;
    std::map<std::uint32_t, int> wind;
    std::vector<std::pair<std::uint32_t, double>> detail;  // the draws whose paint has detail that no seams name: its periods
    std::vector<std::uint32_t> uneven;  // those whose light has more borders than are named, ascending
    bool near = false;        // among the seams are chords, which leave slivers beside them that no cutting needs to find
    bool varies = false;      // the stack says so of this cell
    bool unresolved = false;  // a pixel had detail too fine to be sure of
    std::vector<mix::Shader::Line> lines;
    std::vector<mix::Shader::Circle> circles;
    std::vector<std::pair<P2, P2>> chords;
    P2 middle{0, 0};                       // of the cell, on the frame
    std::vector<Stack::Turn> turns;        // by piece
    // In place of the colour at each point, what this makes of it. And of the last pixel the integral over each of `cells` by
    // `cells` parts of it, row by row, where there are more than one.
    const std::function<Rgba(const Rgba&)>* gives = nullptr;
    int cells = 1;
    std::vector<Rgba> parts;
    std::size_t crowded;
    std::size_t more = 250;  // into so many parts may an integral of it be cut, at level 0
    double loose = 1;  // so many times as much as else may its integrals be off by
  };

  // Whether a piece is read by the picture's own pixels.
  bool by_pixel(std::size_t piece) const { return pixels && (stack == nullptr || stack->sheets[piece].pixels); }
  // Whether a cell on the frame is one of many to a pixel.
  bool among() const { return stack != nullptr && !stack->by_ray; }

  // The cells of a blurred picture are many to a sigma, and their Gaussian mean is what counts.
  int points(int level) const { return pixels ? std::min(2 + level, 5) : 1; }

  // The level at which the points of a cell are painted.
  int painted(int level) const { return pixels ? deep(level) : stack != nullptr ? 2 : std::min(level, kFineInside); }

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

  static constexpr std::size_t kFewBorders = 12;
  static constexpr int kFewLevels = 2;
  // The paints' seams in pixel (i, j) as cuts of no region.
  void add_seams(Work& w, int i, int j, int level) const {
    w.lines.clear();
    w.detail.clear();
    w.uneven.clear();
    w.near = false;
    const auto own = whose(i, j);
    const P2 middle{own[0] + 0.5, own[1] + 0.5};
    for (std::uint32_t d : w.candidates) {
      const mix::Shader& shader = shaders[d];
      if (shader.constant()) continue;
      const bool pixels = by_pixel(piece(d));
      const auto& about = w.boxes[box_of(d)];
      const Nine *back = back_of(d), *forth = forth_of(d);
      if (!about) {
        if (!shader.constant()) w.detail.emplace_back(d, INFINITY);
        continue;
      }
      const auto put = [&](const std::vector<std::pair<P2, P2>>& chords) {
        w.near = w.near || !chords.empty();
        for (auto [p, q] : chords) {
          if (forth != nullptr) {  // what of it lies before the horizon: past that it would come back from the other side
            const Row far = row_of(*forth, 2);
            const double a = at(far, p), b = at(far, q), least = 1e-9 * std::max(a, b);
            if (!(least > 0)) continue;
            if (a < least) p = q + ((b - least) / (b - a)) * (p - q);
            if (b < least) q = p + ((a - least) / (a - b)) * (q - p);
          }
          const auto cells = [&](P2 g) {
            const P2 at = (forth != nullptr ? on(*forth, g) : g) - corner;
            return P2{at.x / cell_size.x, at.y / cell_size.y};
          };
          seam(w, i, j, cells(p), cells(q));
        }
      };
      if (pixels && shader.by_pixel()) {
        if (!shader.known(middle)) w.detail.emplace_back(d, INFINITY);
        w.chords.clear();
        if (const double periods = shader.edge_seams(about->first, about->second, painted(level), w.chords); periods > 0) w.detail.emplace_back(d, periods);
        put(w.chords);
        continue;
      }
      if (pixels && shader.has_beside() && !shader.known(middle)) {
        w.detail.emplace_back(d, INFINITY);
        continue;
      }
      w.circles.clear();
      w.chords.clear();
      // Of an image on a plane a cell is one of many to a pixel: two points to each of its pixels do.
      std::optional<lit::Beside> beside;
      if (pixels && shader.has_beside()) beside = shader.beside(own[0], own[1], deep(level));
      if (const double periods = shader.seams(about->first, about->second, level, painted(level), w.lines, w.circles, w.chords, beside ? &*beside : nullptr); periods > 0)
        w.detail.emplace_back(d, among() && picture.draws[d].paint.kind == Paint::Kind::Image ? periods / 3 : periods);
      const std::size_t before = w.cell.size();
      put(w.chords);
      // Where many borders of light meet in a pixel, cutting it along all of them takes the square of their number, and parting it where
      // it is uneven far less.
      if (this->pixels && shader.lit() && !shader.torn() && w.cell.size() > before + kFewBorders) w.cell.resize(before), w.uneven.push_back(d);
      seam_lines(w, i, j, back);
      for (const auto& c : w.circles) {
        if (forth != nullptr) {
          const auto point = [&](double a) {
            const P2 q = on(*forth, c.of->to_pixels({c.centre.x + c.radius * std::cos(a), c.centre.y + c.radius * std::sin(a)})) - corner;
            return P2{q.x / cell_size.x, q.y / cell_size.y};
          };
          constexpr int parts = 16;
          for (int k = 0; k < parts; ++k) {
            const double a = 2 * std::numbers::pi * k / parts, b = 2 * std::numbers::pi * (k + 1) / parts;
            arcs_through(w, i, j, point, a, b, point(a), point(b), chord_tolerance(level), 0);
          }
          continue;
        }
        // The circle in the frame is an ellipse c + cos u + sin v; chords of it, where they meet the pixel.
        const auto cells = [&](P2 g) {
          const P2 q = c.of->to_pixels(g) - corner;
          return P2{q.x / cell_size.x, q.y / cell_size.y};
        };
        const P2 o = cells(c.centre);
        const P2 u = cells({c.centre.x + c.radius, c.centre.y}) - o;
        const P2 v = cells({c.centre.x, c.centre.y + c.radius}) - o;
        arcs(w, i, j, o, u, v, 0, 2 * 3.14159265358979323846, chord_tolerance(level), 0);
      }
    }
    // Many of them cut a cell into the square of their number. Where a plane lies far off that is every cell, and a pixel is
    // the mean of many: there points among them do.
    constexpr std::ptrdiff_t kMany = 24;
    const auto seam_cut = [](const Cut& c) { return c.region == kSeam; };
    if (among() && std::count_if(w.cell.begin(), w.cell.end(), seam_cut) > kMany) {
      std::erase_if(w.cell, seam_cut);
      for (std::uint32_t d : w.candidates)
        if (!shaders[d].constant() && std::none_of(w.detail.begin(), w.detail.end(), [&](const auto& k) { return k.first == d; })) w.detail.emplace_back(d, 2);
    }
    if (stack != nullptr && stack->by_ray) {
      for (const Row& l : stack->divides) w.lines.push_back({l[0], l[1], -l[2]});
      seam_lines(w, i, j, nullptr);
    }
  }
  // The lines in w.lines, of the coordinates that `back` leads to from the frame, or of the window's own.
  void seam_lines(Work& w, int i, int j, const Nine* back) const {
    for (auto in : w.lines) {
      if (back != nullptr) {
        const Row r = product(Row{in.a, in.b, -in.c}, *back);
        in = {r[0], r[1], -r[2]};
      }
      const mix::Shader::Line l{in.a * cell_size.x, in.b * cell_size.y, in.c - in.a * corner.x - in.b * corner.y};
      if (std::fabs(l.a * (i + 0.5) + l.b * (j + 0.5) - l.c) > 0.51 * (std::fabs(l.a) + std::fabs(l.b))) continue;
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
    w.lines.clear();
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
    seam(w, i, j, p, q);
  }
  // The same of a circle on a plane, from `p` to `q`, a sixteenth of it or less.
  template <class Point>
  void arcs_through(Work& w, int i, int j, const Point& point, double a0, double a1, P2 p, P2 q, double tolerance, int depth) const {
    const double m = 0.5 * (a0 + a1);
    const P2 middle = point(m);
    // Its points lie within twice as far of the chord as its middle does, or nearer: more, for what the plane makes uneven.
    const double bulge = 4 * std::hypot(middle.x - 0.5 * (p.x + q.x), middle.y - 0.5 * (p.y + q.y));
    if (std::max(p.x, q.x) + bulge < i || std::min(p.x, q.x) - bulge > i + 1 || std::max(p.y, q.y) + bulge < j ||
        std::min(p.y, q.y) - bulge > j + 1)
      return;
    if (!(bulge <= 4 * tolerance) && depth < 40) {
      arcs_through(w, i, j, point, a0, m, p, middle, tolerance, depth + 1);
      arcs_through(w, i, j, point, m, a1, middle, q, tolerance, depth + 1);
      return;
    }
    seam(w, i, j, p, q);
  }
  // The straight line from `p` to `q` as a seam.
  void seam(Work& w, int i, int j, P2 p, P2 q) const {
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

  // How finely a blurred picture is made that lies within the cells of another: at 64 cells to its sigma it is off by
  // 0.003 codes at most, at the 32 that a drawing on a plane takes by 0.01, and a finer one would take the time of all its
  // cells for each halving of the other's.
  static constexpr int kFineInside = 3;

  // The integral over a trapezoid that the same draws cover, where some are images of squares: over each part of it that
  // is in one square of each.
  template <class Mix>
  Rgba by_squares(Work& w, const Trapezoid& t, int level, Mix&& mix, double periods, int least) const {
    struct Lines {  // value / by is a whole number on them
      Row value, by;
      double first, last;
    };
    std::vector<Lines> lines;
    const auto in_cells = [&](Row r, const Nine* back) {  // of the picture's coordinates
      if (back != nullptr) r = product(r, *back);
      return Row{r[0] * cell_size.x, r[1] * cell_size.y, r[2] + r[0] * corner.x + r[1] * corner.y};
    };
    bool flat = !w.varies;  // each of the draws has one colour in a part
    for (std::uint32_t d : w.covering) {
      const Nine* back = back_of(d);
      if (shaders[d].squares()) {
        for (const auto& l : shaders[d].between_squares()) lines.push_back({in_cells({l.a, l.b, l.c}, back), in_cells({0, 0, 1}, back), l.first, l.last});
        flat = flat && shaders[d].even_squares();
      } else {
        flat = flat && (shaders[d].constant() || (by_pixel(piece(d)) && shaders[d].by_pixel()));
      }
      flat = flat && !shaders[d].has_edge();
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
        if (part.area() > 0) sum = sum + integral(part, level, mix, periods, points(level), w.loose * enough, least, w.more);
      }
    };
    const std::function<void(std::vector<P2>, std::size_t)> cut = [&](std::vector<P2> q, std::size_t n) {
      if (n == lines.size()) return whole(q);
      const auto& l = lines[n];
      const auto value = [&](P2 p) { return at(l.value, p) / at(l.by, p); };
      double lo = INFINITY, hi = -INFINITY;
      for (P2 p : q) lo = std::min(lo, value(p)), hi = std::max(hi, value(p));
      for (double k = std::max(std::floor(lo) + 1, l.first); k < std::min(hi, l.last + 0.5); ++k) {
        std::vector<P2> below, above;
        for (std::size_t e = 0; e < q.size(); ++e) {
          const P2 a = q[e], b = q[(e + 1) % q.size()];
          const double va = value(a) - k, vb = value(b) - k, wa = at(l.by, a), wb = at(l.by, b);
          if (va <= 0) below.push_back(a);
          if (va >= 0) above.push_back(a);
          if (va * vb < 0) {
            const P2 on = a + (va * wa / (va * wa - vb * wb)) * (b - a);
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

  // What the sheets that cover a point do together there.
  Rgba stacked(Work& w, double x, double y, int level) const {
    std::array<double, 3> c{0, 0, 0}, t{1, 1, 1};
    if (stack->by_ray) w.turns.assign(stack->sheets.size(), {});
    for (std::size_t k = 0; k < w.covering.size();) {
      const std::uint32_t n = piece(w.covering[k]), first = ready->first.empty() ? 0 : ready->first[n];
      w.own.clear();
      for (; k < w.covering.size() && piece(w.covering[k]) == n; ++k) w.own.push_back(w.covering[k] - first);
      const Stack::Sheet& s = stack->sheets[n];
      const P2 p = place(x, y, n);
      const Rgba v = meant(w.mixers[n](w.own, p.x, p.y, false, painted(level)), s.means);
      const double some = s.opacity * w.left[n], left = 1 - some * v.a, color[3] = {some * s.brightness * v.r, some * s.brightness * v.g, some * s.brightness * v.b};
      if (stack->by_ray) c = {0, 0, 0}, t = {1, 1, 1};
      for (std::size_t q = 0; q < 3; ++q) {
        const double by = s.blend == Blend::Plus ? 1 : s.blend == Blend::Multiply ? left + color[q] : left;
        c[q] = by * c[q] + (s.blend == Blend::Multiply ? 0 : color[q]);
        t[q] *= by;
      }
      if (stack->by_ray) w.turns[n] = {c, t};
    }
    if (stack->by_ray) return stack->by_ray(w.middle, corner + P2{x * cell_size.x, y * cell_size.y}, w.turns);
    return stack->through ? Rgba{t[0], t[1], t[2], 1} : Rgba{c[0], c[1], c[2], 1 - t[0]};
  }

  // The mean over pixel (i, j) from the cuts in w.cell.
  Rgba pixel(Work& w, int i, int j, int level, bool ground) const {
    w.unresolved = false;
    const double left = i, right = i + 1;
    const auto mix = [&](double x, double y) {
      if (stack != nullptr) return stacked(w, x, y, level);
      const P2 p = place(x, y);
      const Rgba v = meant(w.mixers.front()(w.covering, p.x, p.y, ground, painted(level)), means);
      return w.gives != nullptr ? (*w.gives)(v) : v;
    };
    if (w.cells > 1) {
      w.parts.assign(std::size_t(w.cells) * std::size_t(w.cells), {});
      for (int c = 1; c < w.cells; ++c) {
        const double x = i + double(c) / w.cells, y = j + double(c) / w.cells;
        w.cell.push_back({x, double(j), x, double(j + 1), 0, kSeam});
        w.cell.push_back({left, y, right, y, 0, kSeam});  // which parts the bands alone
      }
    }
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
            int least = 1;  // where many cells go to the pixel, in each of which a border of light may lie at the same place
            const auto uneven = [&](std::uint32_t d) { return shaders[d].code() || std::binary_search(w.uneven.begin(), w.uneven.end(), d); };
            if (std::any_of(w.covering.begin(), w.covering.end(), uneven)) least = 2 + level;
            for (const auto& [d, n] : w.detail)
              if (std::binary_search(w.covering.begin(), w.covering.end(), d)) periods = std::max(periods, n), least = std::max(least, shaders[d].code() ? 2 + level : !pixels || !shaders[d].torn() ? 1 : shaders[d].squares() ? 3 + 2 * level : 2 + level);
            const bool known = periods <= kMostPeriods;
            if (!known) w.unresolved = true, periods = 2;  // its value need not take long
            const bool code = std::any_of(w.covering.begin(), w.covering.end(), uneven);
            const bool squares = known && std::any_of(w.covering.begin(), w.covering.end(), [&](std::uint32_t d) { return shaders[d].squares(); });
            const Rgba part = constant(w.covering) && !w.varies ? t.area() * mix(0.25 * (t.l0 + t.l1 + t.r0 + t.r1), 0.5 * (s0 + s1))
                         : squares            ? by_squares(w, t, level, mix, periods, least)
                                              : w.varies && constant(w.covering)
                                                  // What changes is itself of small cells, which a rule that asked for more would only find: halving them tells what is left.
                                                  // Each level looks at other places, so that what one misses the next finds.
                                                  ? integral(t, level, mix, 0, 1, 10 * w.loose * enough, 1 + std::min(level, 3), 12)
                                                  : integral(t, level, mix, periods, points(level), w.loose * (code ? 10 * enough : periods > 0 && among() ? 20 * enough : w.near ? 5 * enough : enough), least, w.more, code);
            sum = sum + part;
            if (w.cells > 1) {
              const auto of = [&](double at) { return std::size_t(std::clamp(int(at * w.cells), 0, w.cells - 1)); };
              Rgba& in = w.parts[of(0.5 * (s0 + s1) - j) * std::size_t(w.cells) + of(0.25 * (t.l0 + t.l1 + t.r0 + t.r1) - i)];
              in = in + part;
            }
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

  // `parts`: of w.cells, those of each pixel after those of the one before. `loose`: of each pixel, w.loose.
  void row(Work& w, int k, int j, bool ground, const std::uint8_t* wanted, Rgba* out,
           const std::function<void(int)>& unsure = {}, Rgba* parts = nullptr, const double* loose = nullptr) const {
    bool plain = false;
    Rgba flat;
    const auto put_parts = [&](int i) {
      if (parts != nullptr) std::copy(w.parts.begin(), w.parts.end(), parts + std::ptrdiff_t(i) * w.cells * w.cells);
    };
    const bool fading = stack != nullptr && stack->fades(corner, corner + P2{width * cell_size.x, height * cell_size.y});
    walk(
        w, k, j, wanted,
        [&](int i) {
          if (plain) out[i] = flat, put_parts(i);
          return plain;
        },
        [&](int i, bool edges) {
          const bool rays = stack != nullptr && stack->by_ray;  // what is behind a cell is then its own
          plain = !rays && constant(w.candidates);
          w.detail.clear();
          w.uneven.clear();
          w.middle = corner + P2{(i + 0.5) * cell_size.x, (j + 0.5) * cell_size.y};
          if (fading)
            for (std::size_t n = 0; n < w.left.size(); ++n)
              if (const auto& s = stack->sheets[n]; s.nearness) w.left[n] = s.left(at(*s.nearness, w.middle));
          if (rays && w.candidates.empty() && stack->nothing && stack->nothing(w.middle)) {
            out[i] = {}, w.parts.assign(std::size_t(w.cells) * std::size_t(w.cells), {});
            put_parts(i);
            return;
          }
          w.varies = rays && stack->varies && stack->varies(w.middle);
          if (!plain) {
            const bool boxed = !constant(w.candidates);
            for (std::size_t n = 0; boxed && n < w.boxes.size(); ++n) w.boxes[n] = box(i, j, n);
            std::erase_if(w.candidates, [&](std::uint32_t d) {
              if (!boxed) return false;
              const auto& about = w.boxes[box_of(d)];
              return about && shaders[d].nothing(about->first, about->second);
            });
            add_seams(w, i, j, k);
          }
          if (unsure && w.crowded != std::numeric_limits<std::size_t>::max() && !(pixels && plain) && [&] {
                // Of a frame's pixel the points of a light alone take so long that many edges are too many, or a third level is. So is a
                // torn one of whose strokes' pixels it has too many for each to be named.
                const bool lit = !pixels || std::any_of(w.candidates.begin(), w.candidates.end(), [&](std::uint32_t d) { return shaders[d].lit(); });
                return (lit && w.cell.size() > w.crowded) || (pixels && lit && k > kFewLevels) ||
                       std::any_of(w.detail.begin(), w.detail.end(), [&](const auto& d) { return d.second > kMostPeriods || (d.second >= 1 && pixels && shaders[d.first].torn()); });
              }()) {
            plain = false;
            unsure(i);
            return;
          }
          if (loose != nullptr) w.loose = loose[i];
          out[i] = flat = pixel(w, i, j, k, ground);
          put_parts(i);
          if (w.unresolved && unsure) unsure(i);
          plain = plain && !edges && !fading;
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

}  // namespace palladion::reference::area
