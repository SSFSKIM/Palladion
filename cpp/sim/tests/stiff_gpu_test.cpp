// Stiff bodies on the card: what they do, and the same bits in one go, stopped and gone on with.
#include <gtest/gtest.h>
#include <unistd.h>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "palladion/gpu/testkit.h"
#include "palladion/sim/run.h"
#include "palladion/sim/stiff.h"
#include "turned.h"

namespace palladion::sim {
namespace {

namespace fs = std::filesystem;

struct Folder {
  static inline int count = 0;
  fs::path at = fs::temp_directory_path() / ("pld-stiff-" + std::to_string(::getpid()) + "-" + std::to_string(count++));
  Folder() { fs::remove_all(at), fs::create_directories(at); }
  ~Folder() { fs::remove_all(at); }
};
StiffShape box(float x, float y, float z) {
  StiffShape s;
  s.kind = StiffShape::Kind::Box, s.size = {x, y, z};
  return s;
}
StiffShape ball(float r) {
  StiffShape s;
  s.size = {r, 0, 0};
  return s;
}
struct Pose {
  std::array<float, 3> at;
  std::array<float, 4> turn;
  std::array<float, 3> speed, spin;
};
/// What there is at each moment, with what was asked of the card between them.
std::vector<std::vector<Pose>> all_of(const Plan& plan, gpu::Device& d) {
  const auto solver = plan.solver(&d);
  solver->begin();
  std::vector<std::vector<Pose>> out;
  for (std::uint32_t n = 1; n <= plan.moments() + 1; ++n) {
    if (n > plan.settle) {
      auto b = solver->samples();
      if (b.at(0).same) out.push_back(out.back());
      else out.emplace_back(b[0].bytes.size() / sizeof(Pose)), std::memcpy(out.back().data(), b[0].bytes.data(), b[0].bytes.size());
    }
    if (n <= plan.moments()) EXPECT_TRUE(solver->step(plan.given(n), {}));
  }
  EXPECT_EQ(d.errorCount(), 0u);
  return out;
}
Stiff floor() {
  Stiff s;
  s.shapes = {box(4, 4, .1f)};
  s.bodies = {{0, 0, .5f, .2f, 0, {{0, 0, -.1f}}, {}}};
  return s;
}

TEST(Stiff, ATowerStandsToTheBitUntilABallHitsIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(box(.05f, .05f, .03f)), s.shapes.push_back(ball(.06f));
  for (int i = 0; i < 6; ++i) s.bodies.push_back({1, .36, .5f, .2f, 0, {{0, 0, .03f + .06f * float(i)}}, {}});
  s.bodies.push_back({2, 1.8, .5f, .2f, 0, {{-.35f, .01f, .25f}}, {{5, 0, .5f}, {}}});
  s.steps = 24;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  ASSERT_EQ(at.size(), 25u);
  for (int k = 0; k <= 2; ++k)
    for (int i = 1; i <= 6; ++i)
      for (int a = 0; a < 3; ++a) EXPECT_EQ(at[k][i].at[a], s.bodies[i].start.place[a]) << k << " " << i;
  EXPECT_GT(at.back()[5].at[0], .1f) << "the ball took it along";
  EXPECT_LT(at.back()[1].at[0], .02f) << "and the one below stayed";
  for (const auto& p : at.back())
    if (&p != &at.back()[0]) EXPECT_GT(p.at[2], .02f);
}

TEST(Stiff, ItSlidesAsFrictionLetsItAndFallsAsThingsFall) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const double deg : {15., 30.}) {
    Stiff s = floor();
    s.shapes.push_back(box(.05f, .05f, .03f)), s.shapes.push_back(ball(.02f));
    s.bodies.push_back({1, .36, .5f, .2f, 0, {{0, 0, .03f}}, {}});
    s.bodies.push_back({2, .1, .5f, .2f, 0, {{0, 1, 2}}, {}});
    s.steps = 30;
    const double a = deg * 3.14159265358979 / 180;
    const auto plan = stiff_plan(s, [&](std::uint32_t) {
      StiffGiven g;
      g.gravity = {float(9.81 * std::sin(a)), 0, float(-9.81 * std::cos(a))};
      return g;
    });
    const auto at = all_of(*plan, *d);
    const double t = .5, slides = std::max(0., 9.81 * (std::sin(a) - .5 * std::cos(a)));
    EXPECT_NEAR(at.back()[1].at[0], .5 * slides * t * t, 1e-3) << deg;
    EXPECT_NEAR(at.back()[2].at[0], .5 * 9.81 * std::sin(a) * t * t, 2e-3) << deg;
  }
}

