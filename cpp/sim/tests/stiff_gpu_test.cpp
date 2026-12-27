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

StiffShape rod(float r, float half) {
  StiffShape s;
  s.kind = StiffShape::Kind::Rod, s.size = {r, half, 0};
  return s;
}
TEST(Stiff, ARodRollsOnItsSideAndLiesAcrossAnother) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  const float r = .02f, half = .1f, over = .70710678f;
  s.shapes.push_back(rod(r, half));
  s.bodies.push_back({1, .3, .5f, 0, 0, {{0, 0, r}, {over, over, 0, 0}}, {{.5f, 0, 0}, {}}});                // along y, thrown along x
  s.bodies.push_back({1, .3, .5f, 0, 0, {{0, 2, r}, {over, over, 0, 0}}, {}});                                // and one that lies,
  s.bodies.push_back({1, .3, .5f, 0, 0, {{0, 2, 3 * r + .02f}, {over, 0, over, 0}}, {}});                      // on whose middle another falls across,
  s.bodies.push_back({1, .3, .5f, 0, 0, {{0, -2, half + r + .01f}, {std::cos(.2f), std::sin(.2f), 0, 0}}, {}});  // and one that falls on its round end and then over
  s.steps = 150;
  const auto at = all_of(*stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; }), *d);
  const Pose &rolls = at.back()[1], &across = at.back()[3], &fell = at.back()[4];
  EXPECT_NEAR(rolls.at[2], r, 5e-4);
  EXPECT_NEAR(rolls.spin[1] * r, rolls.speed[0], 2e-3) << "it rolls";
  EXPECT_NEAR(rolls.speed[0], .5 / (1 + .49), .02);  // its own turning takes up a little less than half as much as its going
  EXPECT_LT(across.at[2], 3 * r + 1e-3);
  EXPECT_NEAR(fell.at[2], r, 1e-3);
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
    while (low + 1 < at.size() && (at[low + 1][i].at[2] < at[low][i].at[2] || low < 5)) ++low;
    ASSERT_LT(low + 1, at.size()) << i << " never turned round";
    float high = 0;
    for (std::size_t n = low; n < at.size() && (n < low + 3 || at[n][i].at[2] >= at[n - 1][i].at[2]); ++n) high = std::max(high, at[n][i].at[2]);
    const float share = s.bodies[i].bounce;
    EXPECT_NEAR(std::sqrt(std::max(high - .1f, 0.f) / .5f), share, share > 0 ? .06f : .11f) << i;
  }
}

// However near one begins to what it hits, it gives back the same: the first period may end just as they meet.
TEST(Stiff, AKnockIsOneWhereverItBegins) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const float speed : {1.f, 6.f}) {  // the faster is found too hard for its small steps as it meets, and tried again in shorter ones
    Stiff s = floor();
    s.bodies[0].bounce = 0;
    s.shapes.push_back(ball(.1f));
    for (int i = 0; i < 24; ++i) s.bodies.push_back({1, 1, 0, .9f, 0, {{.3f * float(i % 6) - 1, .3f * float(i / 6) - 1, .1f + speed * (1.45e-3f + 1.5e-5f * float(i))}}, {{0, 0, -speed}, {}}});
    s.steps = 6;
    const auto plan = stiff_plan(s, [](std::uint32_t) { StiffGiven g; g.gravity = {0, 0, 0}; return g; });
    const auto at = all_of(*plan, *d);
    for (std::size_t i = 1; i < s.bodies.size(); ++i) EXPECT_NEAR(at.back()[i].speed[2], .9f * speed, .06f * speed) << i << " at " << speed;
  }
}

// Fast and small against thin, from right before it; and from close by into something broad.
TEST(Stiff, NothingGoesThroughWhatIsThin) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s;
  s.shapes = {box(.5f, .5f, 5e-4f), ball(5e-3f), ball(.1f)};
  s.bodies = {{0, 0, .5f, .2f, 0, {}, {}}};
  for (int i = 0; i < 4; ++i) s.bodies.push_back({1, 4e-3, .5f, .2f, 0, {{.1f * float(i), 0, 5.505e-3f + 1e-3f * float(i)}}, {{0, 0, -90}, {}}});
  s.bodies.push_back({2, 1, .5f, .2f, 0, {{-.3f, 0, .1006f}}, {{0, 0, -75}, {}}});
  s.steps = 3;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  for (std::size_t i = 1; i < s.bodies.size(); ++i) EXPECT_GT(at.back()[i].at[2], 0) << i;
}

