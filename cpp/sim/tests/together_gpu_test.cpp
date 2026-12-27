// A cloth and stiff bodies in one run: each moves the other, and the same bits in one go, stopped and gone on with.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "flag.h"
#include "palladion/gpu/testkit.h"
#include "palladion/ir/shape_block.h"
#include "palladion/sim/together.h"

namespace palladion::sim {
namespace {

using V = std::array<float, 3>;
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
  V at;
  std::array<float, 4> turn;
  V speed, spin;
};
struct Moment {
  std::vector<V> cloth;
  std::vector<Pose> bodies;
};
std::vector<V> points_of(const Bytes& b) {
  ir::ShapeHead h;
  std::memcpy(&h, b.data(), sizeof h);
  std::vector<V> out;
  for (std::uint32_t v = 0; v < h.points; ++v) out.push_back(ir::shape_point(h, b.data(), v).place);
  return out;
}
Moment moment(std::vector<Block> b, const Moment& before) {
  Moment m = before;
  if (!b.at(0).same) m.cloth = points_of(b[0].bytes);
  if (!b.at(1).same) m.bodies.resize(b[1].bytes.size() / sizeof(Pose)), std::memcpy(m.bodies.data(), b[1].bytes.data(), b[1].bytes.size());
  return m;
}
std::vector<Moment> all_of(const Plan& plan, gpu::Device& d) {
  const auto solver = plan.solver(&d);
  solver->begin();
  std::vector<Moment> out;
  for (std::uint32_t n = 1; n <= plan.moments() + 1; ++n) {
    if (n > plan.settle) out.push_back(moment(solver->samples(), out.empty() ? Moment{} : out.back()));
    if (n <= plan.moments()) EXPECT_TRUE(solver->step(plan.given(n), {}));
    if (std::getenv("PLD_SIM_TELL") && n > plan.settle) {
      const Measures m = solver->measures();
      const Pose& p = out.back().bodies.back();
      std::printf("%3u  %.4f %.4f %.4f  speed %.3f %.3f %.3f  again %u period %.2g fast %.2f touching %u\n", n - plan.settle, p.at[0], p.at[1], p.at[2], p.speed[0], p.speed[1], p.speed[2], m.again, m.shortest, m.fastest, m.touching);
    }
  }
  EXPECT_EQ(d.errorCount(), 0u);
  return out;
}

/// A cotton cloth that lies flat at a height, its middle over 0.
Cloth lying(std::uint32_t wide, double spacing, float z) {
  Cloth c;
  c.mesh = testing::sheet(wide, wide, spacing);
  const float half = float(.5 * (8 * wide - 1) * spacing);
  for (V& p : c.mesh.start) p = {p[0] - half, p[2] - half, z};
  c.step = 1. / 60;
  return c;
}
void held_at_its_edge(Cloth& c) {
  ClothPin p;
  float far = 0;
  for (const V& at : c.mesh.start) far = std::max(far, at[0]);
  for (std::uint32_t v = 0; v < c.mesh.points; ++v)
    if (const V& at = c.mesh.start[v]; std::max(std::abs(at[0]), std::abs(at[1])) > far - 1e-4f) p.points.push_back(v), p.at.push_back(at);
  c.pins = {p};
}
ClothGiven calm(std::size_t holds) {
  ClothGiven g;
  g.holds.assign(holds, {testing::still(), {}, testing::still(), {}, 1});
  return g;
}

TEST(Together, ABallComesDownOnACloth) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t;
  t.cloth = lying(4, .02, 0);
  held_at_its_edge(t.cloth);
  t.stiff.shapes = {ball(.06f)};
  t.stiff.bodies = {{0, .3, .5f, .3f, 0, {{.02f, .01f, .15f}}, {}}};
  t.cloth.steps = t.stiff.steps = 60;
  const auto plan = together_plan(t, [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  ASSERT_EQ(at.size(), 61u);
  const V last = at.back().bodies[0].at;
  EXPECT_GT(last[2], -.15f) << "the cloth holds it";
  float low = 0;
  for (const V& p : at.back().cloth) {
    low = std::min(low, p[2]);
    EXPECT_GT(std::hypot(p[0] - last[0], p[1] - last[1], p[2] - last[2]), .059f);
  }
  EXPECT_LT(low, -.01f) << "and gives way";
}

TEST(Together, WhatStandsOnAClothOnATableStandsStill) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t;
  t.cloth = lying(4, .02, .003f);
  t.stiff.shapes = {box(.5f, .5f, .05f), box(.05f, .05f, .05f)};
  t.stiff.bodies = {{0, 0, .5f, .2f, 0, {{0, 0, -.05f}}, {}}, {1, .8, .5f, .2f, 0, {{.013f, .007f, .0561f}}, {}}};
  t.cloth.steps = t.stiff.steps = 60;
  const auto plan = together_plan(t, [](std::uint32_t) { return calm(0); }, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  const Pose &a = at[30].bodies[1], &b = at.back().bodies[1];
  EXPECT_NEAR(b.at[2], .055, .0015);
  for (int k = 0; k < 3; ++k) EXPECT_NEAR(b.at[k], a.at[k], 1e-4);
  EXPECT_LT(std::hypot(b.speed[0], b.speed[1], b.speed[2]), 1e-3);
}

// A push is a push both ways: far from everything, the two together go on as the one did.
TEST(Together, WhatTheBodyLosesTheClothGets) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t;
  t.cloth = lying(3, .02, 0);
  t.cloth.fabric.weight = 3;  // as heavy as rubber, or the air would take most of it
  t.stiff.shapes = {ball(.05f)};
  t.stiff.bodies = {{0, .5, .5f, .3f, 0, {{.02f, .01f, .06f}}, {{0, 0, -2}, {}}}};
  t.cloth.steps = t.stiff.steps = 12;
  const auto plan = together_plan(t, [](std::uint32_t) {
        ClothGiven g = calm(0);
        g.space.gravity = {};
        return g; }, [](std::uint32_t) { return StiffGiven{{}, {}}; });
  const auto at = all_of(*plan, *d);
  // The cloth's by its points' ways: inside, each weighs as much as a square of the sheet, and less at the edge.
  const auto cloth = [&](std::size_t n) {
    double all = 0;
    for (std::size_t v = 0; v < at[n].cloth.size(); ++v) {
      const V &from = at[0].cloth[v], &a = at[n - 1].cloth[v], &b = at[n].cloth[v];
      const double part = (std::abs(from[0]) > .229 ? .5 : 1) * (std::abs(from[1]) > .229 ? .5 : 1);
      all += part * 3 * .02 * .02 * (b[2] - a[2]) * 60;
    }
    return all;
  };
  const auto body = [&](std::size_t n) { return .5 * (at[n].bodies[0].at[2] - at[n - 1].bodies[0].at[2]) * 60; };
  EXPECT_GT(body(12), -.6) << "it has lost some";
  EXPECT_NEAR(body(12) + cloth(12), -1, .04);
}

TEST(Together, AHeavyThingStandsOnItToo) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t;
  t.cloth = lying(4, .02, .003f);
  t.stiff.shapes = {box(.5f, .5f, .05f), box(.1f, .1f, .1f)};
  t.stiff.bodies = {{0, 0, .5f, .2f, 0, {{0, 0, -.05f}}, {}}, {1, 120, .5f, .2f, 0, {{.013f, .007f, .1061f}}, {}}};
  t.cloth.steps = t.stiff.steps = 40;
  const auto plan = together_plan(t, [](std::uint32_t) { return calm(0); }, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  EXPECT_GT(at.back().bodies[1].at[2], .1) << "nor does it press through";
  EXPECT_LT(at.back().bodies[1].at[2], .1055);
  EXPECT_NEAR(at.back().bodies[1].at[0], .013, 2e-3);
}

// The old trick: what is quick enough leaves the cups where they are.
TEST(Together, ItIsPulledOutFromUnderWhatStandsOnIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const float speed : {.3f, 4.f}) {
    Together t;
    t.cloth = lying(4, .02, .003f);
    t.cloth.fabric.friction = speed > 1 ? .05 : .35;  // silk, or cotton
    ClothPin p;
    for (std::uint32_t v = 0; v < t.cloth.mesh.points; ++v)
      if (t.cloth.mesh.start[v][0] > .309f) p.points.push_back(v), p.at.push_back(t.cloth.mesh.start[v]);
    t.cloth.pins = {p};
    t.stiff.shapes = {box(.5f, .5f, .05f), box(.03f, .03f, .05f)};
    t.stiff.bodies = {{0, 0, .5f, .2f, 0, {{0, 0, -.05f}}, {}}, {1, .3, .5f, .2f, 0, {{.1f, .05f, .0555f}}, {}}, {1, .3, .5f, .2f, 0, {{-.1f, -.07f, .0555f}}, {}}};
    t.cloth.steps = t.stiff.steps = 36;
    const auto plan = together_plan(t, [&](std::uint32_t n) {
          ClothGiven g = calm(1);
          const auto x = [&](double u) { return float(u < 6 ? 0 : u < 12 ? speed / 60 * (u - 6) * (u - 6) / 12 : speed / 60 * (u - 9)); };
          const auto v = [&](double u) { return float(u < 6 ? 0 : u < 12 ? speed * (u - 6) / 6 : speed); };
          ClothHold& h = g.holds[0];
          h.at0[3] = x(n - 1), h.at1[3] = x(n), h.rate0[3] = v(n - 1), h.rate1[3] = v(n);
          return g; }, [](std::uint32_t) { return StiffGiven{}; });
    const auto at = all_of(*plan, *d);
    const Pose &a = at.back().bodies[1], &b = at.back().bodies[2];
    std::printf("at %.1f m/s they stand at %.3f %.3f %.3f and %.3f %.3f %.3f\n", speed, a.at[0], a.at[1], a.at[2], b.at[0], b.at[1], b.at[2]);
    if (speed > 1) {
      for (const Pose& p : {a, b}) {
        EXPECT_NEAR(p.at[2], .05, 1e-3) << "it still stands, on the table";
        EXPECT_NEAR(std::abs(p.at[0]), .1, .04);
      }
    } else {
      EXPECT_NEAR(b.at[0] + .1, speed / 60 * 27, .02) << "it goes along";
    }
  }
}

