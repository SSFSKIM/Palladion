// The static path (K1.e): a frame's snapshot is the same bytes whether its static
// steps are evaluated once or at every shutter step, and whether the overlay's steps
// are compared by value or by canonical encoding (the reference path, set_static_path).
// A generated set: static steps under moving ancestors, live and captured reads (in
// the world and in a moving frame), constant expressions, ProgressClips reading
// their progress and their elapsed time, 3D content and an in-world card, layout
// poses and travels, morphs (in and out of their spans, chained, painted after their end,
// trimmed and dashed, under a moving parent and a view group, captured by a step, and
// unbaked at layout); every frame of each, at 1, 2 and 8 shutter steps.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../src/scene_impl.h"
#include "palladion/eval/property_set.h"
#include "palladion/ir/hash.h"
#include "hand_glyphs.h"
#include "scene_build.h"
#include "subset_scene.h"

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

std::uint32_t tracker(Package& s, std::uint32_t parent = 0) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  return s.add(std::move(k), parent, "Tracker");
}

/// A ProgressClip: Param 0 is progress, then the current value, then elapsed seconds.
void progress(Package& s, std::uint32_t node, P property, std::uint32_t interval, const std::vector<E>& value) {
  S::ProgressClipT pc;
  pc.value = std::make_unique<S::ExprRefT>();
  for (const E& e : value) pc.value->outputs.push_back(e.id);
  S::ClipContentUnion u;
  u.Set(std::move(pc));
  s.clip(node, property, interval, std::move(u));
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

/// Every frame of the scene and two past its end, at 1, 2 and 8 steps: the snapshot
/// and the reference are equal, byte for byte, and so are their diagnostics. Prints
/// one digest over every snapshot, so two builds can be compared on the same set.
void same_as_reference(const std::string& name, const Built& built) {
  auto e = evaluator(built);
  ASSERT_TRUE(e);
  std::vector<std::uint8_t> all;
  int moving = 0;  // frames whose overlay keeps more than one step: the set exercises both paths
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      ir::Diagnostics d, r;
      const auto got = e->snapshot(f, {steps}, d);
      set_static_path(false);
      const auto want = e->snapshot(f, {steps}, r);
      set_static_path(true);
      ASSERT_EQ(got.has_value(), want.has_value()) << name << " frame " << f << " steps " << steps << "\n"
                                                   << messages(d) << messages(r);
      EXPECT_EQ(messages(d), messages(r)) << name << " frame " << f << " steps " << steps;
      if (!got) continue;
      ASSERT_EQ(*got, *want) << name << " frame " << f << " steps " << steps;
      if (root(*got).overlay()->steps()->size() > 1) ++moving;
      const ir::Hash h = ir::blake3(*got);
      all.insert(all.end(), h.bytes.begin(), h.bytes.end());
    }
  EXPECT_GT(moving, 0) << name;
  expect_subset_as_full(name, *e);  // a worker's scene of the nodes that can vary (StepScene)
  std::printf("static-path digest %s: %s (%d frames with overlay steps)\n", name.c_str(),
              ir::blake3(all).hex().c_str(), moving);
}

TEST(PropertySet, HoldsAPropertyInAnyOfItsWords) {
  constexpr P kLast = P(64 * PropertySet::kWords - 1);  // the set has a place for it, though the schema has none yet
  const P ids[] = {P(0), P(63), P(64), kLast};
  const PropertySet set(ids);
  for (std::size_t k = 0; k <= std::size_t(kLast); ++k)
    EXPECT_EQ(set.has(P(k)), std::find(std::begin(ids), std::end(ids), P(k)) != std::end(ids)) << k;
  for (P p : ids) {
    PropertySet one;
    EXPECT_FALSE(set.any(one));
    one.add(p);
    EXPECT_TRUE(set.any(one)) << std::size_t(p);
  }
  PropertySet others;
  others.add(P(1)), others.add(P(65));  // the same places in a word as none of `ids`
  EXPECT_FALSE(set.any(others));
}

