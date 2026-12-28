// A liquid and what it moves, on the card: what floats lies as deep as its weight asks and lies still; what is lighter is as sluggish as the liquid that
// it has to push aside; what is heavier sinks and lies on the bottom; and all of it is the same in one go or stopped and gone on with.
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "palladion/gpu/testkit.h"
#include "palladion/sim/afloat.h"
#include "palladion/sim/run.h"
#include "vessel.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;
using namespace testing;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-afloat-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
using Row = std::array<float, 13>;  // place, turn x y z w, speed, spin

/// A pool in a can whose floor is at 0, as deep as `deep`, with these bodies in it, all of which it meets.
Afloat pool(double cell, double wide, double deep, double high, std::uint32_t steps, double step) {
  Afloat a;
  a.liquid.cell = cell, a.liquid.step = step, a.liquid.steps = steps, a.liquid.tension = 0;
  a.liquid.shapes = {cup(wide, high, .01)}, a.liquid.bodies = {0};
  a.liquid.fills = {{.shape = -1, .from = {float(.9 * wide), 0, float(deep / 2)}, .level = deep}};
  StiffShape can;
  can.kind = StiffShape::Kind::Mesh, can.points = a.liquid.shapes[0].points, can.faces = a.liquid.shapes[0].faces;
  a.stiff.shapes = {can}, a.stiff.step = step, a.stiff.steps = steps;
  a.stiff.bodies.resize(1);
  return a;
}
std::unique_ptr<Plan> planned(Afloat a) {
  return afloat_plan(std::move(a), [](std::uint32_t) {
    LiquidGiven g;
    g.poses.resize(1);
    return g;
  }, [](std::uint32_t) { return StiffGiven{}; });
}
/// Of body `b` a row at each moment of the story.
std::vector<Row> rows(gpu::Device& d, const Plan& plan, std::uint32_t b, const fs::path& at, const Stop& stop = {}) {
  const Names names(plan);
  List list(at, plan.start());
  std::vector<Row> out;
  for (Progress q; !q.whole;) q = Runner(plan, names, {at}, "test").run(list, &d, stop);
  for (const ir::Hash& n : names.names)
    if (const Entry* e = list.find(n); e && !e->samples.empty()) {  // the tries before the story give none
      const Digest its = e->samples.at(2).digest;
      const Bytes bytes = *Store{at}.get(its, fs::file_size(Store{at}.path(its)));
      Row r{};
      std::memcpy(r.data(), bytes.data() + b * sizeof(Row), sizeof(Row));
      out.push_back(r);
    }
  return out;
}

TEST(Afloat, ABlockOfHalfItsWeightLiesHalfUnder) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Afloat a = pool(.01, .12, .12, .2, 40, 1. / 30);
  StiffShape block;
  block.kind = StiffShape::Kind::Box, block.size = {.04f, .04f, .02f};
  a.stiff.shapes.push_back(block);
  // It is let go a tenth of a cell too high.
  a.stiff.bodies.push_back({.shape = 1, .mass = 1000 * .08 * .08 * .04 / 2, .start = {{0, 0, .121f}, {1, 0, 0, 0}}});
  a.floats = {1};
  const Folder f;
  const auto way = rows(*d, *planned(std::move(a)), 1, f.at);
  EXPECT_EQ(d->errorCount(), 0u) << gpu::testkit::options().adapter;
  ASSERT_EQ(way.size(), 41u);
  double low = 1, high = 0, fast = 0, lean = 0;
  for (std::size_t i = 0; i < way.size(); i += 4) std::fprintf(stderr, "%.4f ", way[i][2]);
  for (std::size_t i = 20; i < way.size(); ++i) low = std::min<double>(low, way[i][2]), high = std::max<double>(high, way[i][2]), fast = std::max<double>(fast, std::hypot(way[i][7], way[i][8], way[i][9])), lean = std::max<double>(lean, std::hypot(way[i][3], way[i][4]));
  std::fprintf(stderr, "[afloat] a block of half its weight: %.4f to %.4f m high, up to %.4f m/s, leaning %.3f\n", low, high, fast, 2 * lean);
  // At rest its middle is at the surface; and it lies still, whatever cells its waterline goes through.
  EXPECT_NEAR((low + high) / 2, .12, .002);
  EXPECT_LT(high - low, .003);
  EXPECT_LT(lean, .02);
}

