// A flag on the card: the same bits in one go, stopped and gone on with, and whatever the memory held before.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>

#include "flag.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/shape_block.h"
#include "palladion/sim/run.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using namespace testing;
constexpr std::uint32_t kSteps = 12;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-cloth-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
std::string told(gpu::Device& d) {
  std::string out;
  for (const gpu::Incident& i : d.errors(0).incidents) out += i.text + "\n";
  return out.substr(0, 4000);
}
std::unique_ptr<Plan> plan_of(std::uint32_t let_go = ~0u) {
  return cloth_plan(flag(4, 3, .04, kSteps), [=](std::uint32_t n) { return windy(n, 7, n >= let_go ? 0.f : 1.f); });
}
std::vector<Digest> drawn(const fs::path& at, const Plan& plan) {
  const Names names(plan);
  const List list(at, plan.start());
  std::vector<Digest> out;
  for (const ir::Hash& n : names.names)
    if (const Entry* e = list.find(n)) out.push_back(e->samples.at(0).digest);
  return out;
}
Progress go(const fs::path& at, const Plan& plan, gpu::Device& d, const Stop& stop = {}) {
  const Names names(plan);
  List list(at, plan.start());
  return Runner(plan, names, {at}, "test").run(list, &d, stop);
}
std::vector<ir::ShapePoint> points(const fs::path& at, const Digest& digest) {
  const Bytes b = *Store{at}.get(digest, fs::file_size(Store{at}.path(digest)));
  std::string why;
  const auto h = ir::shape_head(b, b.size(), why);
  EXPECT_TRUE(h) << why;
  std::vector<ir::ShapePoint> out;
  for (std::uint32_t v = 0; h && v < h->points; ++v) out.push_back(ir::shape_point(*h, b.data(), v));
  return out;
}

TEST(Cloth, AFlagIsTheSameInOneGoStoppedAndGoneOnWith) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder whole, parts;
  const auto plan = plan_of();
  const Progress p = go(whole.at, *plan, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  std::uint32_t turns = 0;
  for (Progress q; !q.whole && turns < 60; ++turns) {
    int asked = 0;
    q = go(parts.at, *plan, *d, [&] { return ++asked > 75; });  // in the middle of its fourth or so step
    EXPECT_EQ(q.differed, 0u);
  }
  EXPECT_GT(turns, 1u);
  const auto a = drawn(whole.at, *plan), b = drawn(parts.at, *plan);
  EXPECT_EQ(a, b);
  ASSERT_EQ(a.size(), kSteps + 1u);

  // It flies: the pole's side is where it was, and the rest went its way, with speeds that say so.
  const auto first = points(whole.at, a.front()), before = points(whole.at, a[kSteps - 1]), last = points(whole.at, a.back());
  const Cloth c = flag(4, 3, .04, 1);
  double held = 0, most = 0, told = 0;  // the last in the mean
  for (std::uint32_t v = 0; v < last.size(); ++v) {
    const bool pinned = c.mesh.start[v][0] < 1e-6;
    double way = 0, off = 0;
    for (int k = 0; k < 3; ++k) {
      way += std::pow(last[v].place[k] - first[v].place[k], 2);
      const double step = last[v].place[k] - before[v].place[k], said = (before[v].speed[k] + last[v].speed[k]) / 120.;
      off += std::pow(step - said, 2);
    }
    (pinned ? held : most) = std::max(pinned ? held : most, std::sqrt(way));
    told += std::sqrt(off) / double(last.size());
  }
  EXPECT_LT(held, 1e-5);
  EXPECT_GT(most, .03);
  EXPECT_LT(told, .02);
}

TEST(Cloth, AHoldThatLetsGoLeavesItToTheWind) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Folder f;
  const auto kept = plan_of(), let = plan_of(6);
  go(f.at, *kept, *d);
  const Progress p = go(f.at, *let, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(p.worked_out, kSteps - 5);  // up to there the two are one run
  EXPECT_EQ(p.differed, 0u);
  const auto last = points(f.at, drawn(f.at, *let).back());
  const Cloth c = flag(4, 3, .04, 1);
  double gone = 0;
  for (std::uint32_t v = 0; v < last.size(); ++v)
    if (c.mesh.start[v][0] < 1e-6) gone = std::max(gone, double(last[v].place[0]));
  EXPECT_GT(gone, .002);
}

// A flag on a ship that gathers way and turns: worked out in the scene, where the pole goes along, and in the ship, where the pole
// stands and the flag feels what the ship does, it is one flag.
TEST(Cloth, InAShipItFeelsWhatItDoesInTheScene) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kLong = 12;
  constexpr double h = 1. / 60, pull = -5, turn = 9;  // m/s2; 1/s2
  struct Ship { double c, s, x, v, spin; };
  const auto ship = [](double t) { return Ship{std::cos(turn * t * t / 2), std::sin(turn * t * t / 2), pull * t * t / 2, pull * t, turn * t}; };
  const auto wind = [](ClothGiven& g) { g.winds = {{{2, 3, 0}, {2, 3, 0}, {}, {}, 0, 0, 0, 0, 1.5f}}; };
  const Cloth cut = flag(3, 2, .05, kLong);
  const auto in_scene = cloth_plan(cut, [&](std::uint32_t n) {
    ClothGiven g;
    wind(g);
    const auto rows = [](const Ship& s) { return std::array<float, 12>{float(s.c), float(-s.s), 0, float(s.x), float(s.s), float(s.c), 0, 0, 0, 0, 1, 0}; };
    const auto rates = [](const Ship& s) { return std::array<float, 12>{float(-s.s * s.spin), float(-s.c * s.spin), 0, float(s.v), float(s.c * s.spin), float(-s.s * s.spin), 0, 0, 0, 0, 0, 0}; };
    const Ship a = ship(h * (n - 1)), b = ship(h * n);
    g.holds = {{rows(a), rates(a), rows(b), rates(b), 1}};
    return g;
  });
  const auto in_ship = cloth_plan(cut, [&](std::uint32_t n) {
    ClothGiven g;
    wind(g);
    const auto along = [](const Ship& s) { return std::array<float, 3>{float(s.c * s.v), float(-s.s * s.v), 0}; };
    const auto rows = [](const Ship& s) { return std::array<float, 9>{float(s.c), float(-s.s), 0, float(s.s), float(s.c), 0, 0, 0, 1}; };
    const Ship a = ship(h * (n - 1)), b = ship(h * n);
    g.space.v0 = g.space.before = along(a), g.space.v1 = along(b), g.space.spin0 = g.space.spun_before = {0, 0, float(a.spin)}, g.space.spin1 = {0, 0, float(b.spin)};
    g.space.turn0 = rows(a), g.space.turn1 = rows(b);
    g.holds = {{still(), {}, still(), {}, 1}};
    return g;
  });
  const Folder f;
  EXPECT_TRUE(go(f.at, *in_scene, *d).whole); EXPECT_TRUE(go(f.at, *in_ship, *d).whole);
  const auto a = points(f.at, drawn(f.at, *in_scene).back()), b = points(f.at, drawn(f.at, *in_ship).back());
  const Ship s = ship(h * kLong);
  double apart = 0, moved = 0;
  for (std::uint32_t v = 0; v < a.size(); ++v) {
    const auto& p = b[v].place;
    const double x = s.c * p[0] - s.s * p[1] + s.x, y = s.s * p[0] + s.c * p[1];
    apart += std::hypot(x - a[v].place[0], y - a[v].place[1], p[2] - a[v].place[2]) / double(a.size());
    moved += std::hypot(p[0] - cut.mesh.start[v][0], p[1] - cut.mesh.start[v][1], p[2] - cut.mesh.start[v][2]) / double(a.size());
  }
  std::printf("in the mean %.2f mm apart, after it moved %.0f mm on the ship\n", 1000 * apart, 1000 * moved);
  EXPECT_LT(apart, .01 * moved);  // the cubes in which its layers share the wind lie otherwise; later its folds fall one way or another by less than this
}