TEST(StaticPath, StaticStepsUnderMovingAncestors) {
  Package s;
  Spans span{s, {}};
  const auto mover = s.group();
  s.tween(mover, P::Translation, span(5, 20), constant({0, 0, 0}), constant({2, 1, 0}));
  s.expr_clip(mover, P::Angle, span(10, 15), {(s.b.time() * 0.5).id});
  for (int k = 0; k < 3; ++k) {
    const auto p = s.path(mover, unit_square());
    s.base(p, P::Translation, constant({double(k), 0, 0}));
    s.base(p, P::FillColor, constant({0.2, 0.4, 0.8}));
    s.base(p, P::StrokeWidth, constant({0.05}));
    s.base(p, P::StrokeOpacity, constant({1}));
  }
  const E t = s.b.param(0);
  s.curve(mover, t, sin(t * 3.0), 0, 2);  // its tolerance follows the moving world
  const auto still = s.group();
  for (int k = 0; k < 5; ++k) {
    const auto p = s.path(still, unit_square());
    s.base(p, P::Translation, constant({0, double(k) * 0.5, 0}));
  }
  const auto fading = s.path(still, unit_square());
  s.tween(fading, P::Opacity, span(8, 12), constant({1}), constant({0.25}));
  const auto raised = s.path(still, unit_square());
  s.tween(raised, P::ZIndex, span(15, 0), constant({0}), constant({3}));  // a step
  const auto ranked = s.path(still, unit_square());
  s.tween(ranked, P::PaintRank, span(18, 0), constant({0}), constant({2}));  // a step
  const auto hidden = s.path(still, unit_square());
  s.tween(hidden, P::Visible, span(20, 0), constant({1}), constant({0}));
  const auto sprung = s.path(still, unit_square());
  s.spring(sprung, P::Scale, span(3, 30), constant({2, 2, 1}), 120, 8);
  const auto shifted = s.path(still, unit_square());
  s.tween(shifted, P::Translation, span(12, 6), constant({0, 0, 0}), constant({0.5, 0, 0}), S::ClipMode::Additive);
  span.finish(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("moving-ancestors", *built);
}

TEST(StaticPath, APaintRankChangesOnlyTheFramesItChangesWithin) {
  // Siblings whose only change is their PaintRank: `stepped` steps from 0 to 2 at frame 10,
  // `tweened` goes from 0 to 3 over frames 20 to 24, past `still`'s rank of 1 inside a frame.
  // A step lands on its frame's opening, so it holds through that frame's shutter as through
  // every other frame's: no frame reruns it, and frame 10 paints the new order at each of its
  // steps. The tween's rank changes within frames 20 to 23, which rerun it; frames 19 and 24,
  // on either side, hold. Every frame is the reference's, byte for byte.
  Package s;
  Spans span{s, {}};
  // Placed apart: steps that differ only in the order of identical draws compare equal (the
  // entity is no field of the comparison), and would be held as one.
  const auto placed = [&](double x) {
    const auto n = s.path(0, unit_square());
    s.base(n, P::Translation, constant({x, 0, 0}));
    return n;
  };
  const auto stepped = placed(0);
  s.tween(stepped, P::PaintRank, span(10, 0), constant({0}), constant({2}));
  const auto still = placed(0.5);
  s.base(still, P::PaintRank, constant({1}));
  const auto tweened = placed(1);
  s.tween(tweened, P::PaintRank, span(20, 4), constant({0}), constant({3}));
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("paint-rank", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const auto step_of = [&](std::uint32_t n) {
    for (std::uint32_t k = 0; k < impl.order.size(); ++k)
      if (impl.order[k].node == n && impl.order[k].kind == EvalStep::Kind::Property &&
          impl.order[k].property == P::PaintRank)
        return k;
    ADD_FAILURE() << "no PaintRank step for node " << n;
    return std::uint32_t(-1);
  };
  const std::uint32_t step = step_of(stepped), tween = step_of(tweened);
  for (std::int64_t f = 0; f < 30; ++f) {
    const auto times = e->step_times(f, {8});
    const auto rerun = impl.varying_steps(times.front(), times.back());
    EXPECT_FALSE(std::count(rerun.begin(), rerun.end(), step)) << "frame " << f;
    EXPECT_EQ(bool(std::count(rerun.begin(), rerun.end(), tween)), f >= 20 && f < 24) << "frame " << f;
  }
  // Frame 9 paints `stepped` first, frame 10 last, at every step of its shutter.
  const auto order = [&](std::int64_t f, std::uint32_t k) {
    const auto bytes = snapshot_of(*e, f, 8);
    const auto* steps = root(bytes).overlay()->steps();
    const auto* draws = steps->Get(std::min<std::uint32_t>(k, steps->size() - 1))->draws();
    std::vector<std::uint32_t> out;
    for (const auto* d : *draws) out.push_back(d->entity());
    return out;
  };
  for (std::uint32_t k = 0; k < 8; ++k) {
    EXPECT_EQ(order(9, k).front(), stepped + 1) << k;
    EXPECT_EQ(order(10, k).back(), stepped + 1) << k;
  }
  // Frame 10 is held (one overlay step for its shutter); frame 21 is not.
  EXPECT_EQ(root(snapshot_of(*e, 10, 8)).overlay()->steps()->size(), 1u);
  EXPECT_GT(root(snapshot_of(*e, 21, 8)).overlay()->steps()->size(), 1u);
  // Inside frame 21 the tween's rank passes 1: its first step paints `tweened` before
  // `still`, its last after.
  EXPECT_EQ(order(21, 0), (std::vector<std::uint32_t>{tweened + 1, still + 1, stepped + 1}));
  EXPECT_EQ(order(21, 7), (std::vector<std::uint32_t>{still + 1, tweened + 1, stepped + 1}));
}

TEST(StaticPath, AnAncestorsVaryingStrokeScaleMovesAStillStroke) {
  // The camera content's zoom (C3 AD4): a group's stroke scale tweens and springs
  // while the strokes under it hold every value of their own; a stroke scale of
  // their own, still, and an opacity tween beside them.
  Package s;
  Spans span{s, {}};
  const auto zoom = s.group();
  s.tween(zoom, P::StrokeScale, span(4, 20), constant({1}), constant({3}));
  s.spring(zoom, P::StrokeScale, span(26, 10), constant({0.5}), 120, 8);
  const auto inner = s.group(zoom);
  s.base(inner, P::StrokeScale, constant({0.7}));
  for (int k = 0; k < 3; ++k) {
    const auto p = s.path(inner, unit_square());
    s.base(p, P::Translation, constant({double(k), 0, 0}));
    s.base(p, P::StrokeWidth, constant({0.05}));
  }
  const auto fading = s.path(zoom, unit_square());
  s.tween(fading, P::Opacity, span(10, 6), constant({1}), constant({0.25}));
  s.path(0, unit_square());  // beside the zoom: never moves
  span.finish(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("stroke-scale", *built);
  // The strokes follow the scale within a frame: its steps differ in width alone.
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const auto bytes = snapshot_of(*e, 10, 8);
  const auto* steps = root(bytes).overlay()->steps();
  ASSERT_EQ(steps->size(), 8u);
  const float first = steps->Get(0)->draws()->Get(0)->stroke()->width();
  const float last = steps->Get(7)->draws()->Get(0)->stroke()->width();
  EXPECT_LT(first, last);
  EXPECT_GT(first, float(0.05 * 0.7));
}

TEST(StaticPath, LiveReadsOfMovingAndStillNodes) {
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({0, 0}));
  s.tween(t, P::Value, span(5, 20), from_current(), constant({3, 0}));
  const auto still = tracker(s);
  s.base(still, P::Value, expr({(s.b.constant(0.5) * 2.0).id, s.b.constant(0).id}));
  const auto follower = s.path(0, unit_square());  // reads the moving tracker
  s.base(follower, P::Translation,
         expr({(read(s, t, C::Property, 0, P::Value) * 0.5).id, s.b.constant(1).id, s.b.constant(0).id}));
  const auto calm = s.path(0, unit_square());  // reads the still one
  s.base(calm, P::Translation,
         expr({read(s, still, C::Property, 0, P::Value).id, s.b.constant(-1).id, s.b.constant(0).id}));
  const auto parent = s.group();
  s.tween(parent, P::Translation, span(10, 10), constant({0, 0, 0}), constant({0, 2, 0}));
  const auto child = s.path(parent, unit_square());
  const auto watcher = s.path(0, unit_square());  // a world read under a moving ancestor
  s.base(watcher, P::Translation,
         expr({read(s, child, C::World, 13).id, s.b.constant(2).id, s.b.constant(0).id}));
  const auto boxed = s.group();
  for (int k = 0; k < 3; ++k) {
    const auto p = s.path(boxed, unit_square());
    s.base(p, P::Translation, constant({double(k), 0, 0}));
  }
  const auto sizer = s.path(0, unit_square());  // a box read of a still subtree
  s.base(sizer, P::Scale, expr({read(s, boxed, C::PointsBox, 3).id, s.b.constant(1).id, s.b.constant(1).id}));
  const auto dimmer = s.path(0, unit_square());  // reads the follower's world x
  s.base(dimmer, P::Opacity, expr({(read(s, follower, C::World, 12) * 0.1 + 0.5).id}));
  span.finish(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("live-reads", *built);
}

TEST(StaticPath, ARevealedPlotReusesItsSamplingOnceHeld) {
  // A plot revealed through its parameter range by a tracker, then at rest: its
  // geometry step varies while the tracker moves and reuses its sampling (by the
  // values it read, scene_impl.h LastSampling) once it holds; under a parent that
  // steps its scale, a new tolerance exponent.
  Package s;
  Spans span{s, {}};
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0, 0}));
  s.tween(r, P::Value, span(5, 15), from_current(), constant({1, 0}));
  const auto parent = s.group();
  s.tween(parent, P::Scale, span(28, 0), constant({1, 1, 1}), constant({3, 3, 1}));
  const E t = s.b.param(0);
  const E reach = read(s, r, C::Property, 0, P::Value);
  s.curve(parent, t * reach * 2.0, sin(t * reach * 6.0), 0, 1);
  span.finish(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("revealed-plot", *built);
}

TEST(StaticPath, CapturedReadsAndProgressClips) {
  Package s;
  Spans span{s, {}};
  const auto y = tracker(s);
  s.base(y, P::Value, constant({0, 0}));
  s.tween(y, P::Value, span(0, 30), constant({0, 0}), constant({4, 0}));
  // Constant over its span: its current value and a capture of the moving tracker.
  const auto fixed = s.path(0, unit_square());
  const E cap = read(s, y, C::Property, 0, P::Value, true);
  progress(s, fixed, P::Translation, span(10, 15),
           {s.b.param(1) + cap * 0.5, s.b.param(2), s.b.param(3)});
  // Its progress.
  const auto led = s.path(0, unit_square());
  progress(s, led, P::Translation, span(5, 20), {s.b.param(1) + s.b.param(0), s.b.param(2), s.b.param(3)});
  // Its elapsed seconds (Param 4 on three components).
  const auto timed = s.path(0, unit_square());
  progress(s, timed, P::Translation, span(5, 20), {s.b.param(1), s.b.param(2) + s.b.param(4), s.b.param(3)});
  // A live read of the moving tracker.
  const auto live = s.path(0, unit_square());
  progress(s, live, P::Opacity, span(8, 12), {min(s.b.param(1), read(s, y, C::Property, 0, P::Value) * 0.25)});
  span.finish(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("captures-and-progress", *built);
}

TEST(StaticPath, ConstantExpressions) {
  Package s;
  Spans span{s, {}};
  const E k = s.b.constant(0.25);
  const auto a = s.path(0, unit_square());
  s.base(a, P::Translation, expr({(k * 2.0).id, s.b.constant(1).id, s.b.constant(0).id}));
  s.base(a, P::Opacity, expr({sqrt(s.b.constant(0.25)).id}));
  const E t = s.b.param(0);
  s.curve(0, t, sin(t * 3.0) * k, 0, 2);                  // static
  s.curve(0, t, sin(t * 3.0 + s.b.time()) * k, 0, 2);    // moving
  const auto b = s.path(0, unit_square());
  s.tween(b, P::Translation, span(10, 10), constant({0, 0, 0}), expr({k.id, k.id, s.b.constant(0).id}));
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("constants", *built);
}

TEST(StaticPath, ExpressionPaths) {
  // An ExprPath's points: constant, a constant expression's (realized once), and time's
  // (realized at each instant, the geometry step varying through its own points).
  using PV = S::PathVerb;
  Package s;
  Spans span{s, {}};
  const E k = s.b.constant(0.25);
  const E t = s.b.time();
  const E zero = s.b.constant(0), one = s.b.constant(1);
  s.expr_path(0, path_verbs({PV::MoveTo, PV::LineTo, PV::LineTo, PV::Close}), {zero, zero, one, zero, one, one});
  s.expr_path(0, path_verbs({PV::MoveTo, PV::LineTo}), {zero, k, k * 2.0, one});
  s.expr_path(0, path_verbs({PV::MoveTo, PV::QuadTo, PV::LineTo}),
              {zero, zero, sin(t * 3.0), one, one, k, one, zero});
  // No time of its own: an endpoint that reads a moving square's box and a tracker,
  // varying only through the geometry step's dependencies.
  const auto mover = s.path(0, unit_square());
  s.tween(mover, P::Translation, span(5, 15), constant({0, 0, 0}), constant({3, 1, 0}));
  const auto tr = tracker(s);
  s.base(tr, P::Value, constant({0, 0}));
  s.tween(tr, P::Value, span(8, 12), from_current(), constant({2, 0}));
  s.expr_path(0, path_verbs({PV::MoveTo, PV::LineTo}),
              {zero, zero, read(s, mover, C::PointsBox, 3), read(s, tr, C::Property, 0, P::Value)});
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("expr-paths", *built);
}

TEST(StaticPath, AClippedPlotUnderAParentMovingWithinAFrame) {
  // C3 V7: a plot with far points (1/x, drawn cut to the box about the view; curve_clip.h)
  // under a parent tweened by 4000 units over three frames, so its cut moves within each
  // frame's shutter interval: the snapshot's clip reads the world matrix at each step, as
  // the reference does.
  Package s;
  Spans span{s, {}};
  const auto mover = s.group();
  s.tween(mover, P::Translation, span(2, 3), constant({0, 0, 0}), constant({300, 4000, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(mover, t, 1.0 / t, -3, 3);
  s.base(plot, P::StrokeWidth, constant({0.04}));
  s.base(plot, P::StrokeOpacity, constant({1}));
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  {  // it is drawn cut: at 8 steps of the moving frame, the steps' drawn polylines differ
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const std::int64_t frame = e->grid().frame_start(1);  // a quarter and three quarters into frame 2
    const auto at = [&](std::int64_t flicks) {
      const EvaluatedScene sc = e->evaluate(flicks);
      return *drawn_path(impl_of(*e), sc.nodes[plot], plot, draw_scene_map(sc.nodes[plot].world, nullptr));
    };
    EXPECT_NE(at(2 * frame + frame / 4).points, at(2 * frame + 3 * frame / 4).points);
  }
  same_as_reference("clipped-plot", *built);
}

TEST(StaticPath, ACreateOnAGlyphAndAPath) {
  // Trimmed resources (C3 AD8), drawn by hash only where every step is at the whole range: a
  // Create (TrimEnd 0 to 1 under Manim's smooth) on a path and, lagged, on each glyph of an
  // equation; an Uncreate from a frame's start (its first step at exactly [0, 1]); a static
  // partial trim; and a path placed by a box read of a revealing glyph.
  Package s;
  Spans span{s, {}};
  const auto h = three_items(s, true);
  const std::uint32_t rate = manim_smooth(s.b, s.b.param(0)).id;
  const auto p = s.path(0, unit_square());
  s.base(p, P::StrokeWidth, constant({0.05}));
  s.tween(p, P::TrimEnd, span(2, 12), constant({0}), constant({1}), S::ClipMode::Absolute, 0, rate);
  for (std::int64_t k = 0; k < 3; ++k)
    s.tween(h.glyphs[std::size_t(k)], P::TrimEnd, span(4 + 3 * k, 8), constant({0}), constant({1}),
            S::ClipMode::Absolute, 0, rate);
  const auto gone = s.path(0, unit_square());
  s.tween(gone, P::TrimEnd, span(20, 6), constant({1}), constant({0}));
  const auto partial = s.path(0, unit_square());
  s.base(partial, P::TrimStart, constant({0.2}));
  s.base(partial, P::TrimEnd, constant({0.6}));
  const auto follower = s.path(0, unit_square());
  s.base(follower, P::Translation,
         expr({read(s, h.glyphs[1], C::PointsBox, 3).id, s.b.constant(1).id, s.b.constant(0).id}));
  span.finish(30);
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  same_as_reference("trimmed-resources", *built);
}

TEST(StaticPath, AHeldTrimUnderAFadeKeepsItsGeometry) {
  // A trim held after its tween (partial on a glyph, whole on a path) and a fade afterwards: the
  // geometry steps hold through the fade (path operations read only TrimStart, TrimEnd and
  // DashOffset), and the frames are the reference's.
  Package s;
  Spans span{s, {}};
  const auto h = three_items(s, true);
  const auto p = s.path(0, unit_square());
  s.tween(h.glyphs[0], P::TrimEnd, span(0, 5), constant({0}), constant({0.6}));
  s.tween(p, P::TrimEnd, span(0, 5), constant({0}), constant({1}));
  for (std::uint32_t n : {h.glyphs[0], p}) s.tween(n, P::Opacity, span(8, 10), constant({1}), constant({0.2}));
  span.finish(20);
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  same_as_reference("held-trim-fade", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  for (std::uint32_t n : {h.glyphs[0], p}) {
    std::uint32_t geometry = 0, opacity = 0;
    for (std::uint32_t k = 0; k < impl.order.size(); ++k)
      if (impl.order[k].node == n) {
        if (impl.order[k].kind == EvalStep::Kind::Geometry) geometry = k;
        if (impl.order[k].kind == EvalStep::Kind::Property && impl.order[k].property == P::Opacity) opacity = k;
      }
    for (std::int64_t f = 8; f < 18; ++f) {
      const auto times = e->step_times(f, {8});
      const auto rerun = impl.varying_steps(times.front(), times.back());
      EXPECT_TRUE(std::count(rerun.begin(), rerun.end(), opacity)) << n << " frame " << f;
      EXPECT_FALSE(std::count(rerun.begin(), rerun.end(), geometry)) << n << " frame " << f;
    }
  }
}

TEST(StaticPath, ThreeDContentAndAnInWorldCard) {
  // With a surface that waves, no frame holds; without it, frames outside the
  // tweens hold whole, Tier 1 and the view included.
  for (bool waving : {true, false}) {
    Package s;
    Spans span{s, {}};
    const auto cam = s.camera();
    s.base(cam, P::Translation, constant({0, -5, 0}));
    s.tween(cam, P::Translation, span(20, 10), constant({0, -5, 0}), constant({1, -6, 0}));
    s.light();
    const E u = s.b.param(0), v = s.b.param(1);
    s.surface(0, u, v, u);
    if (waving) s.surface(0, u, v, sin(u + s.b.time()));
    s.surface(0, u, v, u * 0.5);
    const auto mover = s.group();
    s.tween(mover, P::Translation, span(5, 10), constant({0, 0, 0}), constant({3, 0, 0}));
    s.mesh(mover);
    s.path(mover, unit_square());  // an overlay draw beside it
    const auto card = s.group(mover, S::Embedding::PlanarInWorld);
    for (int k = 0; k < 3; ++k) {
      const auto p = s.path(card, unit_square());
      s.base(p, P::Translation, constant({double(k), 0, 0}));
    }
    span.finish(35);
    auto built = build(s);
    ASSERT_TRUE(built);
    same_as_reference(waving ? "three-d" : "three-d-still", *built);
  }
}

TEST(StaticPath, ARefusedCurveIsNamedAtEveryStep) {
  // A still curve of too many dashes: a held frame names it at each shutter step's time, as
  // the reference path does. One that is drawn unresolved (scene_test.cpp's oscillation) is
  // named once.
  for (const bool drawn : {false, true}) {
    Package s;
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t, drawn ? sin(t * std::ldexp(3.141592653589793, 20)) : t, 0, 1);
    if (!drawn) s.overdash(plot);
    s.t().root = s.frames(3);
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics d, r;
      EXPECT_EQ(e->snapshot(1, {steps}, d).has_value(), drawn);
      set_static_path(false);
      EXPECT_EQ(e->snapshot(1, {steps}, r).has_value(), drawn);
      set_static_path(true);
      EXPECT_EQ(messages(d), messages(r));
      EXPECT_EQ(d.items().size(), drawn ? 1 : steps);
    }
  }
}

TEST(StaticPath, LayoutPosesChangeAtFrames) {
  Package s;
  Spans span{s, {}};
  S::NodeKindUnion flex;
  flex.Set(S::FlexContainerT{});
  const auto row = s.add(std::move(flex), 0, "Row");
  const auto sq = s.path(row, unit_square());
  s.tween(row, P::Translation, span(9, 6), constant({0, 0, 0}), constant({0, 1, 0}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({read(s, sq, C::World, 12).id, s.b.constant(0).id, s.b.constant(0).id}));
  span.finish(20);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    for (std::int64_t f : {0, 7, 12}) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = sq;
      box->frame = f;
      box->origin = std::make_unique<S::Vec2>(double(f) * 0.1, 0);
      box->min = std::make_unique<S::Vec2>(-1, -1);
      box->max = std::make_unique<S::Vec2>(1, 1);
      pb.object().baked->layout.push_back(std::move(box));
    }
  });
  ASSERT_TRUE(built);
  same_as_reference("layout", *built);
}

/// A read of `node` in the coordinates of its ancestor-or-self `frame` (Read.frame).
E framed(Package& s, std::uint32_t node, C channel, std::uint32_t component, std::uint32_t frame,
         bool captured = false) {
  const E leaf = read(s, node, channel, component, P::Translation, captured);
  s.pkg->composition->reads.back()->frame = frame;
  return leaf;
}

TEST(StaticPath, ReadsInAMovingFrame) {
  // A camera's content group pans, zooms and turns. A path placed in it by reads in its
  // coordinates, one placed in the world by such a read, and the box of a plot under a
  // panning group all hold while it moves, and move while what they read turns under it;
  // a capture in its coordinates, and the box of a plot under a zooming group (its
  // sampling follows the zoom), are there too.
  using PV = S::PathVerb;
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.tween(view, P::Translation, span(5, 20), constant({0, 0, 0}), constant({3, -1, 0}));
  s.tween(view, P::Scale, span(5, 20), constant({1, 1, 1}), constant({2.5, 2.5, 1}));
  s.tween(view, P::Angle, span(8, 10), constant({0}), constant({0.6}));
  const auto g = s.group(view);
  s.base(g, P::Translation, constant({1, 0.5, 0}));
  s.tween(g, P::Angle, span(14, 8), constant({0}), constant({0.5}));  // reads in the view move here
  const auto sq = s.path(g, unit_square());
  const auto label = s.path(view, unit_square());
  s.base(label, P::Translation,
         expr({(framed(s, sq, C::World, 12, view) + 0.5).id, framed(s, g, C::AnchorBox, 4, view).id,
               s.b.constant(0).id}));
  const auto hud = s.path(0, unit_square());
  s.base(hud, P::Translation, expr({framed(s, g, C::PointsBox, 3, g).id, s.b.constant(-2).id, s.b.constant(0).id}));
  const auto pan = s.group();
  s.tween(pan, P::Translation, span(10, 15), constant({0, 0, 0}), constant({2, 1, 0}));
  const E t = s.b.param(0);
  const auto plot = s.curve(pan, t, sin(t * 3.0), 0, 2);
  s.expr_path(0, path_verbs({PV::MoveTo, PV::LineTo}),
              {framed(s, plot, C::PointsBox, 0, pan), framed(s, plot, C::PointsBox, 1, pan),
               framed(s, plot, C::PointsBox, 3, pan), framed(s, plot, C::PointsBox, 4, pan)});
  const auto zoom = s.group();
  s.tween(zoom, P::Scale, span(12, 10), constant({1, 1, 1}), constant({3, 3, 1}));
  const auto plot2 = s.curve(zoom, t, sin(t * 3.0), 0, 2);
  const auto sized = s.path(0, unit_square());
  s.base(sized, P::Scale, expr({framed(s, plot2, C::PointsBox, 3, zoom).id, s.b.constant(1).id, s.b.constant(1).id}));
  const auto caught = s.path(0, unit_square());
  progress(s, caught, P::Translation, span(9, 12),
           {framed(s, sq, C::World, 12, view, true), s.b.param(2), s.b.param(3)});
  span.finish(40);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("reads-in-a-moving-frame", *built);
}

/// A slot Glyph under the equation of three hand items (three_items): its alternates are items 1
/// and 2, and its Choice is `choice`.
std::uint32_t choice_slot(Package& s, HandEquation& h, E choice) {
  S::GlyphT g;
  g.source_start = 0;
  g.source_end = 1;
  for (std::uint32_t k = 1; k < 3; ++k) g.alternates.emplace_back(k, k + 1, 0, 0xFFFFFFFFu);
  S::NodeKindUnion u;
  u.Set(std::move(g));
  const auto slot = s.add(std::move(u), h.node, "Glyph");
  s.pkg->composition->nodes[slot]->key = "slot";
  s.base(slot, P::FillColor, constant({0.9, 0.8, 0.2}));
  s.base(slot, P::FillOpacity, constant({1}));
  s.base(slot, P::Choice, expr({choice.id}));
  h.glyphs = {slot};
  return slot;
}

/// 0 over the first half of each frame (60 a second), 1 over the second.
E half_frame(Package& s) { return floor(s.b.time() * 120.0) - floor(s.b.time() * 60.0) * 2.0; }

/// Each of frame f's 8 shutter steps as the static path evaluates it, and in full.
void steps_of(const SceneEvaluator& e, std::int64_t f, std::vector<EvaluatedScene>& fast,
              std::vector<EvaluatedScene>& full) {
  const SceneEvaluator::Impl& impl = impl_of(e);
  const auto times = e.step_times(f, {8});
  impl.evaluate_steps(times, fast);
  full.clear();
  for (std::int64_t t : times) full.push_back(impl.evaluate(t));
}

TEST(StaticPath, AChoiceSwitchingWithinAFrameRedrawsAGlyphPlacedByItsOwnBox) {
  // A slot whose Choice switches items halfway through each frame, placed by its own points box
  // in its own coordinates: its geometry step runs before its transform (it does not wait for
  // it), yet at every shutter step its outline is the chosen item's, as a full evaluation gives.
  Package s;
  s.t().root = s.frames(4);
  HandEquation h = three_items(s, false);
  const auto slot = choice_slot(s, h, half_frame(s));
  s.base(slot, P::Translation, expr({framed(s, slot, C::PointsBox, 3, slot).id, s.b.constant(0).id, s.b.constant(0).id}));
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 1; f < 3; ++f) {
    SCOPED_TRACE(f);
    std::vector<EvaluatedScene> fast, full;
    steps_of(*e, f, fast, full);
    ASSERT_NE(full.front().nodes[slot][P::Choice][0], full.back().nodes[slot][P::Choice][0]);
    ASSERT_NE(full.front().nodes[slot].geometry.resource, full.back().nodes[slot].geometry.resource);
    for (std::size_t k = 0; k < full.size(); ++k) {
      const EvaluatedNode& got = (fast.size() == 1 ? fast[0] : fast[k]).nodes[slot];
      const EvaluatedNode& want = full[k].nodes[slot];
      EXPECT_EQ(got.geometry.resource, want.geometry.resource) << "step " << k;
      EXPECT_EQ(got.local_bounds.min, want.local_bounds.min) << "step " << k;
      EXPECT_EQ(got.local_bounds.max, want.local_bounds.max) << "step " << k;
      EXPECT_EQ(got.world, want.world) << "step " << k;
    }
  }
  same_as_reference("choice-in-a-frame-own-box", *built);
}

TEST(StaticPath, AGlyphAtTheEmptyChoiceLaterInAFrameHasAnEmptyBoxInAFrame) {
  // A slot that chooses item 1 over the first half of each frame and the empty choice (1.5)
  // over the second, read through its points box in its equation's coordinates: at the later
  // steps the box is an empty subtree's (Manim's: zeros), as a full evaluation gives, not the
  // extent of the item an earlier step chose.
  Package s;
  s.t().root = s.frames(4);
  HandEquation h = three_items(s, false);
  const auto slot = choice_slot(s, h, half_frame(s) * 0.5 + 1.0);
  std::vector<std::uint32_t> box;
  std::vector<E> leaves;
  for (std::uint32_t c = 0; c < 6; ++c) {
    leaves.push_back(framed(s, slot, C::PointsBox, c, h.node));
    box.push_back(std::uint32_t(s.pkg->composition->reads.size() - 1));
  }
  const auto follower = s.path(0, unit_square());
  E sum = s.b.constant(0);
  for (const E& l : leaves) sum = sum + l;
  s.base(follower, P::Translation, expr({sum.id, s.b.constant(0).id, s.b.constant(0).id}));
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 1; f < 3; ++f) {
    SCOPED_TRACE(f);
    std::vector<EvaluatedScene> fast, full;
    steps_of(*e, f, fast, full);
    ASSERT_EQ(full.front().nodes[slot][P::Choice][0], 1.0);
    ASSERT_EQ(full.back().nodes[slot][P::Choice][0], 1.5);
    EXPECT_NE(full.front().reads[box[3]], 0.0);  // item 1's extent
    for (std::size_t k = 0; k < full.size(); ++k) {
      const EvaluatedScene& got = fast.size() == 1 ? fast[0] : fast[k];
      const bool empty = full[k].nodes[slot][P::Choice][0] != 1.0;
      for (std::uint32_t c = 0; c < 6; ++c) {
        EXPECT_EQ(got.reads[box[c]], full[k].reads[box[c]]) << "step " << k << " component " << c;
        if (empty) EXPECT_EQ(got.reads[box[c]], 0.0) << "step " << k << " component " << c;
      }
    }
  }
  same_as_reference("empty-choice-box-in-a-frame", *built);
}