// What is hit as it rests has all of the push that woke it.
TEST(Stiff, WhatIsWokenHasWhatWokeIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const float gap : {4.3e-3f, 4.9e-3f, 2e-2f}) {
    Stiff s;
    s.shapes = {ball(.1f)};
    s.bodies = {{0, 1, 0, .5f, 0, {}, {}}, {0, 1, 0, .5f, 0, {{-.2f - gap, 0, 0}}, {{3, 0, 0}, {}}}};
    s.steps = 4;
    const auto plan = stiff_plan(s, [](std::uint32_t) { StiffGiven g; g.gravity = {0, 0, 0}; return g; });
    const auto at = all_of(*plan, *d);
    EXPECT_NEAR(at.back()[0].speed[0] + at.back()[1].speed[0], 3, .01) << gap;
    EXPECT_GT(at.back()[0].speed[0], 2) << gap;
  }
}

StiffLed led_to(std::uint32_t body, std::array<float, 3> from, std::array<float, 3> to) {
  StiffLed l;
  l.body = body, l.how = StiffLed::How::Led, l.at0.place = from, l.at1.place = to;
  return l;
}

// What stands on a shelf falls once that is off, or elsewhere at once.
TEST(Stiff, WhatLosesItsHoldFalls) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const bool off : {true, false}) {
    Stiff s = floor();
    s.shapes.push_back(box(.3f, .3f, .02f)), s.shapes.push_back(box(.05f, .05f, .05f));
    s.bodies.push_back({1, 0, .5f, .2f, 0, {{0, 0, 1}}, {}}), s.bodies.push_back({2, .5, .5f, .2f, 0, {{0, 0, 1.07f}}, {}});
    s.steps = 30;
    const auto plan = stiff_plan(s, [&](std::uint32_t n) {
      StiffGiven g;
      if (n < 15) return g;
      g.led = {led_to(1, {2, 0, 1}, {2, 0, 1})};
      if (off) g.led[0] = {}, g.led[0].body = 1, g.led[0].how = StiffLed::How::Away;
      return g;
    });
    const auto at = all_of(*plan, *d);
    EXPECT_EQ(at[14][2].at[2], 1.07f);
    EXPECT_NEAR(at[29][2].at[2], 1.07 - .5 * 9.81 * .25 * .25, 5e-3) << off;
  }
}

// It ends its way as fast as it is told, which is how it is seen and how it goes on: here it stops.
TEST(Stiff, WhatIsLedToAStandstillStandsStill) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s;
  s.shapes = {box(.1f, .1f, .1f)};
  s.bodies = {{0, 1, .5f, .2f, 0, {}, {}}};
  s.steps = 4, s.tries = 0;
  const auto plan = stiff_plan(s, [&](std::uint32_t n) {
    StiffGiven g;
    g.gravity = {0, 0, 0};
    if (n == 1) g.led = {led_to(0, {0, 0, 0}, {.1f, 0, 0})};
    if (n == 2) g.led = {led_to(0, {.1f, 0, 0}, {.1f, 0, 0})};
    return g;
  });
  const auto at = all_of(*plan, *d);
  EXPECT_EQ(at[1][0].speed[0], 0);
  EXPECT_NEAR(at[4][0].at[0], .1, 1e-6);
  EXPECT_NEAR(at[4][0].speed[0], 0, 1e-6);
  // And a new solver for each step finds the same.
  const auto whole = plan->solver(d.get());
  whole->begin();
  Bytes state = whole->keep();
  for (std::uint32_t n = 1; n <= 4; ++n) {
    const auto anew = plan->solver(d.get());
    anew->restore(state);
    whole->step(plan->given(n), {}), anew->step(plan->given(n), {});
    state = whole->keep();
    EXPECT_EQ(state, anew->keep()) << n;
  }
}

// A bead turns more than once round in a thirtieth of a second, and more than half round in a period.
TEST(Stiff, WhatSpinsFastTurnsAsFarAsItSpins) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s;
  s.shapes = {ball(.01f)};
  s.bodies = {{0, .01, .5f, .2f, 0, {}, {{}, {0, 0, 2500}}}};
  s.steps = 2;
  const auto plan = stiff_plan(s, [](std::uint32_t) { StiffGiven g; g.gravity = {0, 0, 0}; return g; });
  const auto at = all_of(*plan, *d);
  const double half = 2500 * 2 / 60. / 2;
  const auto& q = at.back()[0].turn;  // x y z w
  EXPECT_NEAR(std::abs(q[3] * std::cos(half) + q[2] * std::sin(half)), 1, 1e-3);
}