TEST(Cloth, ARopeGivesAsMuchAsItIsLongAndHaulsItIn) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kLong = 60;
  const Cloth cut = flag(3, 2, .05, kLong);
  const auto plan = cloth_plan(cut, [&](std::uint32_t n) {  // .1 m from the start on; hauled in over steps 30 to 50
    ClothGiven g = windy(n);
    const auto slack = [](std::uint32_t k) { return .1f * std::clamp(float(50 - int(k)) / 20, 0.f, 1.f); };
    g.holds[0].slack0 = slack(n - 1), g.holds[0].slack1 = slack(n);
    return g;
  });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  const auto all = drawn(f.at, *plan);
  const auto farthest = [&](std::uint32_t n) {
    const auto p = points(f.at, all[n]);
    double far = 0;
    for (const std::uint32_t v : cut.pins[0].points) far = std::max(far, std::hypot(p[v].place[0] - cut.mesh.start[v][0], p[v].place[1] - cut.mesh.start[v][1], double(p[v].place[2] - cut.mesh.start[v][2])));
    return far;
  };
  EXPECT_GT(farthest(30), .098); EXPECT_LT(farthest(30), .1005);
  EXPECT_LT(farthest(40), .0505);
  EXPECT_LT(farthest(60), 2e-5);
}

TEST(Cloth, WhatIsDrawnOfItIsAsLargeAsItsSpaceSays) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Cloth cut = flag(2, 2, .04, 3);
  const auto plain = cloth_plan(cut, [](std::uint32_t n) { return windy(n); });
  cut.unit = 2;
  const auto half = cloth_plan(cut, [](std::uint32_t n) { return windy(n); });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plain, *d).whole); EXPECT_TRUE(go(f.at, *half, *d).whole);
  const auto a = points(f.at, drawn(f.at, *plain).back()), b = points(f.at, drawn(f.at, *half).back());
  for (std::uint32_t v = 0; v < a.size(); v += 7)
    for (int k = 0; k < 3; ++k) {
      EXPECT_NEAR(a[v].place[k], 2 * b[v].place[k], 1e-6);
      EXPECT_NEAR(a[v].speed[k], 2 * b[v].speed[k], 1e-4);
    }
}

ClothBody box(float x, float y, float z) {  // half its sides
  ClothBody b;
  for (int k = 0; k < 8; ++k) b.points.push_back({k & 1 ? x : -x, k & 2 ? y : -y, k & 4 ? z : -z});
  b.faces = {{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6}, {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7}, {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}};
  return b;
}
// A cloth lying over a table, .35 m high, and a floor that is one open sheet of two triangles.
Cloth spread(std::uint32_t steps) {
  Cloth c = flag(4, 4, .025, steps);
  c.pins.clear();
  for (std::uint32_t v = 0; v < c.mesh.points; ++v) c.mesh.start[v] = {float(c.mesh.start[v][0] - .39), float(c.mesh.start[v][2] - .37), .01f};
  ClothBody floor;
  floor.points = {{-2, -2, 0}, {2, -2, 0}, {2, 2, 0}, {-2, 2, 0}}, floor.faces = {{0, 1, 2}, {0, 2, 3}}, floor.open = true;
  c.bodies = {box(.2f, .15f, .175f), floor};
  return c;
}
std::array<float, 12> raised(float x, float z) { return {1, 0, 0, x, 0, 1, 0, 0, 0, 0, 1, z}; }

TEST(Cloth, ItLiesOverATableAndOnTheFloorAndIsLifted) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kLong = 50, kFrom = 30;
  constexpr float h = 1.f / 60, kTop = -.175f, fast = 1.2f;
  const auto at = [](std::uint32_t n) { return n > kFrom ? fast * h * float(n - kFrom) : 0.f; };  // the table then goes aside and up, at once
  const auto plan = cloth_plan(spread(kLong), [&](std::uint32_t n) {
    ClothGiven g;
    const float v = n > kFrom ? fast : 0;
    const std::array<float, 12> rate{0, 0, 0, v, 0, 0, 0, 0, 0, 0, 0, v};
    g.holds = {{raised(at(n - 1), kTop + at(n - 1)), rate, raised(at(n), kTop + at(n)), rate, 1}, {raised(0, -.25f), {}, raised(0, -.25f), {}, 1}};
    return g;
  });
  const Folder f;
  const Progress p = go(f.at, *plan, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  const auto all = drawn(f.at, *plan);
  double shallow = 1, low = 1;
  int on_table = 0, on_floor = 0;
  for (std::uint32_t n = 0; n < all.size(); ++n)
    for (const ir::ShapePoint& q : points(f.at, all[n])) {
      const float x = at(n), out = std::max({std::abs(q.place[0] - x) - .2f, std::abs(q.place[1]) - .15f, std::abs(q.place[2] - kTop - x) - .175f});
      shallow = std::min(shallow, double(out)), low = std::min(low, double(q.place[2]) + .25);
      if (n == kFrom && std::abs(q.place[2]) < .006 && out < .006) ++on_table;
      if (n == kFrom && q.place[2] < -.25 + .006) ++on_floor;
    }
  std::printf("%d points on the table and %d on the floor; nearest to the table's sides %.2f mm, to the floor %.2f mm\n", on_table, on_floor, 1000 * shallow, 1000 * low);
  EXPECT_GT(on_table, 100);
  EXPECT_GT(on_floor, 10);
  EXPECT_GT(shallow, .001);
  EXPECT_GT(low, .001);
}

