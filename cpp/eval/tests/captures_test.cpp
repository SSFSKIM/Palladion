// Clips of progress and of the state at their start (C3 AD7, captures.h) on packages
// built through the build's stages: relative clips composing, with conflicts and
// ties kept; a turn about a point; a group scaling about the centre it has at the
// clip's start, captured before activation; steps that capture one another refused;
// a shard starting late in a chain of captured clips; end values that agree between
// evaluation, preparation and a spring; released clips (Clip.release), absent from
// their ends; a clip's once-per-clip values asked (clip_memo); the states of an
// instant before activation (evaluate_in).
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <random>
#include <thread>

#include <pthread.h>

#include "../src/scene_impl.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/timing.h"
#include "palladion/eval/tracks.h"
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
    const auto t = e->evaluate(f * s.frame).nodes[dot][P::Translation];
    EXPECT_NEAR(std::hypot(t[0] - 1, t[1] - 1), 2.0, 1e-12) << f;
  }
  // On the arc, not the chord: halfway, 45 degrees round.
  const auto mid = e->evaluate(35 * s.frame).nodes[dot][P::Translation];
  EXPECT_NEAR(mid[0], 1 + std::sqrt(2.0), 1e-12);
  EXPECT_NEAR(mid[1], 1 + std::sqrt(2.0), 1e-12);
  const auto end = e->evaluate(50 * s.frame).nodes[dot][P::Translation];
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

std::uint32_t tracker(Package& s) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), 0, "Tracker");
}