TEST(StaticPath, TravelsMoveTheirNodesOverTheirFrames) {
  // A square under a plain group travels at rate p^2 over frames 2 to 10, is taken over
  // at 6 by a linear travel to the scene's last frame; a child rides on it; one node
  // reads its world x, another its anchor box. A still sibling holds throughout.
  Package s;
  const auto g = s.group();
  const auto sq = s.path(g, unit_square());
  const auto child = s.path(sq, unit_square());
  s.base(child, P::Translation, constant({0, 1.5, 0}));
  const auto still = s.path(g, unit_square());
  s.base(still, P::Translation, constant({0, -2, 0}));
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({read(s, sq, C::World, 12).id, s.b.constant(1).id, s.b.constant(0).id}));
  const auto boxer = s.path(0, unit_square());
  s.base(boxer, P::Translation, expr({read(s, child, C::AnchorBox, 3).id, s.b.constant(-1).id, s.b.constant(0).id}));
  const E p = s.b.param(0);
  const std::uint32_t squared = (p * p).id;
  s.t().root = s.frames(14);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto& baked = *pb.object().baked;
    const std::pair<std::int64_t, double> boxes[] = {{0, 0.0}, {10, 2.0}, {14, 3.0}};
    for (const auto& [f, x] : boxes) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = sq;
      box->frame = f;
      box->origin = std::make_unique<S::Vec2>(x, 0);
      box->min = std::make_unique<S::Vec2>(x - 1, -1);
      box->max = std::make_unique<S::Vec2>(x + 1, 1);
      baked.layout.push_back(std::move(box));
    }
    auto travel = [&](std::int64_t start, std::int64_t end, std::int64_t until, double from, double to,
                      std::uint32_t rate) {
      auto row = std::make_unique<S::LayoutTravelT>();
      row->node = sq;
      row->start = start;
      row->end = end;
      row->until = until;
      row->from = std::make_unique<S::Vec2>(from, 0);
      row->to = std::make_unique<S::Vec2>(to, 0.5);
      row->rate = rate;
      baked.layout_travel.push_back(std::move(row));
    };
    travel(2, 10, 6, 0, 2, squared);
    travel(6, 14, 14, 0.5, 3, kNone);
  });
  ASSERT_TRUE(built);
  same_as_reference("travel", *built);
}