// A skirt of wool on a ring over a pole, which spin up together faster than it can follow: it wraps round the pole and is wrung.
// It stays outside of the pole, and goes round it once at every height.
TEST(Cloth, ASkirtWrungRoundAPoleStaysOutsideOfIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kStill = 48, kUp = 144, kSides = 24, kLong = 210;  // 2.5 turns
  constexpr double kTurn = 2 * 3.14159265358979, kSpacing = .04, kPole = .09, kRing = .15;
  Cloth c = flag(6, 6, kSpacing, kLong);
  c.fabric = {.25, 1200, 1000, 60, 1.6e-5, 1.2e-5, .35, .003};  // wool
  c.pins.clear();
  ClothPin ring;
  const auto number = [&](std::uint32_t x, std::uint32_t y) { return 64 * (y / 8 * 6 + x / 8) + 8 * (y % 8) + x % 8; };
  for (std::uint32_t v = 0; v < c.mesh.points; ++v) c.mesh.start[v] = {float(c.mesh.start[v][0] - 23.5 * kSpacing), float(c.mesh.start[v][2] - 23.5 * kSpacing), 1.02f};
  for (std::uint32_t v = 0; v < c.mesh.points; ++v)
    if (std::hypot(c.mesh.start[v][0], c.mesh.start[v][1]) < kRing) ring.points.push_back(v), ring.at.push_back(c.mesh.start[v]);
  c.pins = {ring};
  ClothBody pole;
  for (std::uint32_t k = 0; k < kSides; ++k) {
    const double a = kTurn * k / kSides;
    pole.points.push_back({float(kPole * std::cos(a)), float(kPole * std::sin(a)), -1.f}), pole.points.push_back({float(kPole * std::cos(a)), float(kPole * std::sin(a)), .975f});
  }
  pole.points.push_back({0, 0, -1}), pole.points.push_back({0, 0, .975f});
  for (std::uint32_t k = 0; k < kSides; ++k) {
    const std::uint32_t a = 2 * k, b = 2 * ((k + 1) % kSides);
    pole.faces.push_back({a, b, a + 1}), pole.faces.push_back({b, b + 1, a + 1}), pole.faces.push_back({b, a, 2 * kSides}), pole.faces.push_back({a + 1, b + 1, 2 * kSides + 1});
  }
  c.bodies = {pole};
  const auto turned = [](std::uint32_t n) {  // how far, and how fast
    const double t = std::max(0., (double(n) - kStill) / 60), up = kUp / 60.;
    return t < up ? std::array{kTurn * 2 * (t / up) * (t / up), kTurn * 4 * t / (up * up)} : std::array{kTurn * (2 + 4 / up * (t - up)), kTurn * 4 / up};
  };
  const auto plan = cloth_plan(c, [&](std::uint32_t n) {
    ClothGiven g;
    const auto rows = [&](std::uint32_t k) { const double a = turned(k)[0]; return std::array<float, 12>{float(std::cos(a)), float(-std::sin(a)), 0, 0, float(std::sin(a)), float(std::cos(a)), 0, 0, 0, 0, 1, 0}; };
    const auto rates = [&](std::uint32_t k) { const auto [a, w] = turned(k); return std::array<float, 12>{float(-w * std::sin(a)), float(-w * std::cos(a)), 0, 0, float(w * std::cos(a)), float(-w * std::sin(a)), 0, 0, 0, 0, 0, 0}; };
    const ClothHold h{rows(n - 1), rates(n - 1), rows(n), rates(n), 1};
    g.holds = {h, h};
    return g;
  });
  const Folder f;
  const Progress p = go(f.at, *plan, *d);
  EXPECT_TRUE(p.whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  const auto all = drawn(f.at, *plan);
  double most = 0;
  int many = 0;
  for (std::uint32_t n = 0; n < all.size(); n += 10) {
    const auto q = points(f.at, all[n]);
    double in = 0;
    int inside = 0, loops = 0;
    for (const ir::ShapePoint& v : q)
      if (v.place[2] < .97) {
        const double deep = kPole * std::cos(kTurn / 2 / kSides) - std::hypot(v.place[0], v.place[1]);
        in = std::max(in, deep), inside += deep > 0;
      }
    for (std::uint32_t r = 5; r < 24; r += 3) {  // the squares of threads round the middle
      double sum = 0;
      std::vector<std::uint32_t> way;
      const std::uint32_t lo = 23 - r, hi = 24 + r;
      for (std::uint32_t k = lo; k < hi; ++k) way.push_back(number(k, lo));
      for (std::uint32_t k = lo; k < hi; ++k) way.push_back(number(hi, k));
      for (std::uint32_t k = hi; k > lo; --k) way.push_back(number(k, hi));
      for (std::uint32_t k = hi; k > lo; --k) way.push_back(number(lo, k));
      for (std::size_t k = 0; k < way.size(); ++k) {
        const auto &a = q[way[k]].place, &b = q[way[(k + 1) % way.size()]].place;
        sum += std::atan2(double(a[0]) * b[1] - double(a[1]) * b[0], double(a[0]) * b[0] + double(a[1]) * b[1]);
      }
      const int times = int(std::lround(sum / kTurn));
      loops += times != 1;
    }
    EXPECT_EQ(loops, 0) << n;
    most = std::max(most, in), many = std::max(many, inside);
  }
  std::printf("wrung round the pole %.1f turns: at most %d points in it, %.1f mm deep\n", turned(kLong)[0] / kTurn, many, 1000 * most);
  EXPECT_LT(many, 5);  // of 2304; they come out again
  EXPECT_LT(most, .003);
}

// Nine layers weigh nine times as much and pull as much harder, so they wobble as fast as one and ask for steps as short.
TEST(Cloth, WhatIsSewnOfSeveralLayersHangsStill) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Cloth c = flag(4, 3, .02, 20);
  c.mesh.layers.assign(c.mesh.faces.size(), {9, 27});
  const auto plan = cloth_plan(c, [](std::uint32_t) { ClothGiven g; g.holds = {{still(), {}, still(), {}, 1}}; return g; });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  double fast = 0;
  for (const ir::ShapePoint& p : points(f.at, drawn(f.at, *plan).back())) fast = std::max(fast, std::hypot(double(p.speed[0]), p.speed[1], p.speed[2]));
  std::printf("the fastest point goes %.2f m/s after a third of a second\n", fast);
  EXPECT_LT(fast, 4);
}

