#include "palladion/names/solids.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace palladion::names {
namespace {

constexpr std::uint32_t kLeaf = 4;  // triangles a leaf holds at most, but where they all have one middle
constexpr int kBins = 12;

using F3 = std::array<float, 3>;

struct Bounds {
  F3 low{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
  F3 high{std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
  void take(const F3& p) {
    for (int c = 0; c < 3; ++c) low[c] = std::min(low[c], p[c]), high[c] = std::max(high[c], p[c]);
  }
  void take(const Bounds& b) { take(b.low), take(b.high); }
  double area() const {
    const double x = double(high[0]) - low[0], y = double(high[1]) - low[1], z = double(high[2]) - low[2];
    return x < 0 ? 0 : x * y + y * z + z * x;
  }
};

Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 wide(const F3& a) { return {a[0], a[1], a[2]}; }

}  // namespace

Solid::Solid(std::span<const float> positions, std::span<const std::uint32_t> triangles) {
  std::vector<Triangle> all;
  struct Item {
    Bounds box;
    F3 middle;
    std::uint32_t triangle;
  };
  std::vector<Item> order, aside;
  all.reserve(triangles.size() / 3), order.reserve(triangles.size() / 3);
  for (std::size_t t = 0; t + 2 < triangles.size(); t += 3) {
    std::array<F3, 3> p;
    bool good = true;
    for (int k = 0; k < 3; ++k) {
      const std::size_t at = std::size_t(triangles[t + k]) * 3;
      if (at + 2 >= positions.size()) {
        good = false;
        break;
      }
      for (int c = 0; c < 3; ++c) p[k][c] = positions[at + c], good = good && std::isfinite(p[k][c]);
    }
    if (!good) continue;
    Triangle a{p[0], {}, {}};
    for (int c = 0; c < 3; ++c) a.u[c] = p[1][c] - p[0][c], a.v[c] = p[2][c] - p[0][c];
    const Vec3 n = cross(wide(a.u), wide(a.v));
    if (!(dot(n, n) > 0)) continue;
    Bounds b;
    for (const F3& q : p) b.take(q);
    F3 m;
    for (int c = 0; c < 3; ++c) m[c] = (b.low[c] + b.high[c]) / 2;
    order.push_back({b, m, std::uint32_t(all.size())}), all.push_back(a);
    area_ += std::sqrt(dot(n, n)) / 2;
  }
  if (all.empty()) return;
  aside.resize(all.size());
  boxes_.reserve(all.size());
  triangles_.reserve(all.size());

  // Depth first, so that a box's first half follows it; the second half's place is filled in when it is reached.
  struct Work {
    std::uint32_t first, last;
    std::int64_t second_of;  // the box whose second half this is, or -1
  };
  std::vector<Work> work{{0, std::uint32_t(all.size()), -1}};
  while (!work.empty()) {
    const Work w = work.back();
    work.pop_back();
    Bounds box, mid;
    for (std::uint32_t i = w.first; i < w.last; ++i) box.take(order[i].box), mid.take(order[i].middle);
    const std::uint32_t self = std::uint32_t(boxes_.size());
    if (w.second_of >= 0) boxes_[std::size_t(w.second_of)].first = self;
    boxes_.push_back({box.low, box.high, 0, 0});
    const auto leaf = [&] {
      boxes_[self].first = std::uint32_t(triangles_.size()), boxes_[self].count = w.last - w.first;
      for (std::uint32_t i = w.first; i < w.last; ++i) triangles_.push_back(all[order[i].triangle]);
    };
    int axis = 0;
    for (int c = 1; c < 3; ++c)
      if (mid.high[c] - mid.low[c] > mid.high[axis] - mid.low[axis]) axis = c;
    const float width = mid.high[axis] - mid.low[axis];
    if (w.last - w.first <= kLeaf || !(width > 0)) {
      leaf();
      continue;
    }
    const auto bin = [&](const Item& t) {
      return std::clamp(int((t.middle[axis] - mid.low[axis]) / width * kBins), 0, kBins - 1);
    };
    std::array<Bounds, kBins> bins;
    std::array<std::uint32_t, kBins> held{};
    for (std::uint32_t i = w.first; i < w.last; ++i) {
      const int b = bin(order[i]);
      bins[b].take(order[i].box), ++held[b];
    }
    std::array<double, kBins> after{};
    Bounds sum;
    std::uint32_t n = 0;
    for (int b = kBins - 1; b > 0; --b) sum.take(bins[b]), n += held[b], after[b] = n ? sum.area() * n : 0;
    sum = {}, n = 0;
    int at = 0;
    double best = std::numeric_limits<double>::infinity();
    for (int b = 1; b < kBins; ++b) {
      if (held[b - 1]) sum.take(bins[b - 1]);
      n += held[b - 1];
      if (n == 0 || n == w.last - w.first) continue;
      if (const double cost = sum.area() * n + after[b]; cost < best) best = cost, at = b;
    }
    // Each half keeps its order, so that every machine makes one tree.
    std::uint32_t half = w.first, rest = 0;
    for (std::uint32_t i = w.first; i < w.last; ++i)
      if (bin(order[i]) < at) order[half++] = order[i];
      else aside[rest++] = order[i];
    std::copy_n(aside.begin(), rest, order.begin() + half);
    if (half == w.first || half == w.last) {
      leaf();
      continue;
    }
    work.push_back({half, w.last, self});
    work.push_back({w.first, half, -1});
  }
  sums_.reserve(triangles_.size());
  double sum = 0;
  for (const Triangle& t : triangles_) {
    const Vec3 n = cross(wide(t.u), wide(t.v));
    sums_.push_back(sum += std::sqrt(dot(n, n)));
    const Vec3 p = wide(t.corner);
    volume_ += dot({p[0] - triangles_[0].corner[0], p[1] - triangles_[0].corner[1], p[2] - triangles_[0].corner[2]}, n) / 6;
  }
  low_ = wide(boxes_[0].low), high_ = wide(boxes_[0].high);
  farthest_ = found_farthest();
}

template <class Takes>
void Solid::each(const Vec3& from, const Vec3& to, double found, Takes&& takes) const {
  if (boxes_.empty()) return;
  const Vec3 way{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
  Vec3 over;
  for (int c = 0; c < 3; ++c) over[c] = 1 / (way[c] != 0 ? way[c] : 1e-300);
  std::array<std::uint32_t, 128> stack;
  std::vector<std::uint32_t> more;  // a tree deeper than any that isn't made to be so
  std::size_t held = 0;
  const auto push = [&](std::uint32_t b) { held < stack.size() ? void(stack[held++] = b) : more.push_back(b); };
  push(0);
  while (held || !more.empty()) {
    std::uint32_t at;
    if (!more.empty()) at = more.back(), more.pop_back();
    else at = stack[--held];
    const Box& b = boxes_[at];
    double enter = 0, leave = found;
    for (int c = 0; c < 3; ++c) {
      const double p = (b.low[c] - from[c]) * over[c], q = (b.high[c] - from[c]) * over[c];
      enter = std::max(enter, std::min(p, q)), leave = std::min(leave, std::max(p, q));
    }
    // Rounded outwards: a flat box's two sides are one number.
    if (enter > leave + 1e-12 * std::max(1., std::fabs(leave))) continue;
    if (!b.count) {
      push(b.first), push(at + 1);
      continue;
    }
    for (std::uint32_t i = b.first; i < b.first + b.count; ++i) {
      const Triangle& t = triangles_[i];
      const Vec3 u = wide(t.u), v = wide(t.v), h = cross(way, v);
      const double det = dot(u, h);
      if (det == 0) continue;
      const Vec3 s{from[0] - t.corner[0], from[1] - t.corner[1], from[2] - t.corner[2]};
      const double a = dot(s, h) / det;
      if (!(a >= 0 && a <= 1)) continue;
      const Vec3 q = cross(s, u);
      const double e = dot(way, q) / det;
      if (!(e >= 0 && a + e <= 1)) continue;
      const double k = dot(v, q) / det;
      if (!(k > 0 && k < found)) continue;
      found = takes(k, det < 0);
      if (!(found > 0)) return;
    }
  }
}

bool Solid::meets(const Vec3& from, const Vec3& to, const Counts* counts) const {
  bool any = false;
  each(from, to, 1, [&](double k, bool) { return !counts || (*counts)(k) ? any = true, 0. : 1.; });
  return any;
}

double Solid::first(const Vec3& from, const Vec3& to, const Counts* counts) const {
  double found = 1;
  each(from, to, 1, [&](double k, bool) { return !counts || (*counts)(k) ? found = k : found; });
  return found;
}

int Solid::around(const Vec3& point) const {
  int times = 0;
  if (empty()) return 0;
  for (int c = 0; c < 3; ++c)
    if (!(point[c] >= low_[c] && point[c] <= high_[c])) return 0;
  // Out of the box on a way that no edge of a made thing is likely to lie on.
  const double far = 3 * std::hypot(high_[0] - low_[0], high_[1] - low_[1], high_[2] - low_[2]);
  each(point, {point[0] + .5391 * far, point[1] + .3127 * far, point[2] + .7819 * far}, 1, [&](double, bool out) { return times += out ? 1 : -1, 1.; });
  return times;
}

std::vector<Vec3> Solid::strewn(std::size_t count) const {
  std::vector<Vec3> out;
  if (triangles_.empty()) return out;
  out.reserve(count);
  // Three numbers a point whose sequence fills the cube evenly however far it is taken (Roberts' R3).
  constexpr double kStep[3] = {.8191725133961645, .6710436067037893, .5497004779019703};
  for (std::size_t n = 0; n < count; ++n) {
    double r[3];
    for (int c = 0; c < 3; ++c) r[c] = .5 + kStep[c] * double(n + 1), r[c] -= std::floor(r[c]);
    const std::size_t i = std::min<std::size_t>(std::size_t(std::upper_bound(sums_.begin(), sums_.end(), r[0] * sums_.back()) - sums_.begin()), sums_.size() - 1);
    if (r[1] + r[2] > 1) r[1] = 1 - r[1], r[2] = 1 - r[2];
    const Triangle& t = triangles_[i];
    Vec3 p;
    for (int c = 0; c < 3; ++c) p[c] = t.corner[c] + r[1] * t.u[c] + r[2] * t.v[c];
    out.push_back(p);
  }
  return out;
}

std::vector<Vec3> Solid::found_farthest() const {
  std::vector<Vec3> out;
  if (triangles_.empty()) return out;
  for (int x = -1; x <= 1; ++x)
    for (int y = -1; y <= 1; ++y)
      for (int z = -1; z <= 1; ++z) {
        if (!x && !y && !z) continue;
        double best = -std::numeric_limits<double>::infinity();
        Vec3 at{};
        const std::array<int, 3> way{x, y, z};
        std::vector<std::uint32_t> open{0};
        while (!open.empty()) {
          const std::uint32_t b = open.back();
          open.pop_back();
          double most = 0;
          for (int c = 0; c < 3; ++c) most += way[c] > 0 ? boxes_[b].high[c] : way[c] < 0 ? -double(boxes_[b].low[c]) : 0;
          if (most <= best) continue;
          if (!boxes_[b].count) {
            open.push_back(boxes_[b].first), open.push_back(b + 1);
            continue;
          }
          for (std::uint32_t i = boxes_[b].first; i < boxes_[b].first + boxes_[b].count; ++i)
            for (int k = 0; k < 3; ++k) {
              const Triangle& t = triangles_[i];
              Vec3 p = wide(t.corner);
              for (int c = 0; c < 3 && k; ++c) p[c] += (k == 1 ? t.u : t.v)[c];
              if (const double d = x * p[0] + y * p[1] + z * p[2]; d > best) best = d, at = p;
            }
        }
        out.push_back(at);
      }
  return out;
}

Crowd::Crowd(std::vector<Ball> balls) : balls_(std::move(balls)) {
  for (std::uint32_t i = 0; i < balls_.size(); ++i)
    if (balls_[i].radius >= 0 && std::isfinite(balls_[i].at[0] + balls_[i].at[1] + balls_[i].at[2] + balls_[i].radius)) order_.push_back(i);
  if (order_.empty()) return;
  constexpr std::uint32_t kFew = 4;
  struct Work {
    std::uint32_t first, last;
    std::int64_t second_of;
  };
  std::vector<Work> work{{0, std::uint32_t(order_.size()), -1}};
  while (!work.empty()) {
    const Work w = work.back();
    work.pop_back();
    constexpr double kFar = std::numeric_limits<double>::infinity();
    Vec3 low{kFar, kFar, kFar}, high{-kFar, -kFar, -kFar};
    for (std::uint32_t i = w.first; i < w.last; ++i)
      for (int c = 0; c < 3; ++c) low[c] = std::min(low[c], balls_[order_[i]].at[c]), high[c] = std::max(high[c], balls_[order_[i]].at[c]);
    Node n;
    n.first = w.first, n.last = w.last, n.about.radius = 0;
    int axis = 0;
    for (int c = 0; c < 3; ++c) {
      n.about.at[c] = (low[c] + high[c]) / 2;
      if (high[c] - low[c] > high[axis] - low[axis]) axis = c;
    }
    for (std::uint32_t i = w.first; i < w.last; ++i) {
      const Ball& b = balls_[order_[i]];
      n.about.radius = std::max(n.about.radius, std::hypot(b.at[0] - n.about.at[0], b.at[1] - n.about.at[1], b.at[2] - n.about.at[2]) + b.radius);
    }
    const std::uint32_t self = std::uint32_t(nodes_.size());
    if (w.second_of >= 0) nodes_[std::size_t(w.second_of)].second = self;
    nodes_.push_back(n);
    if (w.last - w.first <= kFew) continue;
    const std::uint32_t half = w.first + (w.last - w.first) / 2;
    std::nth_element(order_.begin() + w.first, order_.begin() + half, order_.begin() + w.last, [&](std::uint32_t a, std::uint32_t b) {
      return balls_[a].at[axis] != balls_[b].at[axis] ? balls_[a].at[axis] < balls_[b].at[axis] : a < b;
    });
    work.push_back({half, w.last, self});
    work.push_back({w.first, half, -1});
  }
}

void Crowd::along(const Vec3& from, const Vec3& to, const std::function<bool(std::uint32_t)>& meets) const {
  if (nodes_.empty()) return;
  const Vec3 way{to[0] - from[0], to[1] - from[1], to[2] - from[2]};
  const double all = std::max(dot(way, way), 1e-300);
  const auto enters = [&](const Ball& b) {
    const Vec3 s{b.at[0] - from[0], b.at[1] - from[1], b.at[2] - from[2]};
    const double k = std::clamp(dot(s, way) / all, 0., 1.);
    const Vec3 off{s[0] - k * way[0], s[1] - k * way[1], s[2] - k * way[2]};
    return dot(off, off) <= b.radius * b.radius * (1 + 1e-9);
  };
  std::array<std::uint32_t, 64> stack;  // halves are of one size: deep enough for any number of them
  std::size_t held = 0;
  stack[held++] = 0;
  while (held) {
    const std::uint32_t at = stack[--held];
    const Node& n = nodes_[at];
    if (!enters(n.about)) continue;
    if (n.second) {
      stack[held++] = n.second, stack[held++] = at + 1;
      continue;
    }
    for (std::uint32_t i = n.first; i < n.last; ++i)
      if (enters(balls_[order_[i]]) && meets(order_[i])) return;
  }
}

}  // namespace palladion::names
