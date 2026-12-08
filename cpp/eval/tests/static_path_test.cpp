// The static path (K1.e): a frame's snapshot is the same bytes whether its static
// steps are evaluated once or at every shutter step, and whether the overlay's steps
// are compared by value or by canonical encoding (the reference path, set_static_path).
// A generated set: static steps under moving ancestors, live and captured reads,
// constant expressions, runtime inputs with two input sets, ProgressClips reading
// their progress and their elapsed time, 3D content and an in-world card, layout
// poses, a morph and nodes that read its style; every frame of each, at 1, 2 and 8
// shutter steps.
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <string>

#include "../src/scene_impl.h"
#include "palladion/ir/hash.h"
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

// ------------------------------------------------------------------ morphs

/// A Morph path from `source` to `target` over `interval` (morph_test.cpp's).
std::uint32_t morph(Package& s, std::uint32_t source, std::uint32_t target, std::uint32_t interval) {
  S::MorphT m;
  m.source = source;
  m.target = target;
  m.interval = interval;
  S::Path2DT p;
  p.source.Set(std::move(m));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  return s.add(std::move(k), 0, "Morph");
}

void style(Package& s, std::uint32_t node, std::array<double, 3> fill, double fill_opacity,
           std::array<double, 3> stroke, double width) {
  s.base(node, P::FillColor, constant({fill[0], fill[1], fill[2]}));
  s.base(node, P::FillOpacity, constant({fill_opacity}));
  s.base(node, P::StrokeColor, constant({stroke[0], stroke[1], stroke[2]}));
  s.base(node, P::StrokeOpacity, constant({1}));
  s.base(node, P::StrokeWidth, constant({width}));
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
    const std::uint32_t iv = span(5, 20);
    const auto a = s.path(0, unit_square());
    const auto z = s.path(0, path_data({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo,
                                        S::PathVerb::Close},
                                       {0, 0, 2, 0, 1, 2}));
    style(s, a, {1, 0, 0}, 1, {0, 0, 1}, 0.04);
    style(s, z, {0, 1, 0}, 0.5, {1, 1, 0}, 0.12);
    m = morph(s, a, z, iv);
    s.tween(m, P::MorphProgress, iv, constant({0}), constant({1}));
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
    s.base(label, P::Translation, expr({(read(s, m, C::PointsBox, 3) + 1.5).id, s.b.constant(0).id,
                                        s.b.constant(0).id}));
    s.base(label, P::FillColor, constant({1, 1, 0}));
    s.base(label, P::FillOpacity, constant({1}));
    span.finish(30);
  }
};

TEST(StaticPath, AMorphAndWhatReadsItsStyle) {
  // Every frame before, through and after the morph, its first and last frames
  // included, at 1, 2 and 8 steps.
  MorphScene f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  same_as_reference("morph", *built);
}

TEST(StaticPath, AMorphRunsItsProgressStyleAndPointsAgainAndNothingElse) {
  MorphScene f;
  auto built = build(f.s);
  ASSERT_TRUE(built);
  auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  using Kind = EvalStep::Kind;
  /// The steps that run again over frame `frame`'s 8 shutter steps, by node.
  auto rerun = [&](std::int64_t frame) {
    const std::vector<std::int64_t> times = e->step_times(frame, 8);
    std::map<std::uint32_t, std::set<std::pair<Kind, P>>> out;
    for (std::uint32_t k : impl.varying_steps(times.front(), times.back())) {
      const EvalStep& step = impl.order[k];
      out[step.node].insert({step.kind, step.kind == Kind::Property ? step.property : P::Translation});
    }
    return out;
  };
  const std::set<std::pair<Kind, P>> morphing = {
      {Kind::Property, P::MorphProgress}, {Kind::Property, P::FillColor},   {Kind::Property, P::FillOpacity},
      {Kind::Property, P::StrokeColor},   {Kind::Property, P::StrokeOpacity}, {Kind::Property, P::StrokeWidth},
      {Kind::Geometry, P::Translation}};
  // Inside the morph: the morph's progress, its five style steps and its points; the live
  // readers' reading steps (their paint, for the opacity; their transform, for the
  // label); the still square and the capture held by its ProgressClip run nothing again.
  for (const std::int64_t frame : {5, 12, 24}) {
    SCOPED_TRACE(frame);
    auto steps = rerun(frame);
    EXPECT_EQ(steps[f.m], morphing);
    EXPECT_EQ(steps.count(f.still), 0u);
    EXPECT_EQ(steps.count(f.captured), 0u);
    EXPECT_TRUE(steps[f.fill].count({Kind::Property, P::FillColor}));
    EXPECT_TRUE(steps[f.dimmed].count({Kind::Property, P::Opacity}));
    EXPECT_TRUE(steps[f.dimmed].count({Kind::Paint, P::Translation}));
    EXPECT_TRUE(steps[f.label].count({Kind::Property, P::Translation}));
    EXPECT_TRUE(steps[f.label].count({Kind::Transform, P::Translation}));
  }
  // Before it and after it, the morph holds: no step of it runs again.
  for (const std::int64_t frame : {0, 4, 25, 29}) {
    SCOPED_TRACE(frame);
    EXPECT_EQ(rerun(frame).count(f.m), 0u);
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
  EXPECT_EQ(fields(ir::object_of<S::Draw2D>()), (Ids{1, 2, 3, 4, 5, 6, 7, 8}));
  EXPECT_EQ(fields(ir::object_of<S::PathGeometry>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::InlinePath>()), (Ids{0, 1}));
  EXPECT_EQ(fields(ir::object_of<S::SolidPaint>()), (Ids{0}));
  EXPECT_EQ(fields(ir::object_of<S::Stroke>()), (Ids{0, 1, 2, 3}));
}

}  // namespace
}  // namespace palladion::eval::test