// A sheet hangs from its upper edge and a box from its lower: the box feels the cloth's pull, and the cloth the box's weight.
Together hung(float slack) {
  Together t;
  t.cloth.mesh = testing::sheet(3, 3, .02);  // stands in x and z, .46 m high
  t.cloth.step = 1. / 60;
  t.cloth.pins = {ClothPin{}, ClothPin{}};
  t.cloth.pins[1].stiff = 0;
  t.stiff.shapes = {box(.23f, .02f, .03f)};
  t.stiff.bodies = {{0, .4, .5f, .2f, 0, {{.23f, 0, -.04f - slack}}, {}}};
  for (std::uint32_t v = 0; v < t.cloth.mesh.points; ++v) {
    V& at = t.cloth.mesh.start[v];
    at[1] = 0;
    if (at[2] > .4599f) t.cloth.pins[0].points.push_back(v), t.cloth.pins[0].at.push_back(at);
    if (at[2] < 1e-6f) t.cloth.pins[1].points.push_back(v), t.cloth.pins[1].at.push_back({at[0] - .23f, 0, .04f});
  }
  t.cloth.steps = t.stiff.steps = 60;
  return t;
}
ClothGiven tied(float slack) {
  ClothGiven g = calm(2);
  g.holds[1].slack0 = g.holds[1].slack1 = slack;
  return g;
}
TEST(Together, ABoxHangsFromACloth) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const float slack : {0.f, .1f}) {
    const auto plan = together_plan(hung(slack), [&](std::uint32_t) { return tied(slack); }, [](std::uint32_t) { return StiffGiven{}; });
    const auto at = all_of(*plan, *d);
    const Pose& last = at.back().bodies[0];
    EXPECT_NEAR(last.at[2], -.04 - slack, .015) << "it stays where it hangs, but for what the cloth stretches";
    EXPECT_LT(last.at[2], -.04 - slack);
    for (const Moment& m : at) EXPECT_LT(std::abs(m.bodies[0].speed[2]), .4) << "and bobs no wider than it began to";
    for (std::uint32_t v = 0; v < at.back().cloth.size(); v += 7) EXPECT_LT(std::abs(at.back().cloth[v][1]), .02);
  }
}
// What ties them pulls both alike: far from everything a box that is thrown takes the cloth along, and pays for it.
TEST(Together, WhatIsTiedTogetherKeepsItsWay) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const float slack : {0.f, .05f}) {
    Together t = hung(slack);
    t.cloth.pins.erase(t.cloth.pins.begin());
    t.cloth.fabric.weight = 3;
    t.stiff.bodies[0].going.speed = {0, 0, -1};
    t.cloth.steps = t.stiff.steps = 20;
    const auto plan = together_plan(t, [&](std::uint32_t) {
          ClothGiven g = tied(slack);
          g.holds.erase(g.holds.begin()), g.space.gravity = {};
          return g; }, [](std::uint32_t) { return StiffGiven{{}, {}}; });
    const auto at = all_of(*plan, *d);
    double cloth = 0;
    for (std::size_t v = 0; v < at[20].cloth.size(); ++v) {
      const V& from = at[0].cloth[v];
      cloth += (std::abs(from[0] - .23f) > .229 ? .5 : 1) * (std::abs(from[2] - .23f) > .229 ? .5 : 1) * 3 * .02 * .02 * (at[20].cloth[v][2] - at[19].cloth[v][2]) * 60;
    }
    const double body = .4 * (at[20].bodies[0].at[2] - at[19].bodies[0].at[2]) * 60;
    EXPECT_GT(body, -.3) << "it has lost some";
    EXPECT_NEAR(body + cloth, -.4, .025);
  }
}