// A mesh that nobody cut for cloth has needles among its triangles. One of them doesn't make the whole cloth's steps short.
TEST(Cloth, ANeedleOfATriangleDoesntSetThePace) {
  Cloth c = flag(2, 2, .02, 1);
  const double even = cloth_small_step(*cloth_plan(c, {}));
  const std::array<std::uint32_t, 3> f = c.mesh.faces[60];
  const auto at = [&](std::size_t k) { return c.mesh.pattern[180 + k]; };
  const std::array<double, 2> a = at(0), b = at(1), d = at(2), p = {(a[0] + b[0]) / 2 + .002 * (d[0] - a[0]), (a[1] + b[1]) / 2 + .002 * (d[1] - a[1])};
  const std::uint32_t v = std::uint32_t(c.mesh.points++);
  c.mesh.start.push_back({float(p[0]), 0, float(p[1])});
  c.mesh.faces[60] = {f[0], f[1], v}, c.mesh.pattern[182] = p;
  for (const int k : {1, 2}) {
    c.mesh.faces.push_back({f[std::size_t(k)], f[std::size_t((k + 1) % 3)], v});
    for (const auto& q : {k == 1 ? b : d, k == 1 ? d : a, p}) c.mesh.pattern.push_back(q);
  }
  const double needle = cloth_small_step(*cloth_plan(c, {}));
  std::printf("small steps of %.1f us, and of %.1f us with a needle in it\n", 1e6 * even, 1e6 * needle);
  EXPECT_GT(needle, .3 * even);
}

// A form that no flat piece makes has each of its triangles laid flat by itself, anywhere in the plane.
TEST(Cloth, ItsTrianglesMayBeLaidFlatOneByOne) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Cloth c = flag(2, 2, .02, 30);
  const auto last = [&](const Cloth& cut) {
    const auto plan = cloth_plan(cut, [](std::uint32_t n) { return windy(n); });
    const Folder f;
    EXPECT_TRUE(go(f.at, *plan, *d).whole);
    return points(f.at, drawn(f.at, *plan).back());
  };
  const auto whole = last(c);
  for (std::size_t f = 0; f < c.mesh.faces.size(); ++f)
    for (std::size_t k = 0; k < 3; ++k) c.mesh.pattern[3 * f + k][0] += double(f % 7) / 8, c.mesh.pattern[3 * f + k][1] -= double(f % 5) / 4;
  const auto apart = last(c);
  double off = 0;
  for (std::size_t v = 0; v < whole.size(); ++v)
    for (int k = 0; k < 3; ++k) off = std::max(off, std::abs(double(whole[v].place[k]) - apart[v].place[k]));
  std::printf("in half a second of wind %.4f mm from where it is in one piece\n", 1000 * off);
  EXPECT_LT(off, 1e-3);
}

// As a flag of nylon does: in a wind that one hardly feels it hangs from its pole, its folds one behind the other, and in a fresh
// one it stands out. Were each fold to meet the whole wind, it would fly in both.
TEST(Cloth, AFlagHangsInALightWindAndFliesInAFreshOne) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kLong = 150;
  const Cloth cut = flag(3, 2, .08, kLong);  // 1.84 m by 1.2 m
  const auto out = [&](float speed) {  // how far the middle of it is from the pole, of how far it could be, in the mean over the last second
    const Folder f;
    const auto plan = cloth_plan(cut, [=](std::uint32_t n) { return windy(n, speed); });
    EXPECT_TRUE(go(f.at, *plan, *d).whole);
    const auto all = drawn(f.at, *plan);
    double sum = 0;
    for (std::uint32_t n = kLong - 60; n < kLong; n += 6)
      for (const ir::ShapePoint& q : points(f.at, all[n])) sum += q.place[0] / (10 * double(cut.mesh.points) * .92);
    return sum;
  };
  const double light = out(1), fresh = out(8);
  std::printf("the middle of the flag stands %.2f of the way out at 1 m/s and %.2f at 8 m/s\n", light, fresh);
  EXPECT_LT(light, .55);
  EXPECT_GT(fresh, .85);
}