TEST(Stiff, WhatCannotBeIsRefusedByName) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto said = [&](const std::function<void(Stiff&)>& change, const std::function<StiffGiven(std::uint32_t)>& given = [](std::uint32_t) { return StiffGiven{}; }) -> std::string {
    Stiff s = floor();
    s.shapes.push_back(ball(.1f)), s.bodies.push_back({1, 1, .5f, .2f, 0, {{0, 0, .1f}}, {}});
    s.steps = 1, s.tries = 0;
    try {
      change(s);
      const auto plan = stiff_plan(s, given);
      const auto solver = plan->solver(d.get());
      solver->begin(), solver->step(plan->given(1), {});
    } catch (const std::runtime_error& e) {
      return e.what();
    }
    return "";
  };
  EXPECT_EQ(said([](Stiff&) {}), "");
  EXPECT_NE(said([](Stiff& s) { s.bodies[1].mass = 1e50; }).find("weighs so much"), std::string::npos);
  EXPECT_NE(said([](Stiff& s) { s.bodies[1].start.place[2] = NAN; }).find("begins nowhere"), std::string::npos);
  EXPECT_NE(said([](Stiff& s) {
    StiffShape& sheet = s.shapes.emplace_back();
    sheet.kind = StiffShape::Kind::Mesh, sheet.open = true, sheet.points = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, sheet.faces = {{0, 1, 3}};
    s.bodies.push_back({2, 0, .5f, .2f, 0, {}, {}});
  }).find("names a point"), std::string::npos);
  EXPECT_NE(said([](Stiff&) {}, [](std::uint32_t) { StiffGiven g; g.led = {led_to(1, {}, {}), led_to(1, {}, {})}; return g; }).find("says twice"), std::string::npos);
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

// One that begins a hair in what it stands on, and is pushed down on: it goes no deeper than any would.
TEST(Stiff, WhatWasPutIntoAnotherBearsItsLoad) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(ball(.05f)), s.shapes.push_back(box(.05f, .05f, .05f));
  const float into = 1e-4f;
  s.bodies.push_back({1, .1, .5f, .2f, 0, {{0, 0, .05f - into}}, {}});
  s.bodies.push_back({2, .1, .5f, .2f, 0, {{1, 0, .05f - into}}, {}});
  s.steps = 30;
  for (const float push : {100.f, 300.f}) {
    const auto plan = stiff_plan(s, [&](std::uint32_t) {
      StiffGiven g;
      for (const std::uint32_t i : {1u, 2u}) {
        StiffLed l;
        l.body = i, l.push = {0, 0, -push};
        g.led.push_back(l);
      }
      return g;
    });
    for (const auto& m : all_of(*plan, *d))
      for (std::size_t i = 1; i < m.size(); ++i) EXPECT_NEAR(m[i].at[2], .05f, 5e-4f) << i << " under " << push;
  }
}

// A push does as much as it is long, to the small step, whatever the next one is and however short the steps get by what others do meanwhile.
TEST(Stiff, APushDoesAllThatItDoes) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(ball(.05f));
  s.bodies.push_back({1, 1, .5f, .2f, 0, {{0, 0, 40}}, {}});
  s.bodies.push_back({1, 1, .5f, .2f, 0, {{1, 0, .4f}}, {{0, 0, -30}, {}}});
  s.steps = 4;
  const auto plan = stiff_plan(s, [](std::uint32_t n) {
    StiffGiven g;
    g.gravity = {0, 0, 0};
    StiffLed l;
    l.body = 1, l.push = {n == 1 ? 600.f : n == 2 ? -600.f : 0.f, 0, 0};
    if (n == 1 || n == 2) g.led.push_back(l);
    return g;
  });
  const auto at = all_of(*plan, *d);
  EXPECT_NEAR(at.back()[1].speed[0], 0, 1e-3);
  EXPECT_NEAR(at.back()[1].at[0], 600 * float(double(s.step) * double(s.step)), 2e-3);
}

