// Layers that stand in the world, or flat in a way of their own (package.fbs Node.world), as frames are described with them:
// where they lie, in which order, at which instants, and what is no part of the overlay then. The arithmetic itself is
// judged in cpp/eval/tests/world_layers_test.cpp; that the writer, the full evaluation and the snapshot agree, by
// expect_same and the self-check that every description here runs under.
#include <algorithm>
#include <cmath>
#include <random>

#include "compare.h"
#include "layers.h"
#include "palladion/ir/snapshot.h"
#include "world_scene.h"

namespace palladion::scene::test {
namespace {

TEST(SceneWorld, EachLiesWhereItsDistanceMovesIt) {
  World w;
  w.square(w.view);
  const auto near = w.layer(10), far = w.layer(40);
  for (const std::uint32_t l : {near, far}) w.square(l, 0.1);
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({2, 0, 20}));
  const Opened o = opened(w, 20);
  for (const std::int64_t f : {0, 5, 15}) {
    const auto d = described(o, f);
    if (!d) return;
    const double moved = std::min(1.0, double(f) / 10) * 2;
    ASSERT_EQ(d->world.size(), 2u) << f;
    // The farther first, whatever the tree says; each seen as far to the side as its depth says.
    for (std::size_t k = 0; k < 2; ++k) {
      const double depth = k == 0 ? 40 : 10;
      const SeenLayer& l = d->world[k];
      EXPECT_FLOAT_EQ(l.z, float(depth));
      ASSERT_EQ(l.seen.size(), 1u);
      EXPECT_NEAR(l.seen[0].transform[4], -moved * 20 / depth, 1e-12) << f;
      EXPECT_NEAR(l.seen[0].transform[0], 1, 1e-12);
      EXPECT_NEAR(l.seen[0].stroke_scale, 1, 1e-12);
      EXPECT_EQ(l.content->draws.size(), 2u);
    }
    ASSERT_EQ(d->overlay.size(), 1u);
    EXPECT_EQ(d->overlay[0]->draws.size(), 1u);
  }
}

TEST(SceneWorld, ItsContentHoldsWhateverTheCameraDoes) {
  World w;
  const auto l = w.layer(10);
  w.square(l, 0.1);
  w.s.tween(l, P::Opacity, w.span(0, 10), constant({0}), constant({1}));
  w.s.tween(l, P::Brightness, w.span(0, 10), constant({1}), constant({30}));
  w.s.tween(l, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({1, 1, 0}));
  w.s.tween(w.view, P::Scale, w.span(0, 10), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
  const Opened o = opened(w, 12);
  const auto a = described(o, 5), b = described(o, 11);
  if (!a || !b) return;
  ASSERT_EQ(a->world.size(), 1u);
  EXPECT_EQ(a->world[0].content->hash, b->world[0].content->hash);
  EXPECT_FLOAT_EQ(a->world[0].opacity, 0.5f);
  EXPECT_FLOAT_EQ(a->world[0].brightness, 15.5f);
  for (const Draw2* d : a->world[0].content->draws) {
    EXPECT_EQ(d->opacity, 1);
    EXPECT_EQ(d->brightness, 1);
  }
  EXPECT_TRUE(a->overlay[0]->draws.empty());
}

// Over an open shutter a frame with a layer in the world is taken once, in the middle; what it smears has its map at the
// shutter's first, middle and last instants too.
TEST(SceneWorld, AnOpenShutterGivesThreeMapsAndOneInstantOfEverythingElse) {
  World w;
  const auto l = w.layer(10), sharp = w.layer(15), still = w.square(l), flat = w.square(w.view);
  w.square(sharp), w.square(l);
  w.node(sharp).world[0]->shutter = S::LayerShutter::Sharp;
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({10, 0, 20}));
  w.s.tween(flat, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({10, 0, 0}));
  w.s.tween(still, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({10, 0, 0}));
  const Opened o = opened(w, 20);
  const auto d = described(o, 4, 8);
  if (!d) return;
  ASSERT_EQ(d->world.size(), 2u);
  const SeenLayer &s = d->world[0], &m = d->world[1];
  EXPECT_EQ(s.seen.size(), 1u);
  EXPECT_NEAR(s.seen[0].transform[4], -4.25 * 20 / 15, 1e-9);
  ASSERT_EQ(m.seen.size(), 3u);
  EXPECT_NEAR(m.seen[0].transform[4], -4.0 * 2, 1e-9);
  EXPECT_NEAR(m.seen[1].transform[4], -4.25 * 2, 1e-9);
  EXPECT_NEAR(m.seen[2].transform[4], -4.5 * 2, 1e-6);
  EXPECT_FLOAT_EQ(m.content->draws[0]->transform[4], 4.25f);
  ASSERT_EQ(d->overlay.size(), 1u);
  EXPECT_FLOAT_EQ(composed(*d->overlay[0])[0].transform[4], 4.25f);
  const auto rest = described(o, 15, 8);
  ASSERT_EQ(rest->world.size(), 2u);
  EXPECT_EQ(rest->world[1].seen.size(), 1u) << "nothing moves";
}

// A move of a group is written on each of its parts: one that takes all of them along is the layer's.
TEST(SceneWorld, AMoveOfAllItsPartsIsTheLayersAndSmearsIt) {
  const auto seen = [](bool all, bool own, double shift, void (*also)(World&, std::uint32_t) = nullptr) {
    World w;
    const auto l = w.layer(20), a = w.square(l), inner = w.s.group(l), c = w.square(l);
    w.square(inner, 0, 2);
    if (also) also(w, c);
    if (own) w.s.tween(l, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({10, 0, 0}));
    for (const auto n : {a, inner, c})
      if (n != c || all) {
        w.s.tween(n, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({shift, 0, 0}));
        w.s.tween(n, P::Angle, w.span(0, 10), constant({0}), constant({shift}));
      }
    const Opened o = opened(w, 20);
    const auto d = described(o, 4, 8);
    std::vector<std::array<double, 6>> out;
    if (d && d->world.size() == 1)
      for (const auto& m : d->world[0].seen) out.push_back(m.transform);
    return out;
  };
  EXPECT_EQ(seen(false, false, 1).size(), 1u) << "one stays behind";
  EXPECT_EQ(seen(false, false, 1, [](World& w, std::uint32_t c) { w.s.base(c, P::Visible, constant({0})); }).size(), 3u) << "and isn't shown";
  const auto turned = seen(true, false, 1);
  ASSERT_EQ(turned.size(), 3u);
  // From where they stand in the middle, at 4.25, to where they stood as it opened, at 4: back by .025 radians about (.425, 0).
  EXPECT_NEAR(turned[0][1], std::sin(-0.025), 1e-7);
  EXPECT_NEAR(turned[0][0] * 0.425 + turned[0][4], 0.4, 1e-7);
  EXPECT_NEAR(turned[1][4], 0, 1e-9);
  EXPECT_NEAR(turned[2][1], std::sin(0.025), 1e-6);
  const auto both = seen(true, true, 1);
  ASSERT_EQ(both.size(), 3u);
  EXPECT_NEAR(both[0][0] * 0.425 + both[0][4], 4.4, 1e-7);

  // Deeper parts of a tilted group move across as they move ahead.
  World w;
  const auto l = w.layer(20), tilted = w.s.group(l), c = w.square(tilted);
  w.s.base(tilted, P::Rotation, constant({0, std::sin(0.25), 0, std::cos(0.25)}));
  w.s.tween(c, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({0, 0, 10}));
  const Opened o = opened(w, 20);
  const auto d = described(o, 4, 8);
  ASSERT_TRUE(d && d->world.size() == 1);
  ASSERT_EQ(d->world[0].seen.size(), 3u);
  EXPECT_NEAR(d->world[0].seen[0].transform[4], -0.25 * std::sin(0.5), 1e-7);
}

// Under a finish a layer lies over it while it is fixed to the frame, and under it before; a frame with a world has its
// finish as it is in the middle of the shutter.
TEST(SceneWorld, WhatALayerIsUnderAFinish) {
  World w;
  w.square(w.view);
  const auto l = w.layer(10);
  w.square(l);
  w.entry(l, S::Stands::Fixed, w.span(12, 6), true);
  w.choose(l, 12, 2);
  w.s.tween(w.s.picture_finish({}), P::Bloom, w.span(0, 24), constant({0}), constant({0.75}));
  const Opened o = opened(w, 24);
  const auto before = described(o, 8, 4), after = described(o, 16, 4);
  if (!before || !after) return;
  EXPECT_TRUE(before->above_white && after->above_white);
  ASSERT_TRUE(before->finish && after->finish);
  EXPECT_FLOAT_EQ(before->finish->bloom, 8.25f / 32);
  EXPECT_FALSE(before->finish->fixed);
  EXPECT_FLOAT_EQ(after->finish->bloom, 16.0f / 32);
  ASSERT_TRUE(after->finish->fixed);
  EXPECT_EQ(after->finish->fixed->draws.size(), 1u);
  EXPECT_EQ(after->overlay[0]->draws.size(), 1u);
}

TEST(SceneWorld, ALayerPassesBetweenItsWaysOnAFrame) {
  World w;
  const auto l = w.layer(10);
  w.square(l);
  const auto then = w.span(12, 6);
  w.s.tween(w.camera, P::Translation, w.span(0, 20), constant({0, 0, 20}), constant({4, 0, 20}));
  w.entry(l, S::Stands::Fixed, then, true);
  w.choose(l, 12, 2);
  const Opened o = opened(w, 24);
  const auto before = described(o, 11, 4), after = described(o, 12, 4), later = described(o, 20, 4);
  if (!before || !after || !later) return;
  EXPECT_EQ(before->world.size(), 1u);
  ASSERT_TRUE(after->world.empty() && later->world.empty());
  // Fixed as it was seen at frame 12, and there it stays.
  const auto at = composed(*after->overlay[0]);
  ASSERT_EQ(at.size(), 1u);
  EXPECT_NEAR(at[0].transform[4], -(12.0 / 20 * 4) * 2, 1e-6);
  EXPECT_EQ(after->overlay[0]->hash, later->overlay[0]->hash);
}

TEST(SceneWorld, ASolidIsSeenThroughTheCamerasLens) {
  World w;
  w.s.mesh(0);
  w.s.base(w.camera, P::NearClip, constant({2}));
  w.s.tween(w.camera, P::LensShift, w.span(0, 4), constant({0, 0}), constant({0, 4}));
  w.s.tween(w.camera, P::Aperture, w.span(4, 4), constant({0}), constant({0.5}));
  w.s.tween(w.camera, P::FocusDistance, w.span(4, 4), constant({4}), constant({0}));
  w.span.finish(8);
  const auto built = build(w.s);
  ASSERT_TRUE(built);
  expect_same("a lens", *built);
  ir::Diagnostics d;
  Opened o;
  o.scene = OpenedScene::open(built->file, d);
  const auto at = [&](std::int64_t f) { return described(o, f)->view->steps.at(0); };
  EXPECT_FALSE(at(0).lens());
  EXPECT_EQ(at(2).shift, (Vec2{0, 0.25f})) << "in heights of the picture, which is 8 units high";
  EXPECT_EQ(at(2).aperture, 0);
  EXPECT_EQ(at(2).focus, 0) << "without a lens there is none";
  EXPECT_EQ(at(6).aperture, 0.25f);
  EXPECT_EQ(at(6).focus, 2) << "no nearer than the near clip";
  EXPECT_NE(described(o, 5)->view->hash, described(o, 6)->view->hash);
}

TEST(SceneWorld, TheLensAndTheNearFade) {
  World w;
  const auto far = w.layer(40), near = w.layer(0.75), sharp = w.layer(10), behind = w.layer(0.3);
  for (const std::uint32_t l : {far, near, sharp, behind}) w.square(l);
  w.s.base(w.camera, P::Aperture, constant({0.1}));
  w.s.base(w.camera, P::FocusDistance, constant({10}));
  const auto d = described(opened(w, 2), 0);
  if (!d) return;
  ASSERT_EQ(d->world.size(), 3u) << "what is nearer than a fortieth of the frame's distance shows nothing";
  EXPECT_FLOAT_EQ(d->world[0].blur, float(0.1 * 20 * 30 / (40 * 10)));
  EXPECT_EQ(d->world[1].blur, 0);
  EXPECT_FLOAT_EQ(d->world[2].opacity, 0.5f);
}

TEST(SceneWorld, ACloseSceneShowsItsLayers) {
  // The frame's own distance is 1, and so the fade ends at a fortieth of a unit.
  World w;
  w.node(w.camera).kind.AsCamera()->frame_distance = 1;
  const auto sharp = w.layer(0.4), near = w.layer(0.0375), far = w.layer(0.8), behind = w.layer(0.02);
  for (const std::uint32_t l : {sharp, near, far, behind}) w.square(l);
  w.s.base(w.camera, P::Aperture, constant({0.01}));
  w.s.base(w.camera, P::FocusDistance, constant({0.4}));
  const auto d = described(opened(w, 2), 0);
  if (!d) return;
  ASSERT_EQ(d->world.size(), 3u);
  EXPECT_FLOAT_EQ(d->world[0].blur, float(0.01 * 20 * 0.4 / (0.8 * 0.4)));
  EXPECT_EQ(d->world[1].blur, 0);
  EXPECT_EQ(d->world[1].opacity, 1);
  EXPECT_FLOAT_EQ(d->world[2].opacity, 0.5f);
}

// A run of frames that are proven alike is alike, though such a frame reads its layers later than its shutter's last step.
TEST(SceneWorld, FramesThatAreProvenAlikeAreAlike) {
  World w;
  const auto l = w.layer(10);
  w.square(l);
  w.square(w.view);
  w.s.tween(w.camera, P::Translation, w.span(3, 4), constant({0, 0, 20}), constant({1, 0, 20}));
  w.s.tween(w.camera, P::Translation, w.span(15, 4), constant({1, 0, 20}), constant({5, 0, 20}));
  const Opened o = opened(w, 30);
  if (!o.scene) return;
  const eval::Shutter shutter{4, 180};
  std::vector<ir::Hash> keys;
  for (std::int64_t f = 0; f < 30; ++f) keys.push_back(described(o, f, 4)->digest);
  std::size_t held = 0;
  for (std::int64_t a = 0; a < 30; ++a)
    for (std::int64_t b = a + 1; b < 30 && o.scene->holds_between(a, b, shutter); ++b, ++held) EXPECT_EQ(keys[std::size_t(a)], keys[std::size_t(b)]) << a << " " << b;
  for (const OpenedScene::Run& r : o.scene->runs(0, 30, shutter))
    for (std::int64_t f = r.first; f < r.first + r.length; ++f) EXPECT_EQ(keys[std::size_t(f)], keys[std::size_t(r.first)]) << f;
  EXPECT_GT(held, 40u);
}

// ---- refusals of a frame, by name -------------------------------------------------------------------------------------

TEST(SceneWorld, AFrameThatCannotBeShownIsNamed) {
  {
    World w;
    const auto l = w.layer(10);
    w.square(l);
    w.s.tween(l, P::Distance, w.span(0, 10), constant({10}), constant({-10}));
    const Opened o = opened(w, 20);
    EXPECT_TRUE(described(o, 2));
    EXPECT_NE(refusal(o, 8).find("distance"), std::string::npos) << refusal(o, 8);
  }
  {
    World w;
    const auto l = w.layer(10);
    w.square(l);
    w.s.tween(l, P::WorldChoice, w.span(4, 4), constant({1}), constant({0}));
    const Opened o = opened(w, 20);
    EXPECT_NE(refusal(o, 6).find("world_choice"), std::string::npos) << refusal(o, 6);
  }
  {
    World w;
    const auto l = w.layer(10), over = w.square(w.view);
    w.square(l);
    w.node(over).blend = S::BlendMode::Multiply;
    const Opened o = opened(w, 4);
    EXPECT_NE(refusal(o, 1).find("BLEND_UNSUPPORTED"), std::string::npos) << refusal(o, 1);
  }
  {
    World w;
    const auto l = w.layer(10), over = w.square(w.view);
    w.square(l);
    w.node(over).blend = S::BlendMode::Plus;  // it adds its light to a world as to anything
    EXPECT_TRUE(described(opened(w, 4), 1));
  }
}

// ---- pictures that are kept --------------------------------------------------------------------------------------------

bool kept(const OverlayStep& s) {
  return !s.draws.empty() && std::ranges::all_of(s.draws, [](const Draw2* d) { return d->picture && d->picture->kept > 0 && d->geometry.kind == GeometryRef::Kind::Whole; });
}

/// Each layer kept or not in frame `f`, from back to front; and what is kept laid out against what the frame would draw.
std::vector<bool> kept_in(const Opened& o, std::int64_t f, std::uint32_t steps = 1) {
  std::vector<bool> out;
  const auto a = described(o, f, steps, true), b = described(o, f, steps, false);
  if (!a || !b) return out;
  EXPECT_EQ(a->world.size(), b->world.size());
  for (std::size_t k = 0; k < a->world.size(); ++k) {
    const SeenLayer &x = a->world[k], &y = b->world[k];
    out.push_back(kept(*x.content));
    if (!out.back()) {
      EXPECT_EQ(x.content->hash, y.content->hash);
      continue;
    }
    std::vector<Draw2> inside;  // one of one colour is that colour, by the picture's alpha
    const Affine2d& m = x.seen[0].transform;
    for (const Draw2* d : x.content->draws)
      for (const Draw2& c : d->picture->soft->content->draws) {
        inside.push_back(c);
        if (d->picture->tinted) inside.back().color = {d->color[0], d->color[1], d->color[2], c.color[3]};
      }
    EXPECT_EQ(inside.size(), y.content->draws.size());
    if (x.content->draws.size() == 1) EXPECT_EQ(x.content->draws[0]->picture->soft->content->groups, y.content->groups);
    for (std::size_t n = 0; n < std::min(inside.size(), y.content->draws.size()); ++n) {
      const Draw2 &p = inside[n], &q = *y.content->draws[n];
      EXPECT_EQ(p.geometry.hash, q.geometry.hash);
      EXPECT_EQ(p.transform, q.transform);
      const bool clip = std::ranges::any_of(y.content->groups, [&](const DrawGroup& g) { return g.clipped && g.first == n; });
      if (!clip) EXPECT_EQ(p.color, q.color);  // a clip's shows nowhere
      EXPECT_EQ(p.stroke.has_value(), q.stroke.has_value());
      // A picture's strokes grow with it; a frame's by the scale that its map comes with.
      if (p.stroke) EXPECT_NEAR(p.stroke->width * std::hypot(m[0], m[1]), q.stroke->width * y.seen[0].stroke_scale, 1e-6);
    }
  }
  return out;
}

// ---- the writer, the snapshot and the full evaluation agree -----------------------------------------------------------

TEST(SceneWorld, EveryWayOfStandingIsTheEvaluatorsOwn) {
  World w;
  Package& s = w.s;
  const auto turn = w.span(10, 0);
  // Groups with a clip and a mask, movers, a soft picture and a gradient inside; strokes throughout.
  const auto rich = w.layer(12);
  const auto clipped = s.group(rich);
  s.pkg->composition->nodes[w.square(clipped, 0, 0.5)]->part = S::Part::Clip;
  const auto mover = w.square(clipped, 0.1);
  s.tween(mover, P::Translation, w.span(3, 10), constant({0, 0, 0}), constant({2, 0, 0}));
  const auto faded = s.group(rich);
  s.tween(faded, P::LayerOpacity, w.span(2, 6), constant({1}), constant({0.5}));
  w.square(faded, 0.05), w.square(faded);
  s.tween(faded, P::ZIndex, w.span(5, 0), constant({0}), constant({-1}));
  const auto lamp = w.square(rich);
  s.tween(lamp, P::Brightness, w.span(0, 10), constant({1}), constant({70}));
  s.base(rich, P::StrokeScale, constant({2}));
  // Between a flat start, the world and a fixed end.
  const auto passing = s.group(w.view);
  s.base(passing, P::Distance, constant({8}));
  w.entry(passing, S::Stands::World, turn);
  w.entry(passing, S::Stands::Fixed, w.span(16, 2), true);
  w.square(passing, 0.1);
  w.choose(passing, 10, 1), w.choose(passing, 16, 2);
  // One that adds and one that multiplies; opacity and brightness from above them.
  const auto above = s.group(w.view);
  s.tween(above, P::Opacity, w.span(0, 12), constant({1}), constant({0.2}));
  s.base(above, P::Brightness, constant({0.5}));
  s.base(above, P::StrokeScale, constant({1.5}));
  s.tween(above, P::Translation, w.span(0, 8), constant({0, 0, 0}), constant({0, 1, 0}));
  for (const auto mode : {S::BlendMode::Plus, S::BlendMode::Multiply}) {
    const auto l = w.layer(mode == S::BlendMode::Plus ? 9 : 14, above);
    w.square(l);
    w.node(l).blend = mode;
  }
  const auto flat = s.group(w.view);
  s.base(flat, P::Brightness, constant({0.25}));
  w.square(flat, 0.1);
  // The camera moves, turns, zooms and pulls its focus; the frame pans and zooms.
  s.tween(w.camera, P::Translation, w.span(0, 14), constant({0, 0, 20}), constant({3, 1, 18}));
  s.tween(w.camera, P::Angle, w.span(6, 10), constant({0}), constant({0.2}));
  s.tween(w.camera, P::VerticalFov, w.span(4, 6), constant({2 * std::atan(4.0 / 20)}), constant({0.3}));
  s.base(w.camera, P::Aperture, constant({0.05}));
  s.tween(w.camera, P::FocusDistance, w.span(1, 9), constant({8}), constant({14}));
  s.tween(w.view, P::Translation, w.span(2, 9), constant({0, 0, 0}), constant({1, -1, 0}));
  s.tween(w.view, P::Scale, w.span(5, 9), constant({1, 1, 1}), constant({1.4, 1.4, 1}));
  s.tween(w.view, P::StrokeScale, w.span(5, 9), constant({1}), constant({1.4}));
  w.span.finish(20);
  const auto b = build(s);
  ASSERT_TRUE(b);
  expect_same("world", *b);
}

TEST(SceneWorld, AChangeOfShapeInALayerIsTheEvaluatorsOwn) {
  // In the world, on its way from flat through the world to the frame, and flat: a square that becomes a ring, by a look of
  // that drawing's own, and then a plot far wider than the frame, which only the flat one is cut to the view in.
  using V = S::PathVerb;
  World w;
  Package& s = w.s;
  const auto ring = s.path(w.view, path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close, V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                             {-2, -2, 2, -2, 2, 2, -2, 2, -1, -1, 1, -1, 1, 1, -1, 1}));
  s.base(ring, P::Visible, constant({0}));
  const auto change = w.span(4, 9);
  const auto t = tracker(s);
  s.tween(t, P::Value, change, constant({0, 0}), constant({1, 0}));
  const E a = read(s, t, C::Property, 0, P::Value), zero = s.b.constant(0), x = s.b.param(0);
  const auto passing = s.group(w.view), flat = s.group(w.view);
  s.base(passing, P::Distance, constant({8}));
  w.entry(passing, S::Stands::World, w.span(7, 0));
  w.entry(passing, S::Stands::Fixed, w.span(16, 2), true);
  w.choose(passing, 7, 1), w.choose(passing, 16, 2);
  std::vector<std::uint32_t> nodes;
  for (const std::uint32_t parent : {w.layer(12), passing, flat}) {
    const auto node = std::uint32_t(s.pkg->composition->nodes.size());
    std::vector<S::PathSourceUnion> k(3);
    S::PathResourceT own;
    own.data = std::make_unique<S::ResourceRef>(s.ref(unit_square()));
    k[0].Set(std::move(own));
    k[1] = s.captured({node, 1}, {ring}, change, {1.0 - a, zero, zero, 1.0 - a, a, zero, zero, a});
    S::ParametricCurveT plot;
    plot.x = x.id, plot.y = sin(x).id, plot.t_min = -200, plot.t_max = 200;
    k[2].Set(std::move(plot));
    s.path_switch(parent, std::move(k));
    nodes.push_back(node);
    auto& ringed = *s.pkg->composition->nodes[node]->kind.AsPath2D()->source.AsPathSwitch()->alternates[1];
    ringed.look = std::make_unique<S::PathLookT>();
    ringed.look->fill_rule = S::FillRule::EvenOdd, ringed.look->join = S::LineJoin::Round;
    styled(s, node, 0.1);
    s.base(node, P::Choice, constant({1}));
    s.tween(node, P::Choice, w.span(4, 0), constant({1}), constant({2}));
    s.tween(node, P::Choice, w.span(18, 0), constant({2}), constant({3}));
    s.tween(node, P::FillOpacity, w.span(18, 0), constant({1}), constant({0}));
    s.tween(node, P::TrimEnd, w.span(8, 6), constant({0.4}), constant({1}));
    s.tween(node, P::Translation, w.span(3, 18), constant({0, 0, 0}), constant({1, 0.5, 0}));
  }
  s.tween(w.camera, P::Translation, w.span(0, 20), constant({0, 0, 20}), constant({2, 1, 16}));
  s.tween(w.view, P::Translation, w.span(2, 18), constant({0, 0, 0}), constant({1, -1, 0}));
  s.tween(w.view, P::Scale, w.span(2, 18), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
  w.span.finish(24);
  const auto b = build(s);
  ASSERT_TRUE(b);
  EXPECT_EQ(b->container->package()->baked()->outlines()->size(), 3u);
  expect_same("a change of shape", *b);
  ir::Diagnostics d;
  Opened o;
  o.scene = OpenedScene::open(b->file, d);
  const auto fill_of = [&](std::int64_t f) {
    const auto y = described(o, f);
    return y && !y->world.empty() ? y->world.back().content->draws.front()->fill_rule : S::FillRule(9);
  };
  EXPECT_EQ(fill_of(2), S::FillRule::NonZero);
  EXPECT_EQ(fill_of(10), S::FillRule::EvenOdd);
  const auto points = [](const OverlayStep& step) {
    std::size_t most = 0;
    for (const Draw2* x : step.draws)
      if (x->geometry.path) most = std::max(most, x->geometry.path->points.size());
    return most;
  };
  const auto y = described(o, 20);
  ASSERT_TRUE(y && !y->world.empty());
  std::size_t in_the_world = 0;
  for (const auto& l : y->world) in_the_world = std::max(in_the_world, points(*l.content));
  EXPECT_GT(in_the_world, 1000u) << "drawn whole in a layer";
}

TEST(SceneWorld, AnyTreeWithLayersIsTheEvaluatorsOwn) {
  std::size_t world = 0, shown = 0, kept = 0;
  for (std::uint32_t seed = 0; seed < (kSanitized ? 4u : 40u); ++seed) {
    std::mt19937 rng(seed);
    const auto pick = [&](int n) { return int(rng() % std::uint32_t(n)); };
    const auto real = [&](double a, double b) { return a + (b - a) * double(rng() % 1000) / 1000; };
    World w;
    Package& s = w.s;
    constexpr std::int64_t kLength = 24;
    const auto any = [&] {
      const std::int64_t from = pick(20);
      return w.span(from, pick(5) == 0 ? 0 : 1 + pick(int(kLength - from)));
    };
    const auto moving = [&](std::uint32_t n) {
      if (pick(3) == 0) s.tween(n, P::Translation, any(), constant({0, 0, 0}), constant({real(-2, 2), real(-2, 2), 0}));
      if (pick(5) == 0) s.tween(n, P::Angle, any(), constant({0}), constant({real(-1, 1)}));
      if (pick(5) == 0) s.tween(n, P::Scale, any(), constant({1, 1, 1}), constant({real(0.5, 2), pick(2) ? 1.5 : 0.7, 1}));
      if (pick(5) == 0) s.tween(n, P::Opacity, any(), constant({1}), constant({real(0, 1)}));
      if (pick(6) == 0) s.tween(n, P::StrokeScale, any(), constant({1}), constant({real(0.5, 2)}));
      if (pick(6) == 0) s.tween(n, P::Visible, any(), constant({1}), constant({0}));
      if (pick(6) == 0) s.tween(n, P::ZIndex, any(), constant({0}), constant({real(-2, 2)}));
    };
    if (pick(2)) s.tween(w.camera, P::Translation, any(), constant({0, 0, 20}), constant({real(-4, 4), real(-4, 4), real(12, 26)}));
    if (pick(3) == 0) s.tween(w.camera, P::Angle, any(), constant({0}), constant({real(-0.4, 0.4)}));
    if (pick(2)) s.base(w.camera, P::Aperture, constant({0.05}));
    if (pick(2)) s.tween(w.view, P::Translation, any(), constant({0, 0, 0}), constant({real(-2, 2), real(-2, 2), 0}));
    if (pick(2)) {
      const auto at = any();
      const double to = real(0.5, 2);
      s.tween(w.view, P::Scale, at, constant({1, 1, 1}), constant({to, to, 1}));
      s.tween(w.view, P::StrokeScale, at, constant({1}), constant({to}));
    }
    const auto fill = [&](std::uint32_t g, bool bright) {
      std::vector<std::uint32_t> groups{g};
      const bool still = pick(2);
      for (int n = 0; n < 5; ++n) {
        const std::uint32_t parent = groups[std::size_t(pick(int(groups.size())))];
        if (pick(4) == 0) {
          groups.push_back(s.group(parent));
          if (!still) moving(groups.back());
          if (pick(3) == 0 && !still) s.tween(groups.back(), P::LayerOpacity, any(), constant({1}), constant({real(0, 1)}));
          if (pick(3) == 0) s.pkg->composition->nodes[w.square(groups.back(), 0, 0.7)]->part = S::Part::Clip;
          if (pick(2)) {  // its opacity, and what reaches it from above, is its picture's
            w.node(groups.back()).isolate = true;
            if (pick(2)) s.base(groups.back(), P::Opacity, constant({real(0.2, 1)}));
            if (pick(2)) w.node(w.square(groups.back(), 0, 0.5)).blend = S::BlendMode::Multiply;
          }
          continue;
        }
        const auto d = w.square(parent, pick(2) ? 0.1 : 0);
        if (!still) moving(d);
        if (pick(4) == 0) s.base(d, P::Brightness, constant({bright || seed % 3 == 0 ? real(0, 5) : real(0, 1)}));
      }
    };
    for (int n = 0; n < 5; ++n) {
      std::uint32_t parent = w.view;
      if (pick(3) == 0) parent = s.group(w.view), moving(parent);
      const auto g = s.group(parent);
      moving(g);
      if (pick(4) == 0) {
        fill(g, false);
        continue;
      }
      s.base(g, P::Distance, constant({real(1, 40)}));
      if (pick(3) == 0) s.tween(g, P::Distance, any(), constant({real(1, 40)}), constant({real(1, 40)}));
      if (pick(4) == 0) w.node(g).blend = S::BlendMode::Plus;
      const int entries = 1 + pick(2);
      bool stands = false;
      std::vector<std::int64_t> at;
      for (int k = 0; k < entries; ++k) {
        const std::int64_t from = pick(20);
        const auto way = S::Stands(pick(3));
        stands = stands || way == S::Stands::World;
        w.entry(g, way, w.span(from, 1));
        w.node(g).world.back()->shutter = pick(2) ? S::LayerShutter::Blurred : S::LayerShutter::Sharp;
        at.push_back(from);
      }
      if (pick(2))
        s.base(g, P::WorldChoice, constant({double(1 + pick(entries))}));
      else
        w.choose(g, 1 + pick(18), 1 + pick(entries));
      fill(g, stands);
    }
    if (seed % 3 == 0) s.tween(s.picture_finish({}), P::Bloom, w.span(2, 20), constant({0}), constant({1}));
    w.span.finish(kLength);
    const auto b = build(s);
    ASSERT_TRUE(b) << seed;
    // A layer that begins to be fixed while the camera rests is where the frame had it, by another record.
    expect_same("seed " + std::to_string(seed), *b, true);
    ASSERT_FALSE(testing::Test::HasFailure()) << "seed " << seed;
    // With pictures that are kept: the same, and what a worker of its own makes of the frame.
    ir::Diagnostics d;
    Opened o;
    o.scene = OpenedScene::open(b->file, d);
    Worker worker(o.scene);
    for (std::int64_t f = 0; f < kLength; ++f) {
      ir::Diagnostics x;
      const auto y = worker.describe(f, {4, 180}, x, true);
      if (!y) continue;
      ++shown, world += !y->world.empty();
      EXPECT_EQ(y->digest, described(o, f, 4, true)->digest) << "seed " << seed << ", frame " << f;
      for (const bool one : kept_in(o, f, 4)) kept += one;
    }
    ASSERT_FALSE(testing::Test::HasFailure()) << "seed " << seed;
  }
  if (kSanitized) return;  // the reduced corpus has too few scenes for these shares
  EXPECT_GT(world, shown / 4) << "of " << shown;
  EXPECT_GT(kept, shown / 20) << "of " << shown;
}

TEST(SceneWorld, WhatHoldsStillIsKeptWhileTheCameraMoves) {
  World w;
  const auto blurred = w.layer(40), sharp = w.layer(10), busy = w.layer(5);
  for (const std::uint32_t l : {blurred, sharp, busy}) w.square(l, 0.1);
  w.s.base(blurred, P::Scale, constant({3, 3, 1}));
  w.s.base(w.camera, P::Aperture, constant({0.1}));
  w.s.base(w.camera, P::FocusDistance, expr({read(w.s, sharp, C::Seen, 6).id}));
  const auto mover = w.square(busy, 0, 0.5);
  w.s.tween(mover, P::Translation, w.span(0, 60), constant({0, 0, 0}), constant({1, 0, 0}));
  w.s.tween(w.camera, P::Translation, w.span(0, 60), constant({0, 0, 20}), constant({1, 0, 18}));
  w.s.tween(w.view, P::Scale, w.span(0, 60), constant({1, 1, 1}), constant({1.1, 1.1, 1}));
  w.s.tween(blurred, P::Opacity, w.span(20, 20), constant({1}), constant({0.2}));
  w.s.tween(blurred, P::Brightness, w.span(20, 20), constant({1}), constant({9}));
  const Opened o = opened(w, 60);
  std::shared_ptr<const PictureContent> first;
  for (std::int64_t f = 0; f < 60; f += 7) {
    // The sharp one is a square and its outline, less than two covers, and is drawn; smeared it is kept.
    EXPECT_EQ(kept_in(o, f), (std::vector<bool>{true, false, false})) << f;
    EXPECT_EQ(kept_in(o, f, 4), (std::vector<bool>{true, true, false})) << f;
    const auto d = described(o, f, 1, true);
    const auto now = d->world[0].content->draws[0]->picture->soft->content;
    if (!first) first = now;
    EXPECT_EQ(first->hash, now->hash) << "no camera is in a kept picture, nor how its layer fades and shines";
  }
}

TEST(SceneWorld, ADeepLayerIsKeptAsSeveralAndOneThatAnswersToItsSizeIsNot) {
  World w;
  const auto deep = w.layer(30), grows = w.layer(20);
  for (int n = 0; n < 60; ++n) w.square(deep);
  w.square(grows, 0.1);
  w.s.base(w.camera, P::Aperture, constant({0.1}));
  w.s.base(w.camera, P::FocusDistance, constant({10}));
  w.s.tween(grows, P::Scale, w.span(0, 40), constant({1, 1, 1}), constant({2, 2, 1}));  // its stroke keeps its width
  const Opened o = opened(w, 40);
  EXPECT_EQ(kept_in(o, 20), (std::vector<bool>{true, false}));
  EXPECT_EQ(described(o, 20, 1, true)->world[0].content->draws.size(), 2u);
}

TEST(SceneWorld, ALayerThatStandsApartIsWrittenInlineWhereAnotherStepCutsIt) {
  World w;
  const auto l = w.s.group(w.view), n = w.square(l, 0.1);
  w.entry(l, S::Stands::Fixed);
  w.s.base(l, P::WorldChoice, constant({1}));
  w.s.tween(n, P::TrimEnd, w.span(2, 3), constant({1}), constant({0.4}));  // whole at the first of frame 2's instants alone
  w.span.finish(8);
  const auto b = build(w.s);
  ASSERT_TRUE(b);
  expect_same("a trimmed path under a fixed layer", *b);
}

TEST(SceneWorld, AGlowIsDimmedWithItsLampAndByWhatItIsMadeOfNoMore) {
  for (const bool stands : {false, true}) {
    World w;
    const auto lamp = stands ? w.layer(10) : w.s.group(w.view);
    w.s.base(lamp, P::Brightness, constant({0.5}));
    const auto source = w.s.group();
    w.node(source).part = S::Part::Source;
    w.s.base(source, P::Brightness, constant({0.25}));
    w.square(source);
    for (const bool tinted : {true, false}) w.s.whole_picture(lamp, w.s.soft_picture(source, {0.2, 0.2}, tinted));
    const auto d = described(opened(w, 2), 0);
    if (!d) return;
    // The lamp's own light is the picture's in the world, and each drawing's where it is flat.
    const double own = stands ? 1 : 0.5;
    if (stands) EXPECT_FLOAT_EQ(d->world[0].brightness, 0.5f);
    const auto& draws = stands ? d->world[0].content->draws : d->overlay[0]->draws;
    ASSERT_EQ(draws.size(), 2u);
    EXPECT_FLOAT_EQ(draws[0]->brightness, float(own)) << "a glow";
    EXPECT_FLOAT_EQ(draws[1]->brightness, float(own * 0.25)) << "a blurred picture";
  }
}

// A node of a layer drawn beside another of it (Node.order_by): in the pictures that hold its place, with the light and the
// fades that its own parents give it. The same in the world, flat in a way of its own, and plain flat.
TEST(SceneWorld, WhatStandsBesideAnotherDoesSoInALayer) {
  for (const int way : {0, 1, 2}) {
    World w;
    const auto l = way == 2 ? w.layer(10) : w.s.group(w.view);
    if (way == 1) w.entry(l, S::Stands::Fixed), w.s.base(l, P::WorldChoice, constant({1}));
    w.s.base(l, P::Opacity, constant({0.8}));
    const auto a = w.s.group(l), x = w.square(a, 0, 1), b = w.s.group(l), y = w.square(b, 0, 0.9), u = w.square(b, 0, 0.8);
    w.node(a).isolate = true;
    w.node(x).blend = S::BlendMode::Multiply;
    w.s.base(a, P::Opacity, constant({0.5}));
    w.s.base(a, P::Brightness, constant({0.5}));
    w.s.base(b, P::Opacity, constant({0.7}));
    w.s.base(b, P::Brightness, constant({0.25}));
    w.s.base(u, P::Opacity, constant({0.9}));
    auto& by = w.node(u).order_by;
    by.emplace_back(a, S::OrderSide::Behind);
    by.emplace_back(x, S::OrderSide::InFront);
    for (const std::int64_t f : {2, 4}) {
      const auto at = w.s.frames(0);
      w.span.roots.push_back(w.s.seq({w.s.frames(f), at}));
      w.s.tween(u, P::Order, at, constant({double(f / 2)}), constant({double(f / 2)}));
    }
    w.span.finish(6);
    const auto built = build(w.s);
    ASSERT_TRUE(built);
    expect_same("beside another, way " + std::to_string(way), *built);
    ir::Diagnostics d;
    Opened o;
    o.scene = OpenedScene::open(built->file, d);
    const std::vector<std::uint32_t> orders[] = {{x, y, u}, {u, x, y}, {x, u, y}};
    const double up = way == 2 ? 1 : 0.8;  // the layer's own is its picture's in the world
    for (const std::int64_t f : {0, 2, 4}) {
      const auto now = described(o, f);
      if (!now) return;
      const OverlayStep& step = way == 2 ? *now->world.at(0).content : *now->overlay.at(0);
      const auto& order = orders[f / 2];
      ASSERT_EQ(step.draws.size(), 3u) << way << ", " << f;
      for (std::size_t k = 0; k < 3; ++k) {
        const Draw2& at = *step.draws[k];
        EXPECT_EQ(at.entity, o.scene->evaluator().entity(order[k])) << way << ", " << f;
        EXPECT_FLOAT_EQ(at.brightness, order[k] == x ? 0.5f : 0.25f);
        // Inside the group's picture, which has the layer's opacity, it keeps what its own parents below the layer give.
        const double own = order[k] == x ? 1 : order[k] == y ? up * 0.7 : f == 4 ? 0.7 * 0.9 : up * 0.7 * 0.9;
        EXPECT_NEAR(at.opacity, own, 1e-6) << way << ", " << f << ", " << k;
      }
      ASSERT_EQ(step.groups.size(), 1u);
      EXPECT_EQ(step.groups[0].last - step.groups[0].first, f == 4 ? 2u : 1u);
      EXPECT_NEAR(step.groups[0].opacity, up * 0.5, 1e-6);
    }
  }
}

// What shines on a node drawn beside one of a picture's source is its own parents' light, which the picture follows.
TEST(SceneWorld, APictureFollowsTheLightOfWhatStandsInIt) {
  World w;
  const auto source = w.s.group();
  w.node(source).part = S::Part::Source;
  const auto x = w.square(source), b = w.s.group(), n = w.square(b, 0, 0.5);
  w.s.whole_picture(w.view, w.s.soft_picture(source, {0.2, 0.2}, false));
  w.node(n).order_by.emplace_back(x, S::OrderSide::InFront);
  w.s.base(n, P::Order, constant({1}));
  w.s.tween(b, P::Brightness, w.span(0, 4), constant({1}), constant({0}));
  const Opened o = opened(w, 6);
  if (!o.scene) return;
  Worker worker(o.scene);
  for (std::int64_t f = 0; f < 6; ++f) {
    ir::Diagnostics d;
    const auto got = worker.describe(f, {1, 360}, d);
    ASSERT_TRUE(got) << messages(d);
    ASSERT_EQ(got->overlay[0]->draws.size(), 1u);
    const PictureContent& in = *got->overlay[0]->draws[0]->picture->soft->content;
    ASSERT_EQ(in.draws.size(), 2u);
    EXPECT_FLOAT_EQ(in.draws[1].brightness, float(1 - std::min(1., double(f) / 4))) << f;
    EXPECT_EQ(got->digest, described(o, f)->digest) << f;
  }
}

/// A blurred drawing is of a layer's picture as any other; and what changes inside one, or comes and goes, changes it.
TEST(SceneWorld, ALayerWithABlurredDrawingInItIsKeptUntilThatChanges) {
  World w;
  std::vector<std::uint32_t> inner;
  const auto blurred = [&](std::uint32_t layer, bool inverse = false) {
    const auto source = w.s.group(layer);
    w.node(source).part = S::Part::Source;
    inner.push_back(w.square(source, 0.1));
    const auto soft = w.s.soft_picture(source, {0.2, 0.1}, inverse, inverse);
    return std::array{source, soft, w.s.whole_picture(layer, soft)};
  };
  std::vector<std::uint32_t> layers;
  for (int k = 0; k < 7; ++k) layers.push_back(w.layer(double(40 - k))), w.square(layers.back(), 0.1);
  std::vector<std::array<std::uint32_t, 3>> has;
  for (const std::uint32_t l : layers) has.push_back(blurred(l));
  w.s.base(w.camera, P::Aperture, constant({0.1}));
  w.s.base(w.camera, P::FocusDistance, constant({10}));
  w.s.tween(w.camera, P::Translation, w.span(0, 80), constant({0, 0, 20}), constant({1, 0, 18}));
  // The first stands still. In the others from frame 40 on, for ten frames: the drawing that is blurred, its colour, the
  // width of the blur, the picture's own place, what is shown of it, and in the last the drawing comes at frame 40.
  w.s.tween(inner[1], P::Translation, w.span(40, 10), constant({0, 0, 0}), constant({1, 0, 0}));
  w.s.tween(inner[2], P::FillColor, w.span(40, 10), constant({1, 1, 1}), constant({1, 0, 0}));
  w.s.tween(has[3][1], P::BlurSigma, w.span(40, 10), constant({0.2, 0.1}), constant({0.4, 0.1}));
  w.s.tween(has[4][1], P::Translation, w.span(40, 10), constant({0, 0, 0}), constant({1, 0, 0}));
  w.s.tween(has[5][2], P::FillOpacity, w.span(40, 10), constant({1}), constant({0.5}));
  w.s.base(inner[6], P::Visible, constant({0}));
  w.s.tween(inner[6], P::Visible, w.span(40, 0), constant({0}), constant({1}));
  const Opened o = opened(w, 80);
  if (!o.scene) return;
  const std::vector<bool> all(7, true);
  EXPECT_EQ(kept_in(o, 10), all);
  EXPECT_EQ(kept_in(o, 10, 4), all);
  EXPECT_EQ(kept_in(o, 45), (std::vector<bool>{true, false, false, false, false, false, true}));
  EXPECT_EQ(kept_in(o, 65), all);
  const auto content = [&](std::int64_t f, std::size_t k) { return described(o, f, 1, true)->world[k].content->draws[0]->picture->soft->content->hash; };
  for (std::size_t k = 0; k < 7; ++k) EXPECT_EQ(content(10, k) == content(65, k), k == 0) << k;
}

/// How deep a layer lies counts a blurred drawing where it shows, and one that is everywhere everywhere.
TEST(SceneWorld, BlurredDrawingsApartAreNoDeepLayer) {
  for (const bool apart : {true, false}) {
    World w;
    const auto layer = w.layer(30);
    w.s.base(layer, P::Angle, constant({0.3}));
    w.s.base(w.camera, P::Aperture, constant({0.1}));
    w.s.base(w.camera, P::FocusDistance, constant({10}));
    for (int n = 0; n < 60; ++n) {
      const auto source = w.s.group(layer);
      w.node(source).part = S::Part::Source;
      w.square(source, 0, 0.5);
      if (apart) w.s.base(source, P::Translation, constant({2.0 * n, 0, 0}));  // the picture lies where its source does
      w.s.base(source, P::Angle, constant({0.5}));
      w.s.whole_picture(layer, w.s.soft_picture(source, {0.05, 0.05}));
    }
    const Opened o = opened(w, 30);
    if (!o.scene) return;
    EXPECT_EQ(kept_in(o, 10), std::vector<bool>{true});
    EXPECT_EQ(described(o, 10, 1, true)->world[0].content->draws.size(), apart ? 1u : 2u);
  }
}

TEST(SceneWorld, WhatAddsLightIsNotKept) {
  World w;
  const auto plain = w.layer(40), glow = w.layer(30);
  for (const std::uint32_t l : {plain, glow}) w.s.base(l, P::Scale, constant({3, 3, 1}));
  w.s.base(w.camera, P::Aperture, constant({0.1}));
  w.square(plain), w.square(plain, 0, 0.8);
  w.square(glow);
  w.node(w.square(glow, 0, 0.8)).blend = S::BlendMode::Plus;
  EXPECT_EQ(kept_in(opened(w, 40), 10), (std::vector<bool>{true, false}));
}

TEST(SceneWorld, NoOrderCrossesALayersBorder) {
  const auto said = [](const auto& change) {
    World w;
    const auto l = w.layer(10), in = w.square(l), out = w.square(w.view), holds = w.s.group(w.view);
    w.layer(5, holds);
    const auto [node, by] = change(l, in, out, holds);
    w.node(node).order_by.emplace_back(by, S::OrderSide::InFront);
    w.span.finish(2);
    ir::Diagnostics d;
    return ir::build_package(w.s.wire(), d) ? "" : messages(d);
  };
  using U = std::uint32_t;
  EXPECT_NE(said([](U, U in, U out, U) { return std::pair(in, out); }).find("the two do not lie in one layer"), std::string::npos);
  EXPECT_NE(said([](U, U in, U out, U) { return std::pair(out, in); }).find("the two do not lie in one layer"), std::string::npos);
  EXPECT_EQ(said([](U l, U, U out, U) { return std::pair(out, l); }), "");
  EXPECT_EQ(said([](U l, U, U out, U) { return std::pair(l, out); }), "");
  EXPECT_EQ(said([](U, U, U out, U holds) { return std::pair(holds, out); }), "");
  EXPECT_EQ(said([](U, U, U out, U holds) { return std::pair(out, holds); }), "");
}

// Of layers at one distance the paint order decides, that by name too; of two at different ones the nearer covers the other,
// so that no order by name holds between them.
TEST(SceneWorld, AnOrderHoldsBetweenLayersAtOneDistance) {
  World w;
  const auto a = w.layer(10), b = w.layer(10), c = w.layer(10), flat = w.square(w.view);
  for (const std::uint32_t l : {a, b, c}) w.square(l);
  w.node(a).order_by.emplace_back(b, S::OrderSide::InFront);
  w.node(a).order_by.emplace_back(flat, S::OrderSide::InFront);
  const auto step = [&](std::int64_t f, double order) {
    const auto at = w.s.frames(0);
    w.span.roots.push_back(w.s.seq({w.s.frames(f), at}));
    w.s.tween(a, P::Order, at, constant({order}), constant({order}));
  };
  step(4, 1), step(8, 0), step(12, 1), step(16, 2), step(20, 0);
  for (const std::uint32_t l : {a, b}) w.s.tween(l, P::Distance, w.span(12, 0), constant({5}), constant({5}));
  w.s.tween(a, P::Distance, w.span(14, 0), constant({4}), constant({4}));
  const Opened o = opened(w, 24);
  if (!o.scene) return;
  const auto order = [&](std::int64_t f) {
    std::vector<std::uint32_t> out;
    if (const auto d = described(o, f))
      for (const SeenLayer& l : d->world) out.push_back(l.entity);
    return out;
  };
  const auto e = [&](std::uint32_t i) { return o.scene->evaluator().entity(i); };
  using Is = std::vector<std::uint32_t>;
  EXPECT_EQ(order(0), (Is{e(a), e(b), e(c)}));
  EXPECT_EQ(order(4), (Is{e(b), e(a), e(c)}));
  EXPECT_EQ(order(8), (Is{e(a), e(b), e(c)}));
  EXPECT_EQ(order(12), (Is{e(c), e(b), e(a)}));
  EXPECT_EQ(order(20), (Is{e(c), e(b), e(a)})) << "each at its own distance, and none by name";
  const std::string apart = refusal(o, 14), on_flat = refusal(o, 16);
  EXPECT_NE(apart.find("it stands 4.0"), std::string::npos) << apart;
  EXPECT_NE(apart.find("that one stands 5.0"), std::string::npos) << apart;
  EXPECT_NE(on_flat.find("that one is flat"), std::string::npos) << on_flat;
}

// In the world a layer is in no picture but its own, by an order neither; while it is flat an order may put it into one.
TEST(SceneWorld, ALayerInTheWorldIsInNoPictureOfOthers) {
  World w;
  const auto one = w.s.group(w.view), in = w.square(one), holds = w.s.group(w.view), l = w.s.group(holds), a = w.square(l);
  w.node(one).isolate = true;
  w.s.base(one, P::Opacity, constant({0.5}));
  w.s.base(l, P::Opacity, constant({0.5}));
  w.s.base(l, P::Distance, constant({10}));
  w.entry(l), w.entry(l, S::Stands::Fixed);
  w.node(holds).order_by.emplace_back(in, S::OrderSide::InFront);
  w.s.base(holds, P::Order, constant({1}));
  w.choose(l, 4, 1), w.choose(l, 8, 2);
  const Opened o = opened(w, 12);
  for (const std::int64_t f : {0, 8})
    if (const auto d = described(o, f)) {
      const OverlayStep& s = *d->overlay.at(0);
      ASSERT_EQ(s.draws.size(), 2u);
      EXPECT_EQ(s.draws[1]->entity, o.scene->evaluator().entity(a)) << f;
      EXPECT_FLOAT_EQ(s.draws[1]->opacity, 0.5f) << f;
      ASSERT_FALSE(s.groups.empty());
      EXPECT_EQ(std::pair(s.groups[0].first, s.groups[0].last), std::pair(0u, 2u));
      EXPECT_FLOAT_EQ(s.groups[0].opacity, 0.5f);
    }
  EXPECT_NE(refusal(o, 4).find("in the picture that node"), std::string::npos) << refusal(o, 4);

  World b;  // beside one that makes a picture of its own it is in none
  const auto x = b.layer(10), y = b.layer(10);
  b.square(x), b.square(y);
  b.node(y).isolate = true;
  b.node(x).order_by.emplace_back(y, S::OrderSide::InFront);
  b.s.base(x, P::Order, constant({1}));
  const Opened two = opened(b, 2);
  if (const auto d = described(two, 0)) EXPECT_EQ(d->world.at(1).entity, two.scene->evaluator().entity(x));
}

// A layer is drawn where the node that it is would be, and as faded, whether it lies in the frame in a way of its own or
// stands in the world among others at its distance: random trees of nodes beside one another, some of them given entries.
TEST(SceneWorld, LayersLieAmongTheRestAsTheirNodesDo) {
  const std::uint32_t seeds = kSanitized ? 6 : 60;
  std::size_t flat = 0, far = 0, refused = 0, beside = 0;
  for (std::uint32_t seed = 1; seed <= seeds; ++seed)
    for (const bool world : {false, true}) {
      const bool pictures = !world && seed % 2;  // groups that show as one
      OrderScene o = order_scene(5000 + seed, 6 + seed % 24, 8, seed % 3 == 0 && !pictures, seed % 5 == 0, pictures);  // else the view is uneven
      Package& s = *o.package;
      ir::Diagnostics d;
      Opened as_nodes;
      as_nodes.built = build(s);
      ASSERT_TRUE(as_nodes.built) << seed;
      as_nodes.scene = OpenedScene::open(as_nodes.built->file, d);
      const std::uint32_t count = std::uint32_t(o.nodes.size()), camera = s.camera();
      s.base(camera, P::VerticalFov, constant({0.4}));
      s.base(camera, P::Translation, constant({0, 0, 20}));
      std::mt19937 rng(seed);
      std::vector<char> layer(count, 0);
      for (std::uint32_t i = 1; i < count; ++i) {
        if (rng() % 2) continue;
        auto e = std::make_unique<S::WorldLayerT>();
        e->stands = world ? S::Stands::World : S::Stands::Fixed;
        e->laid_out_at = std::make_unique<S::TimeAnchor>(scene_start());
        S::NodeT& n = *s.pkg->composition->nodes[i];
        n.world.push_back(std::move(e));
        const std::size_t had = n.properties.size();
        s.base(i, P::Distance, constant({10}));
        s.base(i, P::WorldChoice, constant({1}));
        ir::Diagnostics d;
        layer[i] = bool(ir::build_package(s.wire(), d));
        if (!layer[i]) n.world.clear(), n.properties.resize(had);  // inside another, outside the view group, or beside what is inside one
      }
      const auto held = [&](std::uint32_t i) {
        for (std::int32_t a = std::int32_t(i); a >= 0; a = o.nodes[std::size_t(a)].parent)
          if (layer[std::size_t(a)]) return true;
        return false;
      };
      const auto built = build(s);
      ASSERT_TRUE(built) << seed;
      Opened of;
      of.scene = OpenedScene::open(built->file, d);
      ASSERT_TRUE(of.scene) << messages(d);
      expect_same("layers beside, " + std::to_string(seed) + (world ? ", far" : ""), *built);
      for (std::int64_t f = 0; f < o.frames; ++f) {
        const std::size_t k = std::size_t(f);
        bool crossed = false;
        for (std::uint32_t i = 0; i < count; ++i)
          if (const auto* by = o.beside(i, k)) {
            crossed = crossed || (world && layer[i] != layer[by->first] && o.shown(i, k) && o.shown(by->first, k));
            beside += layer[i] || layer[by->first];
          }
        if (crossed) {
          EXPECT_NE(refusal(of, f).find("order_by"), std::string::npos) << seed << ", " << f;
          ++refused;
          continue;
        }
        const auto got = described(of, f);
        ASSERT_TRUE(got) << seed << ", " << f;
        if (!world) {
          const auto plain = described(as_nodes, f);
          ASSERT_TRUE(plain) << seed << ", " << f;
          const OverlayStep &x = *got->overlay.at(0), &y = *plain->overlay.at(0);
          ASSERT_EQ(x.draws.size(), y.draws.size()) << seed << ", " << f;
          for (std::size_t n = 0; n < x.draws.size(); ++n) {
            EXPECT_EQ(x.draws[n]->entity, y.draws[n]->entity) << seed << ", " << f;
            EXPECT_FLOAT_EQ(x.draws[n]->opacity, y.draws[n]->opacity) << seed << ", " << f;
            EXPECT_EQ(x.draws[n]->blend, y.draws[n]->blend) << seed << ", " << f;
          }
          EXPECT_EQ(x.groups, y.groups) << seed << ", " << f;
          flat += !x.draws.empty();
          if (pictures) continue;
        }
        std::vector<std::uint32_t> want, near, drew;
        for (const std::uint32_t i : o.drawn(k)) (world && held(i) ? near : want).push_back(of.scene->evaluator().entity(i));
        for (const Draw2* x : got->overlay.at(0)->draws) drew.push_back(x->entity);
        EXPECT_EQ(drew, want) << seed << ", " << f;
        drew.clear();
        for (const SeenLayer& l : got->world)
          for (const Draw2* x : l.content->draws) drew.push_back(x->entity);
        EXPECT_EQ(drew, near) << seed << ", " << f;
        far += !near.empty();
      }
    }
  EXPECT_GT(std::min({flat, far, refused, beside}), 0u);
}

TEST(SceneWorld, TheSelfCheckComparesWhoseTheLayersDrawsAre) {
  World w;
  const auto l = w.layer(10);
  w.square(l);
  const auto d = described(opened(w, 2), 0);
  if (!d) return;
  EXPECT_EQ(detail::compare_with_oracle(*d, *d), "");
  FrameDescription other = *d;
  other.world[0].entity += 1;
  EXPECT_NE(detail::compare_with_oracle(*d, other).find("layer 0 in the world: entity"), std::string::npos);
  other = *d;
  std::vector<Draw2> draws{*d->world[0].content->draws[0]};
  draws[0].entity += 1;
  other.world[0].content = own_overlay_step(std::move(draws), {}, std::nullopt);
  EXPECT_NE(detail::compare_with_oracle(*d, other).find("layer 0 in the world, draw 0: entity"), std::string::npos);
}

TEST(SceneWorld, LaidFlatItsDrawsLieWhereTheLayersAreSeen) {
  World w;
  w.square(w.view, 0.02);
  const auto near = w.layer(10), far = w.layer(40);
  w.square(near, 0.1), w.square(far, 0.1);
  // A picture of its own in each, and one in the overlay, so that all of their places in the list move.
  const auto faded = [&](std::uint32_t parent) {
    const auto g = w.s.group(parent);
    w.node(g).isolate = true;
    w.s.base(g, P::Opacity, constant({0.5}));
    w.square(g);
  };
  faded(near), faded(w.view);
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({2, 0, 18}));
  const Opened o = opened(w, 20);
  for (const std::uint32_t steps : {1u, 4u}) {
    const auto d = described(o, 5, steps);
    ASSERT_TRUE(d);
    ASSERT_EQ(d->world.size(), 2u);
    const auto flat = laid_flat(d);
    EXPECT_TRUE(flat->world.empty());
    ASSERT_EQ(flat->overlay.size(), 1u);
    EXPECT_TRUE(validate_description(*flat, 1).items().empty()) << messages(validate_description(*flat, 1));
    const std::vector<Draw2> shown = composed(*flat->overlay[0]), own = composed(*d->overlay[0]);
    const std::size_t behind = d->world[0].content->draws.size(), before = d->world[1].content->draws.size();
    ASSERT_EQ(shown.size(), behind + before + own.size());
    // A point of each layer's draw goes where the layer's map takes it, and its stroke is as wide as it is seen.
    std::size_t at = 0;
    for (const SeenLayer& l : d->world) {
      const OverlayHeader& seen = l.seen[l.seen.size() / 2];
      for (const Draw2* c : l.content->draws) {
        const Affine2 &t = c->transform, &got = shown[at].transform;
        EXPECT_EQ(shown[at].entity, c->entity) << at;
        const Affine2d want = composed_affine(seen.transform, {t[0], t[1], t[2], t[3], t[4], t[5]});
        for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(got[k], want[k], 1e-6) << at;
        if (c->stroke) EXPECT_NEAR(shown[at].stroke->width, seen.stroke_scale * c->stroke->width, 1e-7);
        ++at;
      }
    }
    for (std::size_t k = 0; k < own.size(); ++k) {
      EXPECT_EQ(shown[at + k].transform, own[k].transform);
      EXPECT_EQ(shown[at + k].entity, own[k].entity);
    }
    const auto &groups = flat->overlay[0]->groups, &there = d->world[1].content->groups, &here = d->overlay[0]->groups;
    ASSERT_EQ(groups.size(), 2u);
    ASSERT_EQ(there.size() + here.size(), 2u);
    EXPECT_EQ(groups[0].first, behind + there[0].first);
    EXPECT_EQ(groups[0].last, behind + there[0].last);
    EXPECT_EQ(groups[1].first, behind + before + here[0].first);
    EXPECT_EQ(groups[1].last, shown.size());
  }
  World plain;
  plain.square(plain.view);
  const auto d = described(opened(plain, 2), 0);
  EXPECT_EQ(laid_flat(d), d);
}