// A table whose top swells and leans while a cloth lies on it, beside a floor that doesn't bend: where it is is asked for by name,
// each name once, and gone on with it is the same.
TEST(Cloth, WhatBendsCarriesItAndIsAskedForOnce) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kLong = 40;
  constexpr float h = 1.f / 60;
  Cloth c = spread(kLong);
  std::swap(c.bodies[0], c.bodies[1]);
  c.bodies[1].bends = true;
  const ClothBody table = c.bodies[1];
  const auto name = [](std::uint32_t n) { return ir::blake3(std::array<std::uint8_t, 1>{std::uint8_t(n)}); };
  const auto high = [](std::uint32_t n, float x) { const float t = n < 10 ? 0 : h * float(n - 10); return t * (.3f + x); };
  const auto fast = [](std::uint32_t n, float x) { return n < 10 ? 0.f : .3f + x; };
  std::map<ir::Hash, int> asked;
  const auto plan = cloth_plan(c, [&](std::uint32_t n) {
    ClothGiven g;
    g.holds = {{raised(0, -.25f), {}, raised(0, -.25f), {}, 1}, {raised(0, -.175f), {}, raised(0, -.175f), {}, 1}};
    g.bends = {{name(n - 1), name(n)}};
    return g;
  }, [&](std::uint32_t body, const ir::Hash& which) {
    EXPECT_EQ(body, 1u);
    ++asked[which];
    std::uint32_t n = 0;
    while (name(n) != which) ++n;
    ClothPoints q{table.points, std::vector<std::array<float, 3>>(table.points.size())};
    for (std::size_t v = 0; v < q.at.size(); ++v)
      if (q.at[v][2] > 0) q.speed[v][2] = fast(n, q.at[v][0]), q.at[v][2] += high(n, q.at[v][0]);
    return q;
  });
  const Folder one, two;
  EXPECT_TRUE(go(one.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  EXPECT_EQ(asked.size(), kLong + 1u);
  for (const auto& [n, times] : asked) EXPECT_EQ(times, 1);
  int steps = 0;
  EXPECT_FALSE(go(two.at, *plan, *d, [&] { return ++steps > 700; }).whole);
  EXPECT_TRUE(go(two.at, *plan, *d).whole);
  const auto all = drawn(one.at, *plan);
  EXPECT_EQ(all, drawn(two.at, *plan));
  double shallow = 1;
  int on_table = 0;
  for (std::uint32_t n = 0; n < all.size(); ++n)
    for (const ir::ShapePoint& q : points(one.at, all[n])) {
      const auto [x, y, z] = q.place;
      if (std::abs(x) > .19f || std::abs(y) > .14f) continue;
      const double over = double(z) - high(n, x);  // the top is a plane that leans
      shallow = std::min(shallow, over), on_table += n + 1 == all.size() && over < .006;
    }
  std::printf("nearest to the leaning top %.2f mm, %d points on it at the end\n", 1000 * shallow, on_table);
  EXPECT_GT(shallow, .0005);
  EXPECT_GT(on_table, 100);
}

TEST(Cloth, NothingHangsOnWhatTheMemoryHeld) {
  const Folder a, b;
  const auto plan = cloth_plan(spread(kSteps), [](std::uint32_t) {
    ClothGiven g;
    g.holds = {{raised(0, -.175f), {}, raised(0, -.175f), {}, 1}, {raised(0, -.25f), {}, raised(0, -.25f), {}, 1}};
    return g;
  });
  int i = 0;
  for (const std::uint32_t pattern : {0xDEADBEEFu, 0x3F9A1234u}) {
    gpu::DeviceOptions o = gpu::testkit::options();
    o.poison = true, o.poisonPattern = pattern;
    PLD_GPU_OPEN(d, o);
    go(i++ ? b.at : a.at, *plan, *d);
    EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  }
  EXPECT_EQ(drawn(a.at, *plan), drawn(b.at, *plan));
}

// For a changed kernel's first run on a card that others use: one period alone, all of whose dispatches together end soon.
TEST(Cloth, OnePeriodIsShort) {
  if (!std::getenv("PLD_SIM_FIRST")) GTEST_SKIP() << "PLD_SIM_FIRST=1 asks for it";
  using Clock = std::chrono::steady_clock;
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto plan = cloth_plan(spread(2), [](std::uint32_t) {
    ClothGiven g;
    g.holds = {{raised(0, -.175f), {}, raised(0, -.175f), {}, 1}, {raised(0, -.25f), {}, raised(0, -.25f), {}, 1}};
    return g;
  });
  Clock::time_point from = Clock::now();
  int asked = 0;
  const Folder f;
  EXPECT_FALSE(go(f.at, *plan, *d, [&] { return from = asked++ ? from : Clock::now(), asked > 2; }).whole);
  const double ms = std::chrono::duration<double, std::milli>(Clock::now() - from).count();
  std::printf("one period: %.1f ms\n", ms);
  EXPECT_LT(ms, 50);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
}

// Everything at once that a scene can have: a round cut with a hole in it, a seam all round, held at the hole and at one place more,
// lying on a table and a floor from the first moment on, in a wind.
Cloth skirt(std::uint32_t steps) {
  Cloth c = spread(steps);
  const ClothMesh whole = std::move(c.mesh);
  c.mesh = {};
  std::vector<std::uint32_t> now(whole.points, ~0u);
  const auto far = [&](std::uint32_t v) { return std::hypot(whole.start[v][0], whole.start[v][1]); };
  for (std::size_t f = 0; f < whole.faces.size(); ++f) {
    const auto& q = whole.faces[f];
    const float most = std::max({far(q[0]), far(q[1]), far(q[2])}), least = std::min({far(q[0]), far(q[1]), far(q[2])});
    if (most > .37f || least < .06f) continue;
    std::array<std::uint32_t, 3> face{};
    for (int k = 0; k < 3; ++k) {
      if (now[q[k]] == ~0u) now[q[k]] = c.mesh.points++, c.mesh.start.push_back({whole.start[q[k]][0], whole.start[q[k]][1], .0022f});
      face[k] = now[q[k]], c.mesh.pattern.push_back(whole.pattern[3 * f + k]);
    }
    c.mesh.faces.push_back(face), c.mesh.layers.push_back(most > .33f || least < .09f ? std::array<float, 2>{3, 8} : std::array<float, 2>{1, 1});
  }
  ClothPin ring, place;
  for (std::uint32_t v = 0; v < c.mesh.points; ++v) {
    const float r = std::hypot(c.mesh.start[v][0], c.mesh.start[v][1]);
    if (r < .085f) ring.points.push_back(v), ring.at.push_back(c.mesh.start[v]);
    else if (place.points.empty() && r > .3f) place.points.push_back(v), place.at.push_back(c.mesh.start[v]);
  }
  c.pins = {ring, place};
  ClothBody round;  // a round table with many points: rings over its top, down its side and under it
  constexpr std::uint32_t kRound = 24, kRings = 10;
  round.points.push_back({0, 0, .175f});
  for (std::uint32_t k = 0; k < kRings; ++k)
    for (std::uint32_t j = 0; j < kRound; ++j) {
      const float a = 6.2831853f * float(j) / kRound, r = k < 7 ? .03f * float(k + 1) : .21f, z = k < 7 ? .175f : .175f - .1f * float(k - 6);
      round.points.push_back({r * std::cos(a), r * std::sin(a), z});
    }
  round.points.push_back({0, 0, -.125f});
  const auto on = [&](std::uint32_t k, std::uint32_t j) { return 1 + kRound * k + j % kRound; };
  for (std::uint32_t j = 0; j < kRound; ++j) {
    round.faces.push_back({0, on(0, j), on(0, j + 1)}), round.faces.push_back({on(kRings - 1, j + 1), on(kRings - 1, j), 1 + kRound * kRings});
    for (std::uint32_t k = 0; k + 1 < kRings; ++k) round.faces.push_back({on(k, j), on(k + 1, j), on(k + 1, j + 1)}), round.faces.push_back({on(k, j), on(k + 1, j + 1), on(k, j + 1)});
  }
  c.bodies[0] = round;
  return c;
}
ClothGiven skirt_given(std::uint32_t n) {
  ClothGiven g = windy(n);
  const ClothHold table{raised(0, -.175f), {}, raised(0, -.175f), {}, 1}, floor{raised(0, -.25f), {}, raised(0, -.25f), {}, 1};
  g.holds = {{still(), {}, still(), {}, 1}, {still(), {}, still(), {}, 1}, table, floor};
  return g;
}

// The skirt sewn along its hole to something that bends, a waist that rises, sways and widens, and round it held near to where
// that would have it.
struct Led {
  Cloth cloth;
  static float when(std::uint32_t n) { return float(n) / 60; }
  static std::array<float, 3> at(const std::array<float, 3>& p, float t) {
    const float a = .8f * std::sin(6 * t), wide = 1 + .3f * t;
    return {wide * (p[0] * std::cos(a) - p[1] * std::sin(a)), wide * (p[0] * std::sin(a) + p[1] * std::cos(a)), p[2] + .4f * t + .5f * t * p[0]};
  }
  static ir::Hash name(std::uint32_t n) { return ir::blake3(std::array<std::uint8_t, 1>{std::uint8_t(n)}); }
  explicit Led(std::uint32_t steps) : cloth(skirt(steps)) {
    ClothPin waist;
    waist.led = true;
    for (std::uint32_t v = 0; v < cloth.mesh.points; ++v)
      if (const float r = std::hypot(cloth.mesh.start[v][0], cloth.mesh.start[v][1]); r < .2f)
        waist.points.push_back(v), waist.at.push_back(cloth.mesh.start[v]), waist.far.push_back(r < .085f ? 0 : .15f * (r - .085f));
    cloth.pins = {waist};
  }
  std::unique_ptr<Plan> plan() const {
    return cloth_plan(cloth, [](std::uint32_t n) {
      ClothGiven g = skirt_given(n);
      g.holds.erase(g.holds.begin());
      g.bends = {{name(n - 1), name(n)}};
      return g;
    }, [places = cloth.pins[0].at, bodies = cloth.bodies.size()](std::uint32_t which, const ir::Hash& asked) {
      EXPECT_EQ(which, bodies);
      std::uint32_t n = 0;
      while (name(n) != asked) ++n;
      ClothPoints q;
      for (const auto& p : places) {
        const auto x = at(p, when(n)), y = at(p, when(n) + 1e-3f), z = at(p, when(n) - 1e-3f);
        q.at.push_back(x), q.speed.push_back({(y[0] - z[0]) * 500, (y[1] - z[1]) * 500, (y[2] - z[2]) * 500});
      }
      return q;
    });
  }
};

// The same step by step on one solver, and on a new one for each step that goes on from the last one's state.
std::vector<Bytes> states(const Plan& plan, gpu::Device& d, bool anew, std::vector<Measures>* measured = nullptr) {
  std::vector<Bytes> out;
  std::unique_ptr<Solver> s;
  for (std::uint32_t n = 1; n <= plan.steps; ++n) {
    if (!s || anew) s = plan.solver(&d), out.empty() ? s->begin() : s->restore(out.back());
    EXPECT_TRUE(s->step(plan.given(n), {}));
    if (measured) measured->push_back(s->measures());
    out.push_back(s->keep());
  }
  return out;
}

// A cloth folded up flat in so many layers, `apart` from each other, over a floor and with a board above it.
Cloth pressed(std::uint32_t steps, float apart) {
  Cloth c = flag(6, 6, .02, steps);
  c.pins.clear();
  for (auto& p : c.mesh.start) {
    const std::uint32_t y = std::uint32_t(std::lround(p[2] / .02)), layer = y / 6, in = y % 6;
    p = {p[0], .02f * float(layer % 2 ? 5 - in : in) + .002f * std::sin(40 * p[0]), apart * float(layer) + .02f};
  }
  ClothBody floor;
  floor.points = {{-2, -2, 0}, {2, -2, 0}, {2, 2, 0}, {-2, 2, 0}}, floor.faces = {{0, 1, 2}, {0, 2, 3}}, floor.open = true;
  c.bodies = {floor, box(.6f, .1f, .02f)};
  return c;
}
// Far more places than the eight a point that there is room for at first, from the first step on or from one in the middle of the run
// on, in which it is begun again more than once: it strays, or the list runs over again.
void more_room(gpu::Device& d, std::uint32_t steps, float apart, float from, float speed) {
  const auto plan = cloth_plan(pressed(steps, apart), [=](std::uint32_t n) {
    ClothGiven g;
    const auto high = [=](std::uint32_t k) { return from - speed / 60 * float(k); };
    const std::array<float, 12> rate{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -speed};
    g.holds = {{still(), {}, still(), {}, 1}, {raised(.45f, high(n - 1)), rate, raised(.45f, high(n)), rate, 1}};
    return g;
  });
  std::vector<Measures> one, two;
  const std::vector<Bytes> a = states(*plan, d, false, &one), b = states(*plan, d, true, &two);
  for (std::size_t n = 0; n < a.size(); ++n) {
    std::printf("step %zu: %u touching, again %u and %u, periods %.0f and %.0f\n", n + 1, one[n].touching, one[n].again, two[n].again, 1 / 60. / one[n].shortest, 1 / 60. / two[n].shortest);
    EXPECT_TRUE(a[n] == b[n]) << "after step " << n + 1;
  }
  EXPECT_EQ(d.errorCount(), 0u) << told(d);
}
TEST(Cloth, ItDoesNotShowWhenItsListsGotMoreRoom) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  more_room(*d, 7, .004f, .3f, 1.2f);
}
TEST(Cloth, NorWhenTheyGetItInTheMiddleOfARun) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  more_room(*d, 8, .015f, .2f, 2);
}

