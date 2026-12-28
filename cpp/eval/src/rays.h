// Rays against a scene's triangles on the processor: a tree of boxes over each shape's own, and one over the bodies that wear
// them, so that what moves costs its body's box and no more.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace palladion::eval::rays {

struct V3 {
  float x = 0, y = 0, z = 0;
  float operator[](int k) const { return k == 0 ? x : k == 1 ? y : z; }
  void set(int k, float v) { (k == 0 ? x : k == 1 ? y : z) = v; }
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline V3 unit(V3 a) {
  const float l = std::sqrt(dot(a, a));
  return l > 0 ? a * (1 / l) : V3{0, 0, 1};
}
inline bool finite(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }

/// `f(k)` for every k below n, on `threads` of them.
template <class F>
void each(std::size_t n, unsigned threads, F&& f) {
  threads = unsigned(std::min<std::size_t>(threads, n));
  if (threads < 2) {
    for (std::size_t k = 0; k < n; ++k) f(k);
    return;
  }
  std::atomic<std::size_t> next = 0;
  std::vector<std::jthread> pool;
  for (unsigned i = 0; i < threads; ++i)
    pool.emplace_back([&] {
      for (std::size_t k; (k = next++) < n;) f(k);
    });
}

struct Extent {
  static constexpr float kFar = std::numeric_limits<float>::infinity();
  V3 lo{kFar, kFar, kFar}, hi{-kFar, -kFar, -kFar};
  bool any() const { return lo.x <= hi.x; }
  void grow(V3 p) { lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)}, hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)}; }
  void grow(const Extent& b) {
    lo = {std::min(lo.x, b.lo.x), std::min(lo.y, b.lo.y), std::min(lo.z, b.lo.z)};
    hi = {std::max(hi.x, b.hi.x), std::max(hi.y, b.hi.y), std::max(hi.z, b.hi.z)};
  }
  float area() const {
    const V3 d = hi - lo;
    return d.x >= 0 ? d.x * d.y + d.y * d.z + d.z * d.x : 0;
  }
  /// Where a ray that goes on until `far` comes into it, or no number at all less than `far`.
  float enter(V3 from, V3 inv, float far) const {
    const float ax = (lo.x - from.x) * inv.x, bx = (hi.x - from.x) * inv.x, ay = (lo.y - from.y) * inv.y, by = (hi.y - from.y) * inv.y,
                az = (lo.z - from.z) * inv.z, bz = (hi.z - from.z) * inv.z;
    const float t0 = std::max(std::max(std::min(ax, bx), std::min(ay, by)), std::max(std::min(az, bz), 0.f));
    const float t1 = std::min(std::min(std::max(ax, bx), std::max(ay, by)), std::max(az, bz)) * 1.0000004f;
    return t0 <= std::min(t1, far) ? t0 : kFar;
  }
};

/// Boxes in a tree. A leaf holds `count` of `order` from `next`; else its left child is the node after it, its right `next`.
class BoxTree {
 public:
  struct Node {
    Extent box;
    std::uint32_t next = 0, count = 0;
  };
  std::vector<Node> nodes;
  std::vector<std::uint32_t> order;

  void build(std::span<const Extent> boxes, unsigned threads) {
    nodes.clear(), order.clear();
    std::vector<Item> items;
    items.reserve(boxes.size());
    for (std::size_t i = 0; i < boxes.size(); ++i)
      if (boxes[i].any()) items.push_back({boxes[i], (boxes[i].lo + boxes[i].hi) * .5f, std::uint32_t(i)});
    if (items.empty()) return;
    // The top by one thread, and what hangs below it each by one; joined, it is the tree that one alone makes.
    const std::size_t part = threads < 2 || items.size() < 20000 ? items.size() : std::max<std::size_t>(items.size() / (threads * 4), 2000);
    std::vector<Range> parts;
    std::vector<Node> top;
    split(items, {0, items.size(), 0}, part, top, &parts);
    std::vector<std::vector<Node>> below(parts.size());
    each(parts.size(), threads, [&](std::size_t k) { split(items, parts[k], 0, below[k], nullptr); });
    nodes.reserve(items.size());
    std::size_t part_at = 0;
    if (parts.empty()) nodes = std::move(top);
    else join(top, 0, below, part_at);
    order.resize(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) order[i] = items[i].id;
  }

