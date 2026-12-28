#include "start.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>

namespace palladion::sim::liquid {
namespace {

using gas::D3;

std::uint32_t mixed(std::uint32_t x) {
  x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
  return x ^ x >> 16;
}

struct Walls {
  const Liquid& l;
  const gas::Shapes& shapes;
  std::span<const gas::Where> at;
  double sheet, e;
  double far(const D3& x) const {
    double d = 1e9;
    for (const std::uint32_t k : l.bodies) {
      if (at[k].scale == 0) continue;
      // Roughly first: a mesh's exact distance is only asked for near it.
      double f = gas::far_from(shapes, k, at[k], x);
      if (f < d + 12 * e) f = gas::far_from(shapes, k, at[k], x, true);
      d = std::min(d, l.shapes[k].open ? std::abs(f) - sheet : f);
    }
    return d;
  }
  bool parted(const D3& a, const D3& b) const {
    const double n = std::hypot(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
    for (double s = 0; s < n;) {
      const double t = s / n, d = far({a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]), a[2] + t * (b[2] - a[2])});
      if (d < 0) return true;
      if (d > n - s) return false;
      s += std::max(d, .05 * e);
    }
    return far(b) < 0;
  }
};

/// The largest hollow of a vessel that would hold water: a place at its bottom, and from where to where it is.
struct Hollow {
  D3 from{};
  double bottom = 0, brim = 0;
};
Hollow hollow_of(const Walls& walls, std::span<const std::uint32_t> of) {
  // From all round its box inwards, the lowest first: water in a place stands as high as the highest place of the lowest way out.
  constexpr double kAcross = 64;
  D3 low{1e300, 1e300, 1e300}, high{-1e300, -1e300, -1e300};
  for (const std::uint32_t k : of)
    for (std::size_t c = 0; c < 8 && walls.at[k].scale > 0; ++c) {
      const auto& b = walls.shapes.boxes[k];
      const D3 x = gas::rows(walls.at[k].to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]});
      for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], x[a]), high[a] = std::max(high[a], x[a]);
    }
  if (low[0] > high[0]) throw std::runtime_error("the vessel that a liquid is to fill isn't there as it begins");
  const double e = std::max(walls.e, std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]}) / kAcross);
  std::array<std::int32_t, 3> n;
  for (std::size_t a = 0; a < 3; ++a) n[a] = std::int32_t(std::ceil((high[a] - low[a]) / e)) + 4, low[a] -= 2 * e;
  const auto middle = [&](const Place& p) { return D3{low[0] + (p[0] + .5) * e, low[1] + (p[1] + .5) * e, low[2] + (p[2] + .5) * e}; };
  const auto at = [&](const Place& p) { return std::size_t(p[0]) + std::size_t(n[0]) * (std::size_t(p[1]) + std::size_t(n[1]) * std::size_t(p[2])); };
  std::vector<std::int32_t> stands(std::size_t(n[0]) * std::size_t(n[1]) * std::size_t(n[2]), INT32_MAX);
  using Next = std::pair<std::int32_t, Place>;
  std::priority_queue<Next, std::vector<Next>, std::greater<>> next;
  Place p;
  for (p[2] = 0; p[2] < n[2]; ++p[2])
    for (p[1] = 0; p[1] < n[1]; ++p[1])
      for (p[0] = 0; p[0] < n[0]; ++p[0])
        if (p[0] == 0 || p[1] == 0 || p[2] == 0 || p[0] == n[0] - 1 || p[1] == n[1] - 1 || p[2] == n[2] - 1)
          if (walls.far(middle(p)) > 0) stands[at(p)] = p[2], next.push({p[2], p});
  const auto beside = [&](const Place& q, const auto& f) {
    for (std::size_t a = 0; a < 3; ++a)
      for (const std::int32_t by : {-1, 1}) {
        Place r = q;
        r[a] += by;
        if (r[a] >= 0 && r[a] < n[a]) f(r);
      }
  };
  while (!next.empty()) {
    const auto [high_, q] = next.top();
    next.pop();
    beside(q, [&, high_ = high_, &q = q](const Place& r) {
      if (stands[at(r)] != INT32_MAX || walls.far(middle(r)) <= 0 || walls.parted(middle(q), middle(r))) return;
      stands[at(r)] = std::max(high_, r[2]), next.push({stands[at(r)], r});
    });
  }
  // What stands higher than it lies is under water; what hangs together of that is a hollow.
  std::vector<char> seen(stands.size(), 0);
  Hollow best;
  std::size_t most = 0;
  for (p[2] = 0; p[2] < n[2]; ++p[2])
    for (p[1] = 0; p[1] < n[1]; ++p[1])
      for (p[0] = 0; p[0] < n[0]; ++p[0]) {
        const auto wet = [&](const Place& q) { return stands[at(q)] != INT32_MAX && stands[at(q)] > q[2]; };
        if (seen[at(p)] || !wet(p)) continue;
        std::vector<Place> all{p};
        seen[at(p)] = 1;
        for (std::size_t i = 0; i < all.size(); ++i)
          beside(Place(all[i]), [&](const Place& r) {
            if (!seen[at(r)] && wet(r) && stands[at(r)] == stands[at(p)]) seen[at(r)] = 1, all.push_back(r);
          });
        if (all.size() <= most) continue;
        most = all.size(), best = {middle(p), low[2] + p[2] * e, low[2] + (stands[at(p)] + .5) * e};  // the first is the lowest
      }
  if (most < 8) throw std::runtime_error("the vessel that a liquid is to fill has no hollow that holds one, as it stands when it begins, or its walls have a hole");
  return best;
}

}  // namespace

