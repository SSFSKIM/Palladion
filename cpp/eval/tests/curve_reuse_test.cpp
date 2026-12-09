// A ParametricCurve that varies only by what it reads keeps its latest sampling with
// the values it was sampled from (scene_impl.h NodePrep::LastSampling): an instant
// whose read values, runtime inputs and tolerance exponent are the same bits reuses
// it, any other samples again. Reuse is observed as the same EvaluatedPath; every
// sampling, reused or not, is checked against a fresh evaluator's, which has no slot
// history, so frames stay a pure function of the package and the instant.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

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

/// A plot revealed through its parameter range: (2 t r, sin(6 t r)) on t in [0, 1],
/// r a value in [0, 1] it reads.
std::uint32_t revealed(Package& s, std::uint32_t parent, E r) {
  const E t = s.b.param(0);
  return s.curve(parent, t * r * 2.0, sin(t * r * 6.0), 0, 1);
}

std::shared_ptr<const EvaluatedPath> path_at(const SceneEvaluator& e, std::uint32_t node, std::int64_t frame) {
  return e.evaluate(e.grid().frame_start(frame)).nodes[node].geometry.path;
}

/// Node `node`'s sampling at each frame on one evaluator, in order: whether each one
/// reused the frame before's (the same path), and each one checked against a fresh
/// evaluator's at that frame, point for point.
std::vector<bool> reuse_by_frame(const Built& built, std::uint32_t node, std::int64_t frames,
                                 std::span<const double> inputs = {}) {
  auto e = evaluator(built, inputs);
  EXPECT_TRUE(e);
  std::vector<bool> reused;
  std::shared_ptr<const EvaluatedPath> before;
  for (std::int64_t f = 0; f < frames; ++f) {
    const auto now = path_at(*e, node, f);
    EXPECT_TRUE(now) << f;
    if (!now) return reused;
    auto fresh = evaluator(built, inputs);
    const auto want = path_at(*fresh, node, f);
    EXPECT_EQ(now->points, want->points) << "frame " << f;
    EXPECT_EQ(now->verbs, want->verbs) << "frame " << f;
    reused.push_back(now == before);
    before = now;
  }
  return reused;
}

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

TEST(CurveReuse, ACurveWithATimeLeafTakesNoSlot) {
  // A curve reading a still tracker and time, which adds nothing to its value (time
  // x 0): its samples are the same bits at every frame, but a curve whose sampling
  // reads seconds is sampled at every instant, never reused.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  span.finish(10);
  const E t = s.b.param(0);
  const E k = read(s, r, C::Property, 0, P::Value);
  const auto plot = s.curve(0, t * k * 2.0, sin(t * k * 6.0) + s.b.time() * 0.0, 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_reuse(reuse_by_frame(*built, plot, 10), 1, 10, false, "time leaf");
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
}

TEST(CurveReuse, EachRuntimeInputSetSamplesItsOwnCurve) {
  // A curve reading a still tracker and a slider. An evaluator's runtime inputs are
  // fixed when it is created (SceneEvaluator::create), so one slot never sees them
  // change: each input set reuses its own sampling, and the two differ.
  Package s;
  Spans span{s, {}};
  const E k = s.slider("k");
  const auto r = tracker(s);
  s.base(r, P::Value, constant({1, 0}));
  span.finish(10);
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t * 2.0, sin(t * 6.0) * k * read(s, r, C::Property, 0, P::Value), 0, 1);
  auto built = build(s);
  ASSERT_TRUE(built);
  const double low[] = {0.25}, high[] = {0.75};
  expect_reuse(reuse_by_frame(*built, plot, 10, low), 1, 10, true, "low");
  expect_reuse(reuse_by_frame(*built, plot, 10, high), 1, 10, true, "high");
  auto a = evaluator(*built, low), b = evaluator(*built, high);
  ASSERT_TRUE(a && b);
  EXPECT_NE(path_at(*a, plot, 0)->points, path_at(*b, plot, 0)->points);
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
  std::vector<std::vector<std::vector<std::uint8_t>>> got(kThreads,
                                                          std::vector<std::vector<std::uint8_t>>(std::size_t(frames)));
  std::vector<std::thread> pool;
  for (int k = 0; k < kThreads; ++k)
    pool.emplace_back([&, k] {
      ir::Diagnostics d;  // no EXPECT off the main thread
      for (std::int64_t f = frames - 1 - k; f >= 0; f -= kThreads)
        if (auto b = shared->snapshot(f, 2, d)) got[std::size_t(k)][std::size_t(f)] = std::move(*b);
      for (std::int64_t i = 0; i < frames; ++i) {
        const std::int64_t f = (i + k * frames / kThreads) % frames;
        if (auto b = shared->snapshot(f, 2, d)) got[std::size_t(k)][std::size_t(f)] = std::move(*b);
      }
    });
  for (std::thread& t : pool) t.join();
  for (int k = 0; k < kThreads; ++k)
    for (std::int64_t f = 0; f < frames; ++f)
      EXPECT_EQ(got[std::size_t(k)][std::size_t(f)], want[std::size_t(f)]) << "thread " << k << " frame " << f;
}

}  // namespace
}  // namespace palladion::eval::test
