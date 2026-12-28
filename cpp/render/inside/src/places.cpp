#include "palladion/render/inside/places.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace palladion::render::inside {
namespace {
using U = std::uint32_t;
using V3 = std::array<float, 3>;

V3 operator-(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float dot(const V3& a, const V3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
float middle(std::vector<float> v) {
  if (v.empty()) return 0;
  std::ranges::nth_element(v, v.begin() + std::ptrdiff_t(v.size() / 2));
  return v[v.size() / 2];
}

struct Random {  // the same on every machine
  std::uint64_t state;
  std::uint32_t next() {
    state += 0x9e3779b97f4a7c15ull;
    std::uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull, z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return U((z ^ (z >> 31)) >> 32);
  }
  float one() { return float(next() >> 8) * 0x1p-24f; }
};
std::vector<U> shuffled(std::size_t n, std::uint64_t seed) {
  std::vector<U> out(n);
  std::iota(out.begin(), out.end(), 0u);
  Random r{seed};
  for (std::size_t i = n; i > 1; --i) std::swap(out[i - 1], out[std::size_t((std::uint64_t(r.next()) * i) >> 32)]);
  return out;
}

struct Point {
  V3 at, normal;
};

/// Points by the cell that they lie in.
class Grid {
 public:
  Grid(std::span<const Point> points, float side) : points_(points), side_(std::max(side, 1e-30f)) {
    U bits = 6;
    while ((std::size_t(1) << bits) < points.size() && bits < 26) ++bits;
    mask_ = (U(1) << bits) - 1;
    first_.assign(std::size_t(mask_) + 2, 0);
    std::vector<U> cell(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) cell[i] = of(cell_at(points[i].at)), ++first_[cell[i] + 1];
    std::partial_sum(first_.begin(), first_.end(), first_.begin());
    in_.resize(points.size());
    std::vector<U> to(first_.begin(), first_.end() - 1);
    for (std::size_t i = 0; i < points.size(); ++i) in_[to[cell[i]]++] = U(i);
  }
  float side() const { return side_; }
  /// Every point whose cell is `ring` cells from that of `at` along some axis and no more along any; some of others that share a place
  /// with those.
  template <class F>
  void ring(const V3& at, int ring, F&& take) const {
    const auto c = cell_at(at);
    for (int x = -ring; x <= ring; ++x)
      for (int y = -ring; y <= ring; ++y)
        for (int z = -ring; z <= ring; z += std::abs(x) == ring || std::abs(y) == ring || !ring ? 1 : 2 * ring) {
          const std::array<std::int32_t, 3> q{c[0] + x, c[1] + y, c[2] + z};
          const U h = of(q);
          for (U k = first_[h]; k < first_[h + 1]; ++k)
            if (cell_at(points_[in_[k]].at) == q) take(in_[k]);
        }
  }

 private:
  std::array<std::int32_t, 3> cell_at(const V3& p) const { return {std::int32_t(std::floor(p[0] / side_)), std::int32_t(std::floor(p[1] / side_)), std::int32_t(std::floor(p[2] / side_))}; }
  U of(const std::array<std::int32_t, 3>& c) const { return cell_of(c[0], c[1], c[2], mask_); }
  std::span<const Point> points_;
  float side_;
  U mask_ = 0;
  std::vector<U> first_, in_;
};

/// Some of the points, in `order`, none nearer to another that faces its way than the mean of their two distances.
std::vector<U> apart(std::span<const Point> p, const std::vector<float>& far, const std::vector<U>& order) {
  const float side = p.empty() ? 1 : *std::ranges::max_element(far);
  // As the grid above, but filled as it is asked.
  U bits = 6;
  while ((std::size_t(1) << bits) < p.size() && bits < 22) ++bits;
  const U mask = (U(1) << bits) - 1;
  constexpr U kNone = ~U(0);
  std::vector<U> head(std::size_t(mask) + 1, kNone), next(p.size(), kNone), out;
  const auto cell = [&](const V3& at) { return std::array{std::int32_t(std::floor(at[0] / side)), std::int32_t(std::floor(at[1] / side)), std::int32_t(std::floor(at[2] / side))}; };
  for (const U i : order) {
    const auto c = cell(p[i].at);
    bool free = true;
    for (int k = 0; k < 27 && free; ++k)
      for (U j = head[cell_of(c[0] + k % 3 - 1, c[1] + k / 3 % 3 - 1, c[2] + k / 9 - 1, mask)]; j != kNone && free; j = next[j]) {
        const V3 d = p[i].at - p[j].at;
        const float least = .5f * (far[i] + far[j]);
        free = !(dot(d, d) < least * least && dot(p[i].normal, p[j].normal) > .3f);
      }
    if (!free) continue;
    U& at = head[cell_of(c[0], c[1], c[2], mask)];
    next[i] = at, at = i, out.push_back(i);
  }
  return out;
}

/// How far each of `to` is from the nearest other, about.
float spacing(std::span<const Point> to) {
  if (to.size() < 2) return 0;
  double area = 0;
  V3 lo = to[0].at, hi = lo;
  for (const Point& q : to)
    for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], q.at[a]), hi[a] = std::max(hi[a], q.at[a]);
  const V3 wide = hi - lo;
  area = 2 * double(wide[0] * wide[1] + wide[1] * wide[2] + wide[2] * wide[0]);
  const Grid grid(to, float(std::sqrt(std::max(area, 1e-60) / double(to.size()))));
  std::vector<float> all;
  const std::size_t step = std::max<std::size_t>(1, to.size() / 4000);
  for (std::size_t i = 0; i < to.size(); i += step) {
    float best = INFINITY;
    for (int ring = 0; ring < 64 && !(ring && best <= float(ring - 1) * grid.side() * float(ring - 1) * grid.side()); ++ring)
      grid.ring(to[i].at, ring, [&](U j) {
        if (const V3 d = to[i].at - to[j].at; j != i) best = std::min(best, dot(d, d));
      });
    if (std::isfinite(best)) all.push_back(std::sqrt(best));
  }
  return middle(std::move(all));
}
/// For each point the one of `to` that is nearest and faces its way: how far their normals are apart counts as if it were a distance.
std::vector<U> nearest(std::span<const Point> from, std::span<const Point> to) {
  const float apart = spacing(to), lead = 1.2f * apart;
  const Grid grid(to, std::max(1.5f * apart, 1e-12f));
  std::vector<U> out(from.size(), 0);
  for (std::size_t i = 0; i < from.size(); ++i) {
    float best = INFINITY;
    for (int ring = 0; ring < 64; ++ring) {
      if (const float past = float(ring - 1) * grid.side(); ring && best <= past * past) break;
      grid.ring(from[i].at, ring, [&](U j) {
        const V3 d = from[i].at - to[j].at, n = from[i].normal - to[j].normal;
        const float off = dot(d, d) + lead * lead * dot(n, n);
        if (off < best || (off == best && j < out[i])) best = off, out[i] = j;
      });
    }
    if (std::isfinite(best)) continue;
    for (U j = 0; j < to.size(); ++j)
      if (const V3 d = from[i].at - to[j].at; dot(d, d) < best) best = dot(d, d), out[i] = j;
  }
  return out;
}

/// By which part of `far` places may stand at each point: nearer where the skin turns within that distance and further where it is flat, so
/// that there are about as many. `small`: the way of the colour that goes the least far.
std::vector<float> by_relief(std::span<const Point> p, float far, float small) {
  // A part of the points tells of all: about two dozen within the distance.
  const std::size_t step = std::max<std::size_t>(1, p.size() / 200000);
  std::vector<Point> some;
  for (std::size_t i = 0; i < p.size(); i += step) some.push_back(p[i]);
  const Grid grid(some, far);
  const auto mean = [&](const V3& at, float within, auto&& of) {
    double sum = 0, all = 0;
    for (int ring = 0; ring < 2; ++ring)
      grid.ring(at, ring, [&](U j) {
        const V3 d = at - some[j].at;
        if (const float t = 1 - dot(d, d) / (within * within); t > 0)
          if (const auto [value, weight] = of(j, t); weight > 0) sum += double(value) * double(weight), all += double(weight);
      });
    return all > 0 ? sum / all : 0;
  };
  std::vector<float> turns(some.size()), by(some.size()), out(p.size());
  for (std::size_t i = 0; i < some.size(); ++i)
    turns[i] = float(std::sqrt(mean(some[i].at, far, [&](U j, float) {
      const float c = dot(some[i].normal, some[j].normal);
      return std::pair{std::max(2 - 2 * c, 0.f), j != i && c > -.2f ? 1.f : 0.f};
    })));
  double all = 0;
  for (std::size_t i = 0; i < some.size(); ++i) {
    const double a = mean(some[i].at, .7f * far, [&](U j, float t) { return std::pair{turns[j], t}; });
    by[i] = float(std::clamp(.16 / std::max(a, 1e-3), .33, 1.35)), all += 1 / double(by[i] * by[i]);
  }
  const float whole = some.empty() ? 1 : float(std::sqrt(all / double(some.size()))), least = std::max(.3f, .25f * small / far);
  for (float& f : by) f = std::clamp(f * whole, least, std::max(1.6f, least));
  for (std::size_t i = 0; i < p.size(); ++i) {
    const double f = mean(p[i].at, .7f * far, [&](U j, float t) { return std::pair{by[j], t}; });
    out[i] = far * (f > 0 ? float(f) : 1);
  }
  return out;
}

U spread(U x) {  // ten bits, two free after each
  x = (x | x << 16) & 0x30000ffu, x = (x | x << 8) & 0x300f00fu, x = (x | x << 4) & 0x30c30c3u;
  return (x | x << 2) & 0x9249249u;
}
/// In the order of a curve that keeps near to near.
void along(std::vector<U>& which, std::span<const Point> p) {
  V3 lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
  for (const U i : which)
    for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], p[i].at[a]), hi[a] = std::max(hi[a], p[i].at[a]);
  const float wide = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 1e-30f});
  std::vector<std::pair<U, U>> keyed;
  for (const U i : which) {
    std::array<U, 3> q;
    for (std::size_t a = 0; a < 3; ++a) q[a] = U((p[i].at[a] - lo[a]) / wide * 1023);
    keyed.emplace_back(spread(q[0]) | spread(q[1]) << 1 | spread(q[2]) << 2, i);
  }
  std::ranges::sort(keyed);
  for (std::size_t k = 0; k < which.size(); ++k) which[k] = keyed[k].second;
}
}  // namespace