double far_apart(const std::array<float, 3>& a, const std::array<float, 3>& b) { return std::hypot(double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]); }

// A ball on a tie of its own swings as a pendulum does; on a slack one it falls until that is taut, and no further; and a bar on two ties
// turns about the line through them alone.
TEST(Stiff, WhatIsTiedSwings) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.bodies[0].start.place[2] = -9;
  s.shapes.push_back(ball(.05f)), s.shapes.push_back(box(.4f, .02f, .02f));
  const float tilt = .1f;
  s.bodies.push_back({1, 2, .5f, 0, 0, {{std::sin(tilt), 0, -std::cos(tilt)}}, {}});
  s.bodies.push_back({1, 2, .5f, 0, 0, {{3, 0, 0}}, {}});
  s.bodies.push_back({2, 1, .5f, 0, 0, {{6, 0, 0}}, {}});
  s.joints.resize(3);
  s.joints[0].a = 1, s.joints[0].ties = {{{-std::sin(tilt), 0, std::cos(tilt)}, {0, 0, 0}}};
  s.joints[1].a = 2, s.joints[1].ties = {{{0, 0, 0}, {3, 0, 0}}}, s.joints[1].slack = .5f;
  s.joints[2].a = 3, s.joints[2].ties = {{{-.4f, -.02f, 0}, {5.6f, -.02f, 0}}, {{-.4f, .02f, 0}, {5.6f, .02f, 0}}};
  s.steps = 120;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  const double w = std::sqrt(9.81 / (1 + .4 * .05 * .05) * (1 - tilt * tilt / 8));  // of one that turns with its line
  double lowest = 0, sway = 0;
  for (std::size_t k = 0; k < at.size(); ++k) {
    EXPECT_NEAR(far_apart(at[k][1].at, {}), 1, 2e-3) << k;
    EXPECT_NEAR(at[k][1].at[0], tilt * std::cos(w * double(k) / 60), 2e-3) << k;
    lowest = std::min(lowest, double(at[k][2].at[2]));
    sway = std::max(sway, std::abs(double(at[k][3].at[1])));
    EXPECT_NEAR(far_apart(at[k][3].at, {5.6f, 0, 0}), .4, 2e-3) << k;
  }
  EXPECT_NEAR(at[15][2].at[2], -.5 * 9.81 * .25 * .25, 3e-3) << "it falls while its rope is slack";
  EXPECT_GT(lowest, -.505);
  EXPECT_LT(lowest, -.499);
  EXPECT_LT(sway, 1e-3);
}

/// A heavy ball at the end of a row of rods, let go from a hand's breadth above where it hangs: how far it goes up and down in the second second.
double bobs(float eases, gpu::Device& d) {
  Stiff s = floor();
  s.bodies[0].start.place[2] = -9;
  const float half = .025f;
  s.shapes.push_back(rod(.01f, half)), s.shapes.push_back(ball(.05f));
  const auto tie = [&](std::uint32_t a, std::uint32_t b, StiffTie t) {
    StiffJoint q;
    q.a = a, q.b = b, q.ties = {t}, q.eases = eases;
    s.joints.push_back(q);
  };
  constexpr std::uint32_t kRods = 10;
  for (std::uint32_t k = 0; k < kRods; ++k) {
    s.bodies.push_back({1, .015, .5f, 0, 0, {{0, 0, -half - 2 * half * float(k)}}, {}});
    if (k == 0) tie(1, StiffJoint::kNoBody, {{0, 0, half}, {0, 0, 0}});
    else tie(k + 1, k, {{0, 0, half}, {0, 0, -half}});
  }
  s.bodies.push_back({2, 1, .5f, 0, 0, {{0, 0, -2 * half * float(kRods)}}, {}});
  tie(kRods + 1, kRods, {{0, 0, 0}, {0, 0, -half}});
  s.steps = 120;
  const auto at = all_of(*stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; }), d);
  double low = 1e9, high = -1e9;
  for (std::size_t n = 60; n < at.size(); ++n) low = std::min(low, double(at[n].back().at[2])), high = std::max(high, double(at[n].back().at[2]));
  EXPECT_LT(high, 0);
  EXPECT_GT(low, -.52) << "it sags by a few hundredths of its length at most";
  return high - low;
}
TEST(Stiff, WhatBouncesOnATieThatEasesComesToRest) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const double bounces = bobs(0, *d), rests = bobs(.7f, *d);
  std::printf("%.3g mm and %.3g mm\n", 1000 * bounces, 1000 * rests);
  EXPECT_LT(rests, .1 * bounces);
}