TEST(Stiff, ABallThatIsThrownSkiddingRollsInTheEnd) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(ball(.05f));
  s.bodies.push_back({1, 1, .5f, 0, 0, {{-1, 0, .05f}}, {{1, 0, 0}, {}}});
  s.steps = 30;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  // Five sevenths of its speed are left once it rolls, and nothing takes from those.
  EXPECT_NEAR(at.back()[1].speed[0], 5 / 7., 5e-3);
  EXPECT_NEAR(at.back()[1].spin[1], 5 / 7. / .05, .15);
  EXPECT_NEAR(at.back()[1].at[2], .05, 1e-4);
}

TEST(Stiff, WhatIsLedCarriesWhatStandsOnItAndLetsItGo) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(box(.2f, .2f, .02f)), s.shapes.push_back(box(.04f, .04f, .04f));
  s.bodies.push_back({1, 1, .5f, .2f, 0, {{0, 0, .5f}}, {}});    // a tray, let go after a third of a second
  s.bodies.push_back({2, .1, .5f, .2f, 0, {{0, 0, .56f}}, {}});  // and what stands on it
  s.steps = 40;
  const double w = 4, h = 1 / 60.;
  const auto x = [&](double t) { return .1 * (1 - std::cos(w * t)); };
  const auto plan = stiff_plan(s, [&](std::uint32_t n) {
    StiffGiven g;
    if (n > 20) return g;
    StiffLed l;
    const double a = h * (n - 1), b = h * n;
    l.body = 1, l.how = StiffLed::How::Led;
    l.at0.place = {float(x(a)), 0, .5f}, l.at1.place = {float(x(b)), 0, .5f};
    l.going0.speed = {float(.1 * w * std::sin(w * a)), 0, 0}, l.going1.speed = {float(.1 * w * std::sin(w * b)), 0, 0};
    g.led = {l};
    return g;
  });
  const auto at = all_of(*plan, *d);
  EXPECT_NEAR(at[20][1].at[0], x(20 * h), 1e-5);
  EXPECT_NEAR(at[20][2].at[0], at[20][1].at[0], 2e-3) << "it goes along";
  const double t = 10 * h;
  EXPECT_NEAR(at[30][1].at[2], .5 - .5 * 9.81 * t * t, 2e-3) << "and both fall";
  EXPECT_NEAR(at[30][1].at[0] - at[20][1].at[0], .1 * w * std::sin(w * 20 * h) * t, 2e-3) << "on the way that it had";
}

// What is thrown leaves from where and as fast as it is told.
TEST(Stiff, WhatIsThrownGoesAsFastAsItIsTold) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(box(.1f, .05f, .02f));
  s.bodies.push_back({1, 1, .5f, .2f, 0, {{0, 0, 3}}, {}});
  s.steps = 12, s.tries = 0;
  const auto plan = stiff_plan(s, [&](std::uint32_t n) {
    StiffGiven g;
    if (n > 5) return g;
    StiffLed l;
    l.body = 1, l.how = n < 5 ? StiffLed::How::Led : StiffLed::How::Thrown;
    l.at0.place = l.at1.place = {0, 0, 3}, l.at0.turn = l.at1.turn = {.6f, 0, .8f, 0};
    if (n == 5) l.going0 = {{4, 1, 0}, {0, 3, 0}};  // about its own middle axis, along which it stays
    g.led = {l};
    return g;
  });
  const auto at = all_of(*plan, *d);
  const double t = 8 / 60.;
  EXPECT_EQ(at[4][1].speed[0], 0);
  EXPECT_NEAR(at[12][1].at[0], 4 * t, 1e-4);
  EXPECT_NEAR(at[12][1].at[1], t, 1e-4);
  EXPECT_NEAR(at[12][1].at[2], 3 - .5 * 9.81 * t * t, 1e-3);
  EXPECT_NEAR(at[12][1].spin[1], 3, 1e-4);
}