/// The same sheet, all of it fast to the box, which it doesn't meet.
Together wholly(float weight, float mass) {
  Together t = hung(0);
  t.cloth.fabric.weight = weight;
  ClothPin all;
  all.stiff = 0;
  for (std::uint32_t v = 0; v < t.cloth.mesh.points; ++v) all.points.push_back(v), all.at.push_back({t.cloth.mesh.start[v][0] - .23f, 0, t.cloth.mesh.start[v][2] - .23f});
  t.stiff.bodies[0].start.place[2] = .23f;  // about its middle, or a wind would turn it
  t.cloth.pins = {all}, t.meets = {0}, t.stiff.bodies[0].mass = mass;
  t.cloth.steps = t.stiff.steps = 6;
  return t;
}
TEST(Together, WhatIsTiedToItMakesNothingFallFaster) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto plan = together_plan(wholly(10, 2.1f), [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; });
  EXPECT_NEAR(all_of(*plan, *d).back().bodies[0].speed[2], -.981, .02) << "though it is as heavy as the box";
}
TEST(Together, AWindOnWhatIsTiedToItMovesIt) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto plan = together_plan(wholly(.2f, 10), [](std::uint32_t) {
        ClothGiven g = calm(1);
        g.space.gravity = {};
        ClothGust w;
        w.v0 = w.v1 = {0, 6, 0};
        g.winds = {w};
        return g; }, [](std::uint32_t) { return StiffGiven{{}, {}}; });
  EXPECT_NEAR(all_of(*plan, *d).back().bodies[0].speed[1], .5 * 1.2 * 1.4 * 36 * .46 * .46 / 10 * .1, .015);
}
TEST(Together, AClothComesToRestOnWhatWillMove) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t = hung(0);
  t.cloth.pins.erase(t.cloth.pins.begin());
  t.stiff.bodies[0].going.speed = {1, 0, 0};
  t.cloth.settle = 6, t.cloth.steps = t.stiff.steps = 2;
  const auto plan = together_plan(t, [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; });
  const auto at = all_of(*plan, *d);
  for (const std::uint32_t v : t.cloth.pins[0].points)
    for (int k = 0; k < 3; ++k) EXPECT_NEAR(at[0].cloth[v][k], t.cloth.mesh.start[v][k], 1e-4) << "it hangs on to it before the story too";
  EXPECT_NEAR(at[0].bodies[0].speed[0], 1, 1e-6);
  EXPECT_NEAR(at[2].bodies[0].at[0] - at[0].bodies[0].at[0], 2. / 60, 4e-3);
}
TEST(Together, WhoBendsIsAskedForByItsOwnNumber) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t = hung(0);
  t.cloth.pins.pop_back();
  t.cloth.pins[0].led = true;
  t.cloth.steps = t.stiff.steps = 6;
  const auto name = [](std::uint32_t n) { return ir::blake3({reinterpret_cast<const std::uint8_t*>(&n), sizeof n}); };
  const std::vector<V> first = t.cloth.pins[0].at;
  const auto plan = together_plan(t, [&](std::uint32_t n) {
        ClothGiven g = calm(1);
        g.bends = {{name(n - 1), name(n)}};
        return g; }, [](std::uint32_t) { return StiffGiven{}; }, [&](std::uint32_t who, const ir::Hash& at) {
        EXPECT_EQ(who, 0u) << "the pin, as there are no obstacles but the box";
        ClothPoints out{first, std::vector<V>(first.size(), V{0, .6f, 0})};
        for (std::uint32_t n = 0; n <= 6; ++n)
          if (name(n) == at) for (V& p : out.at) p[1] = .01f * float(n);
        return out; });
  const auto at = all_of(*plan, *d);
  for (const std::uint32_t v : t.cloth.pins[0].points) EXPECT_NEAR(at[6].cloth[v][1], .06, 1e-4);
}
TEST(Together, WhatNamesNoBodyIsRefused) {
  const auto plan = [](Together t) { return together_plan(std::move(t), [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; }); };
  Together t = hung(0);
  t.cloth.pins[1].stiff = 1;
  EXPECT_THROW(plan(t), std::runtime_error);
  EXPECT_THROW(cloth_plan(hung(0).cloth, [](std::uint32_t) { return calm(2); }), std::runtime_error);
  t = hung(0), t.cloth.settle = 2, t.cloth.steps = t.stiff.steps = 0;
  EXPECT_NO_THROW(plan(t)->given(1)) << "a story of one moment has no step to be asked about";
}

