#include "palladion/eval/depth.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <random>
#include <thread>

namespace palladion::eval {
namespace {

using Point = BodyDepth::Point;
using Triangle = BodyDepth::Triangle;
constexpr std::uint32_t kNone = 0xFFFFFFFF;
constexpr double kFar = 2;       // times its radius: from there on what a group of triangles covers is worked out from its mean
constexpr std::uint32_t kLeaf = 4;
constexpr double kFlush = 2e-6;   // of the body's size: nearer than that things lie in one place, and as far on either side of a
                                  // triangle its two sides are asked for

Point operator+(const Point& a, const Point& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Point operator-(const Point& a, const Point& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Point operator*(const Point& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double dot(const Point& a, const Point& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point cross(const Point& a, const Point& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double length(const Point& a) { return std::sqrt(dot(a, a)); }
Point normal(const Triangle& t) { return cross(t[1] - t[0], t[2] - t[0]); }
Point middle(const Triangle& t) { return (t[0] + t[1] + t[2]) * (1.0 / 3); }

struct Nearest {
  double far = std::numeric_limits<double>::infinity();  // squared
  Point at{};
  std::uint32_t triangle = kNone;
  int side = 0;  // of the triangle's plane: 1 behind it, -1 in front, 0 where the place at its border doesn't say
};

void nearest(const Point& p, const Triangle& t, std::uint32_t k, Nearest& best) {
  const Point n = normal(t);
  const double nn = dot(n, n), off = dot(p - t[0], n);
  if (nn > 0) {
    if (off * off / nn >= best.far) return;
    const Point on = p - n * (off / nn);
    bool within = true;
    for (int e = 0; e < 3; ++e) within &= dot(cross(t[(e + 1) % 3] - t[e], on - t[e]), n) >= 0;
    if (within) {
      const Point d = p - on;
      if (const double far = dot(d, d); far < best.far) best = {far, on, k, off < 0 ? 1 : off > 0 ? -1 : 0};
      return;
    }
  }
  for (int e = 0; e < 3; ++e) {
    const Point &a = t[e], ab = t[(e + 1) % 3] - a;
    const double s = std::clamp(dot(p - a, ab) / std::max(dot(ab, ab), 1e-300), 0.0, 1.0);
    const Point q = a + ab * s, d = p - q;
    if (const double far = dot(d, d); far < best.far) best = {far, q, k, 0};
  }
}

/// The part of all directions that a triangle covers, seen from the origin, with its sign: 1 for all of them.
double covers(const Point& a, const Point& b, const Point& c) {
  const double x = length(a), y = length(b), z = length(c);
  return std::atan2(dot(a, cross(b, c)), x * y * z + dot(a, b) * z + dot(b, c) * x + dot(c, a) * y) / (2 * std::numbers::pi);
}

}  // namespace

struct BodyDepth::Tree {
  struct Node {
    Point lo, hi, mean, area;
    double wide;                 // from the mean to the farthest corner of the box
    std::uint32_t first, count;  // of triangles; an inner node: count 0, and its two follow one another from `first`
  };
  std::vector<Triangle> triangles;
  std::vector<Node> nodes;

  explicit Tree(std::vector<Triangle> given) : triangles(std::move(given)) {
    if (triangles.empty()) return;
    nodes.reserve(triangles.size());
    nodes.emplace_back();
    make(0, 0, std::uint32_t(triangles.size()));
  }

  void make(std::uint32_t at, std::uint32_t first, std::uint32_t end) {
    Node n{};
    n.lo.fill(HUGE_VAL), n.hi.fill(-HUGE_VAL);
    Point low = n.lo, high = n.hi, held{};
    double weight = 0;
    for (std::uint32_t k = first; k < end; ++k) {
      const Triangle& t = triangles[k];
      const Point area = normal(t) * 0.5, m = middle(t);
      const double w = length(area);
      n.area = n.area + area, held = held + m * w, weight += w;
      for (std::size_t c = 0; c < 3; ++c) {
        low[c] = std::min(low[c], m[c]), high[c] = std::max(high[c], m[c]);
        for (const Point& p : t) n.lo[c] = std::min(n.lo[c], p[c]), n.hi[c] = std::max(n.hi[c], p[c]);
      }
    }
    n.mean = weight > 0 ? held * (1 / weight) : (n.lo + n.hi) * 0.5;
    Point reach;
    for (std::size_t c = 0; c < 3; ++c) reach[c] = std::max(n.hi[c] - n.mean[c], n.mean[c] - n.lo[c]);
    n.wide = length(reach);
    if (end - first <= kLeaf) {
      n.first = first, n.count = end - first;
      nodes[at] = n;
      return;
    }
    const Point size = high - low;
    const std::size_t axis = std::size_t(std::max_element(size.begin(), size.end()) - size.begin());
    const std::uint32_t half = first + (end - first) / 2;
    std::nth_element(triangles.begin() + first, triangles.begin() + half, triangles.begin() + end,
                     [axis](const Triangle& a, const Triangle& b) { return a[0][axis] + a[1][axis] + a[2][axis] < b[0][axis] + b[1][axis] + b[2][axis]; });
    n.first = std::uint32_t(nodes.size()), n.count = 0;
    nodes[at] = n;
    nodes.emplace_back(), nodes.emplace_back();
    make(n.first, first, half), make(n.first + 1, half, end);
  }

  static double off(const Node& n, const Point& p) {
    double d = 0;
    for (std::size_t c = 0; c < 3; ++c) {
      const double o = std::max({n.lo[c] - p[c], p[c] - n.hi[c], 0.0});
      d += o * o;
    }
    return d;
  }

  Nearest nearest_to(const Point& p) const {
    Nearest best;
    std::array<std::pair<std::uint32_t, double>, 128> stack;  // halves of halves: never that deep
    std::size_t n = 0;
    if (!nodes.empty()) stack[n++] = {0, off(nodes[0], p)};
    while (n) {
      const auto [i, far] = stack[--n];
      if (far >= best.far) continue;
      const Node& at = nodes[i];
      if (at.count) {
        for (std::uint32_t k = at.first; k < at.first + at.count; ++k) nearest(p, triangles[k], k, best);
        continue;
      }
      const double a = off(nodes[at.first], p), b = off(nodes[at.first + 1], p);
      const bool other = b < a;  // the nearer first, so last on the stack
      stack[n++] = {at.first + !other, other ? a : b};
      stack[n++] = {at.first + other, other ? b : a};
    }
    return best;
  }

  double winding(const Point& p) const {
    double w = 0;
    std::array<std::uint32_t, 128> stack;
    std::size_t n = 0;
    if (!nodes.empty()) stack[n++] = 0;
    while (n) {
      const Node& at = nodes[stack[--n]];
      const Point to = at.mean - p;
      const double d2 = dot(to, to);
      if (d2 > kFar * kFar * at.wide * at.wide) {
        w += dot(at.area, to) / (d2 * std::sqrt(d2)) / (4 * std::numbers::pi);
      } else if (at.count) {
        for (std::uint32_t k = at.first; k < at.first + at.count; ++k)
          w += covers(triangles[k][0] - p, triangles[k][1] - p, triangles[k][2] - p);
      } else {
        stack[n++] = at.first, stack[n++] = at.first + 1;
      }
    }
    return w;
  }

  using Flat = std::array<double, 2>;
  struct Line { Flat from, to; };
  struct Plane {  // a triangle's
    Point origin, along, across, up;
    Flat flat(const Point& p) const { return {dot(p - origin, along), dot(p - origin, across)}; }
    Point place(const Flat& f) const { return origin + along * f[0] + across * f[1]; }
  };
  /// A part of a triangle in which nothing changes about who lies on either side of it, convex.
  struct Piece {
    std::vector<Point> corners;
    Point up;
  };

  /// Cuts a triangle where others meet it.
  void pieces(const Triangle& t, double flush, std::vector<Piece>& out) const {
    const Point n = normal(t), side = t[1] - t[0];
    const double area = length(n);
    if (!(area > 0) || !(dot(side, side) > 0)) return;
    const Point up = n * (1 / area), along = side * (1 / length(side));
    const Plane plane{t[0], along, cross(up, along), up};
    std::vector<Line> lines;
    Point lo, hi;
    for (std::size_t c = 0; c < 3; ++c) lo[c] = std::min({t[0][c], t[1][c], t[2][c]}) - flush, hi[c] = std::max({t[0][c], t[1][c], t[2][c]}) + flush;
    std::array<std::uint32_t, 128> stack;
    std::size_t left = 0;
    const std::vector<Flat> whole{plane.flat(t[0]), plane.flat(t[1]), plane.flat(t[2])};
    stack[left++] = 0;
    while (left) {
      const Node& at = nodes[stack[--left]];
      bool apart = false;
      for (std::size_t c = 0; c < 3; ++c) apart |= at.hi[c] < lo[c] || at.lo[c] > hi[c];
      if (apart) continue;
      if (!at.count) stack[left++] = at.first, stack[left++] = at.first + 1;
      for (std::uint32_t k = at.first; k < at.first + at.count; ++k)
        meet(plane, triangles[k], flush, [&](const Line& l) { if (through(whole, l, flush)) lines.push_back(l); });
    }
    // By one line after the other, in an order that has nothing to do with how they lie: so few pieces are cut more than they need.
    std::minstd_rand random;
    std::ranges::shuffle(lines, random);
    std::vector<std::pair<std::vector<Flat>, std::vector<Line>>> todo;
    todo.emplace_back(whole, std::move(lines));
    while (!todo.empty()) {
      auto [shape, over] = std::move(todo.back());
      todo.pop_back();
      if (over.empty()) {
        Piece p{{}, up};
        for (const Flat& f : shape) p.corners.push_back(plane.place(f));
        out.push_back(std::move(p));
        continue;
      }
      const Line by = over.back();
      over.pop_back();
      for (const double sign : {1., -1.}) {
        std::vector<Flat> part = half(shape, by, sign);
        if (part.size() < 3) continue;
        std::vector<Line> here;
        for (const Line& l : over)
          if (through(part, l, flush)) here.push_back(l);
        todo.emplace_back(std::move(part), std::move(here));
      }
    }
  }

  /// Where another triangle comes as near to a plane as its sides are asked for: a line across it, or its outline there.
  template <class Add>
  static void meet(const Plane& plane, const Triangle& o, double flush, const Add& add) {
    std::array<double, 3> h;
    for (std::size_t k = 0; k < 3; ++k) h[k] = dot(o[k] - plane.origin, plane.up);
    if (std::ranges::min(h) > flush || std::ranges::max(h) < -flush) return;
    std::array<Flat, 9> at;
    std::size_t n = 0;
    for (std::size_t k = 0; k < 3; ++k) {
      const std::size_t next = (k + 1) % 3;
      if (std::abs(h[k]) <= flush) at[n++] = plane.flat(o[k]);
      std::array<double, 2> levels{-flush, flush};
      if (h[k] > h[next]) std::swap(levels[0], levels[1]);
      for (const double level : levels)
        if ((h[k] < level) != (h[next] < level) && h[k] != level && h[next] != level)
          at[n++] = plane.flat(o[k] + (o[next] - o[k]) * ((level - h[k]) / (h[next] - h[k])));
    }
    if (n < 2) return;
    const Point across = normal(o);
    if (std::abs(dot(across, plane.up)) > .99 * length(across)) {  // it lies in the plane, or leans a little
      for (std::size_t k = 0; k < n; ++k) add(Line{at[k], at[(k + 1) % n]});
      return;
    }
    Line longest{at[0], at[1]};
    double most = -1;
    for (std::size_t i = 0; i < n; ++i)
      for (std::size_t j = i + 1; j < n; ++j)
        if (const double far = std::hypot(at[i][0] - at[j][0], at[i][1] - at[j][1]); far > most) most = far, longest = {at[i], at[j]};
    add(longest);
  }

  /// Whether a line passes through the inside of a convex shape, and not only along its border.
  static bool through(const std::vector<Flat>& t, const Line& l, double flush) {
    double from = 0, to = 1;
    const Flat d{l.to[0] - l.from[0], l.to[1] - l.from[1]};
    for (std::size_t e = 0; e < t.size(); ++e) {
      const Flat &a = t[e], &b = t[(e + 1) % t.size()], side{b[0] - a[0], b[1] - a[1]};
      const double wide = std::hypot(side[0], side[1]);
      if (wide == 0) continue;
      const double at = (side[0] * (l.from[1] - a[1]) - side[1] * (l.from[0] - a[0])) / wide - flush, by = (side[0] * d[1] - side[1] * d[0]) / wide;
      if (by == 0) {
        if (at <= 0) return false;
      } else {
        by > 0 ? from = std::max(from, -at / by) : to = std::min(to, -at / by);
      }
    }
    return from < to;
  }

  /// What of a convex shape lies on one side of a line, however far that goes on.
  static std::vector<Flat> half(const std::vector<Flat>& t, const Line& by, double sign) {
    const Flat d{by.to[0] - by.from[0], by.to[1] - by.from[1]};
    const auto off = [&](const Flat& p) { return sign * (d[0] * (p[1] - by.from[1]) - d[1] * (p[0] - by.from[0])); };
    std::vector<Flat> out;
    for (std::size_t k = 0; k < t.size(); ++k) {
      const Flat &a = t[k], &b = t[(k + 1) % t.size()];
      const double x = off(a), y = off(b);
      if (x >= 0) out.push_back(a);
      if ((x > 0 && y < 0) || (x < 0 && y > 0)) out.push_back({a[0] + (b[0] - a[0]) * (x / (x - y)), a[1] + (b[1] - a[1]) * (x / (x - y))});
    }
    return out;
  }

  /// A piece is skin where the inside is on one side of it alone; it is told so that it faces outwards.
  void keep(const Piece& p, double flush, std::vector<Triangle>& out) const {
    Point m{};
    for (const Point& c : p.corners) m = m + c * (1. / double(p.corners.size()));
    bool before = false, behind = false;
    for (double aside = flush; aside > flush / 1000; aside /= 8) {  // nearer where a sheet is thinner than that
      before = winding(m + p.up * aside) > .5, behind = winding(m - p.up * aside) > .5;
      if (before || behind) break;
    }
    if (before == behind) return;
    for (std::size_t k = 2; k < p.corners.size(); ++k) out.push_back(before ? Triangle{p.corners[0], p.corners[k], p.corners[k - 1]} : Triangle{p.corners[0], p.corners[k - 1], p.corners[k]});
  }
};

namespace {

/// `work(first, end)` over 0..count, on several threads where there is much.
template <class Work>
void share(std::size_t count, std::size_t least, const Work& work) {
  const std::size_t threads = std::min<std::size_t>({count / least + 1, std::max(1u, std::thread::hardware_concurrency()), 8});
  std::vector<std::thread> pool;
  for (std::size_t k = 1; k < threads; ++k) pool.emplace_back([&, k] { work(k, count * k / threads, count * (k + 1) / threads); });
  work(0, 0, count / threads);
  for (std::thread& t : pool) t.join();
}

}  // namespace

BodyDepth::BodyDepth(std::vector<Triangle> triangles) : tree_(std::make_unique<const Tree>(std::move(triangles))) {
  if (tree_->nodes.empty()) return;
  const double flush = kFlush * length(tree_->nodes[0].hi - tree_->nodes[0].lo);
  const auto gather = [](auto& parts) {
    auto all = std::move(parts[0]);
    for (std::size_t k = 1; k < parts.size(); ++k) std::ranges::move(parts[k], std::back_inserter(all));
    return all;
  };
  std::array<std::vector<Tree::Piece>, 8> cut;
  share(tree_->triangles.size(), 512, [&](std::size_t thread, std::size_t first, std::size_t end) {
    for (std::size_t k = first; k < end; ++k) tree_->pieces(tree_->triangles[k], flush, cut[thread]);
  });
  const std::vector<Tree::Piece> pieces = gather(cut);
  std::array<std::vector<Triangle>, 8> parts;
  share(pieces.size(), 512, [&](std::size_t thread, std::size_t first, std::size_t end) {
    for (std::size_t k = first; k < end; ++k) tree_->keep(pieces[k], flush, parts[thread]);
  });
  std::vector<Triangle> all = gather(parts);
  skin_ = std::make_unique<const Tree>(std::move(all));
}
BodyDepth::~BodyDepth() = default;

double BodyDepth::winding(const Point& p) const { return tree_->winding(p); }

std::vector<std::uint32_t> BodyDepth::words() const {
  std::vector<std::uint32_t> out{0, 0, 0, 0};
  if (!skin_) return out;
  const auto put = [&](float v) { out.push_back(std::bit_cast<std::uint32_t>(v)); };
  const auto past = [](double v, float end) {  // a box still holds what it held
    const float f = float(v);
    return (end > 0 ? f < v : f > v) ? std::nextafter(f, end) : f;
  };
  out[0] = std::uint32_t(skin_->nodes.size()), out[1] = std::uint32_t(skin_->triangles.size());
  out.reserve(4 + 8 * skin_->nodes.size() + 9 * skin_->triangles.size());
  for (const Tree::Node& n : skin_->nodes) {
    for (const double v : n.lo) put(past(v, -HUGE_VALF));
    out.push_back(n.first);
    for (const double v : n.hi) put(past(v, HUGE_VALF));
    out.push_back(n.count);
  }
  for (const Triangle& t : skin_->triangles)
    for (const Point& p : t)
      for (const double v : p) put(float(v));
  return out;
}

double BodyDepth::at(const Point& p, Point* slope) const {
  if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) {
    if (slope) slope->fill(std::numeric_limits<double>::quiet_NaN());
    return std::numeric_limits<double>::quiet_NaN();
  }
  Nearest n = skin_ ? skin_->nearest_to(p) : Nearest{};
  if (n.triangle == kNone) {
    if (slope) slope->fill(0);
    return -std::numeric_limits<double>::infinity();
  }
  if (!n.side) n.side = tree_->winding(p) > .5 ? 1 : -1;
  const double far = std::sqrt(n.far);
  if (slope) {
    const Point out = normal(skin_->triangles[n.triangle]);
    *slope = far > 0 ? (p - n.at) * (n.side / far) : out * (-1 / std::max(length(out), 1e-300));
  }
  return n.side * far;
}

void BodyDepth::at(std::span<const double> places, std::span<double> out) const {
  share(out.size(), 256, [&](std::size_t, std::size_t first, std::size_t end) {
    for (std::size_t k = first; k < end; ++k) out[k] = at({places[3 * k], places[3 * k + 1], places[3 * k + 2]});
  });
}

}  // namespace palladion::eval