// What is hung on a joint stands to the bit where that bears it, and else falls, though nothing breaks while it is tried what stays.
TEST(Stiff, WhatAJointCantBearFalls) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.bodies[0].start.place[2] = -9;
  s.shapes.push_back(ball(.05f));
  const auto hang = [&](std::uint32_t from, float below, float bears) {
    const float x = float(s.bodies.size());
    s.bodies.push_back({1, 1, .5f, 0, 0, {{from ? s.bodies[from].start.place[0] : x, 0, -below}}, {}});
    StiffJoint q;
    q.a = std::uint32_t(s.bodies.size() - 1), q.most = bears * 9.81f;
    if (from) q.b = from, q.ties = {{{0, 0, .1f}, {0, 0, -.1f}}};
    else q.ties = {{{0, 0, .1f}, {x, 0, .1f - below}}};
    s.joints.push_back(q);
  };
  hang(0, .1f, 1.5f), hang(0, .1f, .5f), hang(0, .1f, 1.5f), hang(3, .3f, 1.5f);
  s.steps = 30;
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  EXPECT_EQ(at.back()[1].at, at.front()[1].at) << "it bears what hangs from it";
  EXPECT_NEAR(at.back()[2].at[2], -.1 - .5 * 9.81 * .25, .03) << "and this one doesn't";
  EXPECT_LT(at.back()[3].at[2], -1) << "nor one from which two hang";
  EXPECT_NEAR(at.back()[3].at[2] - at.back()[4].at[2], .2, 2e-3) << "which stay together";
}

// Whether a joint breaks is judged by what it pulls with: one that eases is stretched as far as three times that would stretch it.
TEST(Stiff, WhatEasesBreaksByWhatIsLeftOfItsPull) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.bodies[0].start.place[2] = -9, s.tries = 0;
  s.shapes.push_back(ball(.05f));
  for (const float bears : {2.f, .9f}) {
    const float x = float(s.bodies.size());
    s.bodies.push_back({1, 1, .5f, 0, 0, {{x, 0, 0}}, {}});
    StiffJoint q;
    q.a = std::uint32_t(s.bodies.size() - 1), q.ties = {{{0, 0, 0}, {x, 0, 0}}}, q.most = bears * 9.81f, q.eases = .7f;
    s.joints.push_back(q);
  }
  s.steps = 30;
  const auto at = all_of(*stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; }), *d);
  EXPECT_NEAR(at.back()[1].at[2], 0, 1e-3);
  EXPECT_LT(at.back()[2].at[2], -1);
}