// A ball a tenth as heavy as water, let go deep under: it has to push half as much water as it takes the place of (d'Alembert's added mass), so it goes
// up at .9 / (.1 + .5) of g and not at nine times that.
TEST(Afloat, ALightBallIsAsSluggishAsTheWaterRoundIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  constexpr double R = .03, kStep = 1. / 120;
  Afloat a = pool(.0075, .12, .24, .3, 9, kStep);
  StiffShape ball;
  ball.kind = StiffShape::Kind::Ball, ball.size = {float(R), 0, 0};
  a.stiff.shapes.push_back(ball), a.stiff.tries = 0;
  a.stiff.bodies.push_back({.shape = 1, .mass = 100 * 4 / 3. * M_PI * R * R * R, .start = {{0, 0, .1f}, {1, 0, 0, 0}}});
  a.floats = {1};
  const Folder f;
  const auto way = rows(*d, *planned(std::move(a)), 1, f.at);
  const double t = 6 * kStep, up = way.at(6)[9] / t, free = .9 / .6 * 9.81;
  std::fprintf(stderr, "[afloat] a ball of a tenth of water's weight goes up at %.2f m/s2 (%.2f in a wide sea), %.2f by its way\n", up, free, 2 * (way[6][2] - way[0][2]) / (t * t));
  EXPECT_NEAR(up / free, 1, .15);
  EXPECT_LT(std::hypot(way[6][7], way[6][8]), .05 * way[6][9]);
}

TEST(Afloat, AHeavyOneSinksAndLiesOnTheBottomAndTheSameStoppedAndGoneOnWith) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto scene = [] {
    Afloat a = pool(.01, .1, .1, .16, 24, 1. / 24);
    StiffShape ball, block;
    ball.kind = StiffShape::Kind::Ball, ball.size = {.025f, 0, 0};
    block.kind = StiffShape::Kind::Box, block.size = {.03f, .02f, .01f};
    a.stiff.shapes.push_back(ball), a.stiff.shapes.push_back(block);
    a.stiff.bodies.push_back({.shape = 1, .mass = 2500 * 4 / 3. * M_PI * .025 * .025 * .025, .start = {{.03f, 0, .15f}, {1, 0, 0, 0}}});
    a.stiff.bodies.push_back({.shape = 2, .mass = 300 * .06 * .04 * .02, .start = {{-.04f, .01f, .14f}, {1, 0, 0, 0}}});
    a.floats = {1, 2};
    return planned(std::move(a));
  };
  const Folder whole, parts;
  int asked = 0;
  const auto one = rows(*d, *scene(), 1, whole.at), other = rows(*d, *scene(), 1, parts.at, [&] { return ++asked % 4 == 0; });
  EXPECT_EQ(d->errorCount(), 0u) << gpu::testkit::options().adapter;
  ASSERT_EQ(one.size(), other.size());
  for (std::size_t i = 0; i < one.size(); ++i) EXPECT_EQ(one[i], other[i]) << i;
  std::fprintf(stderr, "[afloat] a ball of glass at the end %.4f m high, %.4f m/s\n", one.back()[2], std::hypot(one.back()[7], one.back()[8], one.back()[9]));
  EXPECT_NEAR(one.back()[2], .025, .003);
  const auto wood = rows(*d, *scene(), 2, whole.at);
  std::fprintf(stderr, "[afloat] a block of wood beside it %.4f m high\n", wood.back()[2]);
  EXPECT_GT(wood.back()[2], .09);
  EXPECT_LT(wood.back()[2], .125);
}

}  // namespace
}  // namespace palladion::sim