TEST(StaticPath, AStepAtATravelsStartAndTheTravelFromIt) {
  // A box at frame 4 and a travel from its origin over frames 4 to 9; a reader of
  // the square's world x.
  Package s;
  const auto sq = s.path(s.group(), unit_square());
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({read(s, sq, C::World, 12).id, s.b.constant(1).id, s.b.constant(0).id}));
  s.t().root = s.frames(12);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    auto& baked = *pb.object().baked;
    const std::pair<std::int64_t, double> boxes[] = {{0, 0.0}, {4, 1.0}, {9, 2.5}};
    for (const auto& [f, x] : boxes) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = sq;
      box->frame = f;
      box->origin = std::make_unique<S::Vec2>(x, 0);
      box->min = std::make_unique<S::Vec2>(x - 1, -1);
      box->max = std::make_unique<S::Vec2>(x + 1, 1);
      baked.layout.push_back(std::move(box));
    }
    auto row = std::make_unique<S::LayoutTravelT>();
    row->node = sq;
    row->start = 4;
    row->end = 9;
    row->until = 9;
    row->from = std::make_unique<S::Vec2>(1.0, 0);
    row->to = std::make_unique<S::Vec2>(2.5, 0);
    baked.layout_travel.push_back(std::move(row));
  });
  ASSERT_TRUE(built);
  same_as_reference("step at a travel's start", *built);
}

TEST(StaticPath, ANodeThatAvoidsIsKeyedOnItsOwnRowsWithNoContainerAbove) {
  // A label that avoids, at the root and under a plain group: no container places it, the
  // layout stage gives it rows of its own (a box at 0, a re-choice that travels over frames 4 to
  // 9). Its frames are the reference's, and a frame's key follows its baked travel: two builds
  // that differ only in where it travels to differ inside the travel and after it, not before.
  for (const bool grouped : {false, true}) {
    auto make = [&](double to) {
      Package s;
      const auto label = s.path(grouped ? s.group() : 0, unit_square());
      const auto other = s.path(0, unit_square());
      s.base(other, P::Translation, constant({0, 3, 0}));
      const auto reader = s.path(0, unit_square());
      s.base(reader, P::Translation,
             expr({read(s, label, C::World, 12).id, s.b.constant(-2).id, s.b.constant(0).id}));
      const auto before = s.frames(4), span = s.frames(5), after = s.frames(3);
      s.t().root = s.seq({before, span, after});
      auto avoid = std::make_unique<S::AvoidT>();
      avoid->candidates = {S::Vec2(0, 0), S::Vec2(to, 0)};
      avoid->obstacles = {other};
      avoid->clearance = 0.1;
      s.pkg->composition->nodes[label]->avoid = std::move(avoid);
      auto pose = std::make_unique<S::LayoutPoseT>();
      pose->node = label;
      pose->interval = span;
      pose->rate = kNone;
      s.pkg->composition->layout_poses.push_back(std::move(pose));
      return build(s, [&](ir::PackageBuild& pb) {
        pb.laid_out = true;  // the rows below are the layout stage's
        auto& baked = *pb.object().baked;
        for (const auto& [f, x] : {std::pair<std::int64_t, double>{0, 0.0}, {9, to}}) {
          auto box = std::make_unique<S::LayoutBoxT>();
          box->node = label;
          box->frame = f;
          box->origin = std::make_unique<S::Vec2>(x, 0);
          box->min = std::make_unique<S::Vec2>(x - 1, -1);
          box->max = std::make_unique<S::Vec2>(x + 1, 1);
          baked.layout.push_back(std::move(box));
        }
        auto row = std::make_unique<S::LayoutTravelT>();
        row->node = label;
        row->start = 4;
        row->end = 9;
        row->until = 9;
        row->from = std::make_unique<S::Vec2>(0, 0);
        row->to = std::make_unique<S::Vec2>(to, 0);
        baked.layout_travel.push_back(std::move(row));
      });
    };
    const auto near = make(2), far = make(3);
    ASSERT_TRUE(near && far);
    same_as_reference(grouped ? "avoid under a group" : "avoid at the root", *near);
    auto a = evaluator(*near), b = evaluator(*far);
    ASSERT_TRUE(a && b);
    for (const std::int64_t f : {0, 3}) EXPECT_EQ(key_of(*a, f, 8), key_of(*b, f, 8)) << "frame " << f;
    for (const std::int64_t f : {5, 8, 9, 11}) EXPECT_NE(key_of(*a, f, 8), key_of(*b, f, 8)) << "frame " << f;
  }
}

// ------------------------------------------------------------------ morphs

/// A Morph path from `source` to `target` over `interval`, under `parent`.
std::uint32_t morph(Package& s, std::uint32_t parent, std::uint32_t source, std::uint32_t target,
                    std::uint32_t interval) {
  S::MorphT m;
  m.source = source;
  m.target = target;
  m.interval = interval;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  return s.add(std::move(k), parent, "Morph");
}

void style(Package& s, std::uint32_t node, std::array<double, 3> fill, double fill_opacity,
           std::array<double, 3> stroke, double width) {
  s.base(node, P::FillColor, constant({fill[0], fill[1], fill[2]}));
  s.base(node, P::FillOpacity, constant({fill_opacity}));
  s.base(node, P::StrokeColor, constant({stroke[0], stroke[1], stroke[2]}));
  s.base(node, P::StrokeOpacity, constant({1}));
  s.base(node, P::StrokeWidth, constant({width}));
}

std::vector<std::uint8_t> triangle() {
  return path_data({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::Close},
                   {0, 0, 2, 0, 1, 2});
}

/// A square morphing into a triangle over `iv` under `parent`, each endpoint with its own
/// style and hidden, its progress tweened 0 to 1 over `iv`.
std::uint32_t square_to_triangle(Package& s, std::uint32_t iv, std::uint32_t parent = 0,
                                 std::uint32_t endpoint_parent = 0) {
  const auto a = s.path(endpoint_parent, unit_square());
  const auto z = s.path(endpoint_parent, triangle());
  style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 0.04);
  style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.12);
  for (const auto n : {a, z}) s.base(n, P::Visible, constant({0}));
  const auto m = morph(s, parent, a, z, iv);
  s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
  return m;
}

using Kind = EvalStep::Kind;
using Steps = std::set<std::pair<Kind, P>>;  // a node's steps, by kind (and property)

/// The steps that run again over frame `frame`'s shutter steps, by node.
std::map<std::uint32_t, Steps> rerun_of(const SceneEvaluator& e, std::int64_t frame, std::uint32_t steps = 8) {
  const SceneEvaluator::Impl& impl = impl_of(e);
  const std::vector<std::int64_t> times = e.step_times(frame, {steps});
  std::map<std::uint32_t, Steps> out;
  for (std::uint32_t k : impl.varying_steps(times.front(), times.back())) {
    const EvalStep& step = impl.order[k];
    out[step.node].insert({step.kind, step.kind == Kind::Property ? step.property : P::Translation});
  }
  return out;
}

/// What a morph runs again while its progress moves and nothing else of it does.
const Steps kMorphing = {{Kind::Property, P::MorphProgress}, {Kind::Property, P::FillColor},
                         {Kind::Property, P::FillOpacity},   {Kind::Property, P::StrokeColor},
                         {Kind::Property, P::StrokeOpacity}, {Kind::Property, P::StrokeWidth},
                         {Kind::Geometry, P::Translation}};

/// The first difference between a scene the static path gives (`a`) and one evaluated in full
/// (`b`), every value compared by its bits (a NaN equals the same NaN); empty when there is none.
std::string scene_difference(const EvaluatedScene& a, const EvaluatedScene& b) {
  auto bits = [](const auto& x, const auto& y) {
    return x.size() == y.size() && std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0;
  };
  auto same_double = [](double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); };
  auto same_bounds = [&](const Bounds& x, const Bounds& y) { return bits(x.min, y.min) && bits(x.max, y.max); };
  if (a.nodes.size() != b.nodes.size()) return "node count";
  for (std::size_t i = 0; i < a.nodes.size(); ++i) {
    const EvaluatedNode &x = a.nodes[i], &y = b.nodes[i];
    const std::string at = "node " + std::to_string(i) + ": ";
    for (std::size_t k = 0; k < kPropertyCount; ++k)
      if (!bits(x.properties[k], y.properties[k])) return at + "property " + std::to_string(k);
    if (!bits(x.world, y.world) || !bits(x.local, y.local)) return at + "transform";
    if (x.visible != y.visible || !same_double(x.opacity, y.opacity) || !same_double(x.stroke_scale, y.stroke_scale))
      return at + "paint";
    if (!same_bounds(x.bounds, y.bounds) || !same_bounds(x.local_bounds, y.local_bounds)) return at + "bounds";
    if (x.geometry.kind != y.geometry.kind || x.geometry.resource != y.geometry.resource ||
        !x.geometry.path != !y.geometry.path)
      return at + "geometry";
    if (x.geometry.path && (x.geometry.path->verbs != y.geometry.path->verbs ||
                            !bits(x.geometry.path->points, y.geometry.path->points)))
      return at + "points";
  }
  // A later step's copy takes again only the reads of the steps it runs (evaluate_steps): each
  // read `a` took is `b`'s.
  for (std::size_t r = 0; r < a.reads.size() && r < b.reads.size(); ++r)
    if (a.has_read[r] && (!b.has_read[r] || !same_double(a.reads[r], b.reads[r]))) return "read " + std::to_string(r);
  return {};
}

/// Frame `frame` at `steps` shutter steps: each step's scene as the static path gives it equals,
/// bit for bit, the scene evaluated in full at its time.
void expect_steps_in_full(const SceneEvaluator& e, std::int64_t frame, std::uint32_t steps = 8) {
  const SceneEvaluator::Impl& impl = impl_of(e);
  const auto times = e.step_times(frame, {steps});
  std::vector<EvaluatedScene> fast;
  impl.evaluate_steps(times, fast);
  ASSERT_TRUE(fast.size() == 1 || fast.size() == times.size()) << fast.size();
  for (std::size_t k = 0; k < times.size(); ++k)
    EXPECT_EQ(scene_difference(fast[fast.size() == 1 ? 0 : k], impl.evaluate(times[k])), "")
        << "frame " << frame << " step " << k << " of " << steps;
}

/// A square that morphs into a triangle over frames 5 to 25 (MorphProgress 0 to 1), each
/// endpoint with its own style; a still square beside it; three nodes that read the morph's
/// style: one's fill is the morph's fill, live; one's opacity follows its stroke width,
/// live; one takes its fill opacity at the start of a ProgressClip over frames 10 to 20;
/// and a label that follows the right edge of the morph's points, live.
struct MorphScene {
  Package s;
  std::uint32_t m = 0, still = 0, fill = 0, dimmed = 0, captured = 0, label = 0;
  MorphScene() {
    Spans span{s, {}};
    m = square_to_triangle(s, span(5, 20));
    still = s.path(0, unit_square());
    s.base(still, P::Translation, constant({3, 0, 0}));
    style(s, still, {0.2, 0.4, 0.8}, 1, {1, 1, 1}, 0.05);
    fill = s.path(0, unit_square());
    s.base(fill, P::Translation, constant({-3, 0, 0}));
    s.base(fill, P::FillColor, expr({read(s, m, C::Property, 0, P::FillColor).id,
                                     read(s, m, C::Property, 1, P::FillColor).id,
                                     read(s, m, C::Property, 2, P::FillColor).id}));
    s.base(fill, P::FillOpacity, constant({1}));
    dimmed = s.path(0, unit_square());
    s.base(dimmed, P::Translation, constant({0, 3, 0}));
    s.base(dimmed, P::FillColor, constant({1, 1, 1}));
    s.base(dimmed, P::FillOpacity, constant({1}));
    s.base(dimmed, P::Opacity, expr({(read(s, m, C::Property, 0, P::StrokeWidth) * 5.0).id}));
    captured = s.path(0, unit_square());
    s.base(captured, P::Translation, constant({0, -3, 0}));
    s.base(captured, P::FillColor, constant({0, 0, 0}));
    s.base(captured, P::FillOpacity, constant({1}));
    progress(s, captured, P::Opacity, span(10, 10), {read(s, m, C::Property, 0, P::FillOpacity, true)});
    label = s.path(0, unit_square());
    s.base(label, P::Translation,
           expr({(read(s, m, C::PointsBox, 3) + 1.5).id, s.b.constant(0).id, s.b.constant(0).id}));
    s.base(label, P::FillColor, constant({1, 1, 0}));
    s.base(label, P::FillOpacity, constant({1}));
    span.finish(30);
  }
};

