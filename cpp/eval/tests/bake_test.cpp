// Stateful bakes (K1.c): a Spring baked at 240 Hz into a BakedTrackData resource is
// bit-identical across runs and thread counts, follows the spring's dynamics, starts
// from its resolved current value, and is sampled by domain-local time.
#include <gtest/gtest.h>

#include <cmath>

#include "palladion/eval/bake.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/tracks.h"
#include "scene_fixture.h"

namespace palladion::eval {
namespace {

using namespace test;
using P = S::PropertyId;

struct Baked {
  std::optional<std::vector<Bake>> bakes;
  ir::Diagnostics d;
};

Baked bake(Scene& s, unsigned threads = 1) {
  Baked out;
  const S::ScenePackage& pkg = s.pack();
  const auto timing = solve_timing(pkg, out.d);
  if (!timing) return out;
  const auto from = resolve_tracks(pkg, timing->intervals, out.d);
  if (!from) return out;
  out.bakes = bake_stateful(pkg, PackageResources{}, timing->intervals, *from, threads, out.d);  // no resources
  return out;
}

const S::BakedTrackData& data(const Bake& b) { return *flatbuffers::GetRoot<S::BakedTrackData>(b.data.data()); }

std::vector<double> at(const Bake& b, std::int64_t local) {
  std::vector<double> out(data(b).dims());
  sample_baked(data(b), local, out);
  return out;
}

TEST(Bake, ACriticallyDampedSpringFollowsItsSolution) {
  // m = 1, k = 100, c = 20: x(t) = 1 - (1 + 10 t) e^(-10 t) from rest at 0 towards 1.
  Scene s(60);
  const auto n = s.node();
  const auto a = s.frames(30);  // 0.5 s
  s.t().root = a;
  s.base(n, P::Opacity, constant({0}));
  s.spring(n, P::Opacity, a, constant({1}), 100, 20);
  Baked b = bake(s);
  ASSERT_TRUE(b.bakes);
  ASSERT_EQ(b.bakes->size(), 1u);
  const S::BakedTrackData& d = data((*b.bakes)[0]);
  EXPECT_EQ(d.step(), kFlicksPerSecond / 240);
  EXPECT_EQ(d.dims(), 1u);
  ASSERT_EQ(d.values()->size(), 121u);  // 0.5 s at 240 Hz, both ends
  for (std::uint32_t i = 0; i <= 120; ++i) {
    const double t = i / 240.0;
    // RK4 at 240 Hz: errors of order (h omega)^4, far below what a frame can show.
    EXPECT_NEAR(d.values()->Get(i), 1 - (1 + 10 * t) * std::exp(-10 * t), 1e-7) << i;
    EXPECT_NEAR(d.derivatives()->Get(i), 100 * t * std::exp(-10 * t), 1e-6) << i;
  }
  // Between samples, the Hermite interpolant.
  for (std::int64_t local : {std::int64_t(1234567), kFlicksPerSecond / 7, kFlicksPerSecond / 2}) {
    const double t = FrameGrid::seconds(local);
    EXPECT_NEAR(at((*b.bakes)[0], local)[0], 1 - (1 + 10 * t) * std::exp(-10 * t), 1e-7);
  }
}

TEST(Bake, ASpringStartsFromTheCurrentValue) {
  Scene s(60);
  const auto n = s.node();
  const auto a = s.frames(12), c = s.frames(24);
  s.t().root = s.seq({a, c});
  s.tween(n, P::Translation, a, constant({0, 0, 0}), constant({1, 2, 3}));
  s.spring(n, P::Translation, c, constant({0, 0, 0}), 200, 10);
  Baked b = bake(s);
  ASSERT_TRUE(b.bakes);
  const auto start = at((*b.bakes)[0], 0);
  EXPECT_EQ(start, (std::vector<double>{1, 2, 3}));
  EXPECT_EQ(data((*b.bakes)[0]).derivatives()->Get(0), 0.0);  // at rest

  // No writer before it: the base value, or the property's unset value.
  Scene u(60);
  const auto m = u.node();
  u.t().root = u.frames(10);
  u.spring(m, P::Scale, 0, constant({2, 2, 2}), 100, 20);
  Baked ub = bake(u);
  ASSERT_TRUE(ub.bakes);
  EXPECT_EQ(at((*ub.bakes)[0], 0), (std::vector<double>{1, 1, 1}));
}

TEST(Bake, ASpringAfterASpringStartsWhereItEnds) {
  Scene s(30);
  const auto n = s.node();
  const auto a = s.frames(7), c = s.frames(9);
  s.t().root = s.seq({a, c});
  s.spring(n, P::Opacity, a, constant({1}), 80, 6);
  s.spring(n, P::Opacity, c, constant({0}), 80, 6);
  Baked b = bake(s);
  ASSERT_TRUE(b.bakes);
  ASSERT_EQ(b.bakes->size(), 2u);
  const std::int64_t first = 7 * s.frame;
  EXPECT_EQ(at((*b.bakes)[1], 0), at((*b.bakes)[0], first));
}

/// A scene with springs on many tracks, time-varying targets and chains.
Scene many_springs() {
  Scene s(24);
  std::vector<std::uint32_t> beats;
  for (int k = 0; k < 6; ++k) beats.push_back(s.interval(s.frame * 5, s.frame * 11 + s.frame / 3, s.frame * 40));
  s.t().root = s.seq(beats);
  const E t = s.b.time();
  for (int k = 0; k < 24; ++k) {
    const auto n = s.node("Dot");
    const E wobble = sin(t * (1.0 + k)) * 0.5;
    s.tween(n, P::Translation, beats[k % 2], constant({0, 0, 0}), constant({double(k), 1, 0}));
    s.spring(n, P::Translation, beats[2 + k % 3], expr({wobble.id, (cos(t) + double(k)).id, s.b.constant(0).id}),
             50.0 + k, 3.0 + 0.5 * k);
    s.spring(n, P::Opacity, beats[k % 6], expr({(0.5 + 0.5 * sin(t * 3.0)).id}), 400, 2);
  }
  return s;
}

TEST(Bake, BitIdenticalAcrossRunsAndThreadCounts) {
  Scene s = many_springs();
  Baked one = bake(s, 1);
  ASSERT_TRUE(one.bakes);
  ASSERT_EQ(one.bakes->size(), 48u);
  for (unsigned threads : {1u, 2u, 3u, 8u, 0u}) {
    Scene again = many_springs();
    Baked b = bake(again, threads);
    ASSERT_TRUE(b.bakes);
    ASSERT_EQ(b.bakes->size(), one.bakes->size());
    for (std::size_t i = 0; i < b.bakes->size(); ++i) {
      EXPECT_EQ((*b.bakes)[i].track, (*one.bakes)[i].track);
      EXPECT_EQ((*b.bakes)[i].clip, (*one.bakes)[i].clip);
      EXPECT_EQ((*b.bakes)[i].data, (*one.bakes)[i].data) << "threads " << threads << ", bake " << i;
    }
  }
}

TEST(Bake, AWholeFrameShiftKeepsAConstantTargetsBake) {
  // A baked domain is sampled by domain-local time (FD6): shifting the beat by whole
  // frames leaves its bake bit-identical when nothing in it reads absolute time.
  auto scene = [](std::int64_t lead) {
    Scene s(25);
    const auto n = s.node();
    const auto pre = s.frames(lead), a = s.frames(17);
    s.t().root = s.seq({pre, a});
    s.base(n, P::Opacity, constant({0.25}));
    s.spring(n, P::Opacity, a, constant({1}), 150, 9);
    return s;
  };
  Scene s3 = scene(3), s8 = scene(8);
  Baked b3 = bake(s3), b8 = bake(s8);
  ASSERT_TRUE(b3.bakes && b8.bakes);
  EXPECT_EQ((*b3.bakes)[0].data, (*b8.bakes)[0].data);
  // 17 frames at 25 fps is 163.2 steps: 165 samples cover the end.
  EXPECT_EQ(data((*b3.bakes)[0]).values()->size(), 165u);
}

TEST(Bake, TheLastPartialStepReadsNoTargetAfterTheClip) {
  // One frame at 25 fps is 9.6 steps of 240 Hz: the tenth step's substeps reach past
  // the clip's end, where sqrt(0.04001 - t) has no value. The target is read no later
  // than the clip's end, so the bake is finite, and bit-identical across threads.
  Scene s(25);
  const auto n = s.node();
  s.t().root = s.frames(1);
  s.spring(n, P::Opacity, 0, expr({sqrt(0.04001 - s.b.time()).id}), 300, 20);
  Baked one = bake(s, 1);
  ASSERT_TRUE(one.bakes) << (one.d.items().empty() ? "" : one.d.items()[0].message);
  Baked four = bake(s, 4);
  ASSERT_TRUE(four.bakes);
  EXPECT_EQ((*one.bakes)[0].data, (*four.bakes)[0].data);
  EXPECT_TRUE(std::isfinite(at((*one.bakes)[0], s.frame)[0]));
}

TEST(Bake, ATooStiffSpringIsRefused) {
  Scene s(60);
  const auto n = s.node();
  s.t().root = s.frames(10);
  s.spring(n, P::Opacity, 0, constant({1}), 1e12, 1, 1, 77);
  Baked b = bake(s);
  EXPECT_FALSE(b.bakes);
  ASSERT_EQ(b.d.items().size(), 1u);
  EXPECT_EQ(b.d.items()[0].code->code, "PACKAGE_INVALID");
  EXPECT_EQ(b.d.items()[0].line, 77u);
  // A stiff one that substeps can carry bakes.
  s.pkg->composition->tracks[0]->clips[0]->content.AsSpring()->stiffness = 1e8;
  Baked ok = bake(s);
  ASSERT_TRUE(ok.bakes);
  EXPECT_NEAR(at((*ok.bakes)[0], 10 * s.frame)[0], 1.0, 1e-6);
  // The rule: the fewest power-of-two substeps up to 256 with (h / n) * sqrt(k/m) <= 1,
  // h = 1/240 s; sqrt(k) = 240 * 256 = 61,440 is the edge.
  s.pkg->composition->tracks[0]->clips[0]->content.AsSpring()->stiffness = 3.7e9;  // sqrt: 60,828
  EXPECT_TRUE(bake(s).bakes);
  s.pkg->composition->tracks[0]->clips[0]->content.AsSpring()->stiffness = 3.8e9;  // sqrt: 61,644
  EXPECT_FALSE(bake(s).bakes);
}

TEST(Bake, ANonFiniteDerivativeIsRefused) {
  // A target near the top of the doubles: the positions of one frame at 240 fps stay
  // finite, but the acceleration k (target - x) overflows.
  Scene s(240);
  const auto n = s.node();
  s.t().root = s.frames(1);
  s.spring(n, P::Opacity, 0, expr({(s.b.time() * 1.6e308).id}), 300, 20, 1, 88);
  Baked b = bake(s);
  EXPECT_FALSE(b.bakes);
  ASSERT_EQ(b.d.items().size(), 1u);
  EXPECT_EQ(b.d.items()[0].code->code, "PACKAGE_INVALID");
  EXPECT_EQ(b.d.items()[0].line, 88u);
  EXPECT_NE(b.d.items()[0].message.find("not finite"), std::string::npos);
}

}  // namespace
}  // namespace palladion::eval
