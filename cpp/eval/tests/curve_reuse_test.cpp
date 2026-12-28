// A ParametricCurve that varies keeps its latest sampling with the values it was
// sampled from (scene_impl.h SourcePrep::LastSampling): an instant that gives what the
// curve takes of it, and the tolerance exponent, the same bits reuses
// it, any other samples again. Reuse is observed as the same EvaluatedPath; every
// sampling, reused or not, is checked against a fresh evaluator's, which has no slot
// history, so frames stay a pure function of the package and the instant.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <thread>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/resources.h"
#include "palladion/ir/self_check.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

std::uint32_t tracker(Package& s, std::uint32_t parent = 0) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), parent, "Tracker");
}

/// An interval of `length` frames starting at frame `from` (a zero length is a step),
/// under the scene's root, which runs `total` frames in parallel with every span.
struct Spans {
  Package& s;
  std::vector<std::uint32_t> roots;
  std::uint32_t operator()(std::int64_t from, std::int64_t length) {
    const std::uint32_t iv = length == 0 ? s.elastic(0) : s.frames(length);
    roots.push_back(from == 0 ? iv : s.seq({s.frames(from), iv}));
    return iv;
  }
  void finish(std::int64_t total) {
    roots.push_back(s.frames(total));
    s.t().root = s.par(roots);
  }
};

/// A plot revealed through its parameter range: (2 t r, sin(k t r)) on t in [0, 1],
/// r a value in [0, 1] it reads.
std::uint32_t revealed(Package& s, std::uint32_t parent, E r, double k = 6.0) {
  const E t = s.b.param(0);
  return s.curve(parent, t * r * 2.0, sin(t * r * k), 0, 1);
}

std::shared_ptr<const EvaluatedPath> path_at(const SceneEvaluator& e, std::uint32_t node, std::int64_t frame) {
  return e.evaluate(e.grid().frame_start(frame)).nodes[node].geometry.path;
}

/// The curve of `p` at parameter `t`, where it reads `values` of the instant.
std::array<double, 2> curve_at(const SourcePrep& p, std::span<const double> values, double t) {
  std::array<double, 2> xy{};
  const double param[1] = {t};
  p.curve_split->line.evaluate(Point{0, param, values}, std::span<double>(xy));
  return xy;
}

/// Node `node`'s sampling at each frame on one evaluator, in order: whether each one
/// reused the frame before's (the same path), and each one checked against a fresh
/// evaluator's at that frame, point for point.
std::vector<bool> reuse_by_frame(const Built& built, std::uint32_t node, std::int64_t frames) {
  auto e = evaluator(built);
  EXPECT_TRUE(e);
  std::vector<bool> reused;
  std::shared_ptr<const EvaluatedPath> before;
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto now = path_at(*e, node, f);
    EXPECT_TRUE(now) << f;
    if (!now) return reused;
    auto fresh = evaluator(built);
    const auto want = path_at(*fresh, node, f);
    EXPECT_EQ(now->points, want->points) << "frame " << f;
    EXPECT_EQ(now->verbs, want->verbs) << "frame " << f;
    reused.push_back(now == before);
    before = now;
  }
  return reused;
}

/// The slot switched off (set_curve_reuse) for this object's lifetime.
struct ReuseOff {
  ReuseOff() { set_curve_reuse(false); }
  ~ReuseOff() { set_curve_reuse(true); }
  ReuseOff(const ReuseOff&) = delete;
  ReuseOff& operator=(const ReuseOff&) = delete;
};

/// Frames [from, to) reused the frame before's sampling, or none of them did.
void expect_reuse(const std::vector<bool>& reused, std::int64_t from, std::int64_t to, bool want, const char* what) {
  for (std::int64_t f = from; f < to && f < std::int64_t(reused.size()); ++f)
    EXPECT_EQ(reused[std::size_t(f)], want) << what << " frame " << f;
}

TEST(CurveReuse, ALiveReadOfATrackerResamplesWhileItMovesAndReusesOnceHeld) {
  // The tracker tweens from 0.25 to 1 over frames [5, 15), then holds.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0.25, 0}));
  s.tween(r, P::Value, span(5, 10), from_current(), constant({1, 0}));
  span.finish(30);
  const auto plot = revealed(s, 0, read(s, r, C::Property, 0, P::Value));
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto reused = reuse_by_frame(*built, plot, 30);
  expect_reuse(reused, 1, 6, true, "before the tween");   // frame 5 is the tween's start: still 0.25
  expect_reuse(reused, 6, 16, false, "during the tween");  // frame 15 is its end: 1, new
  expect_reuse(reused, 16, 30, true, "held");
}

TEST(CurveReuse, SwitchedOffItSamplesAtEveryInstantToTheSameBytes) {
  // set_curve_reuse(false), the cost row's "off" (CurveReuseCost below): the held
  // plot samples at every frame, as before the slot, and every frame is the same
  // bytes as with the slot.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0.25, 0}));
  s.tween(r, P::Value, span(5, 10), from_current(), constant({1, 0}));
  span.finish(30);
  const auto plot = revealed(s, 0, read(s, r, C::Property, 0, P::Value));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto on = evaluator(*built);
  ASSERT_TRUE(on);
  std::vector<std::vector<std::uint8_t>> want;
  for (std::int64_t f = 0; f < 30; ++f) want.push_back(snapshot_of(*on, f, 2));
  ReuseOff off;
  expect_reuse(reuse_by_frame(*built, plot, 30), 1, 30, false, "switched off");
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 30; ++f) EXPECT_EQ(snapshot_of(*e, f, 2), want[std::size_t(f)]) << f;
}

TEST(CurveReuse, APlotReadingAStillTrackerReusesAndOneUlpResamples) {
  // The target case: a plot reading a tracker. The tracker's Value holds still while
  // a tween of its Translation runs over [2, 8) and one of the plot's opacity over
  // [4, 12): the read is time-tainted (it reads a tracked property), the plot reuses
  // its sampling. At frame 10 the Value steps up by one ulp: the plot samples again
  // at that instant, and reuses from the next.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  const double v = 0.5, up = std::nextafter(0.5, 1.0);
  s.base(r, P::Value, constant({v, 0}));
  s.tween(r, P::Translation, span(2, 6), constant({0, 0, 0}), constant({1, 0, 0}));
  s.tween(r, P::Value, span(10, 0), constant({v, 0}), constant({up, 0}));
  span.finish(20);
  const auto plot = revealed(s, 0, read(s, r, C::Property, 0, P::Value));
  s.tween(plot, P::Opacity, span(4, 8), constant({1}), constant({0.5}));
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto reused = reuse_by_frame(*built, plot, 20);
  expect_reuse(reused, 1, 10, true, "still, other tweens running");
  expect_reuse(reused, 10, 11, false, "one ulp up");
  expect_reuse(reused, 11, 20, true, "still again");
}