 private:
  struct Item {
    Extent box;
    V3 middle;
    std::uint32_t id;
  };
  struct Range {
    std::size_t lo, hi;
    int depth;
  };
  static constexpr std::uint32_t kPart = ~0u;  // a node of the top that stands for the next part

  std::uint32_t join(const std::vector<Node>& top, std::uint32_t at, const std::vector<std::vector<Node>>& below, std::size_t& part) {
    const std::uint32_t me = std::uint32_t(nodes.size());
    if (top[at].count == kPart) {
      for (Node n : below[part]) {
        if (!n.count) n.next += me;
        nodes.push_back(n);
      }
      ++part;
      return me;
    }
    nodes.push_back(top[at]);
    if (top[at].count) return me;
    join(top, at + 1, below, part);
    const std::uint32_t second = join(top, top[at].next, below, part);
    nodes[me].next = second;
    return me;
  }

  /// Leaves name places of `items`, which it sorts. Ranges no larger than `part` go to `parts`.
  std::uint32_t split(std::vector<Item>& items, Range r, std::size_t part, std::vector<Node>& out, std::vector<Range>* parts) {
    const std::uint32_t me = std::uint32_t(out.size());
    out.emplace_back();
    const std::size_t n = r.hi - r.lo;
    if (parts && n <= part) {
      if (n == items.size()) return split_all(items, r, out);
      parts->push_back(r), out[me].count = kPart;
      return me;
    }
    Extent all, middles;
    for (std::size_t i = r.lo; i < r.hi; ++i) all.grow(items[i].box), middles.grow(items[i].middle);
    out[me].box = all;
    const V3 d = middles.hi - middles.lo;
    const int axis = d.x > d.y ? (d.x > d.z ? 0 : 2) : d.y > d.z ? 1 : 2;
    const auto leaf = [&] {
      out[me].next = std::uint32_t(r.lo), out[me].count = std::uint32_t(n);
      return me;
    };
    if (n <= 2 || !(d[axis] > 0) || r.depth > 56) return leaf();
    constexpr int kBins = 16;
    std::array<Extent, kBins> bin;
    std::array<std::size_t, kBins> held{};
    const float scale = float(kBins) / d[axis] * .9999f, low = middles.lo[axis];
    const auto of = [&](const Item& i) { return std::size_t(std::clamp(int((i.middle[axis] - low) * scale), 0, kBins - 1)); };
    for (std::size_t i = r.lo; i < r.hi; ++i) bin[of(items[i])].grow(items[i].box), ++held[of(items[i])];
    std::array<float, kBins + 1> right{};
    Extent after, before;
    std::size_t c = 0;
    for (std::size_t k = kBins - 1; k > 0; --k) after.grow(bin[k]), c += held[k], right[k] = after.area() * float(c);
    c = 0;
    float best = Extent::kFar;
    int cut = -1;
    for (std::size_t k = 0; k + 1 < kBins; ++k) {
      before.grow(bin[k]), c += held[k];
      const float cost = before.area() * float(c) + right[k + 1];
      if (c && c < n && cost < best) best = cost, cut = int(k);
    }
    if (cut < 0 || (n <= 4 && best + all.area() >= all.area() * float(n))) return leaf();
    const auto mid = std::partition(items.begin() + std::ptrdiff_t(r.lo), items.begin() + std::ptrdiff_t(r.hi), [&](const Item& i) { return int(of(i)) <= cut; });
    const std::size_t at = std::size_t(mid - items.begin());
    split(items, {r.lo, at, r.depth + 1}, part, out, parts);
    const std::uint32_t second = split(items, {at, r.hi, r.depth + 1}, part, out, parts);
    out[me].next = second;
    return me;
  }
  std::uint32_t split_all(std::vector<Item>& items, Range r, std::vector<Node>& out) {
    out.pop_back();
    return split(items, r, 0, out, nullptr);
  }
};