// A cup by its faces, whose inside is a place, and marbles that fall into it.
Stiff cup(std::uint32_t steps) {
  Stiff s = floor();
  s.shapes.push_back(testing::turned({{0, 0}, {.05, 0}, {.06, .12}, {.055, .12}, {.0455, .005}, {0, .005}}, 48)), s.shapes.push_back(ball(.012f));
  s.bodies.push_back({1, .3, .4f, .2f, 0, {}, {}});
  for (int i = 0; i < 9; ++i) s.bodies.push_back({2, .018, .3f, .4f, 1e-4f, {{.026f * float(i % 3 - 1), .026f * float(i / 3 - 1), .05f + .004f * float(i)}}, {}});
  s.steps = steps, s.tries = 2;
  return s;
}
TEST(Stiff, MarblesStayInACup) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const float size : {1.f, 3.f}) {  // said as large as they are, and as shapes of a third of that
    Stiff s = cup(45);
    for (std::size_t k = 1; k < s.shapes.size(); ++k) {
      for (float& v : s.shapes[k].size) v /= size;
      for (auto& p : s.shapes[k].points)
        for (float& v : p) v /= size;
    }
    for (std::size_t i = 1; i < s.bodies.size(); ++i) s.bodies[i].size = size;
    std::vector<StiffOverlap> into;
    const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; }, &into);
    EXPECT_TRUE(into.empty());
    const auto at = all_of(*plan, *d);
    EXPECT_NEAR(at.back()[1].at[2], 0, 1e-3);
    for (std::size_t i = 2; i < at.back().size(); ++i) {
      const auto& p = at.back()[i].at;
      EXPECT_GT(p[2], .005f + .0115f) << i;
      EXPECT_LT(p[2], .06f) << i;
      EXPECT_LT(std::hypot(p[0], p[1]), .043f) << i;
    }
  }
}

// What a knock gives back is the stuff's, for a ball and for a box that lands on four corners and four edges at once.
TEST(Stiff, AKnockGivesBackWhatTheStuffDoes) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.bodies[0].bounce = 0;
  s.shapes.push_back(ball(.1f)), s.shapes.push_back(box(.1f, .1f, .1f));
  const float shares[]{0, .3f, .6f, .9f};
  for (int k = 0; k < 4; ++k)
    for (int j = 0; j < 2; ++j) s.bodies.push_back({std::uint32_t(1 + j), 2, .4f, shares[k], 0, {{.6f * float(k) - 1, .8f * float(j), .6f}}, {}});
  s.steps = 90;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  for (std::size_t i = 1; i < s.bodies.size(); ++i) {
    std::size_t low = 0;
    while (at[low + 1][i].at[2] < at[low][i].at[2] || low < 5) ++low;
    float high = 0;
    for (std::size_t n = low; n < at.size() && (n < low + 3 || at[n][i].at[2] >= at[n - 1][i].at[2]); ++n) high = std::max(high, at[n][i].at[2]);
    const float share = s.bodies[i].bounce;
    EXPECT_NEAR(std::sqrt(std::max(high - .1f, 0.f) / .5f), share, share > 0 ? .06f : .11f) << i;
  }
}

// A sheet holds what lies on it, whichever way its faces look.
TEST(Stiff, ASheetHoldsWhatFallsOnIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const bool over : {false, true}) {
    Stiff s;
    s.shapes.resize(2);
    StiffShape& sheet = s.shapes[0];
    sheet.kind = StiffShape::Kind::Mesh, sheet.open = true;
    constexpr std::uint32_t n = 12;
    for (std::uint32_t i = 0; i <= n; ++i)
      for (std::uint32_t j = 0; j <= n; ++j) sheet.points.push_back({4.f * float(i) / n - 2, 4.f * float(j) / n - 2, 0});
    for (std::uint32_t i = 0; i < n; ++i)
      for (std::uint32_t j = 0; j < n; ++j) {
        const std::uint32_t a = i * (n + 1) + j, b = a + n + 1;
        sheet.faces.push_back({a, b, a + 1}), sheet.faces.push_back({a + 1, b, b + 1});
      }
    if (over)
      for (auto& f : sheet.faces) std::swap(f[1], f[2]);
    s.shapes[1] = box(.02f, .02f, .02f);
    s.bodies = {{0, 0, .5f, .2f, 0, {}, {}}, {1, .05, .5f, .2f, 0, {{.4f, .3f, .1f}}, {}}};
    s.steps = 60;
    const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
    EXPECT_NEAR(all_of(*plan, *d).back()[1].at[2], .02, 1e-4) << over;
  }
}