Dry dry_in(const Liquid& l, const gas::Shapes& shapes, std::span<const gas::Where> at, double sheet, const Place& low, const Place& high) {
  const double e = l.cell / 2;
  const Walls walls{l, shapes, at, sheet, e};
  Dry out;
  Place lo{INT32_MAX, INT32_MAX, INT32_MAX}, hi{INT32_MIN, INT32_MIN, INT32_MIN};
  for (const std::uint32_t k : l.bodies)
    for (std::size_t c = 0; c < 8 && at[k].scale > 0; ++c) {
      const auto& b = shapes.boxes[k];
      const D3 x = gas::rows(at[k].to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]});
      for (std::size_t a = 0; a < 3; ++a) lo[a] = std::min(lo[a], std::int32_t(std::floor(x[a] / e)) - 2), hi[a] = std::max(hi[a], std::int32_t(std::floor(x[a] / e)) + 3);
    }
  for (std::size_t a = 0; a < 3; ++a) lo[a] = std::max(lo[a], low[a]), hi[a] = std::min(hi[a], high[a]);
  if (lo[0] >= hi[0] || lo[1] >= hi[1] || lo[2] >= hi[2]) return out;
  for (std::size_t a = 0; a < 3; ++a) out.wide[a] = hi[a] - lo[a];
  out.low = lo;
  const std::size_t all = std::size_t(out.wide[0]) * std::size_t(out.wide[1]) * std::size_t(out.wide[2]);
  out.dry.assign(all, 1);
  const auto middle = [&](const Place& p) { return D3{(p[0] + .5) * e, (p[1] + .5) * e, (p[2] + .5) * e}; };
  const auto of = [&](const Place& p) { return std::size_t(p[0] - lo[0]) + std::size_t(out.wide[0]) * (std::size_t(p[1] - lo[1]) + std::size_t(out.wide[1]) * std::size_t(p[2] - lo[2])); };
  const std::int32_t top = std::min(hi[2] - 1, std::int32_t(std::floor(l.sea.level / e)) - 1);  // in what lies no higher than the level it goes from the box's sides inwards
  std::vector<Place> next;
  Place p;
  for (p[2] = lo[2]; p[2] <= top; ++p[2])
    for (p[1] = lo[1]; p[1] < hi[1]; ++p[1])
      for (p[0] = lo[0]; p[0] < hi[0]; ++p[0])
        if ((p[0] == lo[0] || p[1] == lo[1] || p[2] == lo[2] || p[0] == hi[0] - 1 || p[1] == hi[1] - 1) && walls.far(middle(p)) > 0) out.dry[of(p)] = 0, next.push_back(p);
  while (!next.empty()) {
    const Place q = next.back();
    next.pop_back();
    for (std::size_t a = 0; a < 3; ++a)
      for (const std::int32_t by : {-1, 1}) {
        Place r = q;
        r[a] += by;
        if (r[a] < lo[a] || r[a] >= hi[a] || r[2] > top || !out.dry[of(r)] || walls.far(middle(r)) <= 0 || walls.parted(middle(q), middle(r))) continue;
        out.dry[of(r)] = 0, next.push_back(r);
      }
  }
  // A crest above the level stands where there is water beneath it, or where nothing lies below.
  for (p[2] = std::max(top + 1, lo[2]); p[2] < hi[2]; ++p[2])
    for (p[1] = lo[1]; p[1] < hi[1]; ++p[1])
      for (p[0] = lo[0]; p[0] < hi[0]; ++p[0]) out.dry[of(p)] = top < lo[2] ? 0 : out.dry[of({p[0], p[1], top})];
  return out;
}

