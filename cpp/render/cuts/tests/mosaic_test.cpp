#include "../src/mosaic.h"

#include <gtest/gtest.h>

#include <map>
#include <random>

namespace {
using namespace palladion::render::cuts;
using I = std::int64_t;
using U = std::uint32_t;

I turn(Point a, Point b, Point c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }

/// Every tile turns left, has its neighbours' word for it, and all together fill the square.
void check(const Mosaic& m) {
  I area = 0;
  const auto tiles = m.tiles();
  for (U t = 0; t < tiles.size(); ++t) {
    const auto& o = tiles[t];
    const I a = turn(m.point(o.v[0]), m.point(o.v[1]), m.point(o.v[2]));
    ASSERT_GT(a, 0) << t;
    area += a;
    for (U k = 0; k < 3; ++k) {
      if (o.next[k] == Mosaic::kNone) continue;
      const auto& n = tiles[o.next[k]];
      U j = 0;
      while (j < 3 && n.v[j] != o.v[(k + 1) % 3]) ++j;
      ASSERT_LT(j, 3u);
      ASSERT_EQ(n.v[(j + 1) % 3], o.v[k]);
      ASSERT_EQ(n.next[j], t);
      ASSERT_EQ(n.cut[j], -o.cut[k]);
      if (!o.cut[k]) ASSERT_EQ(n.state, o.state);
    }
  }
  const I side = 4 * Mosaic::kReach;
  EXPECT_EQ(area, 2 * side * side);
}

int winding(const std::vector<Point>& p, double x, double y) {
  int out = 0;
  for (std::size_t i = 0; i < p.size(); ++i) {
    const Point a = p[i], b = p[(i + 1) % p.size()];
    if ((double(a.y) > y) == (double(b.y) > y)) continue;
    const double at = double(a.x) + (y - double(a.y)) / double(b.y - a.y) * double(b.x - a.x);
    if (at > x) out += b.y > a.y ? 1 : -1;
  }
  return out;
}

int count(const Mosaic& m, const Mosaic::Tile& t, U label) {
  for (const auto& [l, by] : m.state(t))
    if (l == label) return by;
  return 0;
}

TEST(Mosaic, LabelsAreTheOutlinesWindingsHoweverTheyCross) {
  std::mt19937 rng(7);
  for (int round = 0; round < 300; ++round) {
    // Small figures cross in the same few places; large ones hardly ever in a whole number.
    const I reach = round % 3 == 0 ? 6 : round % 3 == 1 ? 1000 : Mosaic::kReach;
    std::uniform_int_distribution<I> at(-reach, reach);
    std::vector<std::vector<Point>> all(1 + round % 4);
    std::vector<Point> points;
    for (auto& o : all)
      for (int k = 0, n = 3 + int(rng() % 12); k < n; ++k) o.push_back({at(rng), at(rng)}), points.push_back(o.back());
    Mosaic m;
    const auto v = m.add(points);
    std::size_t first = 0;
    for (U l = 0; l < all.size(); ++l) {
      for (std::size_t k = 0; k < all[l].size(); ++k) m.edge(v[first + k], v[first + (k + 1) % all[l].size()], {l, 1});
      first += all[l].size();
    }
    m.label({});
    ASSERT_NO_FATAL_FAILURE(check(m)) << round;
    if (reach < 100) continue;  // edges bend by up to one there
    for (const auto& t : m.tiles()) {
      const Point a = m.point(t.v[0]), b = m.point(t.v[1]), c = m.point(t.v[2]);
      // Of thin ones the middle may lie on the other side of an edge that was bent.
      const double longest = std::sqrt(double(std::max({(a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y), (c.x - b.x) * (c.x - b.x) + (c.y - b.y) * (c.y - b.y),
                                                        (a.x - c.x) * (a.x - c.x) + (a.y - c.y) * (a.y - c.y)})));
      if (double(turn(a, b, c)) / longest < 20) continue;
      for (U l = 0; l < all.size(); ++l)
        ASSERT_EQ(count(m, t, l), winding(all[l], double(a.x + b.x + c.x) / 3, double(a.y + b.y + c.y) / 3)) << round;
    }
  }
}

TEST(Mosaic, OutlinesThatShareTheirEdges) {
  Mosaic m;
  const std::vector<Point> p{{0, 0}, {100, 0}, {200, 0}, {200, 100}, {100, 100}, {0, 100}, {100, 50}, {50, 0}};
  const auto v = m.add(p);
  const auto ring = [&](std::initializer_list<U> of, U label, int by) {
    const std::vector<U> o(of);
    for (std::size_t k = 0; k < o.size(); ++k) m.edge(v[o[k]], v[o[(k + 1) % o.size()]], {label, by});
  };
  ring({0, 1, 4, 5}, 0, 1);
  ring({1, 2, 3, 4}, 1, 1);
  ring({0, 2, 3, 5}, 2, 1);
  ring({0, 1, 4, 5}, 3, 1), ring({5, 4, 1, 0}, 3, 1);  // there and back: nothing
  m.label({});
  check(m);
  I area[4]{};
  for (const auto& t : m.tiles())
    for (const auto& [l, by] : m.state(t)) area[l] += by * turn(m.point(t.v[0]), m.point(t.v[1]), m.point(t.v[2])) / 2;
  EXPECT_EQ(area[0], 10000);
  EXPECT_EQ(area[1], 10000);
  EXPECT_EQ(area[2], 20000);
  EXPECT_EQ(area[3], 0);
}
}  // namespace