Places places_on(const Skin& skin, const std::array<double, 3>& way, std::uint32_t most) {
  Places out;
  const std::size_t faces = skin.corners.size() / 3;
  std::vector<double> until(faces);
  double all = 0;
  const auto corners = [&](std::size_t t) { return std::array{skin.points[skin.corners[3 * t]], skin.points[skin.corners[3 * t + 1]], skin.points[skin.corners[3 * t + 2]]}; };
  for (std::size_t t = 0; t < faces; ++t) {
    const auto [a, b, c] = corners(t);
    const V3 g = cross(b - a, c - a);
    until[t] = all += .5 * std::sqrt(double(dot(g, g)));
  }
  if (!(all > 0) || !std::isfinite(all) || !most) return out;
  std::array<double, 3> ways = way;
  std::ranges::sort(ways);
  const double far = std::max(.5 * ways[1], std::sqrt(all * .68 / most));

  // Points even over its area, many to a place, of which the places are some.
  const std::size_t n = std::size_t(std::clamp(all / (far * far) * 40, 64., 60. * most));
  std::vector<Point> p(n);
  std::vector<Spot> spot(n);
  Random r{1};
  for (std::size_t i = 0, t = 0; i < n; ++i) {
    const double want = (double(i) + double(r.one())) / double(n) * all;
    while (t + 1 < faces && until[t] <= want) ++t;
    const float s = std::sqrt(r.one()), v = r.one();
    const auto [a, b, c] = corners(t);
    const V3 x = b - a, y = c - a, g = cross(x, y);
    const float one = 1 / std::sqrt(std::max(dot(g, g), 1e-38f));
    spot[i] = {U(t), s * (1 - v), s * v};
    for (std::size_t k = 0; k < 3; ++k) p[i].at[k] = a[k] + x[k] * spot[i].u + y[k] * spot[i].v, p[i].normal[k] = g[k] * one;
  }
  std::vector<float> each = by_relief(p, float(far), float(ways[0]));
  double many = 0;
  for (const float e : each) many += 1 / double(e * e);
  if (const double over = std::sqrt(many / double(n) * all * .68 / most); over > 1)
    for (float& e : each) e *= float(over);
  std::vector<U> kept = apart(p, each, shuffled(n, 2));
  along(kept, p);
  const std::size_t count = kept.size();
  std::vector<Point> at(count);
  std::vector<float> reach(count), area(count, 0);
  for (std::size_t i = 0; i < count; ++i) at[i] = p[kept[i]], reach[i] = each[kept[i]];

  // Whose each point is, and of a place's own those that lie the farthest from each other.
  const std::vector<U> own = nearest(p, at);
  std::vector<U> first(count + 1, 0), of(n);
  for (const U k : own) ++first[k + 1];
  std::partial_sum(first.begin(), first.end(), first.begin());
  {
    std::vector<U> to(first.begin(), first.end() - 1);
    for (std::size_t i = 0; i < n; ++i) of[to[own[i]]++] = U(i);
  }
  out.spots.resize(count * Places::kSpots);
  for (std::size_t k = 0; k < count; ++k) {
    const std::span<const U> mine(of.data() + first[k], first[k + 1] - first[k]);
    area[k] = float(all * double(std::max<std::size_t>(mine.size(), 1)) / double(n));
    std::array<U, Places::kSpots> picked;
    picked.fill(kept[k]);
    for (std::size_t s = 1; s < picked.size(); ++s) {
      float best = 0;
      for (const U i : mine) {
        float least = INFINITY;
        for (std::size_t j = 0; j < s; ++j) {
          const V3 d = p[i].at - p[picked[j]].at;
          least = std::min(least, dot(d, d));
        }
        if (least > best) best = least, picked[s] = i;
      }
    }
    for (std::size_t s = 0; s < picked.size(); ++s) out.spots[k * Places::kSpots + s] = spot[picked[s]];
  }

  // The groups: some of the finer ones, for those about them.
  const auto put = [&](std::span<const Point> nodes, const std::vector<float>& areas, const std::vector<float>* reaches) {
    for (std::size_t i = 0; i < nodes.size(); ++i) out.nodes.push_back({nodes[i].at, reaches ? 1.875f * (*reaches)[i] : 0, nodes[i].normal, areas[i]});
  };
  put(at, area, &reach);
  out.level[1] = U(out.nodes.size());
  std::vector<Point> finer = at, mean = at;
  std::vector<float> fine = reach;
  float wider = 1;
  for (U l = 1; l < Places::kLevels; ++l) {
    wider *= 2.4f;
    std::vector<float> wide = fine;
    for (float& w : wide) w *= wider;
    std::vector<U> some = apart(finer, wide, shuffled(finer.size(), 16 + l));
    std::ranges::sort(some);
    std::vector<Point> next(some.size());
    std::vector<float> its(some.size());
    for (std::size_t i = 0; i < some.size(); ++i) next[i] = finer[some[i]], its[i] = fine[some[i]];
    const std::vector<U> up = nearest(finer, next);
    std::vector<std::array<double, 7>> sum(some.size());  // by area: places, normals, areas
    for (std::size_t i = 0; i < up.size(); ++i) {
      const double a = double(area[i]);
      for (std::size_t k = 0; k < 3; ++k) sum[up[i]][k] += a * double(mean[i].at[k]), sum[up[i]][3 + k] += a * double(mean[i].normal[k]);
      sum[up[i]][6] += a, out.parent.push_back(out.level[l] + up[i]);
    }
    mean.assign(some.size(), {}), area.assign(some.size(), 0);
    for (std::size_t i = 0; i < some.size(); ++i) {
      const auto& s = sum[i];
      const double one = std::max(std::sqrt(s[3] * s[3] + s[4] * s[4] + s[5] * s[5]), 1e-30), whole = std::max(s[6], 1e-60);
      for (std::size_t k = 0; k < 3; ++k) mean[i].at[k] = float(s[k] / whole), mean[i].normal[k] = float(s[3 + k] / one);
      area[i] = float(s[6]);
    }
    put(mean, area, nullptr);
    out.level[l + 1] = U(out.nodes.size());
    finer = std::move(next), fine = std::move(its);
  }
  for (U i = out.level[Places::kLevels - 1]; i < out.level[Places::kLevels]; ++i) out.parent.push_back(i);
  out.first.assign(out.nodes.size() + 1, 0);
  for (U i = 0; i < out.level[Places::kLevels - 1]; ++i) ++out.first[out.parent[i] + 1];
  std::partial_sum(out.first.begin(), out.first.end(), out.first.begin());
  out.members.resize(out.first.back());
  {
    std::vector<U> to(out.first.begin(), out.first.end() - 1);
    for (U i = 0; i < out.level[Places::kLevels - 1]; ++i) out.members[to[out.parent[i]]++] = i;
  }

  // The cells that a point asks one of.
  out.side = 1.2f * middle(reach);
  std::size_t cells = 1024;
  while (cells < 8 * count) cells *= 2;
  out.cells.assign(cells, {0, 0});
  std::vector<std::pair<U, U>> in;  // cell, place
  for (U i = 0; i < count; ++i) {
    const Places::Node& q = out.nodes[i];
    std::array<std::int32_t, 3> lo, hi;
    for (std::size_t k = 0; k < 3; ++k) lo[k] = std::int32_t(std::floor((q.at[k] - q.reach) / out.side)), hi[k] = std::int32_t(std::floor((q.at[k] + q.reach) / out.side));
    for (std::int32_t x = lo[0]; x <= hi[0]; ++x)
      for (std::int32_t y = lo[1]; y <= hi[1]; ++y)
        for (std::int32_t z = lo[2]; z <= hi[2]; ++z) {
          float off = 0;
          for (std::size_t k = 0; const std::int32_t c : {x, y, z}) {
            const float near = std::clamp(q.at[k], float(c) * out.side, float(c + 1) * out.side) - q.at[k];
            off += near * near, ++k;
          }
          if (off < q.reach * q.reach) in.emplace_back(cell_of(x, y, z, U(cells - 1)), i);
        }
  }
  std::ranges::sort(in);
  in.erase(std::unique(in.begin(), in.end()), in.end());  // two cells of one place that a hash puts together
  for (const auto& [cell, place] : in) {
    if (!out.cells[cell][1]++) out.cells[cell][0] = U(out.inside.size());
    out.inside.push_back(place);
  }
  return out;
}

}  // namespace palladion::render::inside