// Whose a pixel is, neither a lamp nor an author's shader decides: without them a frame is the plain one, by its hash too.
TEST(SceneWorld, WithoutLightItsSurfacesAreThePlainOnes) {
  World plain, lit_too;
  for (World* w : {&plain, &lit_too}) w->s.mesh(0);
  lit_too.s.light();
  const auto want = described(opened(plain, 2), 0), lamp = described(opened(lit_too, 2), 0);
  ASSERT_TRUE(want && lamp && want->scene3 && lamp->scene3);
  ASSERT_EQ(lamp->scene3->lamps.size(), 1u);
  EXPECT_EQ(without_light(want), want);
  EXPECT_EQ(without_light(lamp)->scene3->hash, want->scene3->hash);
  auto worn = std::make_shared<FrameDescription>(*want);
  auto surfaces = std::make_shared<Scene3>(*want->scene3);
  BlockArray<Draw3> draws = surfaces->runs.at(0).run->draws;
  draws.at(0).shader = std::make_shared<const ShaderCall>();
  surfaces->runs[0].run = make_run3(std::move(draws));
  worn->scene3 = surfaces;
  ASSERT_TRUE(worn->scene3->runs[0].run->shaded);
  const auto got = without_light(worn);
  EXPECT_FALSE(got->scene3->runs[0].run->shaded);
  EXPECT_EQ(got->scene3->hash, want->scene3->hash);
}