// A block stands on a table and on the edge of a cloth that is tied to its foot.
TEST(Together, WhatIsTiedBetweenTwoThingsIsNotCrushed) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  Together t;
  t.cloth.mesh = testing::sheet(1, 1, .02), t.cloth.step = 1. / 60;
  for (V& p : t.cloth.mesh.start) p = {p[0] + .04f, p[2] - .07f, p[0] > 1e-6f ? .004f : 0};
  t.stiff.shapes = {box(.5f, .5f, .05f), box(.04f, .09f, .04f)};
  t.stiff.bodies = {{0, 0, .5f, .2f, 0, {{0, 0, -.05f}}, {}}, {1, .5, .5f, .2f, 0, {{0, 0, .04f}}, {}}};
  ClothPin foot;
  foot.stiff = 1;
  for (std::uint32_t v = 0; v < t.cloth.mesh.points; ++v)
    if (const V& p = t.cloth.mesh.start[v]; p[2] == 0) foot.points.push_back(v), foot.at.push_back({p[0], p[1], -.04f});
  ASSERT_EQ(foot.points.size(), 8u);
  t.cloth.pins = {foot}, t.cloth.steps = t.stiff.steps = 20;
  const auto at = all_of(*together_plan(t, [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; }), *d);
  for (int k = 0; k < 3; ++k) EXPECT_NEAR(at.back().bodies[1].at[k], (V{0, 0, .04f})[k], 5e-4) << "it stands";
  for (const V& p : at.back().cloth) EXPECT_NEAR(p[2], .009, .011);
}