TEST(StaticPathMorph, InsideItsSpanOutsideItAndAtEachEnd) {
  // Every frame before, through and after the morph, its first and last frames included, at 1, 2
  // and 8 steps: the bytes and diagnostics are the reference's. Inside the span the morph runs
  // its progress, its five style steps and its points again, and nothing else of it; the live
  // readers their reading steps (their paint, for the opacity; their transform, for the label);
  // the still square and the capture held by its ProgressClip nothing.
  MorphScene f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  same_as_reference("morph", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {5, 6, 12, 24}) {
    SCOPED_TRACE(frame);
    auto steps = rerun_of(*e, frame);
    EXPECT_EQ(steps[f.m], kMorphing);
    EXPECT_EQ(steps.count(f.still), 0u);
    EXPECT_EQ(steps.count(f.captured), 0u);
    EXPECT_TRUE(steps[f.fill].count({Kind::Property, P::FillColor}));
    EXPECT_TRUE(steps[f.dimmed].count({Kind::Property, P::Opacity}));
    EXPECT_TRUE(steps[f.dimmed].count({Kind::Paint, P::Translation}));
    EXPECT_TRUE(steps[f.label].count({Kind::Property, P::Translation}));
    EXPECT_TRUE(steps[f.label].count({Kind::Transform, P::Translation}));
    expect_steps_in_full(*e, frame);
  }
  // Before it (the frame whose last step is an eighth of a frame short of its start) and from
  // the frame that opens at its end on, no step of the morph runs again.
  for (const std::int64_t frame : {0, 4, 25, 29}) {
    SCOPED_TRACE(frame);
    EXPECT_EQ(rerun_of(*e, frame).count(f.m), 0u);
    expect_steps_in_full(*e, frame);
  }
}

TEST(StaticPathMorph, ACaptureOfItsStyleTakenWhileItPlays) {
  // A tracker's step (a zero-length ProgressClip) at frame 12, inside the morph's span, captures
  // the morph's fill red as it is then; a square is placed by the tracker, live. A captured read
  // is taken once, at its clip's start, so the tracker holds over every frame: before the step,
  // its base value; from the frame that opens at it, the capture. Its frames are the reference's.
  Package s;
  Spans span{s, {}};
  const auto m = square_to_triangle(s, span(5, 20));
  const auto t = tracker(s);
  s.base(t, P::Value, constant({0, 0}));
  progress(s, t, P::Value, span(12, 0), {read(s, m, C::Property, 0, P::FillColor, true), s.b.constant(0)});
  const auto placed = s.path(0, unit_square());
  s.base(placed, P::Translation, expr({read(s, t, C::Property, 0, P::Value).id, s.b.constant(2).id, s.b.constant(0).id}));
  style(s, placed, {0.2, 0.4, 0.8}, 1, {1, 1, 1}, 0.05);
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-captured-style", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  for (std::int64_t frame = 0; frame < 30; ++frame) {
    SCOPED_TRACE(frame);
    EXPECT_EQ(rerun_of(*e, frame).count(t), 0u);
    expect_steps_in_full(*e, frame);
  }
  // The capture is the morph's fill red at the step: neither the source's nor the target's.
  const double at_step = impl.evaluate(12 * s.frame).nodes[m][P::FillColor][0];
  EXPECT_GT(at_step, 0.0);
  EXPECT_LT(at_step, 1.0);
  EXPECT_EQ(impl.evaluate(20 * s.frame).nodes[t][P::Value][0], at_step);
  EXPECT_EQ(impl.evaluate(11 * s.frame).nodes[t][P::Value][0], 0.0);
}

TEST(StaticPathMorph, AMorphNotPlayingLeavesTheWholeStaticPath) {
  // A morph and still content, nothing reading it: outside its span no step of the package runs
  // again and every frame is one overlay step; inside it, exactly the morph's own steps that its
  // progress moves.
  Package s;
  Spans span{s, {}};
  const auto m = square_to_triangle(s, span(5, 10));
  for (int k = 0; k < 4; ++k) {
    const auto p = s.path(s.group(), unit_square());
    s.base(p, P::Translation, constant({double(k), -2, 0}));
    style(s, p, {0.2, 0.4, 0.8}, 1, {1, 1, 1}, 0.05);
  }
  span.finish(20);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-not-playing", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t frame = 0; frame < 20; ++frame) {
    SCOPED_TRACE(frame);
    const auto steps = rerun_of(*e, frame);
    const bool playing = frame >= 5 && frame < 15;
    if (playing) {
      EXPECT_EQ(steps.size(), 1u);
      EXPECT_EQ(steps.count(m) ? steps.at(m) : Steps{}, kMorphing);
    } else {
      EXPECT_TRUE(steps.empty());
    }
    EXPECT_EQ(root(snapshot_of(*e, frame, 8)).overlay()->steps()->size(), playing ? 8u : 1u);
  }
}

TEST(StaticPathMorph, TheFramesWhoseShuttersReachTheSpansStartAndEnd) {
  // The timing solve puts a span's bounds on the frame grid, so the frame whose shutter interval
  // reaches the morph's start is the one that opens at it, and the one before ends its last step
  // short of it; at the end, the frame whose last steps run up to it and the one that opens at it.
  // At 2, 3 and 8 steps, each step of those frames is the scene evaluated in full at its time.
  MorphScene f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  for (const std::uint32_t steps : {2u, 3u, 8u})
    for (const std::int64_t frame : {4, 5, 24, 25}) {
      SCOPED_TRACE("frame " + std::to_string(frame) + " at " + std::to_string(steps) + " steps");
      const bool inside = frame == 5 || frame == 24;
      EXPECT_EQ(rerun_of(*e, frame, steps).count(f.m) ? rerun_of(*e, frame, steps).at(f.m) : Steps{},
                inside ? kMorphing : Steps{});
      expect_steps_in_full(*e, frame, steps);
      // The progress moves within the frames inside, and holds in those outside.
      const auto times = e->step_times(frame, {steps});
      const double first = impl.evaluate(times.front()).nodes[f.m][P::MorphProgress][0];
      const double last = impl.evaluate(times.back()).nodes[f.m][P::MorphProgress][0];
      EXPECT_EQ(first != last, inside) << first << " " << last;
    }
  for (const std::uint32_t steps : {1u, 8u})
    for (const std::int64_t frame : {4, 5, 24, 25}) {
      const auto got = snapshot_of(*e, frame, steps);
      set_static_path(false);
      const auto want = snapshot_of(*e, frame, steps);
      set_static_path(true);
      EXPECT_EQ(got, want) << "frame " << frame << " at " << steps << " steps";
    }
}

TEST(StaticPathMorph, AChainWhoseEndpointIsAnEarlierMorph) {
  // A square morphs into a ring over frames 2 to 12; held at its end, it is the source of a
  // second morph into a triangle over frames 12 to 22. Each runs again only over its own span:
  // the first link's steps hold while the second plays (its bake took the first as it drew).
  Package s;
  const auto first = s.frames(10), second = s.frames(10);
  s.t().root = s.seq({s.frames(2), first, second, s.frames(4)});
  const auto a = s.path(0, unit_square());
  const auto z = s.path(0, path_data({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo,
                                      S::PathVerb::LineTo, S::PathVerb::Close, S::PathVerb::MoveTo,
                                      S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::LineTo,
                                      S::PathVerb::Close},
                                     {-2, -2, 2, -2, 2, 2, -2, 2, -1, -1, -1, 1, 1, 1, 1, -1}));
  const auto tri = s.path(0, triangle());
  style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 0.04);
  style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.12);
  style(s, tri, {0, 0, 1}, 0.25, {1, 0, 1}, 0.08);
  for (const auto n : {a, z, tri}) s.base(n, P::Visible, constant({0}));
  const auto one = morph(s, 0, a, z, first);
  s.tween(one, P::MorphProgress, first, constant({0}), constant({1}));
  const auto two = morph(s, 0, one, tri, second);
  s.tween(two, P::MorphProgress, second, constant({0}), constant({1}));
  s.tween(one, P::Opacity, second, constant({1}), constant({0}));  // the first fades as the second plays
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-chain", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {2, 7, 11}) {
    SCOPED_TRACE(frame);
    auto steps = rerun_of(*e, frame);
    EXPECT_EQ(steps[one], kMorphing);
    EXPECT_EQ(steps.count(two), 0u);
  }
  for (const std::int64_t frame : {12, 17, 21}) {
    SCOPED_TRACE(frame);
    auto steps = rerun_of(*e, frame);
    EXPECT_EQ(steps[two], kMorphing);
    EXPECT_EQ(steps[one], (Steps{{Kind::Property, P::Opacity}, {Kind::Paint, P::Translation}}));
    expect_steps_in_full(*e, frame);
  }
  for (const std::int64_t frame : {0, 22, 25}) EXPECT_TRUE(rerun_of(*e, frame).empty()) << frame;
}

TEST(StaticPathMorph, PaintAfterItsEnd) {
  // A morph over frames 2 to 12, then paint written on the held result (C3 AD15) from frame 14:
  // a fill tween from the current value, an additive stroke width, a released fill opacity, and
  // the progress moved back under the paint. Between the morph and the paint the morph holds
  // whole; under the paint, its clipped style steps run again and its points do only while the
  // progress moves.
  Package s;
  const auto iv = s.frames(10), gap = s.frames(2), paint = s.frames(10), back = s.frames(4);
  s.t().root = s.seq({s.frames(2), iv, gap, s.par({paint, s.seq({s.frames(6), back})}), s.frames(4)});
  const auto m = square_to_triangle(s, iv);
  s.tween(m, P::FillColor, paint, from_current(), constant({0, 0, 1}));
  s.tween(m, P::StrokeWidth, paint, constant({0}), constant({0.1}), S::ClipMode::Additive);
  const auto c = s.tween(m, P::FillOpacity, paint, from_current(), constant({0}));
  s.track(m, P::FillOpacity).clips[c]->release = true;
  s.tween(m, P::MorphProgress, back, from_current(), constant({0.5}));
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-paint-after-its-end", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const std::int64_t frame : {12, 13, 24, 27}) EXPECT_TRUE(rerun_of(*e, frame).empty()) << frame;
  for (const std::int64_t frame : {14, 19}) {  // the paint, the progress held
    SCOPED_TRACE(frame);
    EXPECT_EQ(rerun_of(*e, frame)[m], (Steps{{Kind::Property, P::FillColor},
                                             {Kind::Property, P::FillOpacity},
                                             {Kind::Property, P::StrokeWidth}}));
    expect_steps_in_full(*e, frame);
  }
  for (const std::int64_t frame : {20, 23}) {  // the progress moves under the paint
    SCOPED_TRACE(frame);
    EXPECT_EQ(rerun_of(*e, frame)[m], kMorphing);
    expect_steps_in_full(*e, frame);
  }
}