TEST(SceneWorld, WithoutMaterialsASurfaceHasItsOneColourAndTheLampsStay) {
  World lit_too;
  lit_too.s.mesh(0);
  lit_too.s.light();
  const auto want = described(opened(lit_too, 2), 0);
  ASSERT_TRUE(want && want->scene3);
  EXPECT_EQ(without_materials(want), want);
  auto worn = std::make_shared<FrameDescription>(*want);
  auto surfaces = std::make_shared<Scene3>(*want->scene3);
  BlockArray<Draw3> draws = surfaces->runs.at(0).run->draws;
  draws.at(0).shader = std::make_shared<const ShaderCall>();
  auto copied = std::make_shared<Copied>();
  copied->places = std::make_shared<const eval::RowWork>();
  copied->params = {{0, 0, 0}};
  draws.at(0).copied = copied;
  surfaces->runs[0].run = make_run3(std::move(draws));
  worn->scene3 = surfaces;
  const auto got = without_materials(worn);
  const Scene3::Placed& one = got->scene3->runs[0];
  EXPECT_FALSE(one.run->shaded);
  EXPECT_EQ(one.run->draws.at(0).shader, nullptr);
  EXPECT_TRUE(one.run->draws.at(0).copied && one.run->draws.at(0).copied->params.empty()) << "no word of a shader that is gone";
  EXPECT_EQ(got->scene3->lamps.size(), 1u);
}

}  // namespace
}  // namespace palladion::scene::test