/// Twenty-seven blocks that are glued to one cube, which goes down with `speed` onto the floor; they bear a fall of 2 m/s.
Stiff glued(float speed, std::uint32_t steps) {
  Stiff s = floor();
  const float h = .05f, up = .06f;
  s.shapes.push_back(box(h, h, h));
  const auto who = [](int x, int y, int z) { return std::uint32_t(1 + x + 3 * (y + 3 * z)); };
  for (int z = 0; z < 3; ++z)
    for (int y = 0; y < 3; ++y)
      for (int x = 0; x < 3; ++x) s.bodies.push_back({1, 1, .5f, .1f, 0, {{2 * h * float(x - 1), 2 * h * float(y - 1), up + 2 * h * float(z)}}, {{0, 0, -speed}, {}}});
  const auto glue = [&](std::uint32_t a, std::uint32_t b, int axis) {
    StiffJoint q;
    q.a = a, q.b = b, q.way[std::size_t(axis)] = -1;  // from the one up the axis down to it
    for (const float u : {-.7f * h, .7f * h})
      for (const float v : {-.7f * h, .7f * h}) {
        StiffTie t;
        t.a[std::size_t(axis)] = h, t.b[std::size_t(axis)] = -h;
        t.a[std::size_t(axis + 1) % 3] = t.b[std::size_t(axis + 1) % 3] = u, t.a[std::size_t(axis + 2) % 3] = t.b[std::size_t(axis + 2) % 3] = v;
        q.ties.push_back(t);
      }
    s.joints.push_back(q);
  };
  for (int z = 0; z < 3; ++z)
    for (int y = 0; y < 3; ++y)
      for (int x = 0; x < 3; ++x) {
        if (x < 2) glue(who(x, y, z), who(x + 1, y, z), 0);
        if (y < 2) glue(who(x, y, z), who(x, y + 1, z), 1);
        if (z < 2) glue(who(x, y, z), who(x, y, z + 1), 2);
      }
  std::vector<StiffGlue> all;
  for (std::uint32_t k = 0; k < s.joints.size(); ++k) all.push_back({k, 4. * h * h, 2});
  stiff_glue(s, all);
  s.steps = steps;
  return s;
}
/// The same as it comes down on a corner.
Stiff on_a_corner(Stiff s) {
  const std::array<double, 4> q{.8805, -.3251, .3251, .1};  // about; what is up is one of its corners
  const double l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]), w = q[0] / l, x = q[1] / l, y = q[2] / l, z = q[3] / l;
  const double r[3][3] = {{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)}, {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)}, {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}};
  for (std::size_t i = 1; i < s.bodies.size(); ++i) {
    StiffPose& p = s.bodies[i].start;
    const double c[3] = {p.place[0], p.place[1], double(p.place[2]) - .16};
    for (int k = 0; k < 3; ++k) p.place[std::size_t(k)] = float(r[k][0] * c[0] + r[k][1] * c[1] + r[k][2] * c[2] + (k == 2 ? .27 : 0));
    p.turn = {float(w), float(x), float(y), float(z)};
  }
  return s;
}
/// How many of the breaks between them are open: two that hold together are where they were to each other.
int broken(const Stiff& s, const std::vector<Pose>& at) {
  int out = 0;
  for (const StiffJoint& q : s.joints) out += std::abs(far_apart(at[q.a].at, at[q.b].at) - .1) > 1e-3 || std::abs(at[q.a].turn[0] * at[q.b].turn[0] + at[q.a].turn[1] * at[q.b].turn[1] + at[q.a].turn[2] * at[q.b].turn[2] + at[q.a].turn[3] * at[q.b].turn[3]) < .9999f;
  return out;
}
TEST(Stiff, GlueBreaksWhereItHitsTooFast) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  std::vector<int> all;
  for (const float speed : {1.f, 4.f, 9.f}) {
    const Stiff s = on_a_corner(glued(speed, 24));
    const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
    all.push_back(broken(s, all_of(*plan, *d).back()));
    std::printf("at %g m/s %d of %zu break\n", double(speed), all.back(), s.joints.size());
  }
  EXPECT_EQ(all[0], 0);
  EXPECT_GT(all[1], 4);
  EXPECT_LT(all[1], 45) << "some of it stays together";
  EXPECT_GT(all[2], std::max(all[1], 30));
}

TEST(Stiff, WhatBreaksGetsNoSpeedOfItsBreaking) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  // The blocks reach a hair into each other, as pieces with crooked breaks do: they meet as what held them breaks.
  Stiff s = on_a_corner(glued(9, 20));
  s.shapes[1] = box(.0505f, .0505f, .0505f);
  const auto at = all_of(*stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; }), *d);
  EXPECT_GT(broken(s, at.back()), 20);
  for (const auto& now : at) {
    double all = 0;
    for (std::size_t i = 1; i < now.size(); ++i) {
      const double v = std::hypot(now[i].speed[0], now[i].speed[1], now[i].speed[2]);
      EXPECT_LT(v, 2 * 9 + 1) << "one that is hit goes twice as fast as what hits it at most";
      all += v * v / 2;
    }
    EXPECT_LT(all, 27 * (9 * 9 / 2. + 9.81 * .3)) << "as much as they had, and fell";
  }
}