Together of_all_kinds() {
  Together t;
  t.cloth = lying(3, .02, .2f);
  t.cloth.settle = 2;
  t.stiff.shapes = {box(.5f, .5f, .05f), box(.04f, .04f, .04f), ball(.03f)};
  t.stiff.bodies = {{0, 0, .5f, .2f, 0, {{0, 0, -.05f}}, {}}};
  for (int k = 0; k < 4; ++k) t.stiff.bodies.push_back({1, .3, .5f, .2f, 0, {{.02f, -.01f, .04f + .08f * float(k)}}, {}});
  t.stiff.bodies.resize(3);
  t.stiff.bodies.push_back({2, .1, .5f, .4f, 0, {{-.4f, .02f, .12f}}, {{3, 0, 1}, {}}});
  ClothPin tie{{300, 324}, {}};  // of its middle, a hand above the upper block: one on a rope and one held
  tie.stiff = 2;
  for (const std::uint32_t v : tie.points) tie.at.push_back({t.cloth.mesh.start[v][0] - .02f, t.cloth.mesh.start[v][1] + .01f, .08f});
  tie.far = {.05f, 0}, t.cloth.pins = {tie};
  t.stiff.tries = 4;
  t.cloth.steps = t.stiff.steps = 20;
  return t;
}
TEST(Together, NoKernelReachesPastWhatItWasGiven) {
  if (!std::getenv("PLD_SIM_GUARD")) GTEST_SKIP() << "PLD_SIM_GUARD=1 asks for it";
  gpu::DeviceOptions o = gpu::testkit::options();
  o.guard = true;
  PLD_GPU_OPEN(d, o);
  Together t = of_all_kinds();
  t.cloth.steps = t.stiff.steps = 3, t.stiff.tries = 2, t.cloth.settle = 1;
  for (V& p : t.cloth.mesh.start) p[2] = .165f;
  for (V& p : t.cloth.pins[0].at) p[2] = .045f;
  t.stiff.shapes[2].kind = StiffShape::Kind::Can, t.stiff.shapes[2].size = {.03f, .02f, 0};
  t.stiff.bodies[3].start.place[0] = -.12f;
  const auto plan = together_plan(t, [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; });
  EXPECT_EQ(all_of(*plan, *d).size(), 4u);
}
TEST(Together, ItDoesNotShowWhenItsListsGotMoreRoom) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  for (const std::uint32_t tries : {4u, 0u}) {  // the bodies ask for it while they are tried by themselves, or in the story
    std::vector<Bytes> plenty;
    std::uint32_t had = 0;
    for (const std::uint32_t room : {0u, 1u}) {
      Together t = of_all_kinds();
      t.stiff.room = room, t.stiff.tries = tries, t.cloth.steps = t.stiff.steps = 4;
      const auto plan = together_plan(t, [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; });
      const auto solver = plan->solver(d.get());
      solver->begin();
      std::uint32_t again = 0;
      for (std::uint32_t n = 1; n <= plan->moments(); ++n) {
        ASSERT_TRUE(solver->step(plan->given(n), {}));
        again += solver->measures().again;
        if (room) EXPECT_TRUE(solver->keep() == plenty[n - 1]) << "step " << n;
        else plenty.push_back(solver->keep());
      }
      if (room && !tries) EXPECT_GT(again, had) << "its lists ran over";
      had = again;
      if (room) {
        const auto small = plan->solver(d.get());
        small->restore(plenty.back());
        EXPECT_TRUE(small->keep() == plenty.back()) << "a state for which it has no room yet";
      }
    }
  }
  EXPECT_EQ(d->errorCount(), 0u);
}
TEST(Together, ItIsTheSameInOneGoStoppedAndGoneOnWith) {
  PLD_GPU_OPEN(d, gpu::testkit::options());
  const auto plan = together_plan(of_all_kinds(), [](std::uint32_t) { return calm(1); }, [](std::uint32_t) { return StiffGiven{}; });
  const auto whole = plan->solver(d.get());
  whole->begin();
  std::vector<Bytes> kept{whole->keep()};
  std::vector<Moment> at;
  for (std::uint32_t n = 1; n <= plan->moments(); ++n) {
    ASSERT_TRUE(whole->step(plan->given(n), {}));
    if (n >= plan->settle) at.push_back(moment(whole->samples(), at.empty() ? Moment{} : at.back()));
    kept.push_back(whole->keep());
  }
  EXPECT_EQ(at.front().bodies[2].at, (V{.02f, -.01f, .12f})) << "what stands there stands to the bit";
  EXPECT_GT(at.back().bodies[2].at[0], .03f) << "until it is hit";
  for (const std::uint32_t from : {2u, 5u, plan->settle + 7, plan->settle + 13}) {
    const auto again = plan->solver(d.get());
    again->restore(kept[from]);
    int asked = 0;
    for (std::uint32_t n = from + 1; n <= std::min(from + 6, plan->moments()); ++n) {
      if (n == from + 2) EXPECT_FALSE(again->step(plan->given(n), [&] { return ++asked > 9; })) << "left off in the middle";
      ASSERT_TRUE(again->step(plan->given(n), {}));
      if (n >= plan->settle) again->samples();
      const Bytes now = again->keep();
      std::size_t first = 0;
      while (first < std::min(now.size(), kept[n].size()) && now[first] == kept[n][first]) ++first;
      std::uint64_t cloth = 0;
      std::memcpy(&cloth, now.data() + 24, 8);
      ASSERT_TRUE(now == kept[n]) << from << " " << n << ": from byte " << first << " on, of " << now.size() << " and " << kept[n].size() << "; the cloth's are up to " << 40 + cloth;
    }
  }
}

}  // namespace
}  // namespace palladion::sim