Start start_of(const Liquid& l, const gas::Shapes& shapes, std::span<const gas::Where> at, double sheet) {
  Start out;
  const double e = l.cell / 2, none = 3 * l.cell;
  const Walls walls{l, shapes, at, sheet, e};
  const auto middle = [&](const Place& p) { return D3{(p[0] + .5) * e, (p[1] + .5) * e, (p[2] + .5) * e}; };
  const auto lower = [&](const Place& p, double d) {
    const auto [i, is_new] = out.far.try_emplace(p, float(d));
    if (!is_new) i->second = std::min(i->second, float(d));
  };
  const std::size_t most = std::size_t(l.particles) * 2;
  double bottom = 1e300;  // of all that is in its way
  for (const std::uint32_t k : l.bodies)
    for (std::size_t c = 0; c < 8; ++c) {
      const auto& b = shapes.boxes[k];
      if (at[k].scale > 0) bottom = std::min(bottom, gas::rows(at[k].to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]})[2]);
    }
  for (LiquidFill f : l.fills) {
    if (!f.vessel.empty()) {
      if (std::ranges::any_of(f.vessel, [&](std::uint32_t k) { return k >= l.shapes.size(); })) throw std::runtime_error("the liquid fills a vessel that there is not");
      const Hollow h = hollow_of(walls, f.vessel);
      for (std::size_t a = 0; a < 3; ++a) f.from[a] = float(h.from[a]);
      if (f.litres <= 0) f.level = h.bottom + f.level * (h.brim - h.bottom);
    }
    if (f.shape >= 0) {
      const std::uint32_t k = std::uint32_t(f.shape);
      if (k >= l.shapes.size() || at[k].scale == 0 || l.shapes[k].open) throw std::runtime_error("the liquid fills a shape that there is not, or that has no inside");
      Place low, high;
      for (std::size_t a = 0; a < 3; ++a) low[a] = INT32_MAX, high[a] = INT32_MIN;
      for (std::size_t c = 0; c < 8; ++c) {
        const auto& b = shapes.boxes[k];
        const D3 x = gas::rows(at[k].to, {b[c & 1][0], b[c >> 1 & 1][1], b[c >> 2 & 1][2]});
        for (std::size_t a = 0; a < 3; ++a) low[a] = std::min(low[a], std::int32_t(std::floor((x[a] - none) / e))), high[a] = std::max(high[a], std::int32_t(std::floor((x[a] + none) / e)));
      }
      if (double(high[0] - low[0]) * (high[1] - low[1]) * (high[2] - low[2]) > 4. * double(most)) throw std::runtime_error("the liquid's cells of " + std::to_string(l.cell) + " m are too fine for so much of it; make them longer");
      Place p;
      for (p[2] = low[2]; p[2] <= high[2]; ++p[2])
        for (p[1] = low[1]; p[1] <= high[1]; ++p[1])
          for (p[0] = low[0]; p[0] <= high[0]; ++p[0])
            if (const double d = gas::far_from(shapes, k, at[k], middle(p), true); d < none) lower(p, d);
      continue;
    }
    // The hollow round a place, from its lowest place up: what lies lowest of all that can be reached is taken next.
    using Next = std::pair<std::int32_t, Place>;
    std::priority_queue<Next, std::vector<Next>, std::greater<>> next;
    std::unordered_set<Place, PlaceHash> asked;
    // It begins at the nearest place of the grid that is seen from there: the one it lies in may have its middle in a wall.
    const D3 from{f.from[0], f.from[1], f.from[2]};
    Place seed{};
    double nearest = 1e300;
    for (std::int32_t i = 0; i < 343 && walls.far(from) > 0; ++i) {
      const Place q{std::int32_t(std::floor(from[0] / e)) + i % 7 - 3, std::int32_t(std::floor(from[1] / e)) + i / 7 % 7 - 3, std::int32_t(std::floor(from[2] / e)) + i / 49 - 3};
      const D3 x = middle(q);
      const double d = std::hypot(x[0] - from[0], x[1] - from[1], x[2] - from[2]);
      if (d < nearest && walls.far(x) > 0 && !walls.parted(from, x)) nearest = d, seed = q;
    }
    if (nearest == 1e300) throw std::runtime_error("the place from which a liquid is to fill a hollow lies in what holds it");
    next.push({seed[2], seed}), asked.insert(seed);
    std::vector<Place> taken;
    std::int32_t up = INT32_MIN, lowest = INT32_MAX;
    std::size_t before = 0;  // how many lie below the layer that is being filled
    const double want = f.litres > 0 ? f.litres * 1e-3 / (e * e * e) : 1e300;
    double level = f.litres > 0 ? 0 : f.level;
    bool rose = false;
    const auto holds = [&] { char s[32]; std::snprintf(s, sizeof s, "%.3g", double(before) * e * e * e * 1e3); return std::string(s); };
    while (!next.empty()) {
      const Place p = next.top().second;
      if (p[2] > up) {  // a layer is full
        if (double(taken.size()) >= want) {
          level = (up + (want - double(before)) / double(std::max<std::size_t>(taken.size() - before, 1))) * e;
          break;
        }
        if (f.litres <= 0 && p[2] * e >= level) break;
        if (up != INT32_MIN) rose = rose || !taken.empty();
        before = taken.size(), up = p[2];
      }
      next.pop();
      if (rose && p[2] < lowest - 2) throw std::runtime_error("a hollow holds " + holds() + " litres, then it runs over: less has to be asked for");
      if (p[2] * e < bottom - 4 * l.cell) throw std::runtime_error("what is to hold a liquid has a hole, or is no vessel: it runs out below");
      if (!rose) lowest = std::min(lowest, p[2]);
      taken.push_back(p);
      if (taken.size() > most) throw std::runtime_error("the liquid's cells of " + std::to_string(l.cell) + " m are too fine for so much of it; make them longer");
      for (std::size_t a = 0; a < 3; ++a)
        for (const std::int32_t by : {-1, 1}) {
          Place q = p;
          q[a] += by;
          if (asked.contains(q) || walls.far(middle(q)) <= 0 || walls.parted(middle(p), middle(q))) continue;
          asked.insert(q), next.push({q[2], q});
        }
    }
    if (next.empty() && double(taken.size()) < want && f.litres > 0) throw std::runtime_error("a hollow holds " + holds() + " litres and is closed: less has to be asked for");
    for (const Place& p : taken) lower(p, middle(p)[2] - level);
    // And the air above it, as far as it is asked how far the surface is, and no further aside: a cup that is nearly full has the whole room above its brim.
    std::vector<Place> air, next_air;
    for (const Place& p : taken)
      if (middle(p)[2] > level - 2 * e) air.push_back(p);
    for (int far = 0; far < 2 * int(std::ceil(none / e)) && !air.empty(); ++far, air = std::exchange(next_air, {}))
      for (const Place& p : air)
        for (std::size_t a = 0; a < 3; ++a)
          for (const std::int32_t by : {-1, 1}) {
            Place q = p;
            q[a] += by;
            const double d = middle(q)[2] - level;
            if (d < 0 || d > none || out.far.contains(q) || walls.far(middle(q)) <= 0 || walls.parted(middle(p), middle(q))) continue;
            if (out.far.size() > most) break;
            lower(q, d), next_air.push_back(q);
          }
  }
  std::vector<Place> all;
  for (const auto& [p, d] : out.far)
    if (d < e) all.push_back(p);
  std::ranges::sort(all, [](const Place& a, const Place& b) { return std::array{a[2], a[1], a[0]} < std::array{b[2], b[1], b[0]}; });
  for (const Place& p : all) {
    const std::uint32_t h = mixed(std::uint32_t(p[0]) * 73856093u ^ std::uint32_t(p[1]) * 19349663u ^ std::uint32_t(p[2]) * 83492791u);
    D3 x = middle(p), o{};
    for (std::size_t a = 0; a < 3; ++a) o[a] = .5 * (double(h >> 10 * a & 1023) / 1024 - .5) * e, x[a] += o[a];
    // The surface there: along z it is the level's, elsewhere what lies beside says it.
    double d = out.far.at(p);
    for (std::size_t a = 0; a < 3; ++a) {
      Place q = p;
      q[a] += o[a] < 0 ? -1 : 1;
      if (const auto i = out.far.find(q); i != out.far.end()) d += (i->second - out.far.at(p)) * std::abs(o[a]) / e;
    }
    if (d < 0 && walls.far(x) > 0) out.particles.push_back({float(x[0]), float(x[1]), float(x[2])});
  }
  if (out.particles.empty()) throw std::runtime_error("nothing of the liquid is there as it begins");
  if (out.particles.size() > l.particles) throw std::runtime_error("the liquid's cells of " + std::to_string(l.cell) + " m are too fine for so much of it; make them longer");
  return out;
}

}  // namespace palladion::sim::liquid
