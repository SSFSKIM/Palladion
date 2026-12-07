// Clips of progress and of the state at their start (C3 AD7, captures.h) on packages
// built through the build's stages: relative clips composing, with conflicts and
// ties kept; a turn about a point; a group scaling about the centre it has at the
// clip's start, captured before activation; steps that capture one another refused;
// a shard starting late in a chain of captured clips; end values that agree between
// evaluation, preparation and a spring.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation,
       bool captured = false) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}
E captured(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  return read(s, node, channel, component, property, true);
}

/// A ProgressClip: Param 0 is progress, Params 1.. the current value.
std::uint32_t progress(Package& s, std::uint32_t node, P property, std::uint32_t interval,
                       const std::vector<E>& value, std::uint32_t line = 0) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  return s.clip(node, property, interval, std::move(u), S::ClipMode::Absolute, line);
}

/// A relative scale by k: current * (1 + (k - 1) p), componentwise.
std::uint32_t scale_by(Package& s, std::uint32_t node, std::uint32_t interval, double k, std::uint32_t line = 0) {
  const E p = s.b.param(0), f = 1.0 + (k - 1.0) * p;
  return progress(s, node, P::Scale, interval, {s.b.param(1) * f, s.b.param(2) * f, s.b.param(3) * f}, line);
}

ir::Diagnostics refused(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return d;
}

TEST(Captures, RelativeClipsCompose) {
  // Scale by 2, then by 3, from 1: 6 at the end, 4 halfway through the second.
  Package s;
  const auto a = s.path(0, unit_square());
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(5)});
  scale_by(s, a, one, 2);
  scale_by(s, a, two, 3);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(5 * s.frame).nodes[a][P::Scale][0], 1.5);
  EXPECT_DOUBLE_EQ(e->evaluate(10 * s.frame).nodes[a][P::Scale][0], 2);
  EXPECT_DOUBLE_EQ(e->evaluate(15 * s.frame).nodes[a][P::Scale][1], 4);
  EXPECT_DOUBLE_EQ(e->evaluate(20 * s.frame).nodes[a][P::Scale][2], 6);
  EXPECT_DOUBLE_EQ(e->evaluate(24 * s.frame).nodes[a][P::Scale][0], 6);  // held
}

TEST(Captures, OverlapIsAConflictAndATieIsAmbiguous) {
  Package s;
  const auto a = s.path(0, unit_square());
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.par({one, two});
  scale_by(s, a, one, 2);
  scale_by(s, a, two, 3);
  EXPECT_TRUE(refused(s).contains("PROPERTY_CONFLICT"));

  // Two zero-length writers at one instant, then a relative scale: two latest writers.
  Package t;
  const auto b = t.path(0, unit_square());
  const auto z1 = t.elastic(0), z2 = t.elastic(0), after = t.frames(10);
  t.t().root = t.seq({t.frames(5), t.par({z1, z2}), after});
  t.tween(b, P::Scale, z1, constant({1, 1, 1}), constant({2, 2, 2}));
  t.tween(b, P::Scale, z2, constant({1, 1, 1}), constant({3, 3, 3}));
  scale_by(t, b, after, 2);
  EXPECT_TRUE(refused(t).contains("AMBIGUOUS_PREDECESSOR"));
}