/// Every leaf that a ray may meet before `far`, the nearer first: `leaf(first, count, far)` gives how far it is still to go;
/// below 0 it is done.
template <class Leaf>
void walk(const BoxTree& tree, V3 from, V3 way, float far, Leaf&& leaf) {
  if (tree.nodes.empty()) return;
  const V3 inv{1 / way.x, 1 / way.y, 1 / way.z};
  std::array<std::pair<std::uint32_t, float>, 64> stack;
  std::uint32_t at = 0;
  int depth = 0;
  if (!(tree.nodes[0].box.enter(from, inv, far) < Extent::kFar)) return;
  for (;;) {
    const BoxTree::Node& n = tree.nodes[at];
    if (n.count) {
      far = leaf(n.next, n.count, far);
      if (far < 0) return;
    } else {
      std::uint32_t l = at + 1, r = n.next;
      float dl = tree.nodes[l].box.enter(from, inv, far), dr = tree.nodes[r].box.enter(from, inv, far);
      if (dr < dl) std::swap(l, r), std::swap(dl, dr);
      if (dl < Extent::kFar) {
        if (dr < Extent::kFar) stack[std::size_t(depth++)] = {r, dr};
        at = l;
        continue;
      }
    }
    do {
      if (!depth) return;
      at = stack[std::size_t(--depth)].first;
    } while (!(stack[std::size_t(depth)].second < far));
  }
}

/// A turn, a scale and a move: three rows of four.
struct Move {
  std::array<float, 12> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  V3 way(V3 v) const { return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[4] * v.x + m[5] * v.y + m[6] * v.z, m[8] * v.x + m[9] * v.y + m[10] * v.z}; }
  V3 point(V3 p) const { return way(p) + V3{m[3], m[7], m[11]}; }
};

/// Triangles in their own space, with what each corner has.
struct Shape {
  std::vector<V3> points;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  std::vector<V3> colors;                               // per corner, linear, or empty
  std::array<std::vector<std::array<float, 2>>, 2> uvs;  // per corner, or empty
  std::vector<float> values;                            // likewise, a posed one's that a shader is told
  std::vector<V3> rests;                                // where a bend found each corner, which a shader's `own` is; empty: there
  const std::vector<V3>& own() const { return rests.empty() ? points : rests; }
  Extent own_box() const {
    if (rests.empty()) return box;
    Extent of;
    for (const auto& t : triangles)
      if (std::ranges::all_of(t, [&](std::uint32_t k) { return finite(points[k]) && finite(rests[k]); }))
        for (const std::uint32_t k : t) of.grow(rests[k]);
    return of;
  }

  struct Side {
    V3 a, ab, ac;
    std::uint32_t triangle;
  };
  std::vector<Side> sides;  // in the tree's order
  BoxTree tree;
  Extent box;
  std::vector<double> areas;  // of the triangles before each and it together, where something asks (measure)

  float area(std::uint32_t t) const {
    const auto& [a, b, c] = triangles[t];
    const V3 n = cross(points[b] - points[a], points[c] - points[a]);
    const float s = std::sqrt(dot(n, n)) / 2;
    return std::isfinite(s) ? s : 0;
  }
  void measure() {
    if (areas.size() == triangles.size()) return;
    areas.resize(triangles.size());
    double sum = 0;
    for (std::uint32_t t = 0; t < triangles.size(); ++t) areas[t] = sum += double(area(t));
  }

  void ready(unsigned threads) {
    std::vector<Extent> boxes(triangles.size());
    for (std::size_t t = 0; t < triangles.size(); ++t) {
      const auto& [a, b, c] = triangles[t];
      if (!finite(points[a]) || !finite(points[b]) || !finite(points[c])) continue;
      boxes[t].grow(points[a]), boxes[t].grow(points[b]), boxes[t].grow(points[c]);
    }
    tree.build(boxes, threads);
    sides.reserve(tree.order.size());
    for (const std::uint32_t t : tree.order) {
      const auto& [a, b, c] = triangles[t];
      sides.push_back({points[a], points[b] - points[a], points[c] - points[a], t});
    }
    if (!tree.nodes.empty()) box = tree.nodes[0].box;
  }
};

struct Hit {
  float t = Extent::kFar;
  std::uint32_t body = ~0u, triangle = 0;
  float b = 0, c = 0;  // how much of its second and of its third corner
  bool cut = false;    // it is a cut face, which has no triangle: `n` is square to it
  V3 n{};
  bool any() const { return body != ~0u; }
};

}  // namespace palladion::eval::rays