TEST(Stiff, WhatHangsTogetherMayBeginInsideOfEachOther) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s;
  s.shapes = {ball(.1f), rod(.01f, .02f)};
  s.bodies.push_back({0, 2, .5f, .2f, 0, {{0, 0, 0}}, {}});
  const auto tie = [&](std::uint32_t a, std::uint32_t b, StiffTie t) {
    StiffJoint q;
    q.a = a, q.b = b, q.ties = {t};
    s.joints.push_back(q);
  };
  for (std::uint32_t k = 1; k <= 6; ++k) {  // from the ball's middle up
    s.bodies.push_back({1, .05, .5f, .2f, 0, {{0, 0, .04f * float(k) - .02f}}, {}});
    tie(k, k - 1, {{0, 0, -.02f}, {0, 0, k > 1 ? .02f : 0}});
  }
  tie(6, StiffJoint::kNoBody, {{0, 0, .02f}, {0, 0, .24f}});
  s.steps = 30;
  std::vector<StiffOverlap> into;
  const auto at = all_of(*stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; }, &into), *d);
  EXPECT_TRUE(into.empty());
  for (const auto& now : at)
    for (std::size_t i = 0; i < now.size(); ++i)
      for (int k = 0; k < 3; ++k) EXPECT_NEAR(now[i].at[k], s.bodies[i].start.place[k], 2.5e-3) << i << ": a tie gives a little";
}

TEST(Stiff, WhatIsSaidToMeetMeets) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  // Two balls that begin inside of each other, tied by their middles, once as any joint has them and once as two that touch all the same.
  for (const bool meets : {false, true}) {
    Stiff s;
    s.shapes = {ball(.1f)};
    s.bodies = {{0, 1, .5f, .2f, 0, {{0, 0, 0}}, {}}, {0, 1, .5f, .2f, 0, {{.19f, 0, 0}}, {}}};
    StiffJoint q;
    q.a = 0, q.b = 1, q.slack = 1, q.meets = meets, q.ties = {{}};
    s.joints = {q};
    s.steps = 30;
    const auto at = all_of(*stiff_plan(s, [](std::uint32_t) { StiffGiven g; g.gravity = {0, 0, 0}; return g; }), *d);
    EXPECT_NEAR(far_apart(at.back()[0].at, at.back()[1].at), meets ? .2 + .1 * .87 : .19, meets ? .09 : 1e-6);
  }
}

// Every access that a kernel makes, held to what it was given: Vulkan's validation layer, asked for by the environment, as it
// takes minutes.
TEST(Stiff, NoKernelReachesPastWhatItWasGiven) {
  if (!std::getenv("PLD_SIM_GUARD")) GTEST_SKIP() << "PLD_SIM_GUARD=1 asks for it";
  gpu::DeviceOptions o = gpu::testkit::options();
  o.guard = true;
  PLD_GPU_OPEN(d, o);
  EXPECT_EQ(all_of(*stiff_plan(cup(3), [](std::uint32_t) { return StiffGiven{}; }), *d).size(), 4u);
  Stiff all = glued(12, 3);
  for (StiffJoint& q : all.joints) q.eases = .5f;
  all.shapes.push_back(rod(.02f, .1f)), all.bodies.push_back({std::uint32_t(all.shapes.size() - 1), .3, .5f, .1f, 0, {{.3f, 0, .05f}}, {}});
  EXPECT_EQ(all_of(*stiff_plan(all, [](std::uint32_t) { return StiffGiven{}; }), *d).size(), 4u);
  EXPECT_EQ(d->errorCount(), 0u);
}

/// The same to the bit in one go, and stopped at every few dispatches and gone on with.
void stops_and_goes_on(const Stiff& s, gpu::Device& d) {
  const auto plan = stiff_plan(s, [](std::uint32_t) { return StiffGiven{}; });
  const Folder whole, parts;
  const Names names(*plan);
  const auto go = [&](const fs::path& at, const Stop& stop) {
    List list(at, plan->start());
    return Runner(*plan, names, {at}, "test").run(list, &d, stop);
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

TEST(Stiff, StoppedAndGoneOnWithItIsTheSame) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = floor();
  s.shapes.push_back(box(.05f, .03f, .02f)), s.shapes.push_back(ball(.03f));
  for (int i = 0; i < 12; ++i)
    s.bodies.push_back({1 + std::uint32_t(i % 2), .2, .4f, .3f, 0, {{.03f * float(i % 3), .02f * float(i % 4), .1f + .07f * float(i)}, {.8f, .6f * float(i % 2), .6f * float(1 - i % 2), 0}}, {}});
  s.steps = 20, s.tries = 4;
  stops_and_goes_on(s, *d);
}
TEST(Stiff, StoppedAsItBreaksAndGoneOnWithItIsTheSame) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Stiff s = glued(8, 16);
  for (std::size_t k = 0; k < s.joints.size(); k += 2) s.joints[k].eases = .5f;
  stops_and_goes_on(s, *d);
}

}  // namespace
}  // namespace palladion::sim