/// P moves a node's x to a tracker's value, read live; then, at P's end, `after`
/// (a zero-length step, or a clip of positive length) sets the tracker from 2 to 7.
struct HeldEnd {
  Package s;
  std::uint32_t y = 0, a = 0;
  explicit HeldEnd(bool step) {
    y = tracker(s);
    a = s.group();
    s.base(y, P::Value, constant({2, 0}));
    const auto p = s.frames(10), after = step ? s.elastic(0) : s.frames(10);
    s.t().root = s.seq({p, after, s.frames(10)});
    s.tween(a, P::Translation, p, constant({0, 0, 0}),
            expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
    s.tween(y, P::Value, after, constant({7, 0}), constant({7, 0}));
  }
};

TEST(Captures, AnEndReadsTheLeftLimitOfItsInstant) {
  // The end value takes its live reads in state 1: the tracker before what starts
  // at P's end, whether a step or a clip that jumps it at progress 0. The node stays
  // where P left it, at the end instant and after, while the frame there shows the
  // tracker's new value.
  for (bool step : {true, false}) {
    HeldEnd h(step);
    auto built = build(h.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const EvaluatedScene at = e->evaluate(10 * h.s.frame);
    EXPECT_DOUBLE_EQ(at.nodes[h.a][P::Translation][0], 2) << step;
    EXPECT_DOUBLE_EQ(at.nodes[h.y][P::Value][0], 7) << step;
    EXPECT_DOUBLE_EQ(e->evaluate(15 * h.s.frame).nodes[h.a][P::Translation][0], 2) << step;
    // Continuous from the left: the held value is the limit of the clip's values,
    // 2 (t / length) with the tracker at 2 throughout the clip.
    const std::int64_t length = 10 * h.s.frame;
    for (std::int64_t before : {std::int64_t(1), std::int64_t(1000), h.s.frame / 2})
      EXPECT_NEAR(e->evaluate(length - before).nodes[h.a][P::Translation][0],
                  2.0 * double(length - before) / double(length), 1e-12)
          << step;
  }
}

TEST(Captures, AStepReadsTheStepsItReads) {
  // Two zero-length steps at one instant: one sets the tracker, the other moves a
  // node to the tracker's value, read live. The second reads state 2, the first
  // applied.
  Package s;
  const auto y = tracker(s);
  const auto n = s.group();
  s.base(y, P::Value, constant({2, 0}));
  const auto z1 = s.elastic(0), z2 = s.elastic(0);
  s.t().root = s.seq({s.frames(5), s.par({z1, z2}), s.frames(5)});
  s.tween(y, P::Value, z1, constant({7, 0}), constant({7, 0}));
  s.tween(n, P::Translation, z2, constant({0, 0, 0}),
          expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(5 * s.frame).nodes[n][P::Translation][0], 7);
}

TEST(Captures, AClipStartingAtAnEndCapturesWhatTheEndHolds) {
  // a's tween ends at 10 reading b's x live; b's clip starts at 10 capturing a's x.
  // a's end reads state 1 (b's clip not started: b at 3), so a holds 3, and b's
  // capture reads a held there: no cycle.
  Package s;
  const auto a = s.group();
  const auto b = s.group();
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(5)});
  s.base(b, P::Translation, constant({3, 0, 0}));
  s.tween(a, P::Translation, one, constant({0, 0, 0}),
          expr({read(s, b, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  progress(s, b, P::Translation, two,
           {captured(s, a, C::Property, 0) + s.b.param(0), s.b.param(2), s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_DOUBLE_EQ(e->evaluate(5 * s.frame).nodes[a][P::Translation][0], 1.5);
  for (std::int64_t f : {10, 15, 22}) EXPECT_DOUBLE_EQ(e->evaluate(f * s.frame).nodes[a][P::Translation][0], 3) << f;
  EXPECT_DOUBLE_EQ(e->evaluate(10 * s.frame).nodes[b][P::Translation][0], 3);
  EXPECT_DOUBLE_EQ(e->evaluate(15 * s.frame).nodes[b][P::Translation][0], 3.5);
  EXPECT_DOUBLE_EQ(e->evaluate(22 * s.frame).nodes[b][P::Translation][0], 4);
}

TEST(Captures, EndsThatReadEachOtherAtOneInstantAreACycle) {
  Package s;
  const auto a = s.group();
  const auto b = s.group();
  const auto one = s.frames(10);
  s.t().root = one;
  s.tween(a, P::Translation, one, constant({0, 0, 0}),
          expr({read(s, b, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.tween(b, P::Translation, one, constant({0, 0, 0}),
          expr({read(s, a, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  EXPECT_TRUE(refused(s).contains("EXPR_READ_CYCLE"));
}

TEST(Captures, ClipsStartingTogetherShareTheirInstant) {
  // Three members move away from the group's centre, captured together at 10 with a
  // step at 10 that lifts one of them applied (state 2): box x [-1, 5], y [-1, 5].
  // Built with the members in either order, and asked first through either frame,
  // so that each end of the order reaches the shared state first.
  for (bool reversed : {false, true}) {
    Package s;
    const auto g = s.group();
    std::uint32_t m[3];  // by role: at the origin, at x = 4, lifted
    for (int k = 0; k < 3; ++k) m[reversed ? 2 - k : k] = s.path(g, unit_square());
    s.base(m[1], P::Translation, constant({4, 0, 0}));
    s.base(m[2], P::Translation, constant({0, 2, 0}));
    const auto lift = s.elastic(0), grow = s.frames(10);
    s.t().root = s.seq({s.frames(10), lift, grow, s.frames(3)});
    s.tween(m[2], P::Translation, lift, constant({0, 4, 0}), constant({0, 4, 0}));
    const E cx = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
    const E cy = (captured(s, g, C::AnchorBox, 1) + captured(s, g, C::AnchorBox, 4)) * 0.5;
    for (int k = 0; k < 3; ++k)
      progress(s, m[reversed ? 2 - k : k], P::Translation, grow,
               {cx + (s.b.param(1) - cx) * (1.0 + s.b.param(0)), cy + (s.b.param(2) - cy) * (1.0 + s.b.param(0)),
                s.b.param(3)});
    auto built = build(s);
    ASSERT_TRUE(built);
    const double expect[3][2] = {{-2, -2}, {6, -2}, {-2, 6}};
    for (int order = 0; order < 2; ++order) {  // whichever frame asks first
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      if (order == 1) (void)e->evaluate(15 * s.frame);
      const EvaluatedScene end = e->evaluate(21 * s.frame);
      for (int k = 0; k < 3; ++k) {
        EXPECT_DOUBLE_EQ(end.nodes[m[k]][P::Translation][0], expect[k][0]) << reversed << k;
        EXPECT_DOUBLE_EQ(end.nodes[m[k]][P::Translation][1], expect[k][1]) << reversed << k;
      }
      const SceneEvaluator::Impl& kept = impl_of(*e);
      EXPECT_FALSE(kept.states.kept.empty());
      e->release_scratch();
      EXPECT_TRUE(kept.states.kept.empty() && kept.scratch.free.empty() && kept.scratch.free_done.empty());
      EXPECT_EQ(e->evaluate(21 * s.frame).nodes[m[0]][P::Translation], end.nodes[m[0]][P::Translation]);
    }
  }
}

TEST(Captures, AClipLaterOnAReadNodeIsNotInAnEarlierCapture) {
  // At 10, step A captures B's opacity and step C captures A's; at 20 a clip on B
  // reads C live. At 10 B holds its base: what B does at 20 is not in force there,
  // so no capture at 10 needs C.
  Package s;
  const auto a = s.group(), b = s.group(), c = s.group();
  s.base(b, P::Opacity, constant({0.8}));
  const auto z1 = s.elastic(0), z2 = s.elastic(0), late = s.frames(10);
  s.t().root = s.seq({s.frames(10), s.par({z1, z2}), s.frames(10), late, s.frames(5)});
  progress(s, a, P::Opacity, z1, {captured(s, b, C::Property, 0, P::Opacity) * 0.5});
  progress(s, c, P::Opacity, z2, {captured(s, a, C::Property, 0, P::Opacity) * 0.5});
  s.tween(b, P::Opacity, late, constant({0}), expr({read(s, c, C::Property, 0, P::Opacity).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene at = e->evaluate(12 * s.frame);
  EXPECT_DOUBLE_EQ(at.nodes[a][P::Opacity][0], 0.4);
  EXPECT_DOUBLE_EQ(at.nodes[c][P::Opacity][0], 0.2);
  EXPECT_DOUBLE_EQ(e->evaluate(31 * s.frame).nodes[b][P::Opacity][0], 0.2);
}

TEST(Captures, APredecessorEndingAfterItsClipStartsIsInvalid) {
  // A package whose resolved_from names a later clip as a from_current clip's
  // predecessor: refused when the evaluator is made, not followed.
  Package s;
  const auto a = s.group();
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two});
  s.tween(a, P::Translation, one, from_current(), constant({1, 0, 0}));
  s.tween(a, P::Translation, two, constant({2, 0, 0}), constant({3, 0, 0}));
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto& from = pb.object().baked->resolved_from;
    std::erase_if(from, [](const auto& r) { return r->track == 0 && r->clip == 0; });
    auto r = std::make_unique<S::ResolvedFromT>();
    r->track = 0;
    r->clip = 0;
    r->predecessor = 1;
    from.push_back(std::move(r));
    std::sort(from.begin(), from.end(),
              [](const auto& x, const auto& y) { return std::pair(x->track, x->clip) < std::pair(y->track, y->clip); });
  });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*built->container, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("predecessor"), std::string::npos) << messages(d);
}

/// A tracker advanced by `current + elapsed` (C3 AD13) over an elastic beat that
/// prefers 12 frames and is solved to `length` by a cue on the beat after it, after
/// `lead` frames.
struct Elapsed {
  Package s;
  std::uint32_t y = 0, run = 0;
  Elapsed(std::int64_t lead, std::int64_t length) {
    y = tracker(s);
    s.base(y, P::Value, constant({2, 0}));
    run = s.elastic(12 * s.frame);
    const auto after = s.frames(10);
    s.t().root = s.seq({s.frames(lead), run, after});
    s.constrain(cue_at(s.cue("after", (lead + length) * s.frame)), start(after), 0, 0);
    // Value has two components: Param 3 is the elapsed seconds (the second, from
    // 0, holds it exactly).
    progress(s, y, P::Value, run, {s.b.param(1) + s.b.param(3), s.b.param(2) + s.b.param(3)});
    // A square at the tracker's value, so that frames (and keys) show it.
    const auto a = s.path(0, unit_square());
    s.base(a, P::FillOpacity, constant({1}));
    s.base(a, P::Translation, expr({read(s, y, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
  }
};

TEST(Captures, AProgressClipReadsTheSecondsSinceItsStart) {
  for (std::int64_t length : {7, 20}) {
    Elapsed x(3, length);
    auto built = build(x.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    // k/fps more at frame k of the clip, whatever length the solve gave it.
    for (std::int64_t k = 0; k < length; ++k)
      EXPECT_DOUBLE_EQ(e->evaluate((3 + k) * x.s.frame).nodes[x.y][P::Value][0], 2 + double(k) / 60) << length << k;
    // Then its end value, held: the expression at p = 1 with elapsed the solved length.
    for (std::int64_t k : {length, length + 5})
      EXPECT_DOUBLE_EQ(e->evaluate((3 + k) * x.s.frame).nodes[x.y][P::Value][0], 2 + double(length) / 60) << length;
  }
  // A whole-frame shift keeps every frame's key.
  Elapsed early(3, 20), late(9, 20);
  auto be = build(early.s), bl = build(late.s);
  ASSERT_TRUE(be && bl);
  auto ee = evaluator(*be), el = evaluator(*bl);
  ASSERT_TRUE(ee && el);
  for (std::int64_t f = 0; f < 30; ++f) EXPECT_EQ(key_of(*ee, 3 + f), key_of(*el, 9 + f)) << f;
  EXPECT_NE(key_of(*ee, 3), key_of(*ee, 13));
  // The elapsed seconds themselves, bit for bit, at every shutter step after a
  // shift of a million frames: (t - start) in Flicks, then one division. Scene
  // seconds minus the start's would round differently that far out.
  const std::int64_t far_lead = 1'000'000;
  Elapsed far(far_lead, 20);
  auto bf = build(far.s);
  ASSERT_TRUE(bf);
  auto ef = evaluator(*bf);
  ASSERT_TRUE(ef);
  for (std::int64_t k = 0; k < 20; ++k) {
    const auto near_times = ee->step_times(3 + k, {4}), far_times = ef->step_times(far_lead + k, {4});
    for (std::size_t q = 0; q < 4; ++q) {
      const double a = ee->evaluate(near_times[q]).nodes[early.y][P::Value][1];
      const double b = ef->evaluate(far_times[q]).nodes[far.y][P::Value][1];
      EXPECT_EQ(std::bit_cast<std::uint64_t>(a), std::bit_cast<std::uint64_t>(b)) << k << " " << q;
      EXPECT_EQ(a, FrameGrid::seconds(near_times[q] - 3 * early.s.frame)) << k << " " << q;
    }
  }
}

TEST(Captures, ASpringAfterElapsedTimeStartsFromItsEnd) {
  // `current + elapsed` over an elastic beat solved to 20 frames, then a spring: the
  // spring's bake starts from the clip's end, current + the solved length in seconds.
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({2, 0}));
  const auto run = s.elastic(12 * s.frame), after = s.frames(30);
  s.t().root = s.seq({s.frames(3), run, after});
  s.constrain(cue_at(s.cue("after", 23 * s.frame)), start(after), 0, 0);
  progress(s, y, P::Value, run, {s.b.param(1) + s.b.param(3), s.b.param(2)});
  s.spring(y, P::Value, after, constant({5, 0}), 120, 22);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const double end = 2 + FrameGrid::seconds(20 * s.frame);
  EXPECT_DOUBLE_EQ(e->evaluate(22 * s.frame + s.frame / 2).nodes[y][P::Value][0],
                   2 + FrameGrid::seconds(19 * s.frame + s.frame / 2));
  EXPECT_DOUBLE_EQ(e->evaluate(23 * s.frame).nodes[y][P::Value][0], end);  // the spring starts there
}

TEST(Captures, EachShutterStepReadsItsOwnElapsedTime) {
  // A square moved by `current x + elapsed`: each of 4 shutter steps at its own
  // elapsed time, so the steps differ; moved by its current value alone (no
  // progress, no elapsed), every per-step vector collapses.
  for (bool elapsed : {true, false}) {
    Package s;
    const auto a = s.path(0, unit_square());
    s.base(a, P::FillOpacity, constant({1}));
    const auto run = s.frames(20);
    s.t().root = s.seq({s.frames(2), run, s.frames(3)});
    // Translation has three components: Param 4 is the elapsed seconds.
    progress(s, a, P::Translation, run,
             {elapsed ? s.b.param(1) + s.b.param(4) * 6.0 : s.b.param(1) + 1.0, s.b.param(2), s.b.param(3)});
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const std::int64_t frame = 7;
    const auto bytes = snapshot_of(*e, frame, 4);
    EXPECT_EQ(root(bytes).overlay()->steps()->size(), elapsed ? 4u : 1u) << elapsed;
    if (!elapsed) continue;
    const std::int64_t start = 2 * s.frame;
    for (std::int64_t t : e->step_times(frame, {4}))
      EXPECT_DOUBLE_EQ(e->evaluate(t).nodes[a][P::Translation][0], FrameGrid::seconds(t - start) * 6.0) << t;
  }
}

TEST(Captures, AProgressClipReadingElapsedTimeVaries) {
  // The binding time of a clip's value over its span (for the static path): its
  // elapsed seconds and its progress vary; its current value does not, nor does a
  // capture of a moving tracker, which a live read of it does.
  Package s;
  const auto y = tracker(s);
  s.base(y, P::Value, constant({0, 0}));
  s.t().root = s.frames(10);
  s.tween(y, P::Value, 0, constant({0, 0}), constant({1, 0}));
  const E p = s.b.param(0), cur = s.b.param(1), elapsed = s.b.param(2), twice = s.b.param(1) * 2.0;
  const E live = read(s, y, C::Property, 0, P::Value), capture = captured(s, y, C::Property, 0, P::Value);
  const E fixed = cur + capture * 2.0;
  const S::ScenePackage& pkg = s.pack();
  std::string error;
  const auto own = validate(s.b.graph, error);
  ASSERT_FALSE(own.empty()) << error;
  ir::Diagnostics d;
  const auto facts = facts_through_reads(pkg, s.b.graph, own, d);
  ASSERT_TRUE(facts) << messages(d);
  EXPECT_TRUE((*facts)[capture.id].has_time);  // validation's transitive taint is kept
  auto varies = [&](E e) {
    const std::uint32_t out[1] = {e.id};
    return progress_clip_varies(pkg, s.b.graph, *facts, out, 1);
  };
  EXPECT_TRUE(varies(elapsed));
  EXPECT_TRUE(varies(p));
  EXPECT_FALSE(varies(cur));
  EXPECT_FALSE(varies(twice));
  EXPECT_TRUE(varies(cur + elapsed));
  EXPECT_TRUE(varies(live));
  EXPECT_FALSE(varies(capture));
  EXPECT_FALSE(varies(fixed));
}

TEST(Captures, OverlappingAbsoluteSpansAreInvalid) {
  // A package whose solved spans put two absolute clips of one track over each
  // other ([0, 30) and [10, 15)): refused when the evaluator is made.
  Package s;
  const auto a = s.group();
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(10)});
  s.tween(a, P::Opacity, one, constant({0}), constant({1}));
  s.tween(a, P::Opacity, two, constant({1}), constant({0.5}));
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto& solved = pb.object().baked->solved;
    solved[one] = S::SolvedInterval(0, 30);
    solved[two] = S::SolvedInterval(10, 15);
  });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*built->container, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("overlap"), std::string::npos) << messages(d);
}

TEST(Captures, AClipEndingBeforeItStartsIsInvalid) {
  // A package whose solved span for a capturing clip runs backwards (start 20, end
  // 10): refused when the evaluator is made.
  Package s;
  const auto a = s.group(), b = s.group();
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(5)});
  progress(s, a, P::Opacity, two, {captured(s, b, C::Property, 0, P::Opacity) * s.b.param(0)});
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto& solved = pb.object().baked->solved;
    solved[two] = S::SolvedInterval(solved[two].end(), solved[two].start());
  });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*built->container, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
}

TEST(Captures, ACaptureOfTiedStepsIsAmbiguous) {
  // Two steps set A's opacity at 10 and a tween with its own start starts there:
  // frames show the tween, but B's capture at 10 sees the steps (state 2), and
  // neither comes first.
  auto make = [](bool capture) {
    auto s = std::make_unique<Package>();
    const auto a = s->group(), b = s->group();
    const auto z1 = s->elastic(0), z2 = s->elastic(0), run = s->frames(10);
    s->t().root = s->seq({s->frames(10), s->par({z1, z2, run}), s->frames(5)});
    s->tween(a, P::Opacity, z1, constant({0.2}), constant({0.2}));
    s->tween(a, P::Opacity, z2, constant({0.6}), constant({0.6}));
    s->tween(a, P::Opacity, run, constant({1}), constant({0}));
    if (capture) progress(*s, b, P::Opacity, run, {captured(*s, a, C::Property, 0, P::Opacity) * s->b.param(0)});
    return s;
  };
  auto plain = make(false);
  EXPECT_TRUE(build(*plain));
  auto read_there = make(true);
  const ir::Diagnostics d = refused(*read_there);
  EXPECT_TRUE(d.contains("AMBIGUOUS_PREDECESSOR")) << messages(d);
}

TEST(Captures, AnEndAtALayoutChangeReadsThePoseBefore) {
  // A laid-out square's origin goes from x = 1 to x = 7 at frame 10. A tween ending
  // at 10 reads its world x live (state 1: the pose before, 1); a clip starting at
  // 10 captures it (state 2: the new pose, 7), as the frame there shows.
  Package s;
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), 0, "Row");
  const auto sq = s.path(row, unit_square());
  const auto a = s.group(), b = s.group();
  const auto one = s.frames(10), two = s.frames(10);
  s.t().root = s.seq({one, two, s.frames(5)});
  s.tween(a, P::Translation, one, constant({0, 0, 0}),
          expr({read(s, sq, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
  progress(s, b, P::Translation, two, {captured(s, sq, C::World, 12), s.b.param(2), s.b.param(3)});
  auto built = build(s, [&](ir::PackageBuild& pb) {
    for (auto [frame, x] : {std::pair<std::int64_t, double>{0, 1}, {10, 7}}) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = sq;
      box->frame = frame;
      box->origin = std::make_unique<S::Vec2>(x, 0);
      box->min = std::make_unique<S::Vec2>(x - 0.5, -0.5);
      box->max = std::make_unique<S::Vec2>(x + 0.5, 0.5);
      pb.object().baked->layout.push_back(std::move(box));
    }
  });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene at = e->evaluate(10 * s.frame);
  EXPECT_DOUBLE_EQ(at.nodes[sq].world[12], 7);
  EXPECT_DOUBLE_EQ(at.nodes[a][P::Translation][0], 1);
  EXPECT_DOUBLE_EQ(at.nodes[b][P::Translation][0], 7);
  EXPECT_DOUBLE_EQ(e->evaluate(5 * s.frame).nodes[a][P::Translation][0], 0.5);
}

TEST(Captures, AFrameTakesNoCaptureOfABoxItReads) {
  // A live and a captured read of one box: the frame takes the live one only; the
  // captured entry stays unset there.
  Package s;
  const auto g = s.group();
  s.path(g, unit_square());
  const auto a = s.group(), b = s.group();
  s.t().root = s.frames(10);
  s.base(a, P::Translation, expr({read(s, g, C::AnchorBox, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  const std::uint32_t live = 0, capture = 1;
  progress(s, b, P::Translation, 0, {captured(s, g, C::AnchorBox, 3), s.b.param(2), s.b.param(3)});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene sc = e->evaluate(5 * s.frame);
  EXPECT_EQ(sc.has_read[live], 1);
  EXPECT_DOUBLE_EQ(sc.reads[live], -1);
  EXPECT_EQ(sc.has_read[capture], 0);
  EXPECT_DOUBLE_EQ(sc.reads[capture], 0);
  EXPECT_DOUBLE_EQ(sc.nodes[b][P::Translation][0], 1);  // the capture, in the clip's value
}

TEST(Captures, AReadOfAMissingNodeIsInvalidWhenResolving) {
  // resolve_tracks called directly, without the validation stage before it.
  Package s;
  const auto a = s.group();
  s.t().root = s.frames(10);
  s.tween(a, P::Translation, 0, constant({0, 0, 0}),
          expr({read(s, 99, C::Property, 0).id, s.b.constant(0).id, s.b.constant(0).id}));
  const S::ScenePackage& pkg = s.pack();
  ir::Diagnostics d;
  const auto timing = solve_timing(pkg, d);
  ASSERT_TRUE(timing) << messages(d);
  EXPECT_FALSE(resolve_tracks(pkg, timing->intervals, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
}

TEST(Captures, ASpringTargetWithACaptureIsInvalid) {
  // Invalid (a capture outside a clip with a start), not a member not built yet,
  // whatever else it reads and in whichever component.
  for (bool capture_first : {true, false}) {
    Package s;
    const auto a = s.group(), b = s.group();
    s.t().root = s.frames(30);
    const E c = captured(s, b, C::Property, 0), l = read(s, b, C::Property, 1);
    s.spring(a, P::Translation, 0,
             expr({(capture_first ? c : l).id, (capture_first ? l : c).id, s.b.constant(0).id}), 120, 22);
    const ir::Diagnostics d = refused(s);
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << capture_first << messages(d);
    EXPECT_FALSE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << capture_first << messages(d);
  }
}

TEST(Captures, ASpringAfterACapturingClipWaitsForTheBakeOrder) {
  // The spring's bake starts from the clip's end, which needs its capture: the scene,
  // which a bake does not evaluate yet (M4).
  Package s;
  const auto y = tracker(s);
  const auto a = s.group();
  s.base(y, P::Value, constant({0.5, 0}));
  const auto one = s.frames(10), two = s.frames(30);
  s.t().root = s.seq({one, two});
  progress(s, a, P::Opacity, one, {captured(s, y, C::Property, 0, P::Value) * s.b.param(0)});
  s.spring(a, P::Opacity, two, constant({1}), 120, 22);
  EXPECT_TRUE(refused(s).contains("SCHEMA_MEMBER_UNIMPLEMENTED"));
}

TEST(Captures, AWarpOfANodeWithoutPointsIsInvalid) {
  Package s;
  const auto mesh = s.mesh(0);
  s.camera();
  s.t().root = s.frames(10);
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {s.b.param(1).id, s.b.param(2).id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  s.clip(mesh, P::Geometry, 0, std::move(u));
  const ir::Diagnostics d = refused(s);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("Surface, which has none"), std::string::npos) << messages(d);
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
  // Four threads on one fresh evaluator, each from the end down, interleaved.
  auto threaded = evaluator(*built);
  ASSERT_TRUE(threaded);
  std::vector<std::vector<std::uint8_t>> mine(static_cast<std::size_t>(frames));
  std::vector<std::thread> pool;
  for (std::int64_t k = 0; k < 4; ++k)
    pool.emplace_back([&, k] {
      for (std::int64_t f = frames - 1 - k; f >= 0; f -= 4) {
        ir::Diagnostics d;
        if (auto b = threaded->snapshot(f, {1}, d)) mine[std::size_t(f)] = std::move(*b);
      }
    });
  for (std::thread& t : pool) t.join();
  for (std::int64_t f = 0; f < frames; ++f) EXPECT_EQ(mine[std::size_t(f)], bytes[std::size_t(f)]) << f;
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
  for (std::uint32_t n : {50u, 200u, 800u, 3000u, 20000u}) {
    auto s = chain(n, 4);
    auto built = build(*s);
    ASSERT_TRUE(built);
    const std::int64_t last = std::int64_t(n - 1) * 4 + 2;
    using clock = std::chrono::steady_clock;
    double first = 0, later = 0;
    const int reps = n > 1000 ? 1 : 5;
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
  // n clips of a group's members: "sequential", one frame apart, each turning about
  // the group's centre captured at its own start (a capture per instant, each
  // walking the whole box); "own", all starting at one instant, each about its own
  // centre (and the frames at and after their common end); "pivot", all starting at
  // one instant about the group's centre (one state 2 shared by every capture);
  // "after-move", pivot after a move of every member (each capture's state holds
  // every member's held end).
  using clock = std::chrono::steady_clock;
  auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
  // "sparse-ends": n tweens on n nodes ending at distinct frames, each end reading
  // one tracker live, and a fresh evaluator's frame after them all (a state per end).
  for (std::uint32_t n : {100u, 400u, 1600u}) {
    Package s;
    const auto y = tracker(s);
    s.base(y, P::Value, constant({2, 0}));
    const E ry = read(s, y, C::Property, 0, P::Value);
    std::vector<std::uint32_t> lanes;
    for (std::uint32_t k = 0; k < n; ++k) {
      const auto a = s.group();
      const auto run = s.frames(std::int64_t(k) + 1);
      lanes.push_back(run);
      s.tween(a, P::Translation, run, constant({0, 0, 0}), expr({ry.id, s.b.constant(0).id, s.b.constant(0).id}));
    }
    s.t().root = s.seq({s.par(lanes), s.frames(5)});
    const auto t0 = clock::now();
    auto built = build(s);
    const auto t1 = clock::now();
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    const auto t2 = clock::now();
    ASSERT_TRUE(e);
    (void)e->evaluate((std::int64_t(n) + 2) * s.frame);
    const auto t3 = clock::now();
    (void)e->evaluate((std::int64_t(n) + 3) * s.frame);
    const auto t4 = clock::now();
    std::printf("sparse-ends, %u clips: build %.1f ms, evaluator %.1f ms, first frame %.1f ms, next frame %.2f ms\n", n,
                ms(t0, t1), ms(t1, t2), ms(t2, t3), ms(t3, t4));
  }
  for (const char* mode : {"sequential", "own", "pivot", "after-move"})
    for (std::uint32_t n : {100u, 400u, 1600u}) {
      const bool sequential = mode[0] == 's', own = mode[0] == 'o', moved = mode[0] == 'a';
      Package s;
      const auto g = s.group();
      std::vector<std::uint32_t> members;
      for (std::uint32_t k = 0; k < n; ++k) {
        members.push_back(s.path(g, unit_square()));
        s.base(members.back(), P::Translation, constant({double(k) * 0.01, 0, 0}));
      }
      // One read entry per box component, as the SDK writes them (a read target once).
      const E gx = (captured(s, g, C::AnchorBox, 0) + captured(s, g, C::AnchorBox, 3)) * 0.5;
      std::vector<std::uint32_t> lanes;
      const auto move = s.frames(10), together = s.frames(10);
      for (std::uint32_t k = 0; k < n; ++k) {
        if (moved) s.tween(members[k], P::Translation, move, from_current(), constant({double(k) * 0.02, 1, 0}));
        std::uint32_t run = together;
        if (sequential) {
          run = s.frames(10);
          lanes.push_back(s.seq({s.frames(k), run}));
        }
        const E cx = own ? (captured(s, members[k], C::AnchorBox, 0) + captured(s, members[k], C::AnchorBox, 3)) * 0.5
                         : gx;
        progress(s, members[k], P::Translation, run,
                 {cx + (s.b.param(1) - cx) * (1.0 - s.b.param(0) * 0.5), s.b.param(2), s.b.param(3)});
      }
      s.t().root = sequential ? s.par(lanes) : s.seq({move, together, s.frames(5)});
      const std::int64_t first = sequential ? std::int64_t(n) + 5 : 15;
      const auto t0 = clock::now();
      auto built = build(s);
      const auto t1 = clock::now();
      ASSERT_TRUE(built);
      auto e = evaluator(*built);
      const auto t2 = clock::now();
      ASSERT_TRUE(e);
      (void)e->evaluate(first * s.frame);
      const auto t3 = clock::now();
      (void)e->evaluate((first + 1) * s.frame);
      const auto t4 = clock::now();
      std::printf("%s, %u clips: build %.1f ms, evaluator %.1f ms, first frame %.1f ms, next frame %.2f ms", mode,
                  n, ms(t0, t1), ms(t1, t2), ms(t2, t3), ms(t3, t4));
      if (own) {  // the common end (every end held) and the frame after
        const auto t5 = clock::now();
        (void)e->evaluate(20 * s.frame);
        const auto t6 = clock::now();
        (void)e->evaluate(21 * s.frame);
        const auto t7 = clock::now();
        std::printf(", end frame %.2f ms, after %.2f ms", ms(t5, t6), ms(t6, t7));
      }
      std::printf("\n");
    }
}

/// Runs `fn` on a thread with a stack of `bytes`.
void on_stack(std::size_t bytes, const std::function<void()>& fn) {
  pthread_attr_t attr;
  pthread_attr_init(&attr);
  pthread_attr_setstacksize(&attr, bytes);
  pthread_t thread;
  auto run = [](void* f) -> void* {
    (*static_cast<const std::function<void()>*>(f))();
    return nullptr;
  };
  ASSERT_EQ(pthread_create(&thread, &attr, run, const_cast<std::function<void()>*>(&fn)), 0);
  pthread_join(thread, nullptr);
  pthread_attr_destroy(&attr);
}

/// A fresh evaluator's frame late in a chain of `n` clips per node, on a 256 KB stack.
void late_in_chain_on_a_small_stack(std::uint32_t n) {
  auto s = chain(n, 2);
  auto built = build(*s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t last = std::int64_t(n - 1) * 2 + 1;
  EvaluatedScene late;
  on_stack(256 * 1024, [&] { late = e->evaluate(last * s->frame); });
  // The same frame as an evaluator that went through the chain frame by frame.
  auto stepped = evaluator(*built);
  ASSERT_TRUE(stepped);
  for (std::int64_t f = 0; f < last; f += 2) (void)stepped->evaluate(f * s->frame);
  EXPECT_EQ(late.nodes[1][P::Translation], stepped->evaluate(last * s->frame).nodes[1][P::Translation]);
}

TEST(Captures, AChainOfClipsIsComputedWithoutAStackFramePerClip) {
  // Each clip starts from the one before and captures the other node's clip before:
  // a frame late in the chain needs every earlier clip, made from an explicit stack.
  late_in_chain_on_a_small_stack(3000);
}

// The same at 20,000 clips per node (about 30 s on the L4). Run by hand:
// --gtest_also_run_disabled_tests --gtest_filter='*ChainDepth*'.
TEST(Captures, DISABLED_ChainDepth) { late_in_chain_on_a_small_stack(20000); }

// The static path's cost on the chain (K1.e): per frame, a snapshot at 1 and 8 shutter
// steps through the static path and through the reference path (set_static_path),
// over 50 frames spread along the first 5,000 clips of a chain of 20,000 per node
// (its values overflow float32 after about 5,700), every clip's memo made first. Run by hand: --gtest_also_run_disabled_tests --gtest_filter='*ChainSnapshotCost*'.
TEST(Captures, DISABLED_ChainSnapshotCost) {
  const std::uint32_t n = 20000;
  auto s = chain(n, 2);
  auto built = build(*s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  (void)e->evaluate((std::int64_t(n) * 2 + 1) * s->frame);  // every memo made
  std::vector<std::int64_t> frames;
  for (std::uint32_t k = 0; k < 5000; k += 100) frames.push_back(std::int64_t(k) * 2 + 1);
  using clock = std::chrono::steady_clock;
  for (std::uint32_t steps : {1u, 8u})
    for (bool fast : {false, true}) {
      std::vector<double> runs;
      for (int r = 0; r < 5; ++r) {
        set_static_path(fast);
        const auto t0 = clock::now();
        for (std::int64_t f : frames) (void)snapshot_of(*e, f, steps);
        runs.push_back(std::chrono::duration<double, std::milli>(clock::now() - t0).count() / double(frames.size()));
        set_static_path(true);
      }
      std::sort(runs.begin(), runs.end());
      std::printf("chain %u clips per node, %u steps, %s path: %.3f ms per frame (median of 5)\n", n, steps,
                  fast ? "static" : "reference", runs[2]);
    }
}

// ------------------------------------------------------------------ released clips

/// Marks clip `clip` of (node, property) released (Clip.release).
void release(Package& s, std::uint32_t node, P property, std::uint32_t clip) {
  s.track(node, property).clips[clip]->release = true;
}

TEST(Captures, AClipsOnceValuesAreWhatAFrameStateGives) {
  // A tracker tweened (0, 0) -> (4, 0) over frames 0 to 10. `b` moves from where it is
  // to the tracker's x over 10 to 20 (a from_current() tween that reads: its start and
  // end are memos), then is released over 20 to 30 (its end reads too: a memo no frame needs). `c`'s opacity follows the
  // tracker's x captured at frame 5.
  Package s;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const auto t = s.add(std::move(k), 0, "Tracker");
  const auto first = s.frames(10), second = s.frames(10), third = s.frames(10), lead = s.frames(5),
             held = s.frames(10);
  s.t().root = s.par({s.seq({first, second, third}), s.seq({lead, held})});
  s.base(t, P::Value, constant({0, 0}));
  s.tween(t, P::Value, first, constant({0, 0}), constant({4, 0}));
  const auto b = s.group();
  s.base(b, P::Translation, constant({1, 2, 0}));
  s.tween(b, P::Translation, second, from_current(),
          expr({read(s, t, C::Property, 0, P::Value).id, s.b.constant(0).id, s.b.constant(0).id}));
  s.tween(b, P::Translation, third, constant({0, 0, 0}),
          expr({read(s, t, C::Property, 1, P::Value).id, s.b.constant(1).id, s.b.constant(0).id}));
  release(s, b, P::Translation, 1);
  const auto c = s.path(0, unit_square());
  progress(s, c, P::Opacity, held, {captured(s, t, C::Property, 0, P::Value) * 0.25});
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t f = s.frame;
  ir::Diagnostics none;  // nothing is refused here
  // Composition.tracks: the tracker's (0), b's (1), c's (2).
  auto state = [&](std::int64_t at, InstantState st, std::uint32_t node, P p) {
    ir::Diagnostics d;
    const EvaluatedScene sc = e->evaluate_in(at, st, d);
    EXPECT_TRUE(d.items().empty()) << messages(d);
    const auto& v = sc.nodes[node][p];
    return std::vector<double>(v.begin(), v.begin() + (p == P::Translation ? 3 : 2));
  };
  const auto start = e->clip_memo({Memo::Kind::Start, 1, 0}, none);
  ASSERT_TRUE(start);
  EXPECT_EQ(start->values, state(10 * f, InstantState::StepsApplied, b, P::Translation));
  EXPECT_EQ(start->values, (std::vector<double>{1, 2, 0}));
  const auto end = e->clip_memo({Memo::Kind::End, 1, 0}, none);
  ASSERT_TRUE(end);
  EXPECT_EQ(end->values, state(20 * f, InstantState::LeftLimit, b, P::Translation));
  EXPECT_EQ(end->values, (std::vector<double>{4, 0, 0}));
  const auto tracker_end = e->clip_memo({Memo::Kind::End, 0, 0}, none);
  ASSERT_TRUE(tracker_end);
  EXPECT_EQ(tracker_end->values, state(10 * f, InstantState::LeftLimit, t, P::Value));
  const auto capture = e->clip_memo({Memo::Kind::Capture, 2, 0}, none);
  ASSERT_TRUE(capture);
  EXPECT_EQ(capture->values, (std::vector<double>{state(5 * f, InstantState::StepsApplied, t, P::Value)[0]}));
  EXPECT_EQ(capture->values, (std::vector<double>{2}));
  EXPECT_EQ(capture->geometry, nullptr);
  // The frame uses the same value: c's opacity is the captured x / 4.
  EXPECT_EQ(e->evaluate(8 * f).nodes[c][P::Opacity][0], 0.5);
  // What no frame state needs, nothing: a released clip's end, a start of a clip that
  // does not start from the current value, a capture of a clip that captures nothing,
  // and what does not exist.
  EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 1, 1}, none));
  EXPECT_FALSE(e->clip_memo({Memo::Kind::Start, 0, 0}, none));
  EXPECT_FALSE(e->clip_memo({Memo::Kind::Capture, 1, 0}, none));
  EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 3, 0}, none));
  EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 1, 2}, none));
  EXPECT_TRUE(none.items().empty()) << messages(none);
}

TEST(Captures, AStepAClipRunningAcrossItHidesIsNeededByNoFrame) {
  // b's opacity tweens 0 -> 1 over frames 0 to 10; a step at 5, inside it, sets it to
  // the tracker's x; another at 12, after it, to twice that. The tween runs across the
  // first in every state of frame 5 and outranks it once ended: no frame needs that
  // step's end. The second holds from 12.
  Package s;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const auto t = s.add(std::move(k), 0, "Tracker");
  const auto tween = s.frames(10), early = s.elastic(0), late = s.elastic(0);
  s.t().root = s.par({tween, s.seq({s.frames(5), early}), s.seq({s.frames(12), late}), s.frames(20)});
  s.base(t, P::Value, constant({3, 0}));
  const auto b = s.group();
  s.tween(b, P::Opacity, tween, constant({0}), constant({1}));
  const E x = read(s, t, C::Property, 0, P::Value);
  s.tween(b, P::Opacity, early, constant({0}), expr({x.id}));
  s.tween(b, P::Opacity, late, constant({0}), expr({(x * 2.0).id}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  ir::Diagnostics none;
  EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 0, 1}, none));
  const auto held = e->clip_memo({Memo::Kind::End, 0, 2}, none);
  ASSERT_TRUE(held);
  EXPECT_EQ(held->values, (std::vector<double>{6}));
  EXPECT_EQ(e->evaluate(15 * s.frame).nodes[b][P::Opacity][0], 6);
  EXPECT_TRUE(e->clip_memo({Memo::Kind::End, 0, 0}, none));  // the tween's end holds from 10 to 12
  EXPECT_TRUE(none.items().empty()) << messages(none);
}

TEST(Captures, AStepARunningClipHidesIsNeededOnceItsReleaseExposesIt) {
  // b's opacity tweens 0 -> 1 over frames 0 to 10, released; a step at 5 sets it to
  // the tracker's x. At 10 the tween leaves without holding its end, and the step,
  // the latest writer, holds. With a second step at 7, that one holds at 10 instead,
  // and no frame needs the first's end.
  for (const bool second : {false, true}) {
    Package s;
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto t = s.add(std::move(k), 0, "Tracker");
    const auto tween = s.frames(10), early = s.elastic(0), later = s.elastic(0);
    s.t().root = s.par({tween, s.seq({s.frames(5), early}), s.seq({s.frames(7), later}), s.frames(20)});
    s.base(t, P::Value, constant({3, 0}));
    const auto b = s.group();
    s.tween(b, P::Opacity, tween, constant({0}), constant({1}));
    release(s, b, P::Opacity, 0);
    const E x = read(s, t, C::Property, 0, P::Value);
    s.tween(b, P::Opacity, early, constant({0}), expr({x.id}));
    if (second) s.tween(b, P::Opacity, later, constant({0}), expr({(x * 2.0).id}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    ir::Diagnostics none;
    const auto step = e->clip_memo({Memo::Kind::End, 0, 1}, none);
    const double shown = e->evaluate(12 * s.frame).nodes[b][P::Opacity][0];
    if (second) {
      EXPECT_FALSE(step);
      EXPECT_EQ(shown, 6);
      const auto held = e->clip_memo({Memo::Kind::End, 0, 2}, none);
      ASSERT_TRUE(held);
      EXPECT_EQ(held->values, (std::vector<double>{6}));
    } else {
      ASSERT_TRUE(step);
      EXPECT_EQ(step->values, (std::vector<double>{3}));
      EXPECT_EQ(shown, 3);
    }
    EXPECT_FALSE(e->clip_memo({Memo::Kind::End, 0, 0}, none));  // released
    EXPECT_TRUE(none.items().empty()) << messages(none);
  }
}

TEST(Release, AnAbsoluteClipReturnsToTheBaseOrTheEarlierHold) {
  for (bool released : {true, false}) {
    // a follows an expression of time; b holds an earlier clip's end. Each moves to 1
    // over [10, 20), and when released returns from 20 to what it showed without it.
    Package s;
    const auto a = s.group(), b = s.group();
    s.base(a, P::Opacity, expr({(s.b.time() * 0.1).id}));
    s.base(b, P::Opacity, constant({0.8}));
    const auto before = s.frames(10), move = s.frames(10);
    s.t().root = s.seq({before, move, s.frames(10)});
    s.tween(b, P::Opacity, before, constant({0.8}), constant({0.3}));
    s.tween(a, P::Opacity, move, from_current(), constant({1}));
    s.tween(b, P::Opacity, move, from_current(), constant({1}));
    if (released) {
      release(s, a, P::Opacity, 0);
      release(s, b, P::Opacity, 1);
    }
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const double a10 = (10.0 / 60.0) * 0.1;  // the expression where the tween starts
    EXPECT_NEAR(e->evaluate(15 * s.frame).nodes[a][P::Opacity][0], a10 + (1 - a10) * 0.5, 1e-15);
    EXPECT_NEAR(e->evaluate(15 * s.frame).nodes[b][P::Opacity][0], 0.65, 1e-15);
    for (std::int64_t f : {20, 25, 29}) {
      const EvaluatedScene at = e->evaluate(f * s.frame);
      EXPECT_DOUBLE_EQ(at.nodes[a][P::Opacity][0], released ? (double(f) / 60.0) * 0.1 : 1.0) << f;
      EXPECT_DOUBLE_EQ(at.nodes[b][P::Opacity][0], released ? 0.3 : 1.0) << f;
    }
  }
}

TEST(Release, AnAdditiveClipAddsNothingAfterItsEnd) {
  for (bool released : {true, false}) {
    Package s;
    const auto a = s.group();
    s.base(a, P::Translation, constant({1, 0, 0}));
    const auto one = s.frames(10);
    s.t().root = s.seq({one, s.frames(10)});
    s.tween(a, P::Translation, one, constant({0, 0, 0}), constant({2, 0, 0}), S::ClipMode::Additive);
    if (released) release(s, a, P::Translation, 0);
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    EXPECT_DOUBLE_EQ(e->evaluate(5 * s.frame).nodes[a][P::Translation][0], 2);
    for (std::int64_t f : {10, 15})
      EXPECT_DOUBLE_EQ(e->evaluate(f * s.frame).nodes[a][P::Translation][0], released ? 1 : 3) << f;
  }
}

/// a's opacity, whose base reads src's (0.6) live, goes to 0.2 over [0, 10),
/// released. At 10: a's own ProgressClip halves its current value; b captures a's
/// opacity; c's tween ending at 10 reads a live (its end, in state 1); a step at 10
/// sets d to a, read live (state 2). Each sees a without the released clip: its
/// base, through src's opacity, 0.6.
struct ReleasedEnd {
  Package s;
  std::uint32_t a = 0, b = 0, c = 0, d = 0, src = 0;
  explicit ReleasedEnd(bool released, bool paths = false) {
    auto node = [&] { return paths ? s.path(0, unit_square()) : s.group(); };
    a = node(), b = node(), c = node(), d = node(), src = node();
    s.base(src, P::Opacity, constant({0.6}));
    s.base(a, P::Opacity, expr({read(s, src, C::Property, 0, P::Opacity).id}));
    const auto one = s.frames(10), step = s.elastic(0), two = s.frames(10);
    s.t().root = s.seq({one, step, two, s.frames(5)});
    s.tween(a, P::Opacity, one, from_current(), constant({0.2}));
    if (released) release(s, a, P::Opacity, 0);
    progress(s, a, P::Opacity, two, {s.b.param(1) * 0.5});
    progress(s, b, P::Opacity, two, {captured(s, a, C::Property, 0, P::Opacity)});
    s.tween(c, P::Opacity, one, constant({0}), expr({read(s, a, C::Property, 0, P::Opacity).id}));
    const E live = read(s, a, C::Property, 0, P::Opacity);
    s.tween(d, P::Opacity, step, expr({live.id}), expr({live.id}));
  }
};

TEST(Release, ReadsAtTheEndInstantSeeTheClipAbsent) {
  for (bool released : {true, false}) {
    ReleasedEnd r(released);
    auto built = build(r.s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const double held = released ? 0.6 : 0.2;
    for (std::int64_t f : {10, 15, 22}) {
      const EvaluatedScene at = e->evaluate(f * r.s.frame);
      EXPECT_DOUBLE_EQ(at.nodes[r.a][P::Opacity][0], held * 0.5) << released << f;
      EXPECT_DOUBLE_EQ(at.nodes[r.b][P::Opacity][0], held) << released << f;
      EXPECT_DOUBLE_EQ(at.nodes[r.c][P::Opacity][0], held) << released << f;
      EXPECT_DOUBLE_EQ(at.nodes[r.d][P::Opacity][0], held) << released << f;
    }
  }
}

TEST(Release, LaterClipsStartPastIt) {
  for (bool released : {true, false}) {
    // a: 0.8 -> 0.5 over [0, 10), to 0.1 over [10, 20), then from the current value
    // to 1 over [25, 35). b: a released clip, then a spring from the current value.
    Package s;
    const auto a = s.group(), b = s.group();
    s.base(a, P::Opacity, constant({0.8}));
    s.base(b, P::Opacity, constant({0.8}));
    const auto one = s.frames(10), two = s.frames(10), three = s.frames(10);
    s.t().root = s.seq({one, two, s.frames(5), three, s.frames(5)});
    s.tween(a, P::Opacity, one, constant({0.8}), constant({0.5}));
    s.tween(a, P::Opacity, two, from_current(), constant({0.1}));
    s.tween(a, P::Opacity, three, from_current(), constant({1}));
    s.tween(b, P::Opacity, two, constant({0.8}), constant({0.1}));
    s.spring(b, P::Opacity, three, constant({1}), 120, 22);
    if (released) {
      release(s, a, P::Opacity, 1);
      release(s, b, P::Opacity, 0);
    }
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const double from = released ? 0.5 : 0.1;
    EXPECT_DOUBLE_EQ(e->evaluate(22 * s.frame).nodes[a][P::Opacity][0], from);
    EXPECT_DOUBLE_EQ(e->evaluate(25 * s.frame).nodes[a][P::Opacity][0], from);
    EXPECT_NEAR(e->evaluate(30 * s.frame).nodes[a][P::Opacity][0], from + (1 - from) * 0.5, 1e-15);
    EXPECT_DOUBLE_EQ(e->evaluate(25 * s.frame).nodes[b][P::Opacity][0], released ? 0.8 : 0.1);
  }
}

TEST(Release, AZeroLengthReleasedClipIsRefused) {
  Package s;
  const auto a = s.group();
  const auto z = s.elastic(0);
  s.t().root = s.seq({s.frames(5), z, s.frames(5)});
  s.tween(a, P::Opacity, z, constant({0.8}), constant({0.2}));
  release(s, a, P::Opacity, 0);
  const ir::Diagnostics d = refused(s);
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("is released and solves to zero length"), std::string::npos) << messages(d);
}

TEST(Release, ItSettlesNoTieOfStepsItSpans) {
  // Two steps set a's opacity at 5, where a clip of [5, 15) starts: it settles which
  // of them holds after it, unless it is released.
  for (bool released : {true, false}) {
    Package s;
    const auto a = s.group();
    const auto z1 = s.elastic(0), z2 = s.elastic(0), span = s.frames(10);
    s.t().root = s.seq({s.frames(5), s.par({z1, z2, span}), s.frames(10)});
    s.tween(a, P::Opacity, z1, constant({0.2}), constant({0.2}));
    s.tween(a, P::Opacity, z2, constant({0.3}), constant({0.3}));
    s.tween(a, P::Opacity, span, constant({0.5}), constant({1}));
    if (released) {
      release(s, a, P::Opacity, 2);
      EXPECT_TRUE(refused(s).contains("AMBIGUOUS_PREDECESSOR"));
    } else {
      EXPECT_TRUE(build(s));
    }
  }
}

TEST(Release, ATieItHidesIsRefusedOnlyWhereItResurfaces) {
  // A released tween on a's opacity over [0, 10); two steps set it at 2, and in one
  // scene a third step sets it at 5. When the tween releases, the hold is the step
  // at 5's, so nothing chooses between the two at 2; without it, theirs resurfaces.
  for (bool superseded : {true, false}) {
    Package s;
    const auto a = s.group();
    const auto r = s.frames(10), z1 = s.elastic(0), z2 = s.elastic(0), z3 = s.elastic(0);
    const auto steps = superseded ? s.seq({s.frames(2), s.par({z1, z2}), s.frames(3), z3})
                                  : s.seq({s.frames(2), s.par({z1, z2})});
    s.t().root = s.seq({s.par({r, steps}), s.frames(10)});
    s.tween(a, P::Opacity, r, constant({1}), constant({0.5}));
    release(s, a, P::Opacity, 0);
    s.tween(a, P::Opacity, z1, constant({0.2}), constant({0.2}));
    s.tween(a, P::Opacity, z2, constant({0.3}), constant({0.3}));
    if (!superseded) {
      const ir::Diagnostics d = refused(s);
      EXPECT_TRUE(d.contains("AMBIGUOUS_PREDECESSOR")) << messages(d);
      EXPECT_NE(messages(d).find("held from frame 10"), std::string::npos) << messages(d);
      continue;
    }
    s.tween(a, P::Opacity, z3, constant({0.7}), constant({0.7}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    EXPECT_DOUBLE_EQ(e->evaluate(5 * s.frame).nodes[a][P::Opacity][0], 0.75);
    for (std::int64_t f : {10, 15}) EXPECT_DOUBLE_EQ(e->evaluate(f * s.frame).nodes[a][P::Opacity][0], 0.7) << f;
  }
}

TEST(Release, ATieAnEndReadsInTheLeftLimitIsRefused) {
  // a: a released tween over [0, 10); two steps at 2; at 10, a writer that holds (a
  // step, or a tween of positive length). The frame at 10 shows either writer (state 2
  // sees the step only; the tween first appears in state 3), but the left limit of 10
  // sees neither: there the tween has released and the writer has not started, so the
  // two steps are tied. b's tween ending at 10 reading a live takes that state;
  // without the read, nothing does.
  for (bool step : {true, false})
    for (bool reads : {true, false}) {
      Package s;
      const auto a = s.group(), b = s.group();
      const auto r = s.frames(10), z1 = s.elastic(0), z2 = s.elastic(0);
      const auto later = step ? s.elastic(0) : s.frames(10);
      s.t().root = s.seq({s.par({r, s.seq({s.frames(2), s.par({z1, z2})})}), later, s.frames(10)});
      s.tween(a, P::Opacity, r, constant({1}), constant({0.5}));
      release(s, a, P::Opacity, 0);
      s.tween(a, P::Opacity, z1, constant({0.2}), constant({0.2}));
      s.tween(a, P::Opacity, z2, constant({0.3}), constant({0.3}));
      s.tween(a, P::Opacity, later, constant({0.7}), constant({0.7}));
      s.tween(b, P::Opacity, r, constant({0}),
              reads ? expr({read(s, a, C::Property, 0, P::Opacity).id}) : constant({0.9}));
      if (reads) {
        const ir::Diagnostics d = refused(s);
        EXPECT_TRUE(d.contains("AMBIGUOUS_PREDECESSOR")) << step << messages(d);
        EXPECT_NE(messages(d).find("reads it live at its end, frame 10"), std::string::npos) << messages(d);
        continue;
      }
      auto built = build(s);
      ASSERT_TRUE(built) << step;
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      for (std::int64_t f : {10, 15}) EXPECT_DOUBLE_EQ(e->evaluate(f * s.frame).nodes[a][P::Opacity][0], 0.7) << f;
    }
}

TEST(Release, AZeroLengthReleasedSpanInABuiltPackageIsInvalid) {
  // A package whose solved span for a released clip is [5, 5): refused when the
  // evaluator is made, not shown as absent.
  Package s;
  const auto a = s.group();
  const auto one = s.frames(10);
  s.t().root = s.seq({one, s.frames(10)});
  s.tween(a, P::Opacity, one, constant({0}), constant({1}));
  release(s, a, P::Opacity, 0);
  auto built = build(s, [&](ir::PackageBuild& pb) { pb.object().baked->solved[one] = S::SolvedInterval(5, 5); });
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  EXPECT_FALSE(SceneEvaluator::create(*built->container, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("is released and has zero length"), std::string::npos) << messages(d);
}

TEST(Release, AReleasedPredecessorInABuiltPackageIsInvalid) {
  // A package whose resolved_from names a released clip as a clip's predecessor: a
  // spring's, whose start is in its bake, and a from_current tween's. Refused when
  // the evaluator is made.
  for (bool spring : {true, false}) {
    Package s;
    const auto a = s.group();
    const auto one = s.frames(10), two = s.frames(10);
    s.t().root = s.seq({one, two});
    s.tween(a, P::Opacity, one, constant({0}), constant({1}));
    release(s, a, P::Opacity, 0);
    if (spring)
      s.spring(a, P::Opacity, two, constant({0.5}), 120, 22);
    else
      s.tween(a, P::Opacity, two, from_current(), constant({0.5}));
    auto built = build(s, [&](ir::PackageBuild& pb) {
      for (auto& r : pb.object().baked->resolved_from)
        if (r->track == 0 && r->clip == 1) r->predecessor = 0;
    });
    ASSERT_TRUE(built);
    ir::Diagnostics d;
    EXPECT_FALSE(SceneEvaluator::create(*built->container, d)) << spring;
    EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
    EXPECT_NE(messages(d).find("is released: it holds nothing to start from"), std::string::npos) << messages(d);
  }
}

TEST(Release, FramesBeforeItsEndAreUnchanged) {
  // The same scene with and without the release: equal snapshots and keys before the
  // released clip's end, and from its end the property back at the earlier hold.
  auto make = [](bool released) {
    auto s = std::make_unique<Package>();
    const auto a = s->path(0, unit_square());
    const auto one = s->frames(10), two = s->frames(10);
    s->t().root = s->seq({s->frames(3), one, two, s->frames(5)});
    s->tween(a, P::Translation, one, from_current(), constant({2, 1, 0}));
    progress(*s, a, P::Translation, two, {s->b.param(1) + s->b.param(0), s->b.param(2), s->b.param(3)});
    if (released) release(*s, a, P::Translation, 1);
    return s;
  };
  auto plain = make(false), rel = make(true);
  auto bp = build(*plain), br = build(*rel);
  ASSERT_TRUE(bp && br);
  auto ep = evaluator(*bp), er = evaluator(*br);
  ASSERT_TRUE(ep && er);
  const std::int64_t frames = ep->duration();
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto p = snapshot_of(*ep, f), r = snapshot_of(*er, f);
    if (f < 23) {
      EXPECT_EQ(p, r) << f;
      EXPECT_EQ(ir::frame_key(root(p)), ir::frame_key(root(r))) << f;
    } else {
      EXPECT_NE(p, r) << f;
      EXPECT_DOUBLE_EQ(er->evaluate(f * rel->frame).nodes[1][P::Translation][0], 2) << f;
    }
  }
}

TEST(Release, AReleasedPlayHoldsInsideItsSpanAndNotAfter) {
  // The shape V3 writes under frame_clock="manim": one released ProgressClip over a
  // whole play, [10, 40), moving x by 2 from where it stood over the first fifth and
  // constant after that. The base x follows the clock (an updater), or is fixed.
  // Inside the span the clip holds; at its end instant and after, the base. A frame
  // whose shutter the clip holds constant is the same at 1 and 8 shutter steps, the
  // last frame of the span among them: its steps stop short of the end.
  for (bool clock : {true, false}) {
    Package s;
    const auto a = s.path(0, unit_square());
    s.base(a, P::FillOpacity, constant({1}));
    s.base(a, P::Translation, clock ? expr({s.b.time().id, s.b.constant(0).id, s.b.constant(0).id})
                                    : constant({0.5, 0, 0}));
    const auto play = s.frames(30);
    s.t().root = s.seq({s.frames(10), play, s.frames(10)});
    progress(s, a, P::Translation, play,
             {s.b.param(1) + 2.0 * min(s.b.param(0) * 5.0, s.b.constant(1)), s.b.param(2), s.b.param(3)});
    release(s, a, P::Translation, 0);
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    auto base = [&](std::int64_t t) { return clock ? FrameGrid::seconds(t) : 0.5; };
    const double held = base(10 * s.frame) + 2.0;
    EXPECT_NEAR(e->evaluate(13 * s.frame).nodes[a][P::Translation][0], base(10 * s.frame) + 1.0, 1e-15);
    for (std::int64_t f : {16, 25, 39}) {
      EXPECT_DOUBLE_EQ(e->evaluate(f * s.frame).nodes[a][P::Translation][0], held) << clock << f;
      EXPECT_DOUBLE_EQ(e->evaluate((f + 1) * s.frame - 1).nodes[a][P::Translation][0], held) << clock << f;
    }
    for (std::int64_t t : {40 * s.frame, 40 * s.frame + 1, 45 * s.frame, 49 * s.frame})
      EXPECT_DOUBLE_EQ(e->evaluate(t).nodes[a][P::Translation][0], base(t)) << clock << t;
    for (std::int64_t f = 0; f < e->duration(); ++f) {
      const bool constant_shutter = (f >= 16 && f < 40) || !clock;
      const bool ramp = f >= 10 && f < 16;
      if (ramp) continue;
      const auto one = snapshot_of(*e, f, 1), eight = snapshot_of(*e, f, 8);
      if (constant_shutter)
        EXPECT_EQ(one, eight) << clock << f;
      else
        EXPECT_NE(one, eight) << clock << f;
    }
  }
}

TEST(Release, EqualBytesInAnyFrameOrderAndOnThreads) {
  ReleasedEnd r(true, true);
  auto built = build(r.s);
  ASSERT_TRUE(built);
  auto first = evaluator(*built);
  ASSERT_TRUE(first);
  const std::int64_t frames = first->duration();
  std::vector<std::vector<std::uint8_t>> bytes;
  for (std::int64_t f = 0; f < frames; ++f) bytes.push_back(snapshot_of(*first, f));
  std::vector<std::int64_t> order(static_cast<std::size_t>(frames));
  for (std::int64_t i = 0; i < frames; ++i) order[std::size_t(i)] = i;
  std::mt19937 rng(11);
  std::shuffle(order.begin(), order.end(), rng);
  auto shuffled = evaluator(*built);
  ASSERT_TRUE(shuffled);
  for (std::int64_t f : order) EXPECT_EQ(snapshot_of(*shuffled, f), bytes[std::size_t(f)]) << f;
  auto threaded = evaluator(*built);
  ASSERT_TRUE(threaded);
  std::vector<std::vector<std::uint8_t>> mine(static_cast<std::size_t>(frames));
  std::vector<std::thread> pool;
  for (std::int64_t k = 0; k < 4; ++k)
    pool.emplace_back([&, k] {
      for (std::int64_t f = frames - 1 - k; f >= 0; f -= 4) {
        ir::Diagnostics d;
        if (auto b = threaded->snapshot(f, {1}, d)) mine[std::size_t(f)] = std::move(*b);
      }
    });
  for (std::thread& t : pool) t.join();
  for (std::int64_t f = 0; f < frames; ++f) EXPECT_EQ(mine[std::size_t(f)], bytes[std::size_t(f)]) << f;
}


// ------------------------------------------------------------------ an instant's states

/// At 10: a step sets a's opacity from 0.8 to 0.4, and a tween from the current
/// value starts on it; b's tween ends; path c's tween starts; d captures a's opacity
/// and e captures c's box (both ProgressClips starting at 10); f's tween ending at 10
/// reads a's opacity live.
struct Instant {
  Package s;
  std::uint32_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
  static constexpr std::int64_t at = 10;
  Instant() {
    a = s.group(), b = s.group(), c = s.path(0, unit_square()), d = s.group(), e = s.group(), f = s.group();
    s.base(a, P::Opacity, constant({0.8}));
    s.base(c, P::FillOpacity, constant({1}));
    const auto before = s.frames(10), step = s.elastic(0), after = s.frames(10);
    s.t().root = s.seq({before, step, after, s.frames(5)});
    s.tween(a, P::Opacity, step, constant({0.4}), constant({0.4}));
    s.tween(a, P::Opacity, after, from_current(), constant({1}));
    s.tween(b, P::Translation, before, constant({0, 0, 0}), constant({3, 0, 0}));
    s.tween(c, P::Translation, after, constant({5, 0, 0}), constant({6, 0, 0}));
    progress(s, d, P::Opacity, after, {captured(s, a, C::Property, 0, P::Opacity)});
    progress(s, e, P::Translation, after, {captured(s, c, C::AnchorBox, 0), s.b.param(2), s.b.param(3)});
    s.tween(f, P::Opacity, before, constant({0}), expr({read(s, a, C::Property, 0, P::Opacity).id}));
  }
};

/// evaluate_in, expecting no tie reported.
EvaluatedScene in_state(const SceneEvaluator& e, std::int64_t t, InstantState st) {
  ir::Diagnostics d;
  EvaluatedScene out = e.evaluate_in(t, st, d);
  EXPECT_TRUE(d.items().empty()) << t << messages(d);
  return out;
}

TEST(Instant, TheStatesBeforeActivation) {
  Instant i;
  auto built = build(i.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t t = Instant::at * i.s.frame;
  const EvaluatedScene left = in_state(*e, t, InstantState::LeftLimit);
  const EvaluatedScene steps = in_state(*e, t, InstantState::StepsApplied);
  const EvaluatedScene frame = e->evaluate(t);
  // The step: out of the left limit, in from state 2; the tween starting with it, in
  // the frame only (from the step's value, at progress 0).
  EXPECT_DOUBLE_EQ(left.nodes[i.a][P::Opacity][0], 0.8);
  EXPECT_DOUBLE_EQ(steps.nodes[i.a][P::Opacity][0], 0.4);
  EXPECT_DOUBLE_EQ(frame.nodes[i.a][P::Opacity][0], 0.4);
  // A clip ending there holds its end in every state; one starting there is absent
  // before activation.
  for (const EvaluatedScene* x : {&left, &steps, &frame})
    EXPECT_DOUBLE_EQ(x->nodes[i.b][P::Translation][0], 3);
  EXPECT_DOUBLE_EQ(left.nodes[i.c][P::Translation][0], 0);
  EXPECT_DOUBLE_EQ(steps.nodes[i.c][P::Translation][0], 0);
  EXPECT_DOUBLE_EQ(frame.nodes[i.c][P::Translation][0], 5);
  // A capture at the instant reads state 2: d's capture of a, e's of c's box.
  EXPECT_DOUBLE_EQ(frame.nodes[i.d][P::Opacity][0], steps.nodes[i.a][P::Opacity][0]);
  EXPECT_DOUBLE_EQ(frame.nodes[i.e][P::Translation][0], steps.nodes[i.c].world[12] - 1);
  EXPECT_DOUBLE_EQ(frame.nodes[i.e][P::Translation][0], -1);
  // An end at the instant reads state 1 live: f holds a's left limit.
  EXPECT_DOUBLE_EQ(e->evaluate(15 * i.s.frame).nodes[i.f][P::Opacity][0], left.nodes[i.a][P::Opacity][0]);
  // Away from any clip boundary, both states are the frame.
  const std::int64_t mid = 15 * i.s.frame + 7;
  const EvaluatedScene m = e->evaluate(mid);
  for (InstantState st : {InstantState::LeftLimit, InstantState::StepsApplied}) {
    const EvaluatedScene x = in_state(*e, mid, st);
    for (std::uint32_t n = 0; n < m.nodes.size(); ++n) {
      EXPECT_EQ(x.nodes[n].properties, m.nodes[n].properties) << n;
      EXPECT_EQ(x.nodes[n].world, m.nodes[n].world) << n;
    }
  }
}

bool same_scene(const EvaluatedScene& x, const EvaluatedScene& y) {
  if (x.time != y.time || x.nodes.size() != y.nodes.size() || x.reads != y.reads || x.has_read != y.has_read)
    return false;
  for (std::size_t n = 0; n < x.nodes.size(); ++n) {
    const EvaluatedNode &p = x.nodes[n], &q = y.nodes[n];
    if (p.properties != q.properties || p.world != q.world || p.local != q.local || p.visible != q.visible ||
        p.opacity != q.opacity || p.stroke_scale != q.stroke_scale)
      return false;
  }
  return true;
}

TEST(Instant, TheSameInAnyOrderAndOnThreads) {
  Instant i;
  auto built = build(i.s);
  ASSERT_TRUE(built);
  std::vector<std::pair<std::int64_t, InstantState>> asks;
  for (std::int64_t f : {0, 5, 9, 10, 11, 15, 20, 24})
    for (InstantState st : {InstantState::LeftLimit, InstantState::StepsApplied}) asks.emplace_back(f * i.s.frame, st);
  auto first = evaluator(*built);
  ASSERT_TRUE(first);
  std::vector<EvaluatedScene> expect;
  for (const auto& [t, st] : asks) expect.push_back(in_state(*first, t, st));
  // A fresh evaluator, asked in a shuffled order, frames between.
  std::vector<std::size_t> order(asks.size());
  for (std::size_t k = 0; k < order.size(); ++k) order[k] = k;
  std::mt19937 rng(5);
  std::shuffle(order.begin(), order.end(), rng);
  auto shuffled = evaluator(*built);
  ASSERT_TRUE(shuffled);
  for (std::size_t k : order) {
    (void)shuffled->evaluate(asks[k].first);
    EXPECT_TRUE(same_scene(in_state(*shuffled, asks[k].first, asks[k].second), expect[k])) << k;
  }
  // Four threads on one fresh evaluator, interleaved, from the end down.
  auto threaded = evaluator(*built);
  ASSERT_TRUE(threaded);
  std::vector<char> ok(asks.size(), 0);
  std::vector<std::thread> pool;
  for (std::size_t w = 0; w < 4; ++w)
    pool.emplace_back([&, w] {
      for (std::size_t k = asks.size() - 1 - w; k < asks.size(); k -= 4) {
        ir::Diagnostics d;  // no EXPECT off the main thread
        ok[k] = same_scene(threaded->evaluate_in(asks[k].first, asks[k].second, d), expect[k]) && d.items().empty();
      }
    });
  for (std::thread& th : pool) th.join();
  for (std::size_t k = 0; k < asks.size(); ++k) EXPECT_TRUE(ok[k]) << k;
}

TEST(Instant, ATieTheStateHoldsIsReported) {
  // Two steps set a's opacity at 10 (0.2, 0.6) under a tween starting there: frames
  // show the tween, so the package builds; S2 at 10 holds the tie, S1 does not, nor
  // does S2 at another instant. b, untied, is never reported.
  Package s;
  const auto a = s.group(), b = s.group();
  const auto z1 = s.elastic(0), z2 = s.elastic(0), run = s.frames(10);
  s.t().root = s.seq({s.frames(10), s.par({z1, z2, run}), s.frames(5)});
  s.tween(a, P::Opacity, z1, constant({0.2}), constant({0.2}));
  s.tween(a, P::Opacity, z2, constant({0.6}), constant({0.6}));
  s.tween(a, P::Opacity, run, constant({1}), constant({0}));
  s.tween(b, P::Opacity, run, constant({1}), constant({0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t t = 10 * s.frame;
  ir::Diagnostics d;
  const EvaluatedScene x = e->evaluate_in(t, InstantState::StepsApplied, d);
  ASSERT_EQ(d.items().size(), 1u) << messages(d);
  EXPECT_TRUE(d.contains("AMBIGUOUS_PREDECESSOR"));
  EXPECT_EQ(d.items()[0].node_id, built->container->package()->composition()->nodes()->Get(a)->id());
  EXPECT_NE(messages(d).find("(node " + std::to_string(a) + ")"), std::string::npos) << messages(d);
  const double v = x.nodes[a][P::Opacity][0];
  EXPECT_TRUE(v == 0.2 || v == 0.6) << v;
  (void)in_state(*e, t, InstantState::LeftLimit);
  (void)in_state(*e, 5 * s.frame, InstantState::StepsApplied);
  (void)in_state(*e, 20 * s.frame, InstantState::LeftLimit);
}

TEST(Instant, ATieAReleasedClipUncoversIsReported) {
  // A released tween on a's opacity over [0, 10), two steps at 2 under it, a step at
  // 10. Frames show the tie nowhere (the tween spans 2, the step supersedes at 10),
  // and no end reads a there. S1 at 10: the tween has released and the step has not
  // started, so the tie shows; S2 at 10 sees the step.
  Package s;
  const auto a = s.group();
  const auto r = s.frames(10), z1 = s.elastic(0), z2 = s.elastic(0), z3 = s.elastic(0);
  s.t().root = s.seq({s.par({r, s.seq({s.frames(2), s.par({z1, z2})})}), z3, s.frames(5)});
  s.tween(a, P::Opacity, r, constant({1}), constant({0.5}));
  release(s, a, P::Opacity, 0);
  s.tween(a, P::Opacity, z1, constant({0.2}), constant({0.2}));
  s.tween(a, P::Opacity, z2, constant({0.3}), constant({0.3}));
  s.tween(a, P::Opacity, z3, constant({0.7}), constant({0.7}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  ir::Diagnostics d;
  (void)e->evaluate_in(10 * s.frame, InstantState::LeftLimit, d);
  EXPECT_EQ(d.items().size(), 1u) << messages(d);
  EXPECT_NE(messages(d).find("left limit"), std::string::npos) << messages(d);
  EXPECT_DOUBLE_EQ(in_state(*e, 10 * s.frame, InstantState::StepsApplied).nodes[a][P::Opacity][0], 0.7);
  EXPECT_DOUBLE_EQ(in_state(*e, 5 * s.frame, InstantState::LeftLimit).nodes[a][P::Opacity][0], 0.75);
}

}  // namespace
}  // namespace palladion::eval::test