TEST(StaticPathMorph, AnEndpointUnderAMovingParent) {
  // The source sits under a group that moves through the morph and after it: the morph's bake
  // took it at the start, so the morph runs again only while its progress moves, and the
  // endpoint's move runs only the endpoint's (and its parent's) steps.
  Package s;
  Spans span{s, {}};
  const auto iv = span(5, 10);
  const auto mover = s.group();
  s.tween(mover, P::Translation, span(0, 30), constant({0, 0, 0}), constant({3, 1, 0}));
  const auto m = square_to_triangle(s, iv, 0, mover);
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-endpoint-moving", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t frame = 0; frame < 30; ++frame) {
    SCOPED_TRACE(frame);
    auto steps = rerun_of(*e, frame);
    EXPECT_EQ(steps.count(m) ? steps.at(m) : Steps{}, frame >= 5 && frame < 15 ? kMorphing : Steps{});
    EXPECT_TRUE(steps[mover].count({Kind::Transform, P::Translation}));
  }
  for (const std::int64_t frame : {4, 5, 10, 15, 20}) expect_steps_in_full(*e, frame);
}

TEST(StaticPathMorph, ATrimAndADashOnTheMorph) {
  // A dashed morph whose trim end tweens through its span and its dash offset after it: its
  // points run again under either, its style only while the progress moves.
  Package s;
  Spans span{s, {}};
  const auto iv = span(5, 10);
  const auto m = square_to_triangle(s, iv);
  auto& path = *s.pkg->composition->nodes[m]->kind.AsPath2D();
  path.dash = std::make_unique<S::DashT>();
  path.dash->count = 5;
  path.dash->ratio = 0.5;
  s.tween(m, P::TrimEnd, span(8, 10), constant({0.2}), constant({1}));
  s.tween(m, P::DashOffset, span(20, 5), constant({0}), constant({0.5}));
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-trim-dash", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const Steps points = {{Kind::Geometry, P::Translation}};
  auto trim = points, dash = points;
  trim.insert({Kind::Property, P::TrimEnd});
  dash.insert({Kind::Property, P::DashOffset});
  auto with_trim = kMorphing;
  with_trim.insert({Kind::Property, P::TrimEnd});
  const std::pair<std::int64_t, Steps> cases[] = {{6, kMorphing}, {10, with_trim}, {16, trim}, {19, Steps{}},
                                                  {22, dash}, {26, Steps{}}};
  for (const auto& [frame, want] : cases) {
    SCOPED_TRACE(frame);
    auto steps = rerun_of(*e, frame);
    EXPECT_EQ(steps.count(m) ? steps.at(m) : Steps{}, want);
    expect_steps_in_full(*e, frame);
  }
}

TEST(StaticPathMorph, UnderAViewGroup) {
  // A morph and its endpoints under the camera's view group (C3 AD4), baked in the group's
  // coordinates; the camera pans and zooms through the morph and after it. While the camera
  // alone moves, the morph runs its transform again and neither its points nor its style.
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.tween(view, P::Translation, span(0, 30), constant({0, 0, 0}), constant({2, -1, 0}));
  s.tween(view, P::Scale, span(10, 20), constant({1, 1, 1}), constant({2.5, 2.5, 1}));
  const auto m = square_to_triangle(s, span(5, 10), view, view);
  const auto other = s.path(view, unit_square());
  style(s, other, {0.2, 0.4, 0.8}, 1, {1, 1, 1}, 0.05);
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  same_as_reference("morph-view-group", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t frame = 0; frame < 30; ++frame) {
    SCOPED_TRACE(frame);
    auto steps = rerun_of(*e, frame);
    Steps want = {{Kind::Transform, P::Translation}};
    if (frame >= 5 && frame < 15) want.insert(kMorphing.begin(), kMorphing.end());
    EXPECT_EQ(steps[m], want);
    EXPECT_EQ(steps[other], (Steps{{Kind::Transform, P::Translation}}));
  }
  for (const std::int64_t frame : {4, 5, 10, 15, 20}) expect_steps_in_full(*e, frame);
}