// Two that were put into each other are parted, and not shot apart.
TEST(Stiff, WhatWasPutIntoAnotherIsParted) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(box(.05f, .05f, .05f));
  s.bodies.push_back({1, .5, .5f, .2f, 0, {{0, 0, .05f}}, {}});
  s.bodies.push_back({1, .5, .5f, .2f, 0, {{.097f, .04f, .05f}}, {}});
  s.bodies.push_back({1, .5, .5f, .2f, 0, {{1, 0, .05f}}, {}});  // far into each other: whatever becomes of those, it is slow
  s.bodies.push_back({1, .5, .5f, .2f, 0, {{1.085f, .01f, .05f}}, {}});
  s.steps = 40;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  float fast = 0;
  for (const auto& m : at)
    for (std::size_t i = 1; i < m.size(); ++i) fast = std::max(fast, std::hypot(m[i].speed[0], m[i].speed[1], m[i].speed[2]));
  EXPECT_LT(fast, .3f);
  EXPECT_NEAR(at.back()[2].at[0] - at.back()[1].at[0], .102, 4e-3);
}

// Every access that a kernel makes, held to what it was given: Vulkan's validation layer, asked for by the environment, as it
// takes minutes.
TEST(Stiff, NoKernelReachesPastWhatItWasGiven) {
  if (!std::getenv("PLD_SIM_GUARD")) GTEST_SKIP() << "PLD_SIM_GUARD=1 asks for it";
  gpu::DeviceOptions o = gpu::testkit::options();
  o.guard = true;
  PLD_GPU_OPEN(d, o);
  EXPECT_EQ(all_of(*stiff_plan(cup(3), [](std::uint32_t) { return StiffGiven{}; }), *d).size(), 4u);
  EXPECT_EQ(d->errorCount(), 0u);
}

TEST(Stiff, StoppedAndGoneOnWithItIsTheSame) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(box(.05f, .03f, .02f)), s.shapes.push_back(ball(.03f));
  for (int i = 0; i < 12; ++i)
    s.bodies.push_back({1 + std::uint32_t(i % 2), .2, .4f, .3f, 0, {{.03f * float(i % 3), .02f * float(i % 4), .1f + .07f * float(i)}, {.8f, .6f * float(i % 2), .6f * float(1 - i % 2), 0}}, {}});
  s.steps = 20, s.tries = 4;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const Folder whole, parts;
  const Names names(*plan);
  const auto go = [&](const fs::path& at, const Stop& stop) {
    List list(at, plan->start());
    return Runner(*plan, names, {at}, "test").run(list, d.get(), stop);
  };
  EXPECT_TRUE(go(whole.at, {}).whole);
  std::uint32_t turns = 0;
  for (Progress p; !p.whole && turns < 60; ++turns) {
    int asked = 0;
    p = go(parts.at, [&] { return ++asked > 40; });
    EXPECT_EQ(p.differed, 0u);
  }
  EXPECT_GT(turns, 1u);
  const List a(whole.at, plan->start()), b(parts.at, plan->start());
  for (const ir::Hash& n : names.names) {
    const Entry *x = a.find(n), *y = b.find(n);
    ASSERT_TRUE(x && y);
    ASSERT_EQ(x->samples.size(), y->samples.size());
    if (!x->samples.empty()) EXPECT_EQ(x->samples[0].digest, y->samples[0].digest);
  }
}

}  // namespace
}  // namespace palladion::sim
