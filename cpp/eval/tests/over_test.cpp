// What a thing does over a span of time (over.h), against the scene as the evaluator has it at instants of the span.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

#include "palladion/eval/over.h"
#include "palladion/eval/properties.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
constexpr double kTurn = 2 * std::numbers::pi;

const Bounds kUnit{{-1, -1, -1}, {1, 1, 1}};

std::array<double, 3> through(const Mat4& m, const std::array<double, 3>& p) {
  std::array<double, 3> out;
  for (std::size_t k = 0; k < 3; ++k) out[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
  return out;
}
double way(const std::array<double, 3>& a, const std::array<double, 3>& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }

/// A built scene, and what holds of every answer about a node of it over [t0, t1]: no instant looked at lies outside it. It gives the
/// answer, and by how much more than what was seen its figures say.
struct Shown {
  std::shared_ptr<Built> built;
  std::optional<SceneEvaluator> e;
  std::optional<Over> over;
  explicit Shown(Package& s) : built(build(s)) {
    if (!built) return;
    e = evaluator(*built);
    over.emplace(std::shared_ptr<const ir::Container>(built, &*built->container));
  }
  struct Held {
    Goes said;
    double apart = 0, astray = 0;  // as seen
  };
  Held held(std::uint32_t node, std::int64_t t0, std::int64_t t1, std::uint32_t parts, int looks = 200) const {
    Held out{over->goes({node}, kUnit, t0, t1, parts)};
    const Goes& g = out.said;
    if (g.does == Does::Unknown) return ADD_FAILURE() << g.why, out;
    std::vector<Mat4> at;
    for (int k = 0; k <= looks; ++k) at.push_back(e->evaluate(t0 + (t1 - t0) * k / looks).nodes[node].world);
    for (int corner = 0; corner < 8; ++corner) {
      const std::array<double, 3> p{corner & 1 ? 1. : -1., corner & 2 ? 1. : -1., corner & 4 ? 1. : -1.};
      std::vector<std::array<double, 3>> places;
      for (const Mat4& m : at) places.push_back(through(m, p));
      const double slack = 1e-9 * (1 + way(places[0], {}));
      EXPECT_LE(way(places.front(), places.back()), g.ends + slack);
      for (const auto& q : places) {
        out.astray = std::max(out.astray, std::min(way(q, places.front()), way(q, places.back())));
        for (std::size_t k = 0; k < 3; ++k) EXPECT_TRUE(q[k] >= g.box.min[k] - slack && q[k] <= g.box.max[k] + slack) << k << ": " << q[k];
        for (const auto& r : places) out.apart = std::max(out.apart, way(q, r));
      }
      EXPECT_LE(out.astray, g.astray + slack);
      EXPECT_LE(out.apart, g.apart + slack);
    }
    return out;
  }
};

std::array<double, 4> about(std::array<double, 3> axis, double angle) {
  const double l = std::hypot(axis[0], axis[1], axis[2]), s = std::sin(angle / 2) / l;
  return {axis[0] * s, axis[1] * s, axis[2] * s, std::cos(angle / 2)};
}
auto turn(std::array<double, 3> axis, double angle) {
  const auto q = about(axis, angle);
  return constant({q[0], q[1], q[2], q[3]});
}

TEST(Over, AThingRestsGoesOrReturns) {
  Package s;
  const auto rests = s.group(), goes = s.group(), wheel = s.group(), spoke = s.group(wheel);
  s.base(rests, P::Translation, constant({3, 4, 5}));
  s.base(spoke, P::Translation, constant({5, 0, 0}));
  const auto span = s.frames(60);
  s.t().root = span;
  s.tween(goes, P::Translation, span, constant({0, 0, 0}), constant({6, 0, 0}));
  s.tween(wheel, P::Angle, span, constant({0}), constant({4 * kTurn}));
  const Shown scene(s);
  const std::int64_t end = 60 * s.frame;
  EXPECT_EQ(scene.held(rests, 0, end, 8).said.does, Does::Rests);
  EXPECT_EQ(scene.held(rests, 0, end, 8).said.apart, 0);

  const auto g = scene.held(goes, 0, end, 16);
  EXPECT_EQ(g.said.does, Does::Goes);
  EXPECT_NEAR(g.said.apart, 6, 1e-6);
  EXPECT_NEAR(g.said.astray, 3, 6 / 16. + 1e-6);

  // It turns by a whole number of turns in a quarter of the time: whoever looks at the two ends alone sees it rest.
  const auto w = scene.held(spoke, 0, end / 4, 32);
  EXPECT_EQ(w.said.does, Does::Returns);
  EXPECT_LT(w.said.ends, 1e-6);
  EXPECT_GT(w.astray, 10);
  EXPECT_LT(w.said.astray, 1.35 * w.astray) << "the box about its arcs is a little larger";
  EXPECT_EQ(scene.over->goes({spoke, wheel}, kUnit, 0, end).does, Does::Rests) << "seen from the wheel";
  EXPECT_EQ(scene.over->goes({wheel, spoke}, kUnit, 0, end).does, Does::Unknown) << "which doesn't hold it";
}

TEST(Over, ATurnInSpaceIsHeldAlongItsArc) {
  std::mt19937 rng(3);
  std::uniform_real_distribution<double> any(-1, 1);
  double least = 0;
  for (int trial = 0; trial < 40; ++trial) {
    Package s;
    const auto rig = s.group(), n = s.group(rig);
    s.base(n, P::Translation, constant({any(rng), any(rng), any(rng)}));
    const auto a = s.frames(20), b = s.frames(20);
    s.t().root = s.seq({s.frames(5), a, b, s.frames(5)});
    const auto axis = [&] { return std::array<double, 3>{any(rng), any(rng), any(rng) + 1.5}; };
    const double angle = trial % 4 == 0 ? .01 : 3 * any(rng);  // less than the arc's own rule asks for, and more
    s.tween(rig, P::Rotation, a, turn(axis(), 0), turn(axis(), angle));
    s.tween(rig, P::Rotation, b, turn(axis(), 1), turn(axis(), any(rng)));
    if (trial % 2) s.base(n, P::Rotation, turn(axis(), 2 * any(rng)));
    const Shown scene(s);
    const auto h = scene.held(n, 5 * s.frame, 25 * s.frame - 1, 16);  // it jumps where the next turn begins
    if (h.apart > .001) least = std::max(least, h.said.apart / h.apart);
    if (h.said.apart > 1.6 * h.apart) ADD_FAILURE() << trial << ": " << angle << " " << h.said.apart << " " << h.apart;
    scene.held(n, 0, 50 * s.frame, 7);
    scene.held(n, 24 * s.frame, 26 * s.frame, 1);
  }
  EXPECT_LT(least, 1.6) << "of the way seen: over a sixteenth of the span at a time";
}

TEST(Over, ASpringIsHeldBetweenItsSamples) {
  Package s;
  const auto n = s.group();
  const auto span = s.frames(90);
  s.t().root = s.seq({s.frames(5), span, s.frames(5)});
  s.spring(n, P::Translation, span, constant({2, -1, 0}), 200, 4);
  const Shown scene(s);
  const auto h = scene.held(n, 0, 100 * s.frame, 32, 2000);
  EXPECT_LT(h.said.apart, 1.3 * h.apart);
  EXPECT_GT(h.apart, 3) << "it swings past where it goes";
  EXPECT_EQ(scene.held(n, 96 * s.frame, 100 * s.frame, 4).said.does, Does::Rests) << "past its end";
  scene.held(n, 7 * s.frame + 11, 7 * s.frame + s.frame / 5, 3);
}

TEST(Over, WhatGoesByFormulaOrStepIsHeld) {
  Package s;
  const auto swings = s.group(), steps = s.group(), spins = s.group();
  const auto span = s.frames(40);
  s.t().root = span;
  const auto p = [&](std::uint32_t k) { return s.b.param(k); };
  const E off = sin(s.b.time() * 9.0) * 3.0;
  s.base(swings, P::Translation, expr({off.id, s.b.constant(0).id, s.b.constant(1).id}));
  s.step(steps, P::Translation, span, {(p(1) * 0.8 + 1.0).id, (p(2) + 0.1).id, p(3).id});
  const double si = std::sin(0.3), co = std::cos(0.3);
  s.step(spins, P::Rotation, span, {(p(1) * co + p(2) * si).id, (p(2) * co - p(1) * si).id, (p(3) * co + p(4) * si).id, (p(4) * co - p(3) * si).id});
  const Shown scene(s);
  EXPECT_EQ(scene.held(swings, 0, 40 * s.frame, 40).said.does, Does::Returns);
  EXPECT_EQ(scene.held(steps, 0, 40 * s.frame, 40).said.does, Does::Goes);
  const auto h = scene.held(spins, 0, 40 * s.frame, 40);
  EXPECT_EQ(h.said.does, Does::Returns) << h.said.ends << " " << h.said.astray << " " << h.astray << " " << h.said.apart;
  scene.held(steps, 3 * s.frame + 5, 7 * s.frame + s.frame / 3, 2);
  scene.held(spins, 3 * s.frame + 5, 7 * s.frame + s.frame / 3, 2);
}

}  // namespace
}  // namespace palladion::eval::test