TEST(CurveReuse, AReadThatTurnsFromPlusToMinusZeroResamples) {
  // A read the slot compares by bits, not by ==: the tracker's Value is +0.0 until
  // frame 10, then time x -0.0 (-0.0 at any positive time). The curve's points are
  // the same either way (t + z, sin t + z), but the read is not the same bits, so the
  // plot samples again at frame 10.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0, 0}));
  s.expr_clip(r, P::Value, span(10, 10), {(s.b.time() * -0.0).id, s.b.constant(0).id});
  span.finish(20);
  const E t = s.b.param(0);
  const E z = read(s, r, C::Property, 0, P::Value);
  const auto plot = s.curve(0, t * 2.0 + z, sin(t * 6.0) + z, 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene before = e->evaluate(e->grid().frame_start(9));
  const EvaluatedScene after = e->evaluate(e->grid().frame_start(10));
  ASSERT_EQ(before.reads.size(), 1u);
  ASSERT_TRUE(before.has_read[0] && after.has_read[0]);
  EXPECT_EQ(before.reads[0], 0.0);
  EXPECT_FALSE(std::signbit(before.reads[0])) << "+0.0 before";
  EXPECT_TRUE(std::signbit(after.reads[0])) << "-0.0 after";
  const auto reused = reuse_by_frame(*built, plot, 20);
  expect_reuse(reused, 1, 10, true, "+0.0");
  expect_reuse(reused, 10, 11, false, "-0.0, == to +0.0");
  expect_reuse(reused, 11, 20, true, "-0.0 held");
}

/// A table over the time added to the package as a resource, read at x.
E table(Package& s, double lo, double hi, const std::vector<double>& v, E x) {
  std::vector<std::uint8_t> bytes = sampled_function(lo, hi, 1, v);
  const auto t = sampled_table(bytes);
  const std::uint32_t r = s.resource(std::move(bytes));
  return s.b.sampled(std::make_shared<const SampledTable>(*t), r, x);
}

TEST(CurveReuse, ACurvePlayedFromATableResamplesWhereItsSamplesMove) {
  // An end of a line that a table plays, still over frames [0, 10], moving to 20, and
  // still again, under a parent that moves all the time: the curve is its last
  // sampling wherever the table repeats a sample, whatever the time.
  Package s;
  Spans span{s, {}};
  const auto parent = s.group();
  s.tween(parent, P::Translation, span(0, 30), constant({0, 0, 0}), constant({3, 1, 0}));
  span.finish(30);
  std::vector<double> x;
  for (int k = 0; k <= 60; ++k) x.push_back(0.5 + std::clamp(k / 2.0 - 10, 0.0, 10.0) / 7);
  const E t = s.b.param(0);
  const E end = table(s, 0, 0.5, x, s.b.time());
  const auto plot = s.curve(parent, t * end, sin(t * 5.0) * end, 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto reused = reuse_by_frame(*built, plot, 30);
  expect_reuse(reused, 1, 10, true, "before it moves");
  expect_reuse(reused, 12, 20, false, "on its way");
  expect_reuse(reused, 22, 30, true, "there");
}

TEST(CurveReuse, WhatReachesTheCurveAsTheSameNumberIsReused) {
  // Curves that appear in turn as a counter runs on, each a ramp of it: past its end a
  // curve's ramp is 1 while the counter still moves.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0, 0}));
  s.tween(r, P::Value, span(0, 30), from_current(), constant({3, 0}));
  span.finish(30);
  const E t = s.b.param(0), n = read(s, r, C::Property, 0, P::Value);
  const auto ramp = [&](double k) {
    return s.b.op(ExprOp::Min, s.b.op(ExprOp::Max, n - k, s.b.constant(0)), s.b.constant(1));
  };
  const auto first = s.curve(0, t, sin(t * 6.0) * ramp(0), 0, 1), last = s.curve(0, t, sin(t * 9.0) * ramp(2), 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto a = reuse_by_frame(*built, first, 30), b = reuse_by_frame(*built, last, 30);
  expect_reuse(a, 1, 10, false, "the first's ramp");
  expect_reuse(a, 12, 30, true, "past it");
  expect_reuse(b, 1, 20, true, "before the last's ramp");
  expect_reuse(b, 22, 30, false, "in it");
}

/// The formula of `e` written again: nodes of its own, as a script makes them each time it writes one.
E again(Package& s, E e) {
  std::vector<std::uint32_t> at;
  const std::uint32_t outputs[1] = {e.id};
  Graph& g = s.b.graph;
  const Graph part = part_of(g, outputs, at, [](ExprNode&) {});
  const std::uint32_t from = std::uint32_t(g.nodes.size());
  for (ExprNode n : part.nodes) {
    for (std::uint32_t* o : {&n.a, &n.b, &n.c})
      if (*o != kNone) *o += from;
    for (std::uint32_t& o : n.args) o += from;
    g.nodes.push_back(std::move(n));
  }
  return {&s.b, at[0] + from};
}

TEST(CurveReuse, TheStrokesOfOneFormulaSampleItOnce) {
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s), small = s.group();
  s.base(r, P::Value, constant({0.25, 0}));
  s.base(small, P::Scale, constant({0.125, 0.125, 1}));
  s.tween(r, P::Value, span(5, 20), from_current(), constant({1, 0}));
  span.finish(30);
  const E t = s.b.param(0), v = read(s, r, C::Property, 0, P::Value);
  const E y = s.b.loop(3, {0 * t}, [&](E k, std::span<const E> sum) { return std::vector<E>{sum[0] + sin((k + 1) * 3 * t)}; })[0] * v;
  std::vector<std::uint32_t> strokes;
  for (int k = 0; k < 4; ++k) strokes.push_back(s.curve(0, again(s, t), again(s, y), -1, 1));
  const auto far = s.curve(small, again(s, t), again(s, y), -1, 1);  // at a size of its own
  const auto other = s.curve(0, again(s, t), again(s, y * 2), -1, 1), shorter = s.curve(0, again(s, t), again(s, y), -1, 0.5);
  const auto still = s.curve(0, again(s, t), again(s, sin(4 * t)), -1, 1), beside = s.curve(0, again(s, t), again(s, sin(4 * t)), -1, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  EXPECT_EQ(impl.nodes[strokes[0]].curve, impl.nodes[strokes[3]].curve);
  EXPECT_EQ(impl.nodes[strokes[0]].last, impl.nodes[far].last);
  EXPECT_NE(impl.nodes[strokes[0]].last, impl.nodes[other].last);
  EXPECT_NE(impl.nodes[strokes[0]].last, impl.nodes[shorter].last);
  EXPECT_EQ(impl.nodes[still].samplings, impl.nodes[beside].samplings);
  for (std::int64_t f = 0; f < 30; ++f) {
    const std::uint64_t before = curve_samplings();
    const EvaluatedScene scene = e->evaluate(e->grid().frame_start(f));
    const auto path = [&](std::uint32_t node) { return scene.nodes[node].geometry.path; };
    if (f > 0) EXPECT_EQ(curve_samplings() - before, f > 5 && f <= 25 ? 4u : 0u) << f;
    for (const std::uint32_t k : strokes) EXPECT_EQ(path(k), path(strokes[0])) << f;
    EXPECT_NE(path(far), path(strokes[0]));
    EXPECT_LT(path(far)->verbs.size(), path(strokes[0])->verbs.size());
    EXPECT_EQ(path(still), path(beside));
    // As each has it alone.
    const ReuseOff off;
    const EvaluatedScene fresh = evaluator(*built)->evaluate(e->grid().frame_start(f));
    for (const std::uint32_t k : {strokes[1], far, other, shorter, still}) {
      EXPECT_EQ(fresh.nodes[k].geometry.path->points, path(k)->points) << f;
      EXPECT_EQ(fresh.nodes[k].geometry.path->verbs, path(k)->verbs) << f;
    }
  }
}

/// How many of the frames [from, to) draw the curve cut as the run of frames about it is.
int in_runs(const Built& built, std::uint32_t node, std::int64_t from, std::int64_t to) {
  const auto e = evaluator(built);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const NodePrep& p = impl.nodes[node];
  int out = 0;
  for (std::int64_t f = from; f < to; ++f) {
    const std::int64_t t = e->grid().frame_start(f);
    const EvaluatedScene scene = e->evaluate(t);
    std::vector<double> values(p.curve_split->instant.output_count());
    p.curve_split->instant.evaluate(Point{FrameGrid::seconds(t), {}, scene.reads}, std::span<double>(values));
    const auto held = impl.timed_cuts(p, t, values, p.last->latest().exponent);
    if (!held) continue;
    ++out;
    // Every vertex is where its cuts say, and the curve's own point there (a sine may differ by an ulp of its own, expr_line.h).
    const EvaluatedPath& path = *scene.nodes[node].geometry.path;
    EXPECT_EQ(path.verbs.size(), held->cuts->t.size()) << f;
    const auto [x, y] = curve_at(p, values, held->cuts->t.back());
    EXPECT_DOUBLE_EQ(path.points[path.points.size() - 2], x) << f;
    EXPECT_DOUBLE_EQ(path.points.back(), y) << f;
  }
  return out;
}

TEST(CurveReuse, TheStrokesOfAFormulaOfTheTimeAloneSampleItOnce) {
  Package s;
  Spans span{s, {}};
  span.finish(30);
  const E t = s.b.param(0), y = sin(3 * t + 2 * s.b.time());
  const auto line = s.curve(0, again(s, t), again(s, y), -1, 1), glow = s.curve(0, again(s, t), again(s, y), -1, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_EQ(impl_of(*e).timed_curves.size(), 1u);
  for (std::int64_t f = 0; f < 30; ++f) {
    const std::uint64_t before = curve_samplings();
    const EvaluatedScene scene = e->evaluate(e->grid().frame_start(f));
    EXPECT_EQ(curve_samplings() - before, 1u) << f;
    EXPECT_EQ(scene.nodes[line].geometry.path, scene.nodes[glow].geometry.path) << f;
  }
  EXPECT_GT(in_runs(*built, glow, 0, 30), 24);
}

TEST(CurveReuse, ACurveThatMovesIsCutOnceForEightFrames) {
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s), up = s.group();
  s.base(r, P::Value, constant({0.25, 0}));
  s.tween(r, P::Value, span(5, 27), from_current(), constant({1, 0}));
  s.tween(up, P::Translation, span(0, 48), constant({0, 0, 0}), constant({3, 1, 0}));
  span.finish(48);
  const E t = s.b.param(0);
  const auto by_time = s.curve(0, t, sin(3 * t + 2 * s.b.time()), -3, 3);
  const auto by_tracker = s.curve(0, t, sin(3 * t + 2 * read(s, r, C::Property, 0, P::Value)), -3, 3);
  const auto by_place = s.curve(0, t, sin(3 * t + read(s, up, C::World, 12)), -3, 3);
  const auto pole = s.curve(0, t, tan(t + s.b.time()), -3, 3);
  auto built = build(s);
  ASSERT_TRUE(built);
  for (const auto n : {by_time, by_place}) {
    EXPECT_EQ(in_runs(*built, n, 0, 1), 0);  // where it may have stood before
    EXPECT_EQ(in_runs(*built, n, 1, 48), 47);
  }
  EXPECT_EQ(in_runs(*built, by_tracker, 0, 6), 0);  // it stands
  EXPECT_EQ(in_runs(*built, by_tracker, 6, 32), 26);
  EXPECT_EQ(in_runs(*built, by_tracker, 32, 48), 0);
  EXPECT_EQ(in_runs(*built, pole, 0, 48), 0);
  for (const auto n : {by_time, by_tracker, by_place, pole}) reuse_by_frame(*built, n, 48);
}

TEST(CurveReuse, ACurveInALayerIsCutForRunsOfTheLayersTime) {
  // At 64 frames a second, in the scene and in a layer that is late by sixteen: of the time, of a tracker outside, of one
  // in the layer. And one that reads a tracker in a layer further in, whose clips run in a time of its own.
  Package s(64);
  Spans span{s, {}};
  const auto late = [&](std::uint32_t parent, const E& seconds) {
    const auto g = s.group(parent);
    s.pkg->composition->nodes[g]->own_time = std::make_unique<S::ExprRefT>();
    s.pkg->composition->nodes[g]->own_time->outputs = {seconds.id};
    return g;
  };
  const auto layer = late(0, s.b.time() - 0.25), inner = late(layer, s.b.time() * 2.0);
  const auto outside = tracker(s), inside = tracker(s, layer), further = tracker(s, inner);
  for (const auto r : {outside, inside, further}) {
    s.base(r, P::Value, constant({0.25, 0}));
    s.tween(r, P::Value, span(5, 27), from_current(), constant({1, 0}));
  }
  span.finish(64);
  const E t = s.b.param(0);
  const auto curve = [&](std::uint32_t parent, const E& by) { return s.curve(parent, t, sin(3 * t + 2 * by), -3, 3); };
  const auto value = [&](std::uint32_t r) { return read(s, r, C::Property, 0, P::Value); };
  const std::array here{curve(0, s.b.time()), curve(0, value(outside))}, there{curve(layer, s.b.time()), curve(layer, value(outside))};
  const auto of_its_own = curve(layer, value(inside)), of_the_inner = curve(layer, value(further));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  for (std::int64_t f = 16; f < 64; ++f) {
    const auto now = e->evaluate(e->grid().frame_start(f)), then = e->evaluate(e->grid().frame_start(f - 16));
    const auto same = [&](std::uint32_t a, std::uint32_t b) {
      EXPECT_EQ(now.nodes[a].geometry.path->verbs, then.nodes[b].geometry.path->verbs) << f;
      EXPECT_EQ(now.nodes[a].geometry.path->points, then.nodes[b].geometry.path->points) << f;
    };
    for (std::size_t k = 0; k < here.size(); ++k) same(there[k], here[k]);
    same(of_its_own, here[1]);
  }
  // In how many runs the first 32 frames of a curve's own time are cut.
  const auto runs = [&](std::uint32_t n) {
    const SceneEvaluator::Impl& impl = impl_of(*e);
    const NodePrep& p = impl.nodes[n];
    std::set<std::array<std::int64_t, 2>> out;
    for (std::int64_t f = 0; f < 32; ++f) {
      const EvaluatedScene scene = impl.evaluate(e->grid().frame_start(f), {}, impl.domain_of[n]);
      std::vector<double> values(p.curve_split->instant.output_count());
      p.curve_split->instant.evaluate(Point{FrameGrid::seconds(scene.time), {}, scene.reads}, std::span<double>(values));
      if (impl.timed_cuts(p, scene.time, values, p.last->latest().exponent)) out.insert(*impl.run_about(*p.timed_curve, f));
    }
    return out.size();
  };
  for (const std::uint32_t n : {there[0], there[1], of_its_own}) EXPECT_EQ(runs(n), 4u);
  EXPECT_EQ(runs(of_the_inner), 0u);
}

TEST(CurveReuse, ARestHasOnePathWhereverItBeginsAndEnds) {
  // The curve stands over frames [a, b), about every eighth frame, and moves before and after.
  for (std::int64_t a = 6; a <= 17; ++a)
    for (std::int64_t b = a + 2; b <= 26; b += 3) {
      Package s;
      Spans span{s, {}};
      const auto r = tracker(s);
      s.base(r, P::Value, constant({0, 0}));
      s.tween(r, P::Value, span(0, a), from_current(), constant({0.5, 0}));
      s.tween(r, P::Value, span(b, 30 - b), from_current(), constant({1, 0}));
      span.finish(30);
      const E t = s.b.param(0), v = read(s, r, C::Property, 0, P::Value);
      const auto wave = s.curve(0, t, sin(3 * t + 2 * v), -3, 3);
      // Also one that the time drives, held by a comparison that isn't on a frame.
      const E now = s.b.time(), from = s.b.constant(FrameGrid::seconds(a * s.frame - s.frame / 3)),
              to = s.b.constant(FrameGrid::seconds(b * s.frame + s.frame / 3));
      const E timed = min(now, from) + max(now - to, s.b.constant(0));
      const auto clocked = s.curve(0, t, sin(3 * t + 4 * timed), -3, 3);
      auto built = build(s);
      ASSERT_TRUE(built);
      const auto tracked = reuse_by_frame(*built, wave, 30), told = reuse_by_frame(*built, clocked, 30);
      expect_reuse(tracked, a + 1, b + 1, true, "at rest");
      expect_reuse(told, a + 1, b + 1, true, "held by the time");
      expect_reuse(tracked, b + 1, 30, false, "on its way");
    }
}

/// Two trackers that move a curve in turn, after a lead. `more` adds clips that give it nothing while the second runs, over
/// [lead + 20, lead + 40), and `released` one that has gone 13 frames after that starts.
struct Passage {
  std::unique_ptr<Built> built;
  std::uint32_t wave = 0;
  Passage(std::int64_t lead, bool more = false, bool released = false) {
    Package s;
    Spans span{s, {}};
    const auto a = tracker(s), b = tracker(s), c = tracker(s);
    s.base(a, P::Value, constant({0.25, 0}));
    s.base(b, P::Value, constant({0.5, 0}));
    s.base(c, P::Value, constant({0, 0}));
    const E t = s.b.param(0), va = read(s, a, C::Property, 0, P::Value), vb = read(s, b, C::Property, 0, P::Value),
            vc = read(s, c, C::Property, 0, P::Value);
    s.tween(a, P::Value, span(lead, 20), from_current(), constant({1, 0}));
    s.tween(b, P::Value, span(lead + 20, 20), from_current(), constant({2, 0}));
    if (more) {
      s.tween(a, P::Value, span(lead + 40, 13), from_current(), constant({3, 0}));
      s.tween(c, P::Value, span(lead + 3, 7), constant({0, 0}), constant({1, 0}));  // moves what only the next one reads
      s.tween(b, P::Value, span(lead + 45, 9), from_current(), expr({vc.id, s.b.constant(0).id}));
      s.tween(c, P::Value, span(lead + 23, 11), constant({0, 0}), constant({1, 0}));
    }
    if (released) {
      s.tween(a, P::Value, span(lead + 20, 13), constant({0, 0}), constant({3, 0}));
      s.track(a, P::Value).clips.back()->release = true;
    }
    wave = s.curve(0, t, sin(3 * t + 2 * va) * vb, -3, 3);
    span.finish(lead + 60);
    built = build(s);
  }
};
void expect_same_path(const EvaluatedPath& x, const EvaluatedPath& y, const std::string& what) {
  EXPECT_EQ(x.verbs, y.verbs) << what;
  EXPECT_EQ(x.points, y.points) << what;
}

TEST(CurveReuse, WhatAChoiceLeavesOutSaysNothingOfACurveAtRest) {
  Package s;
  const E t = s.b.param(0), now = s.b.time();
  const E first = s.b.op(ExprOp::Lt, now, s.b.constant(0.5));
  const auto wave = s.curve(0, t, s.b.op(ExprOp::Select, first, abs(sin(5 * t)), abs(sin(5 * t)) * (now + 1)), -2, 2);
  s.t().root = s.frames(40);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  const std::int64_t moves = e->grid().frame_at(kFlicksPerSecond / 2);
  for (std::int64_t f = 1; f < moves; ++f) expect_same_path(*path_at(*e, wave, 0), *path_at(*e, wave, f), "frame " + std::to_string(f));
  EXPECT_GT(in_runs(*built, wave, moves, 40), 5);
}

TEST(CurveReuse, WhatAChoiceLeavesOutNeedHaveNoValue) {
  Package s;
  const E t = s.b.param(0), now = s.b.time(), half = s.b.constant(0.5);
  const auto wave = s.curve(0, t, s.b.op(ExprOp::Select, s.b.op(ExprOp::Lt, now, half), sin(3 * t + now), t * sqrt(now - half)), -2, 2);
  s.t().root = s.frames(40);
  const auto built = build(s);
  ASSERT_TRUE(built);
  EXPECT_GT(in_runs(*built, wave, 0, 30), 20);
}

TEST(CurveReuse, WhatTheClockSetsGoingIsCutAsItWasAfterALongerLead) {
  // Four waves that start with a clamp of the scene's time and stop with another, at sizes of which one or another has cuts
  // that turn on where its runs begin. At 64 frames a second every instant is a binary fraction of one, so a later start
  // gives the same values.
  const auto shot = [](std::int64_t lead) {
    Package s(64);
    const E t = s.b.param(0), now = min(max(s.b.time() - lead / 64.0, s.b.constant(0)), s.b.constant(45 / 64.0));
    E sum = sin(2 * t);
    for (int k = 1; k < 4; ++k) sum = sum + sin((k + 1) * 2.0 * t + 2.0 * k * now) * std::pow(0.5, k);
    std::vector<std::uint32_t> waves;
    for (const double size : {1.0, 2.0, 3.0}) waves.push_back(s.curve(0, size * t, size * sum, -3, 3));
    s.t().root = s.frames(lead + 60);
    return std::pair{build(s), waves};
  };
  const auto [first, waves] = shot(10);
  ASSERT_TRUE(first);
  for (const std::uint32_t wave : waves) {
    EXPECT_GT(in_runs(*first, wave, 10, 55), 40);
    EXPECT_EQ(in_runs(*first, wave, 0, 11) + in_runs(*first, wave, 55, 70), 0);
  }
  const auto as_it_was = evaluator(*first);
  for (const std::int64_t more : {1, 3, 6, 8, 30}) {
    const auto [longer, same] = shot(10 + more);
    ASSERT_TRUE(longer);
    const auto now = evaluator(*longer);
    for (std::int64_t f = 0; f < 60; ++f)
      for (std::size_t k = 0; k < waves.size(); ++k)
        expect_same_path(*path_at(*as_it_was, waves[k], 10 + f), *path_at(*now, same[k], 10 + more + f),
                         "frame " + std::to_string(f) + ", " + std::to_string(more) + " later");
  }
}

TEST(CurveReuse, WhatComesBeforeAMoveMayGrowAndItsFramesStayAsTheyWere) {
  const Passage first(10);
  ASSERT_TRUE(first.built);
  const auto as_it_was = evaluator(*first.built);
  EXPECT_GT(in_runs(*first.built, first.wave, 10, 50), 36);
  for (const std::int64_t more : {1, 3, 6, 8, 30}) {
    const Passage longer(10 + more);
    ASSERT_TRUE(longer.built);
    const auto now = evaluator(*longer.built);
    for (std::int64_t f = 0; f < 60; ++f)
      expect_same_path(*path_at(*as_it_was, first.wave, 10 + f), *path_at(*now, longer.wave, 10 + more + f),
                       "frame " + std::to_string(f) + ", " + std::to_string(more) + " later");
  }
}

TEST(CurveReuse, ClipsThatAreNotInForceChangeNothing) {
  // As in the package of one frame compiled alone, which has none of them.
  const Passage plain(10);
  ASSERT_TRUE(plain.built);
  const auto e = evaluator(*plain.built);
  for (const auto& [more, released] : {std::pair{true, false}, {false, true}, {true, true}}) {
    const Passage other(10, more, released);
    ASSERT_TRUE(other.built);
    const auto now = evaluator(*other.built);
    for (std::int64_t f = released ? 43 : 30; f < 50; ++f)
      expect_same_path(*path_at(*e, plain.wave, f), *path_at(*now, other.wave, f), "frame " + std::to_string(f) + (more ? " more" : "") + (released ? " released" : ""));
  }
}

TEST(CurveReuse, AClipThatTakesTheBoxOfACurveItMovesIsNoCycle) {
  // The curve reads the tracker, whose second clip takes the curve's box at its start: an instant before the clip's start asks for
  // what the curve reads some frames on, where that clip gives it, and it the curve at its start.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0.25, 0}));
  s.tween(r, P::Value, span(0, 10), from_current(), constant({0.75, 0}));
  const E t = s.b.param(0);
  const auto wave = s.curve(0, t, t * 2 * read(s, r, C::Property, 0, P::Value), 0, 1);
  const E top = read(s, wave, C::PointsBox, 4);
  s.pkg->composition->reads.back()->captured = true;
  S::ProgressClipT clip;
  clip.value = std::make_unique<S::ExprRefT>();
  clip.value->outputs = {(top + s.b.param(0)).id, s.b.constant(0).id};
  S::ClipContentUnion u;
  u.Set(std::move(clip));
  s.clip(r, P::Value, span(10, 12), std::move(u));
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  reuse_by_frame(*built, wave, 30);
  std::vector<std::thread> threads;
  const auto e = evaluator(*built);
  for (int k = 0; k < 4; ++k)
    threads.emplace_back([&, k] {
      for (std::int64_t f = 0; f < 30; ++f) path_at(*e, wave, (f * 7 + k * 5) % 30);
    });
  for (std::thread& x : threads) x.join();
}

TEST(CurveReuse, ACurveWhoseParameterMeetsTheTimeIsSampledAtEveryInstant) {
  // A wave that travels: another curve at every instant.
  Package s;
  Spans span{s, {}};
  span.finish(10);
  const E t = s.b.param(0);
  const auto wave = s.curve(0, t, sin(t * 6.0 - s.b.time()), 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_reuse(reuse_by_frame(*built, wave, 10), 1, 10, false, "travels");
}

TEST(CurveReuse, ACurveWithATimeLeafIsReusedWhileWhatItMakesOfTheTimeHolds) {
  // A curve reading a still tracker and time, which adds nothing to its value (time
  // x 0, and which half of the ten frames it is): what it makes of the instant is the same numbers
  // at every frame but the middle one, so it is sampled twice.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  span.finish(10);
  const E t = s.b.param(0);
  const E k = read(s, r, C::Property, 0, P::Value);
  const E half = select(lt(s.b.time(), s.b.constant(FrameGrid::seconds(5 * s.frame))), s.b.constant(1), s.b.constant(2));
  const auto plot = s.curve(0, t * k * 2.0, sin(t * k * 6.0) * half + s.b.time() * 0.0, 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto reused = reuse_by_frame(*built, plot, 10);
  expect_reuse(reused, 1, 5, true, "time leaf");
  expect_reuse(reused, 5, 6, false, "time leaf");
  expect_reuse(reused, 6, 10, true, "time leaf");
}

TEST(CurveReuse, WhatFollowsTheSamplingRunsAtEveryUse) {
  // A curve far wider than the view (x over [-4096, 4096], beyond any box about it)
  // under a parent that moves between frames, its read still: the tolerance exponent
  // stays, so the sampling is reused, and the node's world bounds, and any cut to
  // the view through its world transform, are the moved instant's: every frame
  // equals a fresh evaluator's, path and bounds.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  const auto parent = s.group();
  s.tween(parent, P::Translation, span(2, 6), constant({0, 0, 0}), constant({2048, 3, 0}));
  span.finish(12);
  const E t = s.b.param(0);
  const E k = read(s, r, C::Property, 0, P::Value);
  const auto plot = s.curve(parent, t * k * 4096.0, sin(t * 3.0) * k, -1, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const EvaluatedScene got = e->evaluate(e->grid().frame_start(f));
    auto fresh = evaluator(*built);
    const EvaluatedScene want = fresh->evaluate(fresh->grid().frame_start(f));
    const EvaluatedNode &g = got.nodes[plot], &w = want.nodes[plot];
    EXPECT_EQ(g.geometry.path->points, w.geometry.path->points) << f;
    EXPECT_EQ(g.geometry.path->verbs, w.geometry.path->verbs) << f;
    for (int j = 0; j < 3; ++j) {
      EXPECT_EQ(g.bounds.min[j], w.bounds.min[j]) << f;
      EXPECT_EQ(g.bounds.max[j], w.bounds.max[j]) << f;
    }
    EXPECT_EQ(snapshot_of(*e, f), snapshot_of(*fresh, f)) << f;
  }
  EXPECT_NE(e->evaluate(e->grid().frame_start(1)).nodes[plot].bounds.min[0],
            e->evaluate(e->grid().frame_start(8)).nodes[plot].bounds.min[0])
      << "the parent does move";
}

TEST(CurveReuse, ATrimOfAReusedCurveRunsAtEveryUse) {
  // The slot holds the sampling before anything else: TrimEnd tweens from 0.25 to 1
  // over frames [2, 10) while the read and the exponent hold, so every frame reuses
  // the sampling and trims it anew. A slot that kept a trimmed path would trim it
  // again: every frame's path must change with the trim and equal a fresh
  // evaluator's.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  span.finish(14);
  const auto plot = revealed(s, 0, read(s, r, C::Property, 0, P::Value));
  s.tween(plot, P::TrimEnd, span(2, 8), constant({0.25}), constant({1}));
  auto built = build(s);
  ASSERT_TRUE(built);
  // Two walks: from frame 0, where the slot is first filled untrimmed (TrimEnd 1),
  // and from frame 2, where it is first filled while TrimEnd is 0.25: a slot that
  // kept the trimmed path would show it trimmed twice from frame 3.
  for (std::int64_t from : {0, 2}) {
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    std::vector<double> previous;
    for (std::int64_t f = from; f < 14; ++f) {
      const auto got = path_at(*e, plot, f);
      auto fresh = evaluator(*built);
      const auto want = path_at(*fresh, plot, f);
      ASSERT_TRUE(got && want) << "from " << from << " frame " << f;
      EXPECT_EQ(got->points, want->points) << "from " << from << " frame " << f;
      EXPECT_EQ(got->verbs, want->verbs) << "from " << from << " frame " << f;
      if (f >= 3 && f <= 10) EXPECT_NE(got->points, previous) << "the trim moves at frame " << f;
      previous = got->points;
    }
  }
}

TEST(CurveReuse, ABoxReadResamplesWhileTheBoxChangesAndReusesOnceHeld) {
  // The curve's reach is the square's right edge (its points box's max x), which
  // a scale tween moves from 0.25 to 1 over frames [5, 15).
  Package s;
  Spans span{s, {}};
  const auto square = s.path(0, unit_square());
  s.base(square, P::Scale, constant({0.25, 0.25, 1}));
  s.tween(square, P::Scale, span(5, 10), from_current(), constant({1, 1, 1}));
  span.finish(30);
  const auto plot = revealed(s, 0, read(s, square, C::PointsBox, 3));
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto reused = reuse_by_frame(*built, plot, 30);
  expect_reuse(reused, 1, 6, true, "before the tween");
  expect_reuse(reused, 6, 16, false, "during the tween");
  expect_reuse(reused, 16, 30, true, "held");
}

TEST(CurveReuse, ANewToleranceExponentResamples) {
  // The read holds still; the curve's parent steps from scale 1 to 4 at frame 10 and
  // back to 1 at frame 20: the frame tolerance in local units, and so its exponent,
  // changes at each step. The finer sampling is not the coarser one: reusing across
  // the step would show a coarser curve than the frame asks for.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  const auto parent = s.group();
  s.tween(parent, P::Scale, span(10, 0), constant({1, 1, 1}), constant({4, 4, 1}));
  s.tween(parent, P::Scale, span(20, 0), constant({4, 4, 1}), constant({1, 1, 1}));
  span.finish(30);
  const E t = s.b.param(0);
  const E k = read(s, r, C::Property, 0, P::Value);
  const auto plot = s.curve(parent, t * k, sin(t * k * 40.0) * 0.5, 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto reused = reuse_by_frame(*built, plot, 30);
  expect_reuse(reused, 1, 10, true, "scale 1");
  expect_reuse(reused, 10, 11, false, "the step to 4");
  expect_reuse(reused, 11, 20, true, "scale 4");
  expect_reuse(reused, 20, 21, false, "the step back to 1");  // one slot: sampled again
  expect_reuse(reused, 21, 30, true, "scale 1 again");
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  EXPECT_NE(path_at(*e, plot, 9)->points, path_at(*e, plot, 10)->points) << "the exponent does change";
  // One entry per node: frame 20 (scale 1 again) does not get frame 9's sampling
  // back after frame 10's replaced it; it samples the same points again. Frame 9's
  // path is held, so the new one cannot reuse its address.
  auto one = evaluator(*built);
  ASSERT_TRUE(one);
  const auto nine = path_at(*one, plot, 9);
  (void)path_at(*one, plot, 10);
  const auto twenty = path_at(*one, plot, 20);
  EXPECT_NE(twenty.get(), nine.get());
  EXPECT_EQ(twenty->points, nine->points);
}

/// A tracker revealing a plot over [5, 25), a box read of a scaling square, and a
/// scale step on the plot's parent; a constant curve beside them.
struct Mixed {
  Package s;
  std::uint32_t plot = 0, boxed = 0, still = 0;
  Mixed() {
    Spans span{s, {}};
    const auto r = tracker(s);
    s.base(r, P::Value, constant({0, 0}));
    s.tween(r, P::Value, span(5, 20), from_current(), constant({1, 0}));
    const auto square = s.path(0, unit_square());
    s.base(square, P::Scale, constant({0.5, 0.5, 1}));
    s.tween(square, P::Scale, span(10, 10), from_current(), constant({1, 1, 1}));
    const auto parent = s.group();
    s.tween(parent, P::Scale, span(30, 0), constant({1, 1, 1}), constant({3, 3, 1}));
    span.finish(40);
    plot = revealed(s, parent, read(s, r, C::Property, 0, P::Value));
    boxed = revealed(s, 0, read(s, square, C::PointsBox, 3));
    const E t = s.b.param(0);
    still = s.curve(0, t, sin(t * 5.0), 0, 2);
  }
};

TEST(CurveReuse, FramesAreTheSameBytesForwardsBackwardsAndFromTheMiddle) {
  // Every frame's snapshot, at 1 and 2 shutter steps, on a fresh evaluator per
  // frame (an empty slot), then forwards, backwards and from the middle round to it
  // on one evaluator each (a slot another instant filled first).
  Mixed m;
  auto built = build(m.s);
  ASSERT_TRUE(built);
  auto first = evaluator(*built);
  ASSERT_TRUE(first);
  const std::int64_t frames = first->duration() + 2;
  for (std::uint32_t steps : {1u, 2u}) {
    std::vector<std::vector<std::uint8_t>> want;
    for (std::int64_t f = 0; f < frames; ++f) {
      auto fresh = evaluator(*built);
      want.push_back(snapshot_of(*fresh, f, steps));
    }
    std::vector<std::int64_t> forwards(static_cast<std::size_t>(frames));
    for (std::int64_t f = 0; f < frames; ++f) forwards[std::size_t(f)] = f;
    std::vector<std::int64_t> backwards(forwards.rbegin(), forwards.rend());
    std::vector<std::int64_t> middle = forwards;
    std::rotate(middle.begin(), middle.begin() + frames / 2, middle.end());
    for (const auto& [name, order] : {std::pair{"forwards", forwards}, std::pair{"backwards", backwards},
                                      std::pair{"from the middle", middle}}) {
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      for (std::int64_t f : order)
        EXPECT_EQ(snapshot_of(*e, f, steps), want[std::size_t(f)]) << name << " frame " << f << " steps " << steps;
    }
  }
}

TEST(CurveReuse, ConstantAndVaryingCurvesFromSeveralThreadsAtOnce) {
  // Four threads on one evaluator, interleaved from the end down, then each walking
  // every frame from its own start: the constant curve's samplings and the varying
  // curves' slots are taken and replaced at once. Threads at different instants may
  // replace each other's slot (one slot per curve, no more: that costs sampling time
  // only); every frame is still its serial bytes.
  Mixed m;
  auto built = build(m.s);
  ASSERT_TRUE(built);
  auto serial = evaluator(*built);
  ASSERT_TRUE(serial);
  const std::int64_t frames = serial->duration();
  std::vector<std::vector<std::uint8_t>> want;
  for (std::int64_t f = 0; f < frames; ++f) want.push_back(snapshot_of(*serial, f, 2));
  auto shared = evaluator(*built);
  ASSERT_TRUE(shared);
  constexpr int kThreads = 4;
  // Each call is checked as it returns (an absent snapshot is a mismatch), and the
  // calls and mismatches are asserted after the join: no EXPECT off the main thread.
  std::vector<std::int64_t> calls(kThreads, 0);
  std::vector<std::vector<std::int64_t>> wrong(kThreads);  // the frames a call got wrong
  std::vector<std::thread> pool;
  for (int k = 0; k < kThreads; ++k)
    pool.emplace_back([&, k] {
      auto check = [&](std::int64_t f) {
        ir::Diagnostics d;
        const auto b = shared->snapshot(f, {2}, d);
        ++calls[std::size_t(k)];
        if (!b || *b != want[std::size_t(f)]) wrong[std::size_t(k)].push_back(f);
      };
      for (std::int64_t f = frames - 1 - k; f >= 0; f -= kThreads) check(f);
      for (std::int64_t i = 0; i < frames; ++i) check((i + k * frames / kThreads) % frames);
    });
  for (std::thread& t : pool) t.join();
  for (int k = 0; k < kThreads; ++k) {
    EXPECT_EQ(calls[std::size_t(k)], (frames - k + kThreads - 1) / kThreads + frames) << "thread " << k;
    EXPECT_TRUE(wrong[std::size_t(k)].empty())
        << "thread " << k << ": " << wrong[std::size_t(k)].size() << " calls wrong, the first at frame "
        << wrong[std::size_t(k)].front();
  }
}

// The per-frame cost of a plot at rest after its reveal: a tracker tweens from 0 to 1
// over frames [5, 35) and holds; the plot (2 t r, sin(k t r)) reads it, at k = 6 and
// k = 60 (the denser sampling). From frame 50, PLD_REUSE_FRAMES held frames
// (default 120) at PLD_REUSE_STEPS shutter steps (default 1) are timed as
// SceneEvaluator::snapshot calls (evaluation and the snapshot's bytes), with the
// slot off (set_curve_reuse(false): sampled at every instant, as before it) and on,
// the two alternating within each of PLD_REUSE_REPEATS repeats (default 5), one
// evaluator per mode for the whole run, each warmed in its own mode by an untimed
// snapshot of the held frame before the timed ones. Each mode's row is the median
// per-frame time over every timed call. Every timed frame's bytes are checked,
// outside the timed region, against a fresh evaluator's with the slot off. Run it
// in a release build:
//   PALLADION_SELF_CHECK=0 PLD_REUSE_FRAMES=240 PLD_REUSE_STEPS=8 PLD_REUSE_REPEATS=7 \
//     pld_eval_scene_test --gtest_also_run_disabled_tests --gtest_filter=CurveReuseCost.*
TEST(CurveReuseCost, DISABLED_PlotAtRest) {
  using Clock = std::chrono::steady_clock;
  auto env = [](const char* name, int fallback) {
    const char* v = std::getenv(name);
    return v ? std::atoi(v) : fallback;
  };
  const int frames = env("PLD_REUSE_FRAMES", 120), steps_read = env("PLD_REUSE_STEPS", 1),
            repeats = env("PLD_REUSE_REPEATS", 5);
  ASSERT_GE(frames, 1) << "PLD_REUSE_FRAMES is a positive count of held frames";
  ASSERT_GE(steps_read, 1) << "PLD_REUSE_STEPS is a positive count of shutter steps";
  ASSERT_GE(repeats, 1) << "PLD_REUSE_REPEATS is a positive count of repeats";
  const std::uint32_t steps = std::uint32_t(steps_read);
  for (double k : {6.0, 60.0}) {
    Package s;
    Spans span{s, {}};
    const auto r = tracker(s);
    s.base(r, P::Value, constant({0, 0}));
    s.tween(r, P::Value, span(5, 30), from_current(), constant({1, 0}));
    const std::int64_t first = 50, end = first + frames;
    span.finish(end + 1);
    const auto plot = revealed(s, 0, read(s, r, C::Property, 0, P::Value), k);
    auto built = build(s);
    ASSERT_TRUE(built);
    std::vector<std::vector<std::uint8_t>> want;
    {
      ReuseOff off;
      for (std::int64_t f = first; f < end; ++f) {
        auto fresh = evaluator(*built);
        ASSERT_TRUE(fresh);
        want.push_back(snapshot_of(*fresh, f, steps));
        ASSERT_FALSE(want.back().empty()) << "frame " << f;
      }
    }
    std::size_t points = 0;
    {
      auto e = evaluator(*built);
      ASSERT_TRUE(e);
      const auto path = path_at(*e, plot, first);
      ASSERT_TRUE(path && path->complete) << "k " << k;
      points = path->points.size() / 2;
    }
    std::optional<SceneEvaluator> e[2] = {evaluator(*built), evaluator(*built)};  // off, on
    ASSERT_TRUE(e[0] && e[1]);
    {
      ir::Diagnostics d;
      for (int on : {0, 1}) {
        std::optional<ReuseOff> off;
        if (!on) off.emplace();
        ASSERT_TRUE(e[on]->snapshot(first - 1, {steps}, d)) << messages(d);
      }
    }
    std::vector<double> ms[2];
    for (int rep = 0; rep < repeats; ++rep)
      for (int i = 0; i < 2; ++i) {  // off then on, on then off: alternating which runs first
        const int on = (rep + i) % 2;
        std::optional<ReuseOff> off;
        if (!on) off.emplace();
        for (std::int64_t f = first; f < end; ++f) {
          ir::Diagnostics d;
          const auto t0 = Clock::now();
          const auto got = e[on]->snapshot(f, {steps}, d);
          const auto t1 = Clock::now();
          ASSERT_TRUE(got) << messages(d);
          ASSERT_TRUE(*got == want[std::size_t(f - first)])
              << "k " << k << " reuse " << (on ? "on" : "off") << " frame " << f << " steps " << steps;
          ms[on].push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        }
      }
    for (int on : {0, 1}) {
      std::vector<double> v = ms[on];
      std::sort(v.begin(), v.end());
      const std::size_t mid = v.size() / 2;
      const double median = v.size() % 2 ? v[mid] : (v[mid - 1] + v[mid]) / 2;
      std::printf(
          "curve reuse cost: sin(%gt) reuse %s | %d held frames x %d repeats, %u steps, %zu points, self-check %s | "
          "per frame (median of %zu) %.4f ms\n",
          k, on ? "on " : "off", frames, repeats, steps, points, ir::self_check() ? "on" : "off", v.size(),
          median);
    }
  }
}

}  // namespace
}  // namespace palladion::eval::test
