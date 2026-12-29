#include "palladion/eval/ground.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <queue>
#include <vector>

namespace palladion::eval {
namespace {

constexpr std::array<int, 8> kX{1, 1, 0, -1, -1, -1, 0, 1}, kY{0, 1, 1, 1, 0, -1, -1, -1};

/// Numbers by a place and a count alone (Steele and others, "SplitMix", 2014).
double number(std::uint64_t seed, std::uint64_t k) {
  std::uint64_t z = seed * 0x9e3779b97f4a7c15u + (k + 1) * 0xd1342543de82ef95u;
  z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9u, z = (z ^ z >> 27) * 0x94d049bb133111ebu;
  return double((z ^ z >> 31) >> 11) * 0x1p-53;
}

/// How water leaves every place: over the lowest rims, without a way back. `order` is that in which it is reached from the ends of the rivers.
struct Ways {
  std::vector<std::uint32_t> order, to;  // `to`: where a place's water goes on; its own number at an end
  std::vector<double> level;             // as high as the water stands before it runs on
};

Ways ways(const Lattice& on, std::span<const double> height, std::uint32_t seed) {
  const std::size_t n = on.across * on.along;
  Ways w{{}, std::vector<std::uint32_t>(n), std::vector<double>(height.begin(), height.end())};
  w.order.reserve(n);
  struct Edge {
    double level;
    std::uint32_t turn, place;
    bool operator<(const Edge& o) const { return level != o.level ? level > o.level : turn > o.turn; }
  };
  std::priority_queue<Edge> open;
  std::vector<std::uint32_t> when(n, ~0u);  // in which turn it was reached
  std::vector<bool> reached(n);
  std::uint32_t turn = 0;
  for (std::size_t y = 0; y < on.along; ++y)
    for (std::size_t x = 0; x < on.across; ++x)
      if (!x || !y || x + 1 == on.across || y + 1 == on.along) {
        const auto k = std::uint32_t(y * on.across + x);
        w.to[k] = k, reached[k] = true, open.push({height[k], turn++, k});
      }
  while (!open.empty()) {
    const std::uint32_t k = open.top().place;
    open.pop();
    if (when[k] != ~0u) continue;  // by a lower way before
    when[k] = std::uint32_t(w.order.size()), w.order.push_back(k);
    const int x = int(k % on.across), y = int(k / on.across);
    const bool end = w.to[k] == k;
    double best = 0;
    std::uint32_t to = w.to[k];
    for (std::size_t d = 0; d < 8; ++d) {
      const int i = x + kX[d], j = y + kY[d];
      if (i < 0 || j < 0 || i >= int(on.across) || j >= int(on.along)) continue;
      const std::uint32_t o = std::uint32_t(j) * std::uint32_t(on.across) + std::uint32_t(i);
      if (when[o] != ~0u && !end) {
        // The steepest way down, among those that are reached; somewhat by chance, or all rivers run along the rows.
        const double slope = (w.level[k] - w.level[o]) / (d & 1 ? std::numbers::sqrt2 : 1) * (0.6 + 0.8 * number(seed, k * std::uint64_t(8) + d));
        if (slope > best) best = slope, to = o;
      }
      if (when[o] != ~0u) continue;
      // Over standing water the way is a little longer here than there, or rivers and the ridges between them would run straight over what was flat.
      const double chance = number(seed ^ 0x5bd1e995u, o), level = std::max(w.level[k] + 1e-6 * on.cell * (d & 1 ? std::numbers::sqrt2 : 1) * (0.2 + 3 * chance * chance), height[o]);
      if (!reached[o] || level < w.level[o]) reached[o] = true, w.to[o] = k, w.level[o] = level, open.push({level, turn++, o});
    }
    w.to[k] = to;
  }
  return w;
}

double apart(const Lattice& on, std::uint32_t a, std::uint32_t b) {
  return on.cell * (a % on.across != b % on.across && a / on.across != b / on.across ? std::numbers::sqrt2 : 1);
}

/// 0 in a soft layer and 1 in a hard one, with a narrow border.
double layer(double height, double bed) {
  const double t = height / bed - std::floor(height / bed);
  const auto over = [](double a, double b, double x) { const double s = std::clamp((x - a) / (b - a), 0.0, 1.0); return s * s * (3 - 2 * s); };
  return over(0.50, 0.58, t) * (1 - over(0.92, 1.0, t));
}

void slide(const Lattice& on, std::span<const double> steepest, std::span<double> height, std::span<double> soil, std::vector<double>& moved) {
  moved.assign(height.size(), 0.0);
  for (std::size_t y = 0; y < on.along; ++y)
    for (std::size_t x = 0; x < on.across; ++x) {
      const std::size_t k = y * on.across + x;
      for (const std::size_t d : {0u, 1u, 2u, 3u}) {  // each pair once
        const std::ptrdiff_t i = std::ptrdiff_t(x) + kX[d], j = std::ptrdiff_t(y) + kY[d];
        if (i < 0 || i >= std::ptrdiff_t(on.across) || j >= std::ptrdiff_t(on.along)) continue;
        const std::size_t o = std::size_t(j) * on.across + std::size_t(i), high = height[k] > height[o] ? k : o, low = high == k ? o : k;
        const double over = height[high] - height[low] - steepest[high] * on.cell * (d & 1 ? std::numbers::sqrt2 : 1);
        if (over > 0) moved[high] -= 0.11 * over, moved[low] += 0.11 * over;
      }
    }
  for (std::size_t y = 1; y + 1 < on.along; ++y)
    for (std::size_t x = 1; x + 1 < on.across; ++x) {
      const std::size_t k = y * on.across + x;
      height[k] += moved[k];
      if (!soil.empty()) soil[k] = std::max(0.0, soil[k] + moved[k]);
    }
}

}  // namespace

void rivers(const Lattice& on, const Rising& by, std::span<const double> rise, std::span<const double> sunk, std::span<double> height, std::span<double> area) {
  const double cell = on.cell * on.cell;
  std::vector<double> steepest(height.size(), by.steepest), moved;
  for (int step = 0; step < by.steps; ++step) {
    for (std::size_t k = 0; k < height.size(); ++k) {
      const std::size_t x = k % on.across, y = k / on.across;
      if (x && y && x + 1 < on.across && y + 1 < on.along) height[k] += rise[k] * by.time;
    }
    const Ways w = ways(on, height, by.seed + std::uint32_t(step) / 8);
    std::ranges::fill(area, cell);
    for (std::size_t k = w.order.size(); k-- > 0;)
      if (const std::uint32_t at = w.order[k]; w.to[at] != at) area[w.to[at]] += area[at];
    for (const std::uint32_t at : w.order) {
      const std::uint32_t to = w.to[at];
      if (to == at) continue;
      double gives = 1;
      if (by.bed > 0) {
        const double hard = layer(height[at] + sunk[at], by.bed);
        gives = 1 - by.hard * hard;
        steepest[at] = by.steepest * (1 + 7 * by.hard * hard);
      }
      const double cut = gives * by.time * std::sqrt(area[at]) / apart(on, at, to);
      // The height after the step, by that of the place below after it; a hollow fills to its rim.
      height[at] = height[at] > height[to] ? (height[at] + cut * height[to]) / (1 + cut) : std::max(height[at], height[to] + 1e-6 * on.cell);
    }
    for (int k = 0; k < 2; ++k) slide(on, steepest, height, {}, moved);
  }
}

void rain(const Lattice& on, const Rain& by, std::span<double> height, std::span<double> soil) {
  const double wide = double(on.across - 1), deep = double(on.along - 1);
  for (std::size_t k = 0; k < by.drops; ++k) {
    double x = 1 + number(by.seed, 2 * k) * (wide - 2), y = 1 + number(by.seed, 2 * k + 1) * (deep - 2);
    double goesX = 0, goesY = 0, fast = 1, water = 1, load = 0;
    for (int hop = 0; hop < by.hops; ++hop) {
      const auto i = std::size_t(x), j = std::size_t(y);
      const double u = x - double(i), v = y - double(j);
      const std::size_t at = j * on.across + i;
      const double a = height[at], b = height[at + 1], c = height[at + on.across], d = height[at + on.across + 1];
      const double downX = (a - b) * (1 - v) + (c - d) * v, downY = (a - c) * (1 - u) + (b - d) * u, steep = std::hypot(downX, downY);
      const double here = a * (1 - u) * (1 - v) + b * u * (1 - v) + c * (1 - u) * v + d * u * v;
      if (steep > 1e-12) goesX = 0.35 * goesX + downX / steep, goesY = 0.35 * goesY + downY / steep;
      const double goes = std::hypot(goesX, goesY);
      if (goes < 1e-9) break;
      goesX /= goes, goesY /= goes;
      const double nextX = x + goesX, nextY = y + goesY;
      if (nextX < 1 || nextY < 1 || nextX >= wide - 1 || nextY >= deep - 1) break;  // over the edge, with all it carries
      const auto p = std::size_t(nextX), q = std::size_t(nextY);
      const double r = nextX - double(p), s = nextY - double(q);
      const std::size_t to = q * on.across + p;
      const double there = height[to] * (1 - r) * (1 - s) + height[to + 1] * r * (1 - s) + height[to + on.across] * (1 - r) * s + height[to + on.across + 1] * r * s;
      const double falls = here - there, holds = std::max(falls, 0.0) * fast * water * by.holds;
      double takes;  // below 0 what it leaves
      if (falls < 0) takes = -std::min(load, -falls);
      else takes = load > holds ? -by.lays * (load - holds) : std::min(by.cuts * (holds - load), 0.5 * falls);
      if (takes < 0) {
        const std::array<double, 4> share{(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v};
        const std::array<std::size_t, 4> of{at, at + 1, at + on.across, at + on.across + 1};
        for (std::size_t n = 0; n < 4; ++n) height[of[n]] -= takes * share[n], soil[of[n]] -= takes * share[n];
      } else if (takes > 0) {  // from the nine places about it, so that it leaves no pinholes
        const auto m = std::size_t(x + 0.5), n = std::size_t(y + 0.5);
        const double e = x - double(m), f = y - double(n);
        const std::array<double, 3> across{0.5 * (0.5 - e) * (0.5 - e), 0.75 - e * e, 0.5 * (0.5 + e) * (0.5 + e)},
            along{0.5 * (0.5 - f) * (0.5 - f), 0.75 - f * f, 0.5 * (0.5 + f) * (0.5 + f)};
        for (std::size_t h = 0; h < 3; ++h)
          for (std::size_t g = 0; g < 3; ++g) {
            const std::size_t o = (n + h - 1) * on.across + m + g - 1;
            height[o] -= takes * across[g] * along[h], soil[o] = std::max(0.0, soil[o] - takes * across[g] * along[h]);
          }
      }
      load += takes;
      if (falls < 0 && load <= 0) break;  // it stands in a hollow
      fast = std::sqrt(std::max(0.0, fast * fast * 0.96 + falls / on.cell)), water *= 0.985;
      x = nextX, y = nextY;
    }
  }
}

void slides(const Lattice& on, std::span<const double> steepest, int times, std::span<double> height, std::span<double> soil) {
  std::vector<double> moved;
  for (int k = 0; k < times; ++k) slide(on, steepest, height, soil, moved);
}

void drains(const Lattice& on, std::span<const double> height, std::span<double> area) {
  const Ways w = ways(on, height, 0);
  std::ranges::fill(area, 1.0);
  for (std::size_t k = w.order.size(); k-- > 0;) {
    const std::uint32_t at = w.order[k];
    if (w.to[at] == at) continue;
    const int x = int(at % on.across), y = int(at / on.across);
    std::array<double, 8> share{};
    double all = 0;
    for (std::size_t d = 0; d < 8; ++d) {  // no end of a river is reached here, so all eight are there
      const std::size_t o = std::size_t(y + kY[d]) * on.across + std::size_t(x + kX[d]);
      const double down = (w.level[at] - w.level[o]) / (d & 1 ? std::numbers::sqrt2 : 1);
      if (down > 0) all += share[d] = std::pow(down, 1.1);
    }
    if (all <= 0) {
      area[w.to[at]] += area[at];
      continue;
    }
    for (std::size_t d = 0; d < 8; ++d)
      if (share[d] > 0) area[std::size_t(y + kY[d]) * on.across + std::size_t(x + kX[d])] += area[at] * share[d] / all;
  }
}

}  // namespace palladion::eval
