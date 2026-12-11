// The static path (K1.e): a frame's snapshot is the same bytes whether its static
// steps are evaluated once or at every shutter step, and whether the overlay's steps
// are compared by value or by canonical encoding (the reference path, set_static_path).
// A generated set: static steps under moving ancestors, live and captured reads (in
// the world and in a moving frame), constant expressions, runtime inputs with two input sets, ProgressClips reading
// their progress and their elapsed time, 3D content and an in-world card, layout
// poses and travels; every frame of each, at 1, 2 and 8 shutter steps.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include "../src/scene_impl.h"
#include "palladion/ir/hash.h"
#include "hand_glyphs.h"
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
void same_as_reference(const std::string& name, const Built& built, std::span<const double> inputs = {}) {
  auto e = evaluator(built, inputs);
  ASSERT_TRUE(e);
  std::vector<std::uint8_t> all;
  int moving = 0;  // frames whose overlay keeps more than one step: the set exercises both paths
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      ir::Diagnostics d, r;
      const auto got = e->snapshot(f, steps, d);
      set_static_path(false);
      const auto want = e->snapshot(f, steps, r);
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
  std::printf("static-path digest %s: %s (%d frames with overlay steps)\n", name.c_str(),
              ir::blake3(all).hex().c_str(), moving);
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

TEST(StaticPath, ConstantExpressionsAndRuntimeInputs) {
  Package s;
  Spans span{s, {}};
  const E k = s.slider("k");
  const auto a = s.path(0, unit_square());
  s.base(a, P::Translation, expr({(k * 2.0).id, s.b.constant(1).id, s.b.constant(0).id}));
  s.base(a, P::Opacity, expr({sqrt(s.b.constant(0.25)).id}));
  const E t = s.b.param(0);
  s.curve(0, t, sin(t * 3.0) * k, 0, 2);                  // static for a given input
  s.curve(0, t, sin(t * 3.0 + s.b.time()) * k, 0, 2);    // moving
  const auto b = s.path(0, unit_square());
  s.tween(b, P::Translation, span(10, 10), constant({0, 0, 0}), expr({k.id, k.id, s.b.constant(0).id}));
  span.finish(30);
  auto built = build(s);
  ASSERT_TRUE(built);
  const double low[1] = {0.25}, high[1] = {0.75};
  same_as_reference("inputs-low", *built, low);
  same_as_reference("inputs-high", *built, high);
}

TEST(StaticPath, ExpressionPaths) {
  // An ExprPath's points: constant, a runtime input's (realized once), and time's
  // (realized at each instant, the geometry step varying through its own points).
  using PV = S::PathVerb;
  Package s;
  Spans span{s, {}};
  const E k = s.slider("k");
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
  const double low[1] = {0.25}, high[1] = {0.75};
  same_as_reference("expr-paths-low", *built, low);
  same_as_reference("expr-paths-high", *built, high);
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
      return *drawn_path(impl_of(*e), e->evaluate(flicks).nodes[plot], plot);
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
      const auto times = e->step_times(f, 8);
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
    s.surface(0, u, v, u * s.slider("h"));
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

TEST(StaticPath, AnUnresolvedCurveIsNamedAtEveryStep) {
  // A still curve the sampler cannot resolve (scene_test.cpp's oscillation): a held
  // frame names it at each shutter step's time, as the reference path does.
  Package s;
  const E t = s.b.param(0);
  s.curve(0, t, sin(t * std::ldexp(3.141592653589793, 20)), 0, 1);
  s.t().root = s.frames(3);
  auto built = build(s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::uint32_t steps : {1u, 8u}) {
    ir::Diagnostics d, r;
    EXPECT_FALSE(e->snapshot(1, steps, d));
    set_static_path(false);
    EXPECT_FALSE(e->snapshot(1, steps, r));
    set_static_path(true);
    EXPECT_EQ(messages(d), messages(r));
    EXPECT_EQ(d.items().size(), steps);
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
  const auto times = e.step_times(f, 8);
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
  EXPECT_EQ(fields(ir::object_of<S::OverlayStep>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::Draw2D>()), (Ids{1, 2, 3, 4, 5, 6, 7, 8, 9}));
  EXPECT_EQ(fields(ir::object_of<S::PathGeometry>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::InlinePath>()), (Ids{0, 1}));
  EXPECT_EQ(fields(ir::object_of<S::SolidPaint>()), (Ids{0}));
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
    const auto times = e->step_times(f, 8);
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

}  // namespace
}  // namespace palladion::eval::test