TEST(StaticPathMorph, AtLayoutWithItsBakeDeferred) {
  // The layout stage's evaluator (EvaluatorOptions::defer_missing_bakes) on a package whose
  // morph is not baked yet: a frame that draws it is refused alike with the static path on and
  // off, at 1 and 8 steps; and each shutter step's scene is the full evaluation's, bit for bit,
  // the NaN of the morph and of what reads it at every step, a moving node's later steps their
  // own, never the first step's.
  Package s;
  const auto iv = s.frames(20);
  s.t().root = s.seq({s.frames(5), iv, s.frames(5)});
  const auto g = s.group();
  const auto m = square_to_triangle(s, iv, g);
  const auto reader = s.path(0, unit_square());
  s.base(reader, P::Translation, expr({read(s, m, C::PointsBox, 3).id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto styled = s.path(0, unit_square());
  s.base(styled, P::Opacity, expr({read(s, m, C::Property, 0, P::FillOpacity).id}));
  const auto free = s.path(0, unit_square());
  s.tween(free, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
              ir::entity_stage(*pb, d))
      << messages(d);
  auto so_far = pb->closed_so_far(d);
  ASSERT_TRUE(so_far) << messages(d);
  auto c = ir::parse_container(so_far->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << messages(d);
  auto e = SceneEvaluator::create(*c, d, EvaluatorOptions{.defer_missing_bakes = true});
  ASSERT_TRUE(e) << messages(d);
  ASSERT_TRUE(d.items().empty()) << messages(d);
  for (const std::uint32_t steps : {1u, 8u})
    for (const std::int64_t frame : {0, 5, 15, 24, 25, 29}) {
      SCOPED_TRACE("frame " + std::to_string(frame) + " at " + std::to_string(steps) + " steps");
      ir::Diagnostics on, off;
      EXPECT_FALSE(e->snapshot(frame, {steps}, on));
      set_static_path(false);
      EXPECT_FALSE(e->snapshot(frame, {steps}, off));
      set_static_path(true);
      EXPECT_EQ(messages(on), messages(off));
      EXPECT_NE(messages(on).find("BAKE_INPUT_UNAVAILABLE"), std::string::npos) << messages(on);
    }
  const SceneEvaluator::Impl& impl = impl_of(*e);
  for (const std::int64_t frame : {0, 5, 15, 24, 25}) {
    SCOPED_TRACE(frame);
    expect_steps_in_full(*e, frame);
    std::vector<EvaluatedScene> fast;
    const auto times = e->step_times(frame, {8});
    impl.evaluate_steps(times, fast);
    for (const EvaluatedScene& step : fast)
      for (const auto n : {m, reader, styled}) {
        EXPECT_TRUE(std::isnan(step.nodes[n].world[12])) << n;
        EXPECT_TRUE(std::isnan(step.nodes[n][P::FillOpacity][0])) << n;
      }
    if (frame >= 5 && frame < 25) {  // the free node moves within the frame, the copies with it
      ASSERT_EQ(fast.size(), 8u);
      EXPECT_NE(fast.front().nodes[free].world[12], fast.back().nodes[free].world[12]);
    }
  }
}

/// A still filled square whose red channel is `red`, frame 3 at 8 shutter steps: the
/// snapshot equals the reference path's; returns how many overlay steps it keeps.
std::uint32_t overlay_steps_with_red(const std::function<E(Package&)>& red) {
  Package s;
  const auto p = s.path(0, unit_square());
  s.base(p, P::FillColor, expr({red(s).id, s.b.constant(0.5).id, s.b.constant(0.5).id}));
  s.base(p, P::FillOpacity, constant({1}));
  s.t().root = s.frames(10);
  auto built = build(s);
  if (!built) return 0;
  auto e = evaluator(*built);
  if (!e) return 0;
  const auto got = snapshot_of(*e, 3, 8);
  set_static_path(false);
  const auto want = snapshot_of(*e, 3, 8);
  set_static_path(true);
  EXPECT_EQ(got, want);
  if (got.empty()) return 0;
  EXPECT_FALSE(root(got).overlay()->steps()->Get(0)->draws()->empty());  // the fill is drawn
  return root(got).overlay()->steps()->size();
}

TEST(StaticPath, StepsCompareByBitsAsTheCanonicalEncodingDoes) {
  // The middle of frame 3, in seconds: the frame's first four steps fall before it.
  const double middle = 3.5 / 60;
  // -0.0 before the middle, +0.0 after: equal as numbers, not as bits. Kept.
  EXPECT_EQ(overlay_steps_with_red([&](Package& s) { return (s.b.time() - middle) * 0.0; }), 8u);
  // The same NaN at every step: equal bits, though not equal as numbers. Collapsed.
  EXPECT_EQ(overlay_steps_with_red([](Package& s) { return sqrt(s.b.time() * 0.0 - 1.0); }), 1u);
  // NaNs of either sign: different bits. Kept.
  EXPECT_EQ(overlay_steps_with_red([&](Package& s) {
              const E nan = sqrt(s.b.time() * 0.0 - 1.0);
              return select(lt(s.b.time(), s.b.constant(middle)), nan, -nan);
            }),
            8u);
}

TEST(StaticPath, TheOverlayComparisonCoversEverySemanticField) {
  // frame_snapshot.cpp's same_draw compares these fields (union types included),
  // structs whole: a field added to one of these tables needs a line there.
  auto fields = [](const reflection::Object& o) { return *ir::planned_field_ids(o); };
  using Ids = std::vector<std::uint16_t>;
  EXPECT_EQ(fields(ir::object_of<S::OverlayStep>()), (Ids{0, 1, 2}));  // `base`: one for a frame, whatever its steps
  EXPECT_EQ(fields(ir::object_of<S::Draw2D>()), (Ids{1, 2, 3, 4, 5, 6, 7, 8, 9, 10}));
  EXPECT_EQ(fields(ir::object_of<S::PathGeometry>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::InlinePath>()), (Ids{0, 1, 2}));
  EXPECT_EQ(fields(ir::object_of<S::SolidPaint>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::LinearPaint>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::RadialPaint>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::GradientPaint>()), (Ids{0, 1, 2, 3, 4, 5, 6, 7}));
  EXPECT_EQ(fields(ir::object_of<S::GradientStops>()), (Ids{0, 1, 2, 3}));
  EXPECT_EQ(fields(ir::object_of<S::Stroke>()), (Ids{0, 1, 2, 3}));
}

TEST(StaticPath, ADiscreteStepClipHoldsWithinAFrameAndAContinuousOneMoves) {
  // C3 AD13, D2: a discrete step clip (Visible) holds over a frame's shutter steps; a
  // continuous one (Translation) moves, linear between its samples. Bakes by hand.
  Package s;
  Spans span{s, {}};
  const auto blink = s.path(0, unit_square());
  const auto slide = s.path(0, unit_square());
  for (const auto n : {blink, slide}) s.base(n, P::FillOpacity, constant({1}));
  const std::uint32_t v = span(2, 6), t = span(4, 6);
  s.step(blink, P::Visible, v, {s.b.param(1).id});  // track 0
  s.step(slide, P::Translation, t, {s.b.param(1).id, s.b.param(2).id, s.b.param(3).id});  // track 1
  span.finish(14);
  const std::int64_t F = s.frame;
  std::vector<double> moves;
  for (int j = 0; j <= 6; ++j) moves.insert(moves.end(), {0.25 * j, -0.1 * j * j, 0});
  auto built = build(s, [&](ir::PackageBuild& pb) {
    add_bakes(pb, {{0, 0, F, 1, {1, 0, 1, 0, 0, 1, 1}, {}}, {1, 0, F, 3, moves, {}}});
  });
  ASSERT_TRUE(built);
  same_as_reference("step-clips", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  EXPECT_TRUE(impl.tracks[0].clips[0].holds);
  EXPECT_FALSE(impl.tracks[1].clips[0].holds);
  std::uint32_t visible = 0, translation = 0;
  for (std::uint32_t k = 0; k < impl.order.size(); ++k) {
    if (impl.order[k].kind != EvalStep::Kind::Property) continue;
    if (impl.order[k].node == blink && impl.order[k].property == P::Visible) visible = k;
    if (impl.order[k].node == slide && impl.order[k].property == P::Translation) translation = k;
  }
  for (std::int64_t f = 2; f < 8; ++f) {  // the blink's frames, before and while the slide runs
    const auto times = e->step_times(f, {8});
    const auto rerun = impl.varying_steps(times.front(), times.back());
    EXPECT_FALSE(std::count(rerun.begin(), rerun.end(), visible)) << "frame " << f;
    EXPECT_EQ(std::count(rerun.begin(), rerun.end(), translation), f >= 4 ? 1 : 0) << "frame " << f;
  }
}

TEST(StaticPath, DiscreteStepClips) {
  // C1's addition (C3 AD13, D2): a Visible and a Choice step clip that change at every frame,
  // baked by the step stage. The static path holds a discrete step clip from a frame's first
  // shutter step to its last (ClipEval::holds), which is right because the steps start at the
  // frame's start: at 2 and 8 shutter steps (same_as_reference's 1, 2 and 8) it draws what the
  // reference path draws on every frame, byte for byte.
  Package s;
  Spans span{s, {}};
  HandEquation h = three_items(s, false);
  const auto slot = choice_slot(s, h, s.b.constant(0));
  const auto blink = s.path(0, unit_square());
  s.base(blink, P::FillOpacity, constant({1}));
  const std::uint32_t iv = span(1, 12);
  const E prev = s.b.param(1);
  s.step(blink, P::Visible, iv, {(1.0 - prev).id});                                                  // track 0
  s.step(slot, P::Choice, iv, {select(lt(prev, s.b.constant(1.5)), prev + 1.0, s.b.constant(0)).id});  // track 1
  const auto slide = s.path(0, unit_square());  // moves within frames: the set takes both paths
  s.base(slide, P::FillOpacity, constant({1}));
  s.tween(slide, P::Translation, span(4, 6), constant({0, 0, 0}), constant({1, 0, 0}));
  span.finish(16);
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  same_as_reference("discrete-step-clips", *built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  EXPECT_TRUE(impl.tracks[0].clips[0].holds);
  EXPECT_TRUE(impl.tracks[1].clips[0].holds);
  for (std::int64_t f = 1; f < 13; ++f) {  // each changes at every frame of the clips
    const EvaluatedScene a = e->evaluate(e->grid().frame_start(f)), b = e->evaluate(e->grid().frame_start(f + 1));
    EXPECT_NE(a.nodes[blink][P::Visible][0], b.nodes[blink][P::Visible][0]) << f;
    EXPECT_NE(a.nodes[slot][P::Choice][0], b.nodes[slot][P::Choice][0]) << f;
  }
}

TEST(StaticPath, StillDrawsBesideAMoverAreCountedAtEveryStep) {
  // Still nodes under the view group beside one that moves: the frame keeps every shutter step, and a
  // still node draws at each later step what it drew at the first (Realizer::overlay shares those
  // draws). The bytes are the reference path's, and so are K5.d's counts in every form, each still
  // draw counted at every step: written re-based (Rebased), or past the switch and culled (Switch,
  // the far square, 5,000 frame units out).
  for (RebaseForm form : {RebaseForm::Switch, RebaseForm::Plain, RebaseForm::Rebased}) {
    Package s;
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    const auto iv = s.frames(10);
    s.t().root = iv;
    auto styled = [&](double x) {
      const auto p = s.path(view, unit_square());
      s.base(p, P::Translation, constant({x, 0, 0}));
      s.base(p, P::FillColor, constant({0.2, 0.4, 0.8}));
      s.base(p, P::FillOpacity, constant({1}));
      s.base(p, P::StrokeWidth, constant({0.05}));
      s.base(p, P::StrokeOpacity, constant({1}));
      return p;
    };
    for (int k = 0; k < 4; ++k) styled(0.5 * k);
    styled(5000);
    const auto mover = styled(-2);
    s.tween(mover, P::Translation, iv, constant({-2, 0, 0}), constant({-1, 1, 0}));
    auto built = build(s);
    ASSERT_TRUE(built);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    set_rebase_form(*e, form);
    using Counts = std::array<std::uint64_t, 3>;
    auto counts = [&] { return Counts{rebased_draws(*e), culled_draws(*e), switched_draws(*e)}; };
    auto delta = [](const Counts& a, const Counts& b) { return Counts{b[0] - a[0], b[1] - a[1], b[2] - a[2]}; };
    std::map<std::uint32_t, Counts> reference;
    for (std::uint32_t steps : {1u, 8u}) {
      ir::Diagnostics d, r;
      const Counts c0 = counts();
      const auto got = e->snapshot(3, {steps}, d);
      const Counts fast = delta(c0, counts());
      set_static_path(false);
      const Counts c1 = counts();
      const auto want = e->snapshot(3, {steps}, r);
      reference[steps] = delta(c1, counts());
      set_static_path(true);
      ASSERT_TRUE(got && want) << int(form) << " steps " << steps << "\n" << messages(d) << messages(r);
      EXPECT_EQ(*got, *want) << int(form) << " steps " << steps;
      EXPECT_EQ(root(*got).overlay()->steps()->size(), steps) << int(form);
      EXPECT_EQ(fast, reference[steps]) << int(form) << " steps " << steps;
    }
    for (std::size_t k = 0; k < 3; ++k) EXPECT_EQ(reference[8][k], 8 * reference[1][k]) << int(form) << " count " << k;
    if (form == RebaseForm::Rebased) EXPECT_GT(reference[1][0], 0u);
    if (form == RebaseForm::Switch) EXPECT_EQ(reference[1][1], 2u) << "the far square's fill and stroke, culled";
  }
}

TEST(StaticPath, ARefusedStillCurveBesideAMoverIsNamedAtEveryStep) {
  // ARefusedCurveIsNamedAtEveryStep's curve beside a moving square: the frame keeps every step,
  // and the still curve, drawn at later steps as at the first, is named at each step's time. A
  // still square beside them is drawn at later steps as step 0's objects, so the refused frame
  // also leaves with borrowed draws in its tree (FrameObjects).
  Package s;
  const auto iv = s.frames(3);
  s.t().root = iv;
  const E t = s.b.param(0);
  s.overdash(s.curve(0, t, t, 0, 1));
  const auto still = s.path(0, unit_square());
  s.base(still, P::Translation, constant({2, 0, 0}));
  s.base(still, P::FillOpacity, constant({1}));
  const auto mover = s.path(0, unit_square());
  s.base(mover, P::FillOpacity, constant({1}));
  s.tween(mover, P::Translation, iv, constant({0, 0, 0}), constant({1, 0, 0}));
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::uint32_t steps : {1u, 8u}) {
    ir::Diagnostics d, r;
    EXPECT_FALSE(e->snapshot(1, {steps}, d));
    set_static_path(false);
    EXPECT_FALSE(e->snapshot(1, {steps}, r));
    set_static_path(true);
    EXPECT_EQ(messages(d), messages(r));
    EXPECT_EQ(d.items().size(), steps);
  }
}


/// Six still squares beside one that moves over frames [2, 10): the moving square's steps vary
/// within a frame, the still ones' never do.
std::unique_ptr<Built> one_mover_among_still(Package& s, std::uint32_t& mover) {
  Spans span{s, {}};
  for (int k = 0; k < 6; ++k) {
    const auto p = s.path(0, unit_square());
    s.base(p, P::Translation, constant({0, double(k) * 0.5, 0}));
  }
  mover = s.path(0, unit_square());
  s.tween(mover, P::Translation, span(2, 8), constant({0, 0, 0}), constant({2, 1, 0}));
  span.finish(12);
  return build(s);
}

// (C3 V1) A later shutter step owns only the nodes of the steps it runs again, and reads every
// other node from the first step's scene, whose values it holds there bit for bit.
TEST(StaticPath, ALaterStepOwnsOnlyTheNodesItRunsAgain) {
  Package s;
  std::uint32_t mover = 0;
  auto built = one_mover_among_still(s, mover);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const auto times = e->step_times(5, {8});
  FrameSteps steps;
  impl.evaluate_steps(times, steps);
  ASSERT_EQ(steps.size(), times.size());
  EXPECT_EQ(steps.rerun, impl.varying_steps(times.front(), times.back()));
  std::set<std::uint32_t> ran;
  for (std::uint32_t r : steps.rerun) ran.insert(impl.order[r].node);
  ASSERT_TRUE(ran.count(mover));
  ASSERT_LT(ran.size(), steps.scenes[0].nodes.size());
  for (std::size_t k = 0; k < times.size(); ++k) {
    SCOPED_TRACE(k);
    const EvaluatedScene full = impl.evaluate(times[k]);
    if (k > 0) {
      EXPECT_EQ(steps.scenes[k].nodes.size(), ran.size());
      EXPECT_EQ(steps.scenes[k].time, times[k]);
    }
    for (std::uint32_t i = 0; i < full.nodes.size(); ++i) {
      const EvaluatedNode& got = steps.node(k, i);
      const EvaluatedNode& want = full.nodes[i];
      if (k > 0 && !ran.count(i)) EXPECT_EQ(&got, &steps.scenes[0].nodes[i]) << i;  // shared, not copied
      EXPECT_EQ(std::memcmp(&got.world, &want.world, sizeof want.world), 0) << i;
      EXPECT_EQ(std::memcmp(&got.properties, &want.properties, sizeof want.properties), 0) << i;
      EXPECT_EQ(got.visible, want.visible) << i;
      EXPECT_EQ(std::bit_cast<std::uint64_t>(got.opacity), std::bit_cast<std::uint64_t>(want.opacity)) << i;
      EXPECT_EQ(got.geometry.kind, want.geometry.kind) << i;
      EXPECT_EQ(got.geometry.resource, want.geometry.resource) << i;
      EXPECT_EQ(std::memcmp(&got.bounds, &want.bounds, sizeof want.bounds), 0) << i;
    }
  }
  // The whole-scene form is the same steps, each later node in place over the first's.
  std::vector<EvaluatedScene> whole;
  impl.evaluate_steps(times, whole);
  ASSERT_EQ(whole.size(), times.size());
  for (std::size_t k = 1; k < times.size(); ++k)
    for (std::uint32_t i = 0; i < whole[k].nodes.size(); ++i)
      EXPECT_EQ(std::memcmp(&whole[k].nodes[i].world, &steps.node(k, i).world, sizeof(Mat4)), 0) << k << " " << i;
  // A held frame (before the mover starts) is the first scene alone, owning every node.
  FrameSteps held;
  impl.evaluate_steps(e->step_times(0, {8}), held);
  EXPECT_EQ(held.size(), 1u);
  EXPECT_TRUE(held.place.empty());
  EXPECT_TRUE(held.rerun.empty());
  same_as_reference("one-mover-among-still", *built);
}

TEST(StaticPathDeathTest, ALaterStepThatWouldWriteANodeItDoesNotOwnAborts) {
  // A later step's scene owns the varying steps' nodes alone: a step of any other node run in
  // it aborts at its write (StepScene::write), in every build, rather than write step 0's node.
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  Package s;
  std::uint32_t mover = 0;
  auto built = one_mover_among_still(s, mover);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  const auto times = e->step_times(5, {8});
  FrameSteps steps;
  impl.evaluate_steps(times, steps);
  ASSERT_GT(steps.size(), 1u);
  std::size_t other = 0;
  while (other < impl.order.size() && steps.place[impl.order[other].node] >= 0) ++other;
  ASSERT_LT(other, impl.order.size());
  const std::uint32_t node = impl.order[other].node;
  EXPECT_DEATH(impl.run_step(steps.step(1), other, times[1], {}),
               "a step wrote node " + std::to_string(node) + ", which its scene does not own");
  impl.run_step(steps.step(1), steps.rerun.front(), times[1], {});  // an owned node's: no abort
}

/// Whether `a` holds `b`'s steps bit for bit (node by node through FrameSteps::node).
void expect_same_steps(const FrameSteps& a, const FrameSteps& b, const std::string& at) {
  ASSERT_EQ(a.size(), b.size()) << at;
  EXPECT_EQ(a.place, b.place) << at;
  EXPECT_EQ(a.rerun, b.rerun) << at;
  for (std::size_t k = 0; k < a.size(); ++k) {
    EXPECT_EQ(a.scenes[k].time, b.scenes[k].time) << at << " step " << k;
    EXPECT_EQ(a.scenes[k].nodes.size(), b.scenes[k].nodes.size()) << at << " step " << k;
    ASSERT_EQ(a.scenes[k].reads.size(), b.scenes[k].reads.size()) << at << " step " << k;
    if (!a.scenes[k].reads.empty())
      EXPECT_EQ(std::memcmp(a.scenes[k].reads.data(), b.scenes[k].reads.data(), sizeof(double) * a.scenes[k].reads.size()),
                0)
          << at << " step " << k;
    EXPECT_EQ(a.scenes[k].has_read, b.scenes[k].has_read) << at << " step " << k;
    for (std::uint32_t i = 0; i < a.scenes[0].nodes.size(); ++i) {
      const EvaluatedNode& x = a.node(k, i);
      const EvaluatedNode& y = b.node(k, i);
      EXPECT_EQ(std::memcmp(&x.world, &y.world, sizeof y.world), 0) << at << " step " << k << " node " << i;
      EXPECT_EQ(std::memcmp(&x.properties, &y.properties, sizeof y.properties), 0) << at << " step " << k << " node " << i;
      EXPECT_EQ(x.visible, y.visible) << at << " step " << k << " node " << i;
      EXPECT_EQ(x.geometry.kind, y.geometry.kind) << at << " step " << k << " node " << i;
      EXPECT_EQ(std::memcmp(&x.bounds, &y.bounds, sizeof y.bounds), 0) << at << " step " << k << " node " << i;
    }
  }
}

// (C3, the steps' scratch) A FrameSteps evaluated again keeps its scenes' storage, step k's node
// vector included, through frames of any step count and released between them as a snapshot
// gives it back (Impl::give_steps), and holds what a fresh one would.
TEST(StaticPath, AFrameStepsEvaluatedAgainReusesItsStorageAndHoldsAFreshOnesSteps) {
  Package s;
  std::uint32_t mover = 0;
  auto built = one_mover_among_still(s, mover);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  FrameSteps reused;
  impl.evaluate_steps(e->step_times(5, {8}), reused);
  ASSERT_EQ(reused.size(), 8u);
  std::vector<const EvaluatedNode*> storage;
  for (const EvaluatedScene& sc : reused.scenes) storage.push_back(sc.nodes.data());
  // Moving (8 steps), held (one scene), one step, then moving again, each after a release.
  for (const auto& [frame, steps] : std::vector<std::pair<std::int64_t, std::uint32_t>>{
           {6, 8}, {0, 8}, {5, 1}, {7, 8}, {3, 2}, {5, 8}}) {
    const std::string at = "frame " + std::to_string(frame) + " at " + std::to_string(steps) + " steps";
    reused.release();
    for (const EvaluatedScene& sc : reused.scenes) {
      EXPECT_TRUE(sc.nodes.empty()) << at;
      EXPECT_TRUE(sc.in_frame.empty()) << at;
    }
    const auto times = e->step_times(frame, {steps});
    impl.evaluate_steps(times, reused);
    FrameSteps fresh;
    impl.evaluate_steps(times, fresh);
    expect_same_steps(reused, fresh, at);
    // Step k's storage is the one step k had at the first frame: nothing was allocated again.
    for (std::size_t k = 0; k < reused.size(); ++k) EXPECT_EQ(reused.scenes[k].nodes.data(), storage[k]) << at << " step " << k;
  }
}

// (C3, the steps' scratch) Snapshots of one evaluator taken at once each evaluate into a
// FrameSteps of their own (Impl::take_steps): a snapshot never takes one another caller holds,
// and every frame is the bytes a lone snapshot gives.
TEST(StaticPath, ConcurrentSnapshotsNeverShareAFrameSteps) {
  Package s;
  std::uint32_t mover = 0;
  auto built = one_mover_among_still(s, mover);
  ASSERT_TRUE(built);
  auto lone = evaluator(*built), shared = evaluator(*built);
  ASSERT_TRUE(lone && shared);
  const SceneEvaluator::Impl& impl = impl_of(*shared);
  const auto free_count = [&] {
    const std::lock_guard lock(impl.step_scratch.mutex);
    return impl.step_scratch.free.size();
  };
  const auto free_holds = [&](const FrameSteps* p) {
    const std::lock_guard lock(impl.step_scratch.mutex);
    return std::any_of(impl.step_scratch.free.begin(), impl.step_scratch.free.end(),
                       [&](const auto& f) { return f.get() == p; });
  };
  const std::int64_t frames = shared->duration();
  constexpr std::uint32_t kSteps = 8;
  std::vector<std::vector<std::uint8_t>> want(static_cast<std::size_t>(frames));
  for (std::int64_t f = 0; f < frames; ++f) want[std::size_t(f)] = snapshot_of(*lone, f, kSteps);

  // A caller mid-snapshot holds one: a snapshot taken meanwhile evaluates into another, which it
  // gives back released; the one held is never in the free list while it is held.
  ASSERT_EQ(free_count(), 0u);
  std::unique_ptr<FrameSteps> held = impl.take_steps();
  impl.evaluate_steps(shared->step_times(5, {kSteps}), *held);
  const std::vector<std::uint8_t> during = snapshot_of(*shared, 5, kSteps);
  EXPECT_EQ(during, want[5]);
  EXPECT_EQ(free_count(), 1u);
  EXPECT_FALSE(free_holds(held.get()));
  ASSERT_EQ(held->size(), std::size_t(kSteps));  // untouched by the snapshot taken meanwhile
  FrameSteps fresh;
  impl.evaluate_steps(shared->step_times(5, {kSteps}), fresh);
  expect_same_steps(*held, fresh, "the held steps");
  const FrameSteps* const held_at = held.get();
  impl.give_steps(std::move(held));
  EXPECT_EQ(free_count(), 2u);
  EXPECT_TRUE(free_holds(held_at));

  // Two threads, started together, snapshotting every frame each, four rounds: every snapshot
  // of every round is the lone one's (each kept, so an intermittent difference is not hidden).
  constexpr int kRounds = 4;
  std::vector<std::optional<std::vector<std::uint8_t>>> got[2];
  for (auto& g : got) g.resize(std::size_t(kRounds * frames));
  std::atomic<int> ready{0};
  std::vector<std::thread> threads;
  for (int w = 0; w < 2; ++w)
    threads.emplace_back([&, w] {
      ready.fetch_add(1);
      while (ready.load() < 2) std::this_thread::yield();
      for (int round = 0; round < kRounds; ++round)
        for (std::int64_t f = w ? frames - 1 : 0; w ? f >= 0 : f < frames; f += w ? -1 : 1) {
          ir::Diagnostics d;
          got[w][std::size_t(round * frames + f)] = shared->snapshot(f, {kSteps}, d);
        }
    });
  for (std::thread& t : threads) t.join();
  for (int w = 0; w < 2; ++w)
    for (int round = 0; round < kRounds; ++round)
      for (std::int64_t f = 0; f < frames; ++f) {
        const auto& g = got[w][std::size_t(round * frames + f)];
        ASSERT_TRUE(g.has_value()) << "thread " << w << " round " << round << " frame " << f;
        EXPECT_EQ(*g, want[std::size_t(f)]) << "thread " << w << " round " << round << " frame " << f;
      }
  EXPECT_EQ(free_count(), 2u);  // at most one a caller at once: the two already kept serve them
}

// (C12 N1, after #506) The memory a frame reuses from earlier ones (the evaluator's kept
// snapshot builder, and the later steps' node storage, which holds an earlier frame's nodes
// until a frame's own are copied in) never shows in a frame: frames taken out of order and
// again on one evaluator, a frame of fewer moving nodes and fewer draws right after one of
// more, are each the bytes a fresh evaluator gives for that frame. Every node differs from the
// others in what its varying steps do not write (its shape and paint), so a node left from an
// earlier frame in a later step's storage would show.
TEST(StaticPath, FramesOnReusedMemoryAreAFreshEvaluatorsInAnyOrder) {
  using V = S::PathVerb;
  Package s;
  Spans span{s, {}};
  int shape = 0;
  // A quadrilateral of its own and a paint of its own, per path.
  const auto own_path = [&](std::uint32_t parent) {
    const double k = 0.25 * ++shape;
    const auto p = s.path(parent, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                            {-1, -1, 1 + k, -1, 1, 1 + k, -1 - k, 1}));
    s.base(p, P::FillColor, constant({0.07 * shape, 1 - 0.05 * shape, 0.5}));
    s.base(p, P::FillOpacity, constant({0.5 + 0.03 * shape}));
    s.base(p, P::StrokeWidth, constant({0.01 * shape}));
    return p;
  };
  // Frames 2-10: eight paths under a group move, each its own way (many nodes a later step owns).
  const auto many = s.group();
  for (int k = 0; k < 8; ++k)
    s.tween(own_path(many), P::Translation, span(2, 8), constant({0, double(k), 0}),
            constant({double(k + 1), double(k) * 0.5, 0}));
  // Frames 4-12: a curve revealed by a tracker (a later step's own geometry, which changes each step).
  const auto r = tracker(s);
  s.base(r, P::Value, constant({0, 0}));
  s.tween(r, P::Value, span(4, 8), from_current(), constant({1, 0}));
  const E t = s.b.param(0);
  const E reach = read(s, r, C::Property, 0, P::Value);
  const auto plot = s.curve(0, t * reach * 2.0, sin(t * reach * 6.0), 0, 1);
  s.base(plot, P::StrokeWidth, constant({0.04}));
  s.base(plot, P::StrokeOpacity, constant({1}));
  // Frames 12-16: three paths fade out (fewer draws from there on).
  for (int k = 0; k < 3; ++k) {
    const auto p = own_path(0);
    s.base(p, P::Translation, constant({-2, double(k), 0}));
    s.tween(p, P::Opacity, span(12, 4), constant({1}), constant({0}));
  }
  // Frames 18-22: two paths move (few nodes a later step owns); held after.
  for (int k = 0; k < 2; ++k)
    s.tween(own_path(0), P::Translation, span(18, 4), constant({0, double(k), 0}), constant({1, -3, 0}));
  span.finish(26);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto reused = evaluator(*built);
  ASSERT_TRUE(reused);
  const auto fresh = [&](std::int64_t f, std::uint32_t steps) {
    auto e = evaluator(*built);
    EXPECT_TRUE(e);
    return e ? snapshot_of(*e, f, steps) : std::vector<std::uint8_t>{};
  };
  const auto draws = [](const std::vector<std::uint8_t>& b) {
    std::size_t n = 0;
    for (const auto* st : *root(b).overlay()->steps()) n += st->draws()->size();
    return n;
  };
  // The sequence crosses every span from every other, at 8, 1 and 2 steps, and takes frames again.
  const std::vector<std::pair<std::int64_t, std::uint32_t>> order{
      {6, 8},  {20, 8}, {6, 8},  {24, 8}, {14, 8}, {8, 8}, {17, 8}, {3, 1},  {9, 8},  {20, 2},
      {0, 8},  {11, 8}, {19, 8}, {5, 2},  {25, 8}, {6, 8}, {13, 8}, {7, 1},  {20, 8}, {10, 8}};
  bool fewer_after_more = false;
  std::size_t last_draws = 0;
  std::uint32_t last_steps = 0;
  for (const auto& [f, steps] : order) {
    const std::string at = "frame " + std::to_string(f) + " at " + std::to_string(steps) + " steps";
    const std::vector<std::uint8_t> want = fresh(f, steps);
    ASSERT_FALSE(want.empty()) << at;
    EXPECT_EQ(snapshot_of(*reused, f, steps), want) << at;
    const std::size_t n = draws(want);
    fewer_after_more = fewer_after_more || (steps == 8 && last_steps == 8 && n < last_draws);
    last_draws = n;
    last_steps = steps;
  }
  EXPECT_TRUE(fewer_after_more);
  // The memory was kept: one builder and one FrameSteps at rest, as snapshots ran one at a time.
  const SceneEvaluator::Impl& impl = impl_of(*reused);
  {
    const std::lock_guard lock(impl.builder_scratch.mutex);
    EXPECT_EQ(impl.builder_scratch.free.size(), 1u);
  }
  {
    const std::lock_guard lock(impl.step_scratch.mutex);
    EXPECT_EQ(impl.step_scratch.free.size(), 1u);
  }
}

}  // namespace
}  // namespace palladion::eval::test