TEST(Captures, ATurnAboutAPointKeepsItsDistance) {
  // A dot turns a quarter turn about a pivot, captured at the turn's start: the
  // pivot moved there earlier and jumps away when the turn starts (a clip starting
  // then, left out of the capture).
  Package s;
  const auto pivot = s.group();
  const auto dot = s.path(0, unit_square());
  const auto move = s.frames(20), turn = s.frames(30);
  s.t().root = s.seq({move, turn, s.frames(5)});
  s.base(dot, P::Translation, constant({3, 1, 0}));
  s.tween(pivot, P::Translation, move, from_current(), constant({1, 1, 0}));
  s.tween(pivot, P::Translation, turn, constant({5, 5, 0}), constant({5, 5, 0}));
  const E cx = captured(s, pivot, C::Property, 0), cy = captured(s, pivot, C::Property, 1);
  const E angle = s.b.param(0) * (std::numbers::pi / 2);
  const E dx = s.b.param(1) - cx, dy = s.b.param(2) - cy;
  progress(s, dot, P::Translation, turn,
           {cx + dx * cos(angle) - dy * sin(angle), cy + dx * sin(angle) + dy * cos(angle), s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 20; f <= 55; ++f) {
    const auto& t = e->evaluate(f * s.frame).nodes[dot][P::Translation];
    EXPECT_NEAR(std::hypot(t[0] - 1, t[1] - 1), 2.0, 1e-12) << f;
  }
  // On the arc, not the chord: halfway, 45 degrees round.
  const auto& mid = e->evaluate(35 * s.frame).nodes[dot][P::Translation];
  EXPECT_NEAR(mid[0], 1 + std::sqrt(2.0), 1e-12);
  EXPECT_NEAR(mid[1], 1 + std::sqrt(2.0), 1e-12);
  const auto& end = e->evaluate(50 * s.frame).nodes[dot][P::Translation];
  EXPECT_NEAR(end[0], 1, 1e-12);
  EXPECT_NEAR(end[1], 3, 1e-12);
}

TEST(Captures, AGroupScalesAboutItsCentreAtTheStart) {
  // a moves up by an earlier tween; at the scale's start b jumps to x = 10 (a clip
  // starting then), and the group's own scale and translation clips start. The
  // centre is the box of a at (0, 2) and b at (4, 0), before activation: (2, 1).
  Package s;
  const auto g = s.group();
  const auto a = s.path(g, unit_square());
  const auto b = s.path(g, unit_square());
  const auto move = s.frames(30), grow = s.frames(30);
  s.t().root = s.seq({move, grow, s.frames(5)});
  s.base(b, P::Translation, constant({4, 0, 0}));
  s.tween(a, P::Translation, move, from_current(), constant({0, 2, 0}));
  s.tween(b, P::Translation, grow, constant({10, 0, 0}), constant({10, 0, 0}));
  const E cx = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
  const E cy = (captured(s, g, C::AnchorBox, 1) + captured(s, g, C::AnchorBox, 4)) * 0.5;
  const E f = 1.0 + s.b.param(0);
  scale_by(s, g, grow, 2);
  progress(s, g, P::Translation, grow, {cx + (s.b.param(1) - cx) * f, cy + (s.b.param(2) - cy) * f, s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene end = e->evaluate(62 * s.frame);
  EXPECT_DOUBLE_EQ(end.nodes[g].world[12], -2);
  EXPECT_DOUBLE_EQ(end.nodes[g].world[13], -1);
  EXPECT_DOUBLE_EQ(end.nodes[g][P::Scale][0], 2);
  // a's corner (1, 3) is twice as far from the centre (2, 1) as it was.
  EXPECT_DOUBLE_EQ(end.nodes[a].bounds.max[0], 0);
  EXPECT_DOUBLE_EQ(end.nodes[a].bounds.max[1], 5);
}

TEST(Captures, StepsThatCaptureOneAnotherAreACycle) {
  // Two zero-length steps at one instant, each capturing the other's opacity: each
  // capture has the other step in it (a step at that instant is in), so neither
  // comes first.
  auto make = [](bool zero) {
    auto s = std::make_unique<Package>();
    const auto a = s->group();
    const auto b = s->group();
    const auto at = zero ? s->elastic(0) : s->frames(10);
    s->t().root = s->seq({s->frames(5), at, s->frames(5)});
    progress(*s, a, P::Opacity, at, {captured(*s, b, C::Property, 0, P::Opacity) * 0.5});
    progress(*s, b, P::Opacity, at, {captured(*s, a, C::Property, 0, P::Opacity) * 0.5});
    return s;
  };
  auto steps = make(true);
  const ir::Diagnostics d = refused(*steps);
  ASSERT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  EXPECT_NE(messages(d).find("(node 1)"), std::string::npos) << messages(d);
  EXPECT_NE(messages(d).find("(node 2)"), std::string::npos) << messages(d);

  // Clips of positive length starting together leave each other out: each takes
  // the other's value before it starts.
  auto clips = make(false);
  auto built = build(*clips);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(10 * clips->frame).nodes[1][P::Opacity][0], 0.5);
  EXPECT_DOUBLE_EQ(e->evaluate(10 * clips->frame).nodes[2][P::Opacity][0], 0.5);

  // A step capturing its own node is no cycle: a capture never holds its own clip.
  Package one;
  const auto n = one.group();
  const auto at = one.elastic(0);
  one.t().root = one.seq({one.frames(5), at, one.frames(5)});
  one.base(n, P::Opacity, constant({0.8}));
  progress(one, n, P::Opacity, at, {captured(one, n, C::Property, 0, P::Opacity) * 0.5});
  auto b1 = build(one);
  ASSERT_TRUE(b1);
  auto e1 = evaluator(*b1);
  ASSERT_TRUE(e1);
  EXPECT_DOUBLE_EQ(e1->evaluate(7 * one.frame).nodes[n][P::Opacity][0], 0.4);
}

TEST(Captures, AnEndThatReadsWhatCapturesItIsACycle) {
  // a's tween ends at S reading b's x live; b's clip starts at S capturing a's x,
  // which at S is a's end value: a's end needs b's value then, which needs it.
  Package s;
  const auto a = s.group();
  const auto b = s.group();
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two});
  s.tween(a, P::Translation, one, constant({0, 0, 0}),
          expr({read(s, b, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  progress(s, b, P::Translation, two,
           {captured(s, a, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  EXPECT_TRUE(refused(s).contains("EXPR_READ_CYCLE"));
}

TEST(Captures, ACapturedReadOutsideAClipWithAStartIsInvalid) {
  Package s;
  const auto a = s.group();
  const auto b = s.group();
  s.t().root = s.frames(10);
  s.base(a, P::Opacity, expr({captured(s, b, C::Property, 0, P::Opacity).id}));
  EXPECT_TRUE(refused(s).contains("PACKAGE_INVALID"));
}

/// Two nodes with `n` clips each in sequence, every one capturing the other node's
/// x at its start (each leaves out the other's clip starting with it), and a
/// shape following a: values that chain through every earlier capture.
std::unique_ptr<Package> chain(std::uint32_t n, std::int64_t frames_each) {
  auto s = std::make_unique<Package>();
  const auto a = s->path(0, unit_square());
  const auto b = s->path(0, unit_square());
  s->base(b, P::Translation, constant({1, 0, 0}));
  std::vector<std::uint32_t> beats;
  for (std::uint32_t k = 0; k < n; ++k) beats.push_back(s->frames(frames_each));
  beats.push_back(s->frames(3));
  s->t().root = s->seq(beats);
  for (std::uint32_t k = 0; k < n; ++k) {
    const E p = s->b.param(0);
    const E bx = captured(*s, b, C::Property, 0), ax = captured(*s, a, C::Property, 0);
    progress(*s, a, P::Translation, beats[k],
             {s->b.param(1) + p * (bx * 0.25 + 0.5), s->b.param(2) + p * 0.01, s->b.param(3)});
    progress(*s, b, P::Translation, beats[k],
             {s->b.param(1) - p * (ax * 0.125 - 0.25), s->b.param(2), s->b.param(3)});
  }
  return s;
}

TEST(Captures, AShardLateInAChainRendersAsFromFrameZero) {
  auto s = chain(20, 6);
  auto built = build(*s);
  ASSERT_TRUE(built);
  auto full = evaluator(*built);
  ASSERT_TRUE(full);
  const std::int64_t frames = full->duration();
  std::vector<std::vector<std::uint8_t>> bytes;
  for (std::int64_t f = 0; f < frames; ++f) bytes.push_back(snapshot_of(*full, f));
  // A fresh evaluator asked only for frames from inside the last clip on, then in
  // reverse: the same bytes and keys.
  const std::int64_t from = 19 * 6 + 3;
  auto shard = evaluator(*built);
  ASSERT_TRUE(shard);
  for (std::int64_t f = from; f < frames; ++f) {
    const auto mine = snapshot_of(*shard, f);
    EXPECT_EQ(mine, bytes[std::size_t(f)]) << f;
    EXPECT_EQ(ir::frame_key(root(mine)), ir::frame_key(root(bytes[std::size_t(f)]))) << f;
  }
  auto backwards = evaluator(*built);
  ASSERT_TRUE(backwards);
  for (std::int64_t f = frames; f-- > 0;) EXPECT_EQ(snapshot_of(*backwards, f), bytes[std::size_t(f)]) << f;
  // And the chain moves.
  EXPECT_NE(ir::frame_key(root(bytes[10])), ir::frame_key(root(bytes[std::size_t(from)])));
}

TEST(Captures, EndValuesAgreeEverywhere) {
  // A relative scale by 3 (no reads: its end is fixed at preparation and in the
  // spring's bake), then a spring from it; and on another node a captured clip (its
  // end computed on demand), then a tween from it.
  Package s;
  const auto a = s.path(0, unit_square());
  const auto b = s.path(0, unit_square());
  const auto one = s.frames(10), two = s.frames(30);
  s.t().root = s.seq({one, two});
  s.base(a, P::Scale, constant({0.5, 0.5, 0.5}));
  scale_by(s, a, one, 3);
  s.spring(a, P::Scale, two, constant({2, 2, 2}), 120, 22);
  s.base(b, P::Translation, constant({1, 0, 0}));
  progress(s, b, P::Translation, one,
           {s.b.param(1) + s.b.param(0) * captured(s, a, C::Property, 0, P::Scale), s.b.param(2), s.b.param(3)});
  s.tween(b, P::Translation, two, from_current(), constant({0, 0, 0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene at = e->evaluate(10 * s.frame);
  EXPECT_DOUBLE_EQ(at.nodes[a][P::Scale][0], 1.5);  // the spring's bake starts at the clip's end
  EXPECT_DOUBLE_EQ(at.nodes[b][P::Translation][0], 1.5);  // 1 + the captured 0.5; the tween starts there
  // The scale's end as the frame before the end sees it approach.
  EXPECT_NEAR(e->evaluate(9 * s.frame).nodes[a][P::Scale][0], 0.5 * (1 + 2 * 0.9), 1e-15);
  // A fresh evaluator asked only for the tween's start agrees.
  auto fresh = evaluator(*built);
  ASSERT_TRUE(fresh);
  EXPECT_DOUBLE_EQ(fresh->evaluate(10 * s.frame).nodes[b][P::Translation][0], 1.5);
}

// The first-frame cost of a shard late in a chain of captured clips (V1, M3): a
// fresh evaluator's first frame inside the last clip against a later frame. Run by
// hand: --gtest_also_run_disabled_tests --gtest_filter='*ShardCost*'.
TEST(Captures, DISABLED_ShardCost) {
  for (std::uint32_t n : {50u, 200u, 800u}) {
    auto s = chain(n, 4);
    auto built = build(*s);
    ASSERT_TRUE(built);
    const std::int64_t last = std::int64_t(n - 1) * 4 + 2;
    using clock = std::chrono::steady_clock;
    double first = 0, later = 0;
    const int reps = 5;
    for (int r = 0; r < reps; ++r) {
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      const auto t0 = clock::now();
      (void)e->evaluate(last * s->frame);
      const auto t1 = clock::now();
      (void)e->evaluate((last + 1) * s->frame);
      const auto t2 = clock::now();
      first += std::chrono::duration<double, std::micro>(t1 - t0).count() / reps;
      later += std::chrono::duration<double, std::micro>(t2 - t1).count() / reps;
    }
    std::printf("chain %u clips per node: first frame %.1f us, next frame %.1f us\n", n, first, later);
  }
  // A lagged group: n members each turning about the group's centre, captured at its
  // own start, one frame apart (a LaggedStart over a group's members): each capture
  // walks the whole group's box.
  for (std::uint32_t n : {100u, 400u, 1600u}) {
    Package s;
    const auto g = s.group();
    std::vector<std::uint32_t> members, lags;
    for (std::uint32_t k = 0; k < n; ++k) {
      members.push_back(s.path(g, unit_square()));
      s.base(members.back(), P::Translation, constant({double(k) * 0.01, 0, 0}));
    }
    std::vector<std::uint32_t> lanes;
    // One read entry per box component, as the SDK writes them (a read target once).
    const E cx = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
    for (std::uint32_t k = 0; k < n; ++k) {
      const auto lead = s.frames(k), run = s.frames(10);
      lanes.push_back(s.seq({lead, run}));
      progress(s, members[k], P::Translation, run,
               {cx + (s.b.param(1) - cx) * (1.0 - s.b.param(0) * 0.5), s.b.param(2), s.b.param(3)});
    }
    s.t().root = s.par(lanes);
    using clock = std::chrono::steady_clock;
    const auto t0 = clock::now();
    auto built = build(s);
    const auto t1 = clock::now();
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    const auto t2 = clock::now();
    ASSERT_TRUE(e);
    (void)e->evaluate(std::int64_t(n + 5) * s.frame);
    const auto t3 = clock::now();
    (void)e->evaluate(std::int64_t(n + 6) * s.frame);
    const auto t4 = clock::now();
    auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    std::printf("lagged group of %u: build %.1f ms, evaluator %.1f ms, first frame %.1f ms, next frame %.2f ms\n", n,
                ms(t0, t1), ms(t1, t2), ms(t2, t3), ms(t3, t4));
  }
}

}  // namespace
}  // namespace palladion::eval::test