// A tile of one point with 215 round it, more than a kernel once took: its middle hangs where the slices hold it.
TEST(Cloth, AMiddleWithManyRoundItIsHeldByAllOfThem) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto plan = cloth_plan(fan(6), [](std::uint32_t) { ClothGiven g; g.holds = {{still(), {}, still(), {}, 1}}; return g; });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  for (const Digest& n : drawn(f.at, *plan)) {
    const auto [x, y, z] = points(f.at, n).back().place;
    std::printf("the middle is %.2f mm aside, %.2f mm down\n", 1000 * std::hypot(x, y), -1000 * z);
    EXPECT_LT(std::hypot(x, y), 1e-3);
    EXPECT_LT(std::abs(z), .035);
  }
}
// The same of a body: a kernel took what was left in the group's memory for the numbers of the points that it had not read.
TEST(Cloth, ItLiesOnAFloorOfBlades) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Cloth c = flag(1, 3, .008, 20);
  c.pins.clear(), c.bodies = {blades()};
  for (auto& p : c.mesh.start) p = {p[0] + .9f, p[2] + .25f, .008f};
  const auto plan = cloth_plan(c, [](std::uint32_t) { ClothGiven g; g.holds = {{still(), {}, still(), {}, 1}}; return g; });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  double low = 1, high = 0;
  for (const ir::ShapePoint& p : points(f.at, drawn(f.at, *plan).back())) low = std::min(low, double(p.place[2])), high = std::max(high, double(p.place[2]));
  std::printf("its points lie %.2f to %.2f mm over the blades\n", 1000 * low, 1000 * high);
  EXPECT_GT(low, .001);
  EXPECT_LT(high, .008);
}

