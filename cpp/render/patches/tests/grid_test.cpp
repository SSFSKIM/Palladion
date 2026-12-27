// Triangles by the picture on the processor (grid.h): no crack between patches, to the bit; L never above the level of a
// patch; how many triangles the trial's surfaces take and how far they are off
// (docs/doperpowers/ledgers/2026-12-25-triangles-by-the-picture-trial.md); and what a camera's small step moves.
#include <algorithm>
#include <chrono>
#include <map>
#include <random>
#include <set>
#include <unordered_map>

#include "world.h"

namespace palladion::render::patches {
namespace {
using testing::Made;
using testing::Shape;
using testing::eye_of;
using F2 = std::array<float, 2>;

struct Side {
  std::vector<F2> line;  // where the points of a patch's edge stand, those that stand together once
};
std::vector<F2> edge(const Grid& g, U i0, U k0, U di, U dk, U n) {
  std::vector<F2> out;
  for (U x = 0; x <= n; ++x) {
    const F2 p = slide(g, i0 + di * x, k0 + dk * x);
    if (out.empty() || out.back() != p) out.push_back(p);
  }
  return out;
}

/// Every edge of every patch against the patches on its other side, in whole numbers and 32 bits.
struct Cracks {
  long edges = 0, broken = 0;
  std::map<int, long> by_difference;
};
Cracks cracks(const Grid& g) {
  std::map<std::array<U, 3>, bool> have;
  for (const Grid::Patch& p : g.patches) have[{p.level, p.a, p.b}] = true;
  Cracks out;
  for (const Grid::Patch& p : g.patches)
    for (int side = 0; side < 4; ++side) {
      const U na = g.range.bases[0] << p.level, nb = g.range.bases[1] << p.level;
      std::int64_t a = std::int64_t(p.a) + (side == 0 ? -1 : side == 1 ? 1 : 0), b = std::int64_t(p.b) + (side == 2 ? -1 : side == 3 ? 1 : 0);
      bool turned = false;  // over an end that closes
      if (a < 0 || a >= na) {
        if (!g.range.closed[0]) continue;
        a = (a + na) % na, turned = true;
      }
      if (b < 0 || b >= nb) {
        if (!g.range.closed[1]) continue;
        b = (b + nb) % nb, turned = true;
      }
      // The finer one asks: whoever has this neighbour, or one it is part of.
      U level = p.level;
      while (level && !have.contains({level, U(a), U(b)})) --level, a >>= 1, b >>= 1;
      if (!have.contains({level, U(a), U(b)})) continue;
      ++out.edges, ++out.by_difference[int(p.level - level)];
      const U w = 1u << (kUnit - p.level), cell = w / kCells;
      const bool along_v = side < 2;
      const U i = p.a * w + (side == 1 ? w : 0), k = p.b * w + (side == 3 ? w : 0);
      const std::vector<F2> mine = along_v ? edge(g, i, k, 0, cell, kCells) : edge(g, i, k, cell, 0, kCells);
      // The same stretch by the coarser one's points, from its side of an end.
      const U wide = 1u << (kUnit - level), step = std::max(wide / kCells, 1u);
      const U on = along_v ? (side == 0 ? U(a + 1) * wide : U(a) * wide) : (side == 2 ? U(b + 1) * wide : U(b) * wide);
      const U from = along_v ? k : i;
      std::vector<F2> theirs;
      const U first = from / step * step, last = (from + w + step - 1) / step * step;
      for (U x = first; x <= last; x += step) {
        const F2 q = along_v ? slide(g, on, x) : slide(g, x, on);
        if (theirs.empty() || theirs.back() != q) theirs.push_back(q);
      }
      // What a finer edge stands on: all of its points are the coarser one's, or lie on one cell of it.
      const auto same = [&](const F2& p, const F2& q) { return along_v ? p[1] == q[1] && (turned || p[0] == q[0]) : p[0] == q[0] && (turned || p[1] == q[1]); };
      bool ok = true;
      for (const F2& q : mine) ok &= std::ranges::any_of(theirs, [&](const F2& t) { return same(q, t); });
      if (w >= step) ok &= mine.size() == theirs.size();
      if (!ok) ++out.broken;
    }
  return out;
}

TEST(Grid, PatchesOfAllLevelsMeetWithoutACrackToTheBit) {
  long edges = 0;
  std::map<int, long> by;
  for (const Shape& s : eval::testing::shapes()) {
    const Made m(s);
    for (const double t : {0., .37, 1.}) {
      const double time = s.morphs ? t : s.time + 2 * t;
      const Grid g = m.grid(time, eye_of(s.flight(t), 1080), {.smallest = 16});
      const Cracks c = cracks(g);
      EXPECT_EQ(c.broken, 0) << s.name << " at " << t << ", of " << c.edges;
      edges += c.edges;
      for (const auto& [d, n] : c.by_difference) by[d] += n;
    }
  }
  printf("%ld edges;", edges);
  for (const auto& [d, n] : by) printf(" %ld between patches %d levels apart,", n, d);
  printf(" none with a crack\n");
  EXPECT_GT(by[1], 1000);
}

TEST(Grid, ACrackIsFoundWhereThereIsOne) {
  const auto all = eval::testing::shapes();
  const Shape& s = all[0];
  Grid g = Made(s).grid(0, eye_of(s.flight(0), 1080), {.smallest = 16});
  ASSERT_EQ(cracks(g).broken, 0);
  // A table that says more than what the patches were chosen by.
  for (Grid::Point& p : g.points) p.level += .5f;
  EXPECT_GT(cracks(g).broken, 0);
}

TEST(Grid, NowhereIsLAboveTheLevelOfThePatchThere) {
  for (const Shape& s : eval::testing::shapes()) {
    const Made m(s);
    const Grid g = m.grid(s.time, eye_of(s.flight(0), 1080), {.smallest = 16});
    float over = -100;
    for (const Grid::Patch& p : g.patches) {
      if (p.level == kTop) continue;
      const U w = 1u << (kUnit - p.level);
      for (U k = 0; k <= 32; k += 3)
        for (U i = 0; i <= 32; i += 3) {
          const auto held = [&](U x, int way) { return g.range.closed[std::size_t(way)] && x == g.range.bases[std::size_t(way)] << kUnit ? 0u : x; };
          over = std::max(over, g.level_at(held(p.a * w + i * (w / 32), 0), held(p.b * w + k * (w / 32), 1))[0] - float(p.level));
        }
    }
    EXPECT_LT(over, kMargin) << s.name;
  }
}

// The list follows a curve without a jump: each patch has a side in common with the one before it, or a part of one.
TEST(Grid, APatchLiesBesideTheOneBeforeItInTheList) {
  for (const Shape& s : eval::testing::shapes()) {
    const Grid g = Made(s).grid(s.time, eye_of(s.flight(0), 1080), {});
    std::size_t apart = 0;
    for (std::size_t n = 1; n < g.patches.size(); ++n) {
      std::array<std::array<std::uint64_t, 4>, 2> box;
      for (std::size_t k = 0; k < 2; ++k) {
        const Grid::Patch& p = g.patches[n - k];
        const std::uint64_t w = std::uint64_t(1) << (kUnit - p.level);
        box[k] = {p.a * w, (p.a + 1) * w, p.b * w, (p.b + 1) * w};
      }
      const auto over = [&](std::size_t k) { return std::int64_t(std::min(box[0][k + 1], box[1][k + 1])) - std::int64_t(std::max(box[0][k], box[1][k])); };
      apart += !((over(0) == 0 && over(2) > 0) || (over(2) == 0 && over(0) > 0));
    }
    EXPECT_EQ(apart, 0u) << s.name << ", of " << g.patches.size();
  }
}

TEST(Grid, ClosedRangesAreFoundAndOpenOnesAreNot) {
  for (const Shape& s : eval::testing::shapes()) {
    const Made m(s);
    EXPECT_EQ(m.range.closed[0], s.closed_u) << s.name;
    EXPECT_EQ(m.range.closed[1], s.closed_v) << s.name;
  }
  const auto all = eval::testing::shapes();
  const Shape& sheet = *std::ranges::find(all, "sheet", &Shape::name);
  EXPECT_FALSE(closes(*Made(sheet).misses, Made(sheet).at(.9), Made(sheet).range.domain)[0]);
}

struct Off {
  double most = 0, most_999 = 0;
  std::size_t triangles = 0, seen = 0;
  double stretch = 0;  // of its bound, where the smallest cell doesn't say
};
/// Of a grid's triangles in the picture, how far the formula is from the middles of their edges and of themselves, in pixels,
/// along its normal.
Off off(const Made& m, const Grid& g, double time, const eval::Eye& eye, std::size_t one_in) {
  Off out;
  std::vector<double> all;
  std::size_t next = 0;
  for (const Grid::Patch& p : g.patches) {
    const U w = 1u << (kUnit - p.level), cell = w / kCells;
    std::vector<F2> at(kPoints);
    for (U i = 0; i < kPoints; ++i) at[i] = slide(g, p.a * w + i % kSide * cell, p.b * w + i / kSide * cell);
    const bool look = next++ % one_in == 0;
    for (U t = 0; t < 2 * kCells * kCells; ++t) {
      const U c = t / 2, i = c / kCells * kSide + c % kCells;
      const std::array<U, 3> k = t & 1 ? std::array{i, i + kSide + 1, i + kSide} : std::array{i, i + 1, i + kSide + 1};
      if (at[k[0]] == at[k[1]] || at[k[1]] == at[k[2]] || at[k[0]] == at[k[2]]) continue;
      ++out.triangles;
      if (!look) continue;
      std::array<double, 3> p3[3];
      for (int x = 0; x < 3; ++x) p3[x] = m.place(at[k[std::size_t(x)]], time);
      for (const auto& share : {std::array{.5, .5, 0.}, {0., .5, .5}, {.5, 0., .5}, {1 / 3., 1 / 3., 1 / 3.}}) {
        std::array<double, 3> flat{};
        double uv[2] = {0, 0};
        for (int x = 0; x < 3; ++x)
          for (std::size_t y = 0; y < 3; ++y) flat[y] += share[std::size_t(x)] * p3[x][y];
        for (int x = 0; x < 3; ++x)
          for (std::size_t y = 0; y < 2; ++y) uv[y] += share[std::size_t(x)] * std::lerp(m.range.domain[2 * y], m.range.domain[2 * y + 1], double(at[k[std::size_t(x)]][y]));
        eval::Dual d[3];
        m.program->evaluate(eval::Point{time, uv}, std::span<eval::Dual>(d));
        const std::array<double, 3> n{d[1].d[0] * d[2].d[1] - d[2].d[0] * d[1].d[1], d[2].d[0] * d[0].d[1] - d[0].d[0] * d[2].d[1], d[0].d[0] * d[1].d[1] - d[1].d[0] * d[0].d[1]};
        const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        double by = 0, far = 0, along = 0;
        for (std::size_t y = 0; y < 3; ++y) by += (d[y].v - flat[y]) * n[y], far += std::pow(flat[y] - eye.at[y], 2), along += (flat[y] - eye.at[y]) * eye.ahead[y];
        far = std::sqrt(far);
        const bool outside = eye.perspective ? std::acos(along / far) > eye.corner : std::sqrt(std::max(far * far - along * along, 0.)) > eye.corner;
        if (!(l > 0) || !std::isfinite(by) || outside) continue;
        all.push_back(std::fabs(by) / l / ((eye.perspective ? far : 1) * eye.pixel)), ++out.seen;
      }
    }
  }
  if (all.empty()) return out;
  std::ranges::sort(all);
  out.most = all.back(), out.most_999 = all[std::size_t(.999 * double(all.size() - 1))];
  return out;
}

TEST(Grid, TheTrialsErrorsAndCounts) {
  printf("%-12s %-5s %-5s | triangles, patches | off at most, 99.9%% | table: tiles, points | ms: all, with the bounds kept\n", "", "", "");
  for (const Shape& s : eval::testing::shapes()) {
    const Made m(s);
    for (const double height : {1080., 2160.})
      for (const double smallest : {8., 4.}) {
        if (s.name == "wind" && height > 1080) continue;
        const eval::Eye eye = eye_of(s.flight(0), height);
        const auto now = m.at(s.time);
        Bounds bounds(m.misses, now, m.range);
        const auto t0 = std::chrono::steady_clock::now();
        Grid g = grid_of(*m.misses, now, bounds, eval::kAtRest, {&eye, 1}, {.smallest = smallest});
        const auto t1 = std::chrono::steady_clock::now();
        g = grid_of(*m.misses, now, bounds, eval::kAtRest, {&eye, 1}, {.smallest = smallest});
        const auto t2 = std::chrono::steady_clock::now();
        const Off o = off(m, g, s.time, eye, std::max<std::size_t>(1, g.patches.size() / 100));
        printf("%-12s %-5g %-5g | %8zu %6zu | %6.2f %6.2f | %6zu %6zu | %6.1f %6.1f\n", s.name.c_str(), height, smallest, o.triangles, g.patches.size(), o.most, o.most_999, g.tiles.size(), g.points.size(),
               std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t2 - t1).count());
        // A quarter over what the ledger has, by the smallest cell: of 99.9% of the places, how far off, and millions of triangles.
        struct Most {
          double off, triangles;
        };
        const std::map<std::string, std::pair<Most, Most>> most{{"storm", {{1.65, .87}, {.72, 3.3}}},     {"wind", {{.88, .84}, {.4, 3.3}}},         {"ripple", {{1, .5}, {.5, .65}}},
                                                                {"ripple-wide", {{1, .6}, {.6, .8}}}, {"crease", {{2.6, .13}, {1.25, .24}}},     {"sphere", {{.3, .09}, {.3, .09}}},
                                                                {"torus", {{.3, .17}, {.3, .17}}},    {"sheet", {{.57, .17}, {.3, .17}}},         {"jump", {{76, .4}, {57, 1.3}}},
                                                                {"plane", {{.001, .001}, {.001, .001}}}};
        const Most limit = smallest == 8 ? most.at(s.name).first : most.at(s.name).second;
        EXPECT_LE(o.most_999, limit.off) << s.name;
        EXPECT_LE(double(o.triangles), 1e6 * limit.triangles * (height > 1080 && s.name != "sphere" && s.name != "torus" && s.name != "plane" ? 4 : 1)) << s.name;
        if (s.name == "sphere" || s.name == "torus") EXPECT_LT(o.most, .3) << s.name;
      }
  }
}

/// A band wound into a coil of so many turns.
Shape coil(int turns) {
  Shape s;
  s.name = "coil of " + std::to_string(turns);
  using E = eval::Builder::E;
  const E a = s.graph.param(0), v = s.graph.param(1);
  s.outputs = {(cos(a) * 1.0).id, (sin(a) * 1.0).id, (a * (.15 / (2 * 3.14159265358979)) + v * .1).id};
  s.u1 = 2 * 3.14159265358979 * turns, s.bases_u = 32;
  return s;
}
// Where the formula goes round once or a few times between two points of the table, they lie together, and what is between them
// isn't short for that.
TEST(Grid, ManyTurnsAreNotTakenForAShortWay) {
  for (const int turns : {20, 50, 64, 100, 128, 300}) {
    const Shape s = coil(turns);
    const Made m(s);
    const double long_ = .15 * turns;
    const eval::Eye eye = eye_of({{0, -std::max(1.6 * long_, 8.), long_ / 2}, {0, 0, long_ / 2}, 38}, 1080);
    const Off o = off(m, m.grid(0, eye), 0, eye, 1);
    printf("%s: %zu triangles, off by %.2f at most\n", s.name.c_str(), o.triangles, o.most);
    EXPECT_LT(o.most, .5) << s.name;
    EXPECT_LT(o.triangles, 6'000'000u) << s.name;
  }
}

// A view without perspective of a small part of a large surface has its triangles there.
TEST(Grid, AViewWithoutPerspectiveOfASmallPart) {
  Shape s;
  using E = eval::Builder::E;
  const E x = s.graph.param(0), y = s.graph.param(1);
  s.outputs = {x.id, y.id, (sin(x * 12.6) * sin(y * 12.6) * .1).id};
  s.u0 = s.v0 = -100, s.u1 = s.v1 = 100, s.bases_u = s.bases_v = 4;
  const Made m(s);
  for (const double high : {200., 20., 1., .05}) {
    eval::Eye eye;
    eye.at = {3.3, -20, 20}, eye.ahead = {0, std::sqrt(.5), -std::sqrt(.5)}, eye.perspective = false;
    eye.pixel = high / 1080, eye.corner = high / 2 * std::hypot(1, 16 / 9.);
    const Grid g = m.grid(0, eye);
    const Off o = off(m, g, 0, eye, std::max<std::size_t>(1, high < 10 ? 1 : g.patches.size() / 100));
    printf("%g units high: %zu patches, %zu tiles, off by %.2f at most, 99.9%% %.2f\n", high, g.patches.size(), g.tiles.size(), o.most, o.most_999);
    EXPECT_GT(o.seen, 100u);
    if (high < 10) EXPECT_LT(o.most_999, .6) << high;
    EXPECT_LT(g.smallest, 8) << high;
    EXPECT_LT(g.tiles.size(), 200'000u) << high;
  }
}

// By hand (--gtest_also_run_disabled_tests): a frame's table and patches where the bounds are kept, as in a flight.
TEST(Grid, DISABLED_Times) {
  for (const Shape& s : eval::testing::shapes())
    for (const double height : {1080., 2160.}) {
      const Made made(s);
      const auto now = made.at(s.time);
      Bounds bounds(made.misses, now, made.range);
      std::size_t patches = 0;
      const auto frames = [&](int n) {
        const auto t0 = std::chrono::steady_clock::now();
        for (int f = 0; f < n; ++f) {
          const eval::Eye eye = eye_of(s.flight(.2 + .01 * (f % 20)), height);
          patches = packed(grid_of(*made.misses, now, bounds, eval::kAtRest, {&eye, 1}, {})).count;
        }
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
      };
      frames(20);
      std::printf("%-12s %4.0f | %6zu patches | %.2f ms\n", s.name.c_str(), height, patches, frames(60));
    }
}

}  // namespace
}  // namespace palladion::render::patches