// All of it is held but one point, and a blade stands under one of that point's edges, close to the other end: the only thing that gives
// there is far from the place, and no push at the place may throw it.
TEST(Cloth, WhatIsTouchedBesideAHoldIsNotThrown) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Cloth c = flag(1, 1, .02, 6);
  c.pins = {{}};
  for (std::uint32_t v = 0; v < c.mesh.points; ++v) {
    auto& p = c.mesh.start[v];
    p = {p[0], p[2], 0};
    if (v != 27) c.pins[0].points.push_back(v), c.pins[0].at.push_back(p);
  }
  ClothBody blade;
  blade.points = {{.0796f, .055f, -.001f}, {.0796f, .065f, -.001f}, {.0796f, .06f, -.02f}}, blade.faces = {{0, 1, 2}}, blade.open = true;
  c.bodies = {blade};
  const auto plan = cloth_plan(c, [](std::uint32_t) { ClothGiven g; g.holds = {{still(), {}, still(), {}, 1}, {still(), {}, still(), {}, 1}}; return g; });
  std::vector<Measures> all;
  states(*plan, *d, false, &all);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  double fastest = 0;
  for (const Measures& m : all) fastest = std::max(fastest, m.fastest);
  std::printf("the point goes %.3f m/s at most, %u places touch\n", fastest, all.back().touching);
  EXPECT_GT(all.back().touching, 0u);
  EXPECT_LT(fastest, .3);
}

// Stiff sheet metal, thin and light, with its points close together: what its bend asks for is a step far shorter than its stretch does.
TEST(Cloth, AStiffBendOnClosePointsStaysWhole) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Cloth c = flag(2, 2, .004, 20);
  c.fabric = {.1, 800, 800, 60, 2e-3, 2e-3, .35, .003};
  const auto plan = cloth_plan(c, [](std::uint32_t n) { return windy(n); });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  double most = 0;
  for (const ir::ShapePoint& p : points(f.at, drawn(f.at, *plan).back())) most = std::max(most, std::hypot(double(p.speed[0]), p.speed[1], p.speed[2]));
  std::printf("the fastest point goes %.2f m/s\n", most);
  EXPECT_LT(most, 3);
}

// The tip of a cone of a hundred faces, all of which push the one point of the cloth that it meets.
TEST(Cloth, AsManyPushesAsThereMayBeOnAPointPushItOneWay) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr std::uint32_t kSides = 96, kLong = 30;
  Cloth c = flag(2, 2, .02, kLong);
  c.pins[0] = {};
  for (std::uint32_t v = 0; v < c.mesh.points; ++v) {
    const float x = c.mesh.start[v][0], y = c.mesh.start[v][2];
    c.mesh.start[v] = {x, y, 0};
    if (x < 1e-6 || x > .3f - 1e-6 || y < 1e-6 || y > .3f - 1e-6) c.pins[0].points.push_back(v), c.pins[0].at.push_back(c.mesh.start[v]);
  }
  ClothBody cone;
  for (std::uint32_t k = 0; k < kSides; ++k) cone.points.push_back({float(.05 * std::cos(6.283185307 * k / kSides)), float(.05 * std::sin(6.283185307 * k / kSides)), .1f});
  cone.points.push_back({0, 0, 0}), cone.points.push_back({0, 0, .1f});
  for (std::uint32_t k = 0; k < kSides; ++k) cone.faces.push_back({(k + 1) % kSides, k, kSides}), cone.faces.push_back({k, (k + 1) % kSides, kSides + 1});
  c.bodies = {cone};
  const float fast = 1.2f;
  const auto plan = cloth_plan(c, [=](std::uint32_t n) {
    ClothGiven g;
    const auto at = [=](std::uint32_t k) { return std::array<float, 12>{1, 0, 0, .1401f, 0, 1, 0, .1402f, 0, 0, 1, .006f - fast / 60 * float(std::min(k, 5u))}; };
    const std::array<float, 12> rate{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, n <= 5 ? -fast : 0};
    g.holds = {{still(), {}, still(), {}, 1}, {at(n - 1), rate, at(n), rate, 1}};
    return g;
  });
  const Folder f;
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  const auto all = drawn(f.at, *plan);
  const float tip = .006f - fast / 12;
  float over = -1;
  for (const ir::ShapePoint& p : points(f.at, all.back()))
    if (std::hypot(p.place[0] - .1401f, p.place[1] - .1402f) < .012f) over = std::max(over, p.place[2] - tip);
  std::printf("what the tip holds lies %.3f mm under it\n", -1000 * over);
  EXPECT_LT(over, -3e-5);  // 0 to .01 mm, going to and fro, where sums ran over
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
}

// A tube that bends in its middle until one half runs through the other, a small cloth in the crook.
struct Tube {
  static constexpr double kRound = .06, kLong = .4, kSharp = .03;
  static constexpr std::uint32_t kSides = 72, kRings = 160;
  static std::array<double, 2> middle(double s, double bend) {  // of its middle line, x and z, at the way s from the crook
    const auto one = [&](double s) -> std::array<double, 2> {
      const double k = bend / kSharp, a = std::min(s, kSharp), rest = s - a;
      const double x = k > 1e-9 ? std::sin(k * a) / k : a, z = k > 1e-9 ? (1 - std::cos(k * a)) / k : 0;
      return {x + rest * std::cos(bend), z + rest * std::sin(bend)};
    };
    const auto p = one(std::abs(s));
    return {s < 0 ? -p[0] : p[0], p[1]};
  }
  static std::vector<std::array<float, 3>> at(double bend) {
    std::vector<std::array<float, 3>> out;
    for (std::uint32_t r = 0; r <= kRings; ++r) {
      const double s = kLong * (2. * r / kRings - 1), a = bend * std::clamp(s / kSharp, -1., 1.);
      const auto m = middle(s, bend);
      for (std::uint32_t k = 0; k < kSides; ++k) {
        const double w = 6.283185307179586 * k / kSides, up = kRound * std::cos(w);
        out.push_back({float(m[0] - up * std::sin(a)), float(kRound * std::sin(w)), float(m[1] + up * std::cos(a))});
      }
    }
    for (const double s : {-kLong, kLong}) {
      const auto m = middle(s, bend);
      out.push_back({float(m[0]), 0, float(m[1])});
    }
    return out;
  }
  static ClothBody body() {
    ClothBody b;
    b.points = at(0), b.bends = true;
    const auto on = [](std::uint32_t r, std::uint32_t k) { return r * kSides + k % kSides; };
    for (std::uint32_t k = 0; k < kSides; ++k) {
      for (std::uint32_t r = 0; r < kRings; ++r) b.faces.push_back({on(r, k), on(r + 1, k + 1), on(r, k + 1)}), b.faces.push_back({on(r, k), on(r + 1, k), on(r + 1, k + 1)});
      b.faces.push_back({on(0, k), on(0, k + 1), kSides * (kRings + 1)}), b.faces.push_back({on(kRings, k + 1), on(kRings, k), kSides * (kRings + 1) + 1});
    }
    return b;
  }
};
// `bent`: how far each half has turned up when step n ends.
struct Crook {
  Cloth cloth;
  std::unique_ptr<Plan> plan;
  Crook(std::uint32_t steps, double (*bent)(double)) : cloth(flag(2, 2, .016, steps)) {
    cloth.fabric = {.12, 1500, 1200, 60, 8e-6, 6e-6, .35, .003};
    cloth.pins.clear(), cloth.bodies = {Tube::body()};
    for (auto& p : cloth.mesh.start) p = {p[0] - .12f, p[2] - .12f, float(Tube::kRound) + .004f};
    const auto name = [](std::uint32_t n) { return ir::blake3(std::array<std::uint8_t, 1>{std::uint8_t(n)}); };
    plan = cloth_plan(cloth, [=](std::uint32_t n) {
      ClothGiven g;
      g.holds = {{still(), {}, still(), {}, 1}}, g.bends = {{name(n - 1), name(n)}};
      return g;
    }, [=](std::uint32_t, const ir::Hash& which) {
      std::uint32_t n = 0;
      while (name(n) != which) ++n;
      ClothPoints q{Tube::at(bent(n)), {}};
      const auto a = Tube::at(bent(n - .01)), b = Tube::at(bent(n + .01));
      for (std::size_t v = 0; v < a.size(); ++v) q.speed.push_back({(b[v][0] - a[v][0]) * 3000, (b[v][1] - a[v][1]) * 3000, (b[v][2] - a[v][2]) * 3000});
      return q;
    });
  }
};
TEST(Cloth, ItIsSewnToWhatBendsAndStaysNearIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const Led led(30);
  const auto plan = led.plan();
  const Folder one, two;
  EXPECT_TRUE(go(one.at, *plan, *d).whole);
  int steps = 0;
  EXPECT_FALSE(go(two.at, *plan, *d, [&] { return ++steps > 300; }).whole);
  EXPECT_TRUE(go(two.at, *plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
  const auto all = drawn(one.at, *plan);
  EXPECT_EQ(all, drawn(two.at, *plan));
  const ClothPin& waist = led.cloth.pins[0];
  double sewn = 0, past = 0, off = 0;
  for (std::uint32_t n = 0; n < all.size(); ++n) {
    const auto now = points(one.at, all[n]);
    for (std::size_t i = 0; i < waist.points.size(); ++i) {
      const auto& p = now[waist.points[i]].place;
      const auto q = Led::at(waist.at[i], Led::when(n));
      const double from = std::hypot(double(p[0]) - q[0], double(p[1]) - q[1], double(p[2]) - q[2]);
      if (waist.far[i] == 0) sewn = std::max(sewn, from);
      else past = std::max(past, from - waist.far[i]), off = std::max(off, from);
    }
  }
  std::printf("sewn points %.3f mm from where they are led, the others %.2f mm past their ropes and %.1f mm off at most\n", 1000 * sewn, 1000 * past, 1000 * off);
  EXPECT_LT(sewn, 2e-4);
  EXPECT_LT(past, 5e-4);
  EXPECT_GT(off, .002);
}

// The halves of the tube run through each other and squeeze the cloth into where both are. Were the skin that lies inside an
// obstacle there, each would push the cloth to the other side of the other, and the cloth's threads come out three times as long.
TEST(Cloth, WhereABodyHasFoldedIntoItselfItIsNoObstacle) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto longest = [&](double (*bent)(double)) {  // of its threads, metres
    constexpr std::uint32_t kLong = 44;
    const Crook c(kLong, bent);
    const auto s = c.plan->solver(d.get());
    s->begin();
    double most = 0;
    for (std::uint32_t n = 1; n <= kLong; ++n) {
      EXPECT_TRUE(s->step(c.plan->given(n), {}));
      const Block b = s->samples().at(0);
      if (b.same) continue;
      std::string why;
      const auto h = ir::shape_head(b.bytes, b.bytes.size(), why);
      const auto at = [&](std::uint32_t v) { return ir::shape_point(*h, b.bytes.data(), v).place; };
      for (const auto& f : c.cloth.mesh.faces) {
        const auto p = at(f[0]), q = at(f[1]);
        most = std::max(most, std::hypot(double(p[0] - q[0]), p[1] - q[1], p[2] - q[2]));
      }
    }
    return most;
  };
  const double open = longest([](double n) { return .8 * std::clamp(n / 40, 0., 1.); }), folded = longest([](double n) { return 1.5 * std::clamp(n / 40, 0., 1.); });
  std::printf("the longest side of a face: %.1f mm in an open crook, %.1f mm in one that is folded shut\n", 1000 * open, 1000 * folded);
  EXPECT_LT(open, .025);  // 22.6 mm in the cut
  EXPECT_LT(folded, 1.3 * open);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
}

// Every access that a kernel makes, held to what it was given: Vulkan's validation layer, asked for by the environment, as it
// takes minutes.
TEST(Cloth, NoKernelReachesPastWhatItWasGiven) {
  if (!std::getenv("PLD_SIM_GUARD")) GTEST_SKIP() << "PLD_SIM_GUARD=1 asks for it";
  gpu::DeviceOptions o = gpu::testkit::options();
  o.guard = true;
  PLD_GPU_OPEN(d, o);
  const Folder f;
  const auto plan = cloth_plan(flag(2, 2, .04, 2), [](std::uint32_t n) { return windy(n); });
  EXPECT_TRUE(go(f.at, *plan, *d).whole);
  const auto touching = cloth_plan(skirt(4), skirt_given);
  EXPECT_TRUE(go(f.at, *touching, *d).whole);
  EXPECT_TRUE(go(f.at, *Led(3).plan(), *d).whole);
  const Crook folded(2, [](double) { return 1.5; });
  EXPECT_TRUE(go(f.at, *folded.plan, *d).whole);
  EXPECT_EQ(d->errorCount(), 0u) << told(*d);
}

}  // namespace
}  // namespace palladion::sim
