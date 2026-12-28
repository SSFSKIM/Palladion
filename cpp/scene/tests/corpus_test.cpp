// N1's corpus (the plan's D9): a named fixture for each branch of the two mirrors (the record
// writer, writer.cpp; the analysis of what varies, varies.cpp), each compared with the present
// evaluator in every mode of `--all-modes` (corpus.h expect_same).
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <set>
#include <string_view>

#include "corpus.h"
#include "frame_light.h"   // eval::kDaylight
#include "k5d_clip_fixtures.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/scene_cache.h"
#include "program.h"     // Varies (the stepped spans)
#include "scene_impl.h"  // eval::switched_draws, K5.d's count (tests)
#include "hand_glyphs.h"
#include "view_group_scene.h"

namespace palladion::scene::test {
namespace {

using V = S::PathVerb;

/// Varies::changes_of against the steps that vary, on every fixture: wherever a node's transform, paint or geometry varies
/// from one frame to the next, one of the node's changes lies between the two. Not where the node's own time goes back
/// between them (a loop): a step is then asked over all that lies between, the loop's end too, which no frame shows.
void expect_changes_told(const std::string& name, const OpenedScene& o) {
  using Kind = scene::detail::EvalStep::Kind;
  const scene::detail::EvalImpl& e = *o.impl().e;
  const scene::detail::Varies& v = *o.impl().varies;
  std::vector<std::uint32_t> nodes(e.nodes.size()), steps;
  for (std::uint32_t i = 0; i < nodes.size(); ++i) nodes[i] = i;
  const auto changes = v.changes_of(nodes);
  auto scratch = v.scratch();
  for (std::int64_t f = 0; f < e.duration; ++f) {
    const auto span = scene::detail::Span::between(e.grid.frame_start(f), e.grid.frame_start(f + 1));
    v.steps(span, scratch, steps);
    const auto from = e.domain_spans(span.t0, span.t0), to = e.domain_spans(span.t1, span.t1);
    for (const std::uint32_t s : steps) {
      const auto& step = e.order[s];
      if (step.kind != Kind::Transform && step.kind != Kind::Paint && step.kind != Kind::Geometry) continue;
      if (const std::uint32_t d = from.empty() ? 0 : e.domain_of[step.node]; d != 0 && to[d].first < from[d].first) continue;
      const auto& its = changes[step.node];
      EXPECT_TRUE(its.always || std::ranges::any_of(its.at, [&](const auto& c) { return c.first <= span.t1 && span.t0 < c.last; }))
          << name << ": node " << step.node << ", kind of step " << int(step.kind) << ", frame " << f;
    }
  }
}
[[maybe_unused]] const bool told = (also_expected = expect_changes_told, true);

TEST(SceneCorpus, FillAndStroke) {
  Package s;
  Spans span{s, {}};
  const auto a = s.path(0, unit_square(), S::FillRule::EvenOdd);
  styled(s, a);
  s.tween(a, P::FillOpacity, span(5, 10), constant({1}), constant({0}));     // a fill that stops showing
  s.tween(a, P::StrokeWidth, span(10, 10), constant({0.05}), constant({0}));  // a stroke that does
  s.tween(a, P::FillColor, span(0, 8), constant({0.2, 0.4, 0.8}), constant({0.9, 0.1, 0.1}));
  const auto b = s.path(0, unit_square());
  styled(s, b, 0.08, 0);  // stroke only
  s.tween(b, P::Translation, span(3, 6), constant({0, 0, 0}), constant({1, 0.5, 0}));
  s.tween(b, P::Opacity, span(12, 4), constant({1}), constant({0.25}));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("fill-and-stroke", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_EQ(o->counts().inexact_nodes, 0u);  // the walk without D19 (Writer::overlay_step_exact)
}

// C2's gradients: one definition two draws use, its end, a stop's place, its colour and its alpha each animated over
// its own frames; a still one; a box that follows a moving shape; under a view group that zooms past K5.d's switch.
TEST(SceneCorpus, GradientsWhoseEveryNumberMoves) {
  for (const bool zoom : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    if (zoom) {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    const auto stops = s.stop_list({{0, {1, 0, 0}}, {0.5, {0, 1, 0}, 0.5}, {1, {0, 0, 1}}});
    const auto moving = s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0}, S::Spread::Reflect);
    const auto rings = s.gradient<S::RadialGradientT>(s.stop_list({{0, {1, 1, 0}}, {1, {0, 1, 1}}}), {0.5, 0.5, 0}, {0.5, 0.5, 0.5});
    s.tween(moving, P::GradientTo, span(1, 4), constant({1, 0, 0}), constant({0.5, 0.5, 0}));
    s.tween(stops + 2, P::StopOffset, span(6, 3), constant({0.5}), constant({0.9}));
    s.tween(stops + 2, P::FillColor, span(10, 3), constant({0, 1, 0}), constant({1, 1, 1}));
    s.tween(stops + 1, P::Opacity, span(14, 3), constant({1}), constant({0}));
    const auto a = s.path(view, unit_square()), b = s.path(view, unit_square()), still = s.path(view, unit_square());
    for (const auto n : {a, b, still}) styled(s, n);
    s.paint_with(a, true, moving, S::PaintUnit::Box);
    s.paint_with(b, false, moving);
    s.paint_with(still, true, rings, S::PaintUnit::Box, std::array<double, 6>{1, 0.25, 0, 1, 0, 0});
    const E grown = 1.0 + s.b.time(), zero = s.b.constant(0);
    using V = S::PathVerb;
    const auto shape = s.expr_path(view, path_verbs({V::MoveTo, V::LineTo, V::QuadTo, V::Close}),
                                   {zero, zero, grown, zero, grown, grown, zero, s.b.constant(1)});
    styled(s, shape);
    s.paint_with(shape, true, rings, S::PaintUnit::Box);
    s.tween(b, P::Translation, span(12, 5), constant({0, 0, 0}), constant({0.5, 0, 0}));
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(zoom ? "gradients-zoomed" : "gradients", *built);
    if (zoom) continue;
    // Two draws of one definition hold one stop list; in the frames in which it stands still it has one hash.
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    const auto lists = [&](std::int64_t f) {
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      std::vector<std::shared_ptr<const StopList>> out;
      if (desc)
        for (const Draw2* r : desc->overlay[0]->draws)
          if (r->gradient) out.push_back(r->gradient->stops);
      return out;
    };
    const auto first = lists(3), second = lists(4), third = lists(8);
    ASSERT_EQ(first.size(), 4u);
    EXPECT_EQ(first[0], first[1]);
    EXPECT_EQ(first[2], first[3]);
    EXPECT_NE(first[0], first[2]);
    EXPECT_EQ(first[0]->hash, second[0]->hash);
    EXPECT_NE(first[0]->hash, third[0]->hash);
    EXPECT_EQ(first[2]->hash, third[2]->hash);
  }
}

// Every blend mode without 3D, on moving and on still draws, drawn or hidden; and Plus beside a mesh. A step lies on
// the background exactly where a draw shown in the frame blends and the frame has no 3D.
TEST(SceneCorpus, BlendModes) {
  for (const std::string name : {"blends", "blends-3d", "blends-zoomed"}) {
    const bool solid = name == "blends-3d";
    Package s;
    Spans span{s, {}};
    s.pkg->composition->background = std::make_unique<S::Vec3>(0.1, 0.2, 0.3);
    const auto view = s.group();
    if (name == "blends-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(2, 12), constant({1, 1, 1}), constant({1.5, 1.5, 1}));
    }
    if (solid) {
      s.mesh(0);
      s.base(s.camera(), P::Translation, constant({0, -5, 0}));
    }
    styled(s, s.path(view, unit_square()));
    const int last = solid ? 1 : int(S::BlendMode::MAX);
    std::vector<std::uint32_t> nodes;
    for (int m = 1; m <= last; ++m) {
      const auto n = s.path(view, unit_square());
      styled(s, n, 0, 1);
      s.pkg->composition->nodes[n]->blend = S::BlendMode(m);
      nodes.push_back(n);
      if (m % 2) s.tween(n, P::Translation, span(m, 3), constant({0, 0, 0}), constant({0.5, 0.25, 0}));
    }
    // All hidden from frame 12 on: the frame no longer blends.
    const E shown = select(lt(s.b.time(), s.b.constant(12.0 / 60)), s.b.constant(1.0), s.b.constant(0.0));
    for (const auto n : nodes) s.base(n, P::Visible, expr({shown.id}));
    span.finish(16);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    for (const std::int64_t f : {0, 5, 11, 12, 15}) {
      const auto desc = w.describe(f, {1}, d);
      ASSERT_TRUE(desc) << messages(d);
      EXPECT_EQ(desc->overlay[0]->base.has_value(), !solid && f < 12) << "frame " << f;
    }
  }
}

// Groups over draws that hold and draws that move: a fade over still ones, a clip that moves, empties and hides, a mask
// that comes and goes, a node that changes its place among its siblings (and never passes the clip or the mask), and
// all of it under a view group that zooms past K5.d's switch, where a clip far off the view is left out of its record.
// The same on a card in the world, whose content has its groups.
TEST(SceneCorpus, GroupsThatShowAsOne) {
  for (const std::string name : {"groups", "groups-moving", "groups-zoomed", "groups-on-a-card", "groups-on-a-card-that-fades"}) {
    const bool moving = name != "groups", card = name.starts_with("groups-on-a-card"), fades = name.ends_with("fades");
    Package s;
    Spans span{s, {}};
    if (card) s.base(s.camera(), P::Translation, constant({0, -5, 0}));
    const auto view = card ? s.group(0, S::Embedding::PlanarInWorld) : s.group();
    if (name == "groups-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    auto& nodes = s.pkg->composition->nodes;
    const auto shape = [&](std::uint32_t parent) {
      const auto n = s.path(parent, unit_square());
      styled(s, n);
      return n;
    };
    shape(view);
    const auto faded = s.group(view);
    shape(faded), shape(faded);
    s.tween(faded, P::LayerOpacity, span(2, 6), constant({1}), constant({0.25}));
    if (fades) s.tween(view, P::LayerOpacity, span(16, 4), constant({1}), constant({0.5}));  // once all else on it stands still
    const auto cut = s.group(view);
    const auto low = shape(cut), high = shape(cut);
    s.base(high, P::ZIndex, constant({2}));
    const auto clip = shape(cut);
    nodes[clip]->part = S::Part::Clip;
    const auto mask = s.group(cut);
    nodes[mask]->part = S::Part::Mask;
    nodes[cut]->mask_kind = S::MaskKind::Luminance;
    shape(mask), shape(mask);
    nodes[cut]->blend = S::BlendMode::Multiply;
    const auto inner = s.group(cut);
    nodes[inner]->isolate = true;
    nodes[shape(inner)]->blend = S::BlendMode::Screen;
    if (moving) {
      s.tween(clip, P::Translation, span(1, 6), constant({0, 0, 0}), constant({3, 0, 0}));
      s.tween(clip, P::TrimEnd, span(8, 3), constant({1}), constant({0}));
      s.tween(low, P::ZIndex, span(3, 8), constant({0}), constant({5}));
      s.tween(mask, P::Opacity, span(5, 5), constant({1}), constant({0}));
      s.tween(low, P::Translation, span(2, 7), constant({0, 0, 0}), constant({2, 1, 0}));
      s.tween(cut, P::Opacity, span(4, 5), constant({1}), constant({0.5}));  // its picture's, by the mask
      s.tween(inner, P::Opacity, span(6, 5), constant({1}), constant({0.5}));
      auto box = std::make_unique<S::ReadT>();  // the mask follows what its group shows
      box->node = box->frame = cut;
      box->channel = S::ReadChannel::PointsBox;
      box->component = 3;
      s.pkg->composition->reads.push_back(std::move(box));
      const E right = s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)), none = s.b.constant(0.0);
      s.base(mask, P::Translation, expr({right.id, none.id, none.id}));
      const E at = s.b.time(), on = s.b.constant(1.0), off = s.b.constant(0.0);
      s.base(mask, P::Visible, expr({select(lt(at, s.b.constant(12.0 / 60)), on, off).id}));
      s.base(clip, P::Visible, expr({select(lt(at, s.b.constant(15.0 / 60)), on, off).id}));
    }
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    const auto of = [&](std::int64_t f) {
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      return !desc ? std::vector<DrawGroup>{} : card ? desc->scene3->cards.at(0).content->groups : desc->overlay[0]->groups;
    };
    const auto first = of(0), later = of(19);
    if (fades) {
      EXPECT_LT(of(18).at(0).opacity, of(17).at(0).opacity);
      continue;
    }
    ASSERT_EQ(first.size(), 3u);  // the fade is at 1, and nothing blends in it
    EXPECT_TRUE(first[0].clipped);
    EXPECT_EQ(first[0].mask, MaskKind::Luminance);
    EXPECT_EQ(first[0].blend, S::BlendMode::Multiply);
    EXPECT_TRUE(first[1].isolate);
    EXPECT_EQ(first[2].blend, S::BlendMode::Screen);  // of a fill and a stroke together
    ASSERT_EQ(later.size(), 4u);
    EXPECT_EQ(later[0].opacity, 0.25f);
    EXPECT_EQ(later[1].clipped, !moving);
    EXPECT_EQ(later[1].mask, moving ? MaskKind::None : MaskKind::Luminance);
  }
}

// Light worked out from a form and a lamp (C2): the form's marks follow the time and another node, the lamp moves by itself
// and with the group that holds it, one lamp lights two parts of which one stands, lights change, a piece goes away, and
// all of it is under a view group that zooms.
TEST(SceneCorpus, LightFromAFormAndALamp) {
  for (const std::string name : {"forms", "forms-zoomed"}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    if (name == "forms-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    const auto body = s.group(view), flame = s.group(view);
    const auto arm = s.path(body, unit_square()), face = s.path(view, unit_square()), wall = s.path(view, unit_square());
    styled(s, arm), styled(s, face), styled(s, wall);
    s.base(wall, P::Translation, constant({4, 0, 0}));
    const E zero = s.b.constant(0), one = s.b.constant(1), t = s.b.time();
    using Shape = S::FormShape;
    S::FormPieceT limb, cheek, heights;
    limb.from = 0, limb.to = 1, limb.flat = 0.8;
    cheek.shape = Shape::Swell, cheek.from = 2;
    heights.shape = Shape::Picture, heights.from = 3;
    heights.picture = std::make_unique<S::ResourceRef>(s.ref(eval::test::line_data(8, 2, 1)));
    heights.low = -0.2, heights.high = 0.2;
    // The hand turns with the time; the swell is gone from the 14th frame on.
    const auto form = s.form({zero.id, zero.id, zero.id, one.id, sin(t * 3.0).id, cos(t * 3.0).id, (t * 0.5).id, s.b.constant(0.4).id,
                              s.b.constant(0.3).id, zero.id, s.b.constant(-0.2).id, (s.b.constant(13.5 / 60) - t).id, zero.id, zero.id, zero.id, zero.id},
                             {limb, cheek, heights}, view);
    const auto ball = s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}});
    const auto lamp = s.form_lamp({1, 1, 2}, flame), moon = s.form_lamp({-0.5, 0.5, 0.7}, 0, S::FormLampKind::Far);
    const auto stops = s.stop_list({{0, {1, 1, 0.8}}, {0.5, {1, 0.5, 0.2}}, {1, {0.1, 0.1, 0.3}, 0}});
    const auto skin = s.form_paint(form, {0.6, 0.4, 0.3}, view), plain = s.form_paint(ball, {0.2, 0.2, 0.3}), still = s.form_paint(ball, {0.2, 0.2, 0.4});
    const auto warm = s.form_light(skin, lamp, stops, 0.2, 0.1), cold = s.form_light(skin, moon, stops, 0.5);
    s.form_light(plain, lamp, stops, 0.1, 0.3), s.form_light(still, moon, stops);
    auto& paint = *s.pkg->composition->nodes[skin]->kind.AsFormPaint();
    paint.strokes = std::make_unique<S::PaintUseT>();
    paint.strokes->node = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
    paint.stroke_reach = 0.3, paint.stroke_share = 0.5;
    s.paint_with(arm, true, skin, S::PaintUnit::User, std::array<double, 6>{0.5, 0, 0, 0.5, 0.1, 0});
    s.paint_with(face, true, plain), s.paint_with(wall, true, still);
    // The wall's light lies on a gradient that turns, the face's on its colour as it changes.
    const auto dusk = s.gradient<S::LinearGradientT>(s.stop_list({{0, {0.9, 0.4, 0.2}}, {1, {0.1, 0.2, 0.5}, 0.5}}), {0, 0, 0}, {1, 0, 0});
    auto& over = *s.pkg->composition->nodes[still]->kind.AsFormPaint();
    over.base = std::make_unique<S::PaintUseT>(), over.base->node = dusk, over.base->unit = S::PaintUnit::Box, over.shade_sheen = 0.16;
    for (const auto of : {plain, still}) {
      auto& l = *s.pkg->composition->nodes[s.form_light(of, moon, stops, 0.3, 0.2)]->kind.AsFormLight();
      l.on_base = true, l.strength = 0.9, l.power = 2.06, l.sheen = 0.08;
    }
    s.tween(dusk, P::GradientTo, span(3, 3), constant({1, 0, 0}), constant({0, 1, 0}));
    s.tween(moon, P::FillColor, span(8, 3), constant({1, 1, 1}), constant({0.5, 0.7, 1}));
    s.tween(plain, P::FillColor, span(5, 3), constant({0.2, 0.2, 0.3}), constant({0.6, 0.2, 0.3}));
    s.tween(still, P::Shade, span(11, 3), constant({1, 1, 1}), constant({0.3, 0.2, 0.4}));
    s.base(lamp, P::LampReach, constant({3}));
    s.tween(lamp, P::Translation, span(2, 4), constant({1, 1, 2}), constant({-1, 1, 2}));
    s.tween(flame, P::Translation, span(7, 3), constant({0, 0, 0}), constant({1, 0, 0}));
    s.tween(body, P::Translation, span(10, 3), constant({0, 0, 0}), constant({2, 1, 0}));
    s.tween(warm, P::LightGain, span(13, 2), constant({1}), constant({0.5}));
    s.tween(cold, P::LightAt, span(15, 2), constant({0.5}), constant({0.1}));
    s.tween(form, P::FormMelt, span(17, 2), constant({0}), constant({0.4}));
    // The arm shades the face, more and more, and fades with what holds it.
    s.cast(plain, arm, 0xFFFFFFFFu, 0.5), s.cast(plain, wall);
    s.pkg->composition->nodes[plain]->kind.AsFormPaint()->shadow_softness = 0.1;
    const auto shaded = s.form_light(plain, moon, stops, 0.4, 0.1);
    s.tween(shaded, P::LightShadowed, span(1, 4), constant({0}), constant({0.5}));
    s.tween(body, P::Opacity, span(4, 3), constant({1}), constant({0.5}));
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);

    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    const auto at = [&](std::int64_t f) {
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      std::vector<FormUse> out;
      if (desc)
        for (const Draw2* x : desc->overlay[0]->draws)
          if (x->form) out.push_back(*x->form);
      return out;
    };
    if (name == "forms-zoomed") {  // the zoom takes the wall, then the arm, off the frame
      for (const auto& [f, count] : {std::pair{0, 3u}, std::pair{6, 2u}, std::pair{10, 2u}, std::pair{19, 1u}}) EXPECT_EQ(at(f).size(), count) << f;
      continue;
    }
    const auto first = at(0), lit = at(6), held = at(10), moved = at(13), late = at(19);
    for (const auto* x : {&first, &lit, &held, &moved, &late}) ASSERT_EQ(x->size(), 3u);
    ASSERT_EQ(first[0].lights.size(), 2u);
    EXPECT_EQ(first[0].form->pieces.size(), 3u);
    EXPECT_EQ(late[0].form->pieces.size(), 2u);
    EXPECT_NEAR(late[0].form->melt, 0.4, 1e-12);
    // The paint's place takes a half of its user's lengths, so the lamp is twice as far there.
    EXPECT_EQ(first[0].lights[0].lamp, (std::array<double, 3>{1.8, 2, 4}));
    EXPECT_EQ(first[1].lights[0].lamp, (std::array<double, 3>{1, 1, 2}));
    EXPECT_EQ(first[0].lights[0].reach, 6);
    EXPECT_NEAR(lit[1].lights[0].lamp[0], -1, 1e-12);
    EXPECT_NEAR(held[1].lights[0].lamp[0], 0, 1e-12);
    EXPECT_NEAR(moved[1].lights[0].lamp[0], 0, 1e-12);   // the body moves, not the face
    EXPECT_NEAR(moved[0].lights[0].lamp[0], -4.2, 1e-12);
    EXPECT_NEAR(late[0].lights[0].gain, 0.5, 1e-12);
    EXPECT_EQ(first[0].lights[1].lamp, (std::array<double, 3>{-0.5, 0.5, 0.7}));
    EXPECT_EQ(at(15)[2].hash, late[2].hash);  // the wall stays as its gradient, the moon and the shade have left it
    EXPECT_TRUE(first[2].surface && first[2].surface->gradient && first[2].lights[1].on_base);
    EXPECT_FALSE(first[1].surface || first[1].lights[1].on_base);
    EXPECT_NE(first[2].lights[1].factor, late[2].lights[1].factor);
    EXPECT_NE(first[2].shade, late[2].shade);
    EXPECT_NE(first[0].hash, lit[0].hash);
    EXPECT_TRUE(first[1].casters.empty());  // which take nothing yet
    ASSERT_EQ(late[1].casters.size(), 1u);  // the wall has the face's own form
    EXPECT_NEAR(late[1].casters[0].alpha, 0.5, 1e-6);
    EXPECT_NEAR(late[1].casters[0].rise, 0.5, 1e-12);
    EXPECT_EQ(late[1].lights.back().shadowed, 0.5);
    EXPECT_EQ(late[1].casters[0].form->pieces.size(), 1u);
    EXPECT_NE(at(18)[1].hash, late[1].hash);  // the hand turns
  }
}

// A drawing in its own light (C2): what is in a mouth is shaded by the mouth's rim, and the mouth by its own, as it opens, is moved and
// fades, and as the lamp goes. The picture that takes the light is by what covers, another when an outline is and the same when a lamp
// or a colour is; that of the same mouth in a mirror has its light.
TEST(SceneCorpus, AHollowInItsOwnShadow) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group(), face = s.group(view), mouth = s.group(face), mirror = s.path(view, unit_square());
  const auto inside = s.path(mouth, unit_square()), tongue = s.path(mouth, unit_square());
  for (const auto n : {mirror, inside, tongue}) styled(s, n);
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto lamp = s.form_lamp({1, 1, 2}, view), candle = s.form_lamp({-1, 1, 1}, view), stops = s.stop_list({{0, {1, 1, 0.8}}, {1, {0.1, 0.1, 0.3}, 0}});
  const auto ball = s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}});
  const auto deep = s.form_paint(ball, {0.3, 0.1, 0.1}), wet = s.form_paint(ball, {0.7, 0.3, 0.3});
  const auto rim = s.soft_picture(inside, {0.05, 0.05}, true), all = s.soft_picture(mouth, {0.05, 0.05}, true);
  for (const auto paint : {deep, wet}) {
    s.base(s.form_light(paint, lamp, stops, 0.2, 0.1), P::LightShadowed, constant({0.9})), s.form_light(paint, candle, stops);
    for (const auto& [node, picture, only] : {std::tuple{inside, rim, 0xFFFFFFFFu}, std::tuple{mouth, all, candle}}) {
      auto& c = s.cast(paint, node);
      c.picture = picture, c.height = 0.4, c.inverse = true, c.lamp = only;
    }
  }
  s.paint_with(inside, true, deep), s.paint_with(tongue, true, wet), s.paint_with(mirror, true, s.soft_picture(mouth, {0.05, 0.05}));
  s.tween(lamp, P::Translation, span(2, 4), constant({1, 1, 2}), constant({-1, 1, 2}));
  s.tween(wet, P::FillColor, span(4, 3), constant({0.7, 0.3, 0.3}), constant({0.3, 0.3, 0.7}));
  s.tween(face, P::Translation, span(6, 3), constant({0, 0, 0}), constant({2, 1, 0}));
  s.tween(inside, P::Scale, span(10, 4), constant({1, 1, 1}), constant({1, 0.2, 1}));
  s.tween(tongue, P::Angle, span(13, 3), constant({0}), constant({1}));
  s.tween(face, P::Opacity, span(15, 3), constant({1}), constant({0.5}));
  s.tween(wet, P::Opacity, span(17, 2), constant({1}), constant({0.5}));
  // A light on the tongue's own colour, which lies there with less than all of it; and a badge on an image in that colour.
  for (const auto of : {wet, deep}) s.pkg->composition->nodes[s.form_light(of, candle, stops, 0.3, 0.2)]->kind.AsFormLight()->on_base = true;
  auto& print = *s.pkg->composition->nodes[deep]->kind.AsFormPaint();
  print.base = std::make_unique<S::PaintUseT>(), print.base->node = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 128}), true), print.base->unit = S::PaintUnit::Box;
  s.tween(deep, P::FillColor, span(8, 3), constant({0.3, 0.1, 0.1}), constant({0.1, 0.3, 0.1}));
  // Leaves that no frame paints: their pictures alone show them, a lit one and one that is there as far as its paint is.
  const auto leaves = s.group(view), lit = s.path(leaves, unit_square());
  s.pkg->composition->nodes[leaves]->part = S::Part::Source;
  styled(s, lit);
  const auto green = s.form_paint(ball, {0.2, 0.5, 0.2});
  s.form_light(green, lamp, stops, 0.1, 0.1);
  s.paint_with(lit, true, green);
  s.tween(green, P::Opacity, span(5, 6), constant({1}), constant({0.25}));
  s.tween(green, P::FillColor, span(15, 3), constant({0.2, 0.5, 0.2}), constant({0.5, 0.1, 0.2})), s.base(lit, P::Brightness, constant({0.5}));
  auto& shade = s.cast(wet, leaves);
  shade.picture = s.soft_picture(leaves, {0.1, 0.1}, true), shade.height = 1, shade.lamp = lamp;
  // The same leaves as glass before the other lamp: by their colours, the lit one's its own.
  auto& glass = s.cast(wet, leaves);
  glass.picture = s.soft_picture(leaves, {0.1, 0.1}), glass.height = 1, glass.lamp = candle, glass.inverse = true;
  span.finish(20);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("hollow", *built);

  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  struct Seen {
    std::shared_ptr<const FrameDescription> held;
    std::vector<const Draw2*> forms;
    std::shared_ptr<const PictureContent> own, all, mirrored;
  };
  const auto at = [&](std::int64_t f) {
    Seen out;
    out.held = w.describe(f, {1}, d);
    EXPECT_TRUE(out.held) << messages(d);
    for (const Draw2* x : out.held->overlay[0]->draws) {
      if (x->form) out.forms.push_back(x);
      if (x->picture) out.mirrored = x->picture->soft->content;
    }
    const FormUse& f0 = *out.forms.at(0)->form;
    EXPECT_EQ(f0.casters.size(), 2u);
    out.own = f0.casters.at(0).picture->soft->content, out.all = f0.casters.at(1).picture->soft->content;
    return out;
  };
  const Seen first = at(0), later = at(9), closing = at(12), turned = at(16), last = at(19);
  ASSERT_EQ(first.forms.size(), 2u);
  const FormUse& deep_ = *first.forms[0]->form;
  EXPECT_EQ(deep_.casters[0].lamp, -1);
  EXPECT_EQ(deep_.casters[1].lamp, 1);
  EXPECT_EQ(deep_.lights[1].which, 1u);
  EXPECT_TRUE(deep_.casters[0].inverse);
  EXPECT_EQ(deep_.casters[0].place, (Affine2d{1, 0, 0, 1, 0, 0}));
  ASSERT_EQ(first.own->draws.size(), 2u);  // its fill and its stroke
  ASSERT_EQ(first.all->draws.size(), 4u);
  for (const Draw2& x : first.all->draws) EXPECT_FALSE(x.form);
  EXPECT_EQ(first.own->draws[0].color, (Vec4{0, 0, 0, 1}));
  EXPECT_TRUE(first.mirrored->draws[0].form);
  // The lamp has gone, the tongue has another colour, and the face has moved: what covers is what it was.
  EXPECT_EQ(first.own, later.own);
  EXPECT_EQ(first.all, later.all);
  EXPECT_NE(first.mirrored->hash, later.mirrored->hash);
  EXPECT_NE(first.all->hash, closing.all->hash);
  EXPECT_EQ(closing.own->hash, first.own->hash);  // it grows and shrinks as its user does, whose light it is in
  EXPECT_NE(closing.all->hash, turned.all->hash);
  EXPECT_EQ(turned.own, last.own);
  EXPECT_EQ(last.all->draws[2].color[3], 0.5f);
  // A frame alone has the leaf as the film has it.
  for (const std::int64_t f : {14, 3, 9, 19}) {
    Worker alone(o);
    const auto leaf = [&](Worker& by) {
      const auto desc = by.describe(f, {1}, d);
      const Draw2* wet_ = nullptr;
      for (const Draw2* x : desc->overlay[0]->draws)
        if (x->form && x->form->casters.size() == 4) wet_ = x;
      if (wet_) {
        const FormCaster &shade = wet_->form->casters[2], &glass = wet_->form->casters[3];
        EXPECT_TRUE(shade.over_all && glass.over_all && shade.picture->tinted && !glass.picture->tinted && !glass.picture->soft->alpha);
        const Draw2 &there = shade.picture->soft->content->draws.at(0), &of = glass.picture->soft->content->draws.at(0);
        EXPECT_EQ(of.color, (f <= 15 ? Vec4{0.2f, 0.5f, 0.2f, there.color[3]} : f >= 18 ? Vec4{0.5f, 0.1f, 0.2f, there.color[3]} : of.color));
        EXPECT_EQ(there.brightness, 1);
        EXPECT_EQ(of.brightness, 0.5f);
      }
      return wet_ ? wet_->form->casters[2].picture->soft->content->draws.at(0).color[3] : -1.f;
    };
    EXPECT_EQ(leaf(alone), leaf(w)) << f;
    EXPECT_NEAR(leaf(w), f <= 5 ? 1 : f >= 11 ? 0.25 : 1 - 0.75 * double(f - 5) / 6, f <= 5 || f >= 11 ? 1e-6 : 0.2) << f;
  }
}

// A sheet shadows one lamp and filters another. Its clarity and the width of its softest picture change
// without moving the glass or the light.
TEST(SceneCorpus, GlassOverAPlane) {
  Package s;
  Spans span{s, {}};
  const auto wall = s.path(0, unit_square()), glass = s.path(0, unit_square());
  styled(s, wall), styled(s, glass);
  const E zero = s.b.constant(0), one = s.b.constant(1);
  S::FormPieceT plane;
  plane.shape = S::FormShape::Plane, plane.to = 1;
  const auto ground = s.form({zero.id, zero.id, one.id, s.b.constant(-0.25).id, zero.id, s.b.constant(0.125).id, s.b.constant(0.1).id, zero.id}, {plane});
  const auto sheet = s.form({zero.id, zero.id, one.id, s.b.constant(-1).id,
                             one.id, zero.id, zero.id, zero.id, zero.id, one.id, zero.id, zero.id, zero.id, zero.id, zero.id, one.id,
                             one.id, s.b.constant(0.02).id, s.b.constant(0.04).id, (s.b.time() + 0.5).id}, {plane});
  const auto paint = s.form_paint(ground, {0.1, 0.2, 0.3}), lamp = s.form_lamp({1, 1, 2});
  const auto stops = s.stop_list({{0, {1, 1, 1}}, {1, {0, 0, 0}, 0}});
  s.base(s.form_light(paint, lamp, stops), P::LightShadowed, constant({0.75}));
  const auto second = s.form_lamp({0, 1, 3});
  s.form_light(paint, second, stops);
  s.paint_with(wall, true, paint);
  auto& c = s.cast(paint, glass);
  c.picture = s.soft_picture(glass, {0.02, 0.02}, true), c.stands = sheet, c.lamp = lamp, c.shadow = true;
  c.softer = {s.soft_picture(glass, {0.04, 0.04}, true), s.soft_picture(glass, {0.08, 0.08}, true)};
  s.tween(c.softer.back(), P::BlurSigma, span(3, 3), constant({0.08, 0.08}), constant({0.12, 0.12}));
  auto& colour = s.cast(paint, glass);
  colour.picture = s.soft_picture(glass, {0.02, 0.02}), colour.stands = sheet, colour.lamp = second;
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("glass-over-a-plane", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::set<Hash> seen;
  for (const std::int64_t frame : {0, 6, 2}) {
    const auto desc = w.describe(frame, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const auto& f = desc->overlay[0]->draws[0]->form;
    ASSERT_TRUE(f);
    ASSERT_EQ(f->form->pieces.size(), 1u);
    const auto& p = f->form->pieces.front();
    EXPECT_EQ(p.shape, FormPiece::Shape::Plane);
    EXPECT_EQ(p.from, (std::array<double, 4>{0, 0, 1, -0.25}));
    EXPECT_EQ(p.to, (std::array<double, 4>{0, 0.125, 0.1, 0}));
    ASSERT_EQ(f->casters.size(), 2u);
    EXPECT_EQ(f->lights.at(0).shadowed, 0.75);
    const FormCaster& by = f->casters.front();
    ASSERT_TRUE(by.picture && by.stands && by.shadow && by.lamp == 0);
    EXPECT_TRUE(by.picture->tinted);
    const FormCaster& filtered = f->casters.back();
    ASSERT_TRUE(filtered.picture && filtered.stands && filtered.lamp == 1);
    EXPECT_NEAR((*filtered.stands)[19], 0.5 + double(frame) / 60, 1e-12);
    EXPECT_FALSE(filtered.picture->tinted || filtered.inverse || filtered.shadow);
    ASSERT_EQ(by.softer.size(), 2u);
    EXPECT_EQ(by.softer[0]->soft->sigma[0], 0.04);
    EXPECT_EQ(by.softer[1]->soft->sigma[0], frame == 6 ? 0.12 : 0.08);
    for (const auto& level : by.softer) EXPECT_EQ(level->soft->content, by.picture->soft->content);
    EXPECT_TRUE(seen.insert(f->hash).second);
  }
}

// Soft edges (C2): on a plain fill, an image, a gradient and a drawing at rest; wider at one place than at another, one of
// them following the time; colours by depth and grain; an edge that comes from nothing; and all of it zoomed in on.
TEST(SceneCorpus, SoftEdges) {
  for (const std::string name : {"edges", "edges-zoomed"}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    if (name == "edges-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    const auto leaf = s.path(view, unit_square()), sky = s.path(view, unit_square()), arm = s.path(view, unit_square()), wall = s.path(view, unit_square());
    for (const auto n : {leaf, sky, arm, wall}) styled(s, n);
    const auto stops = s.stop_list({{0, {1, 1, 0.8}}, {0.5, {1, 0.5, 0.2}}, {1, {0.1, 0.1, 0.3}, 0}});
    const auto grain = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
    const E zero = s.b.constant(0), one = s.b.constant(1), t = s.b.time();
    const auto corners = eval::test::linear_data(4, {-1, 1, 1, -1, -1, -1, 1, 1});
    const auto net = s.rest_mesh({-1, -1, 1, -1, 1, 1, -1, 1}, {0, 1, 2, 0, 2, 3}, {{corners, {one, zero, zero, one}}}, view);
    const auto shared = s.edge(0.4, {{-1, 0, 0}, {1, 0, 1}}), plain = s.edge(0), rubbed = s.edge(0.2);
    s.pkg->composition->nodes[shared + 1]->properties.clear();
    s.base(shared + 1, P::Translation, expr({sin(t).id, zero.id, zero.id})), s.base(shared + 1, P::EdgeSoftness, constant({0}));
    const std::array<double, 6> half{0.5, 0, 0, 0.5, 0, 0};
    const auto held = [&](std::uint32_t n, std::uint32_t e, bool grained) {
      S::EdgeT& edge = s.edge_with(n, e);
      if (!grained || edge.grain) return;
      edge.grain = std::make_unique<S::PaintUseT>();
      edge.grain->node = grain;
      edge.grain->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(half));
      s.base(e, P::Grain, constant({0.5}));
    };
    held(leaf, shared, true);
    const auto held_grain = std::make_unique<S::PaintUseT>(*s.pkg->composition->nodes[shared]->kind.AsEdge()->grain);
    held(sky, shared, true), held(wall, plain, false), held(arm, rubbed, true);
    s.pkg->composition->nodes[rubbed]->kind.AsEdge()->stops = stops;
    const auto fade = s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0});
    s.paint_with(sky, true, fade);
    auto& grains = s.pkg->composition->nodes[fade]->kind.AsLinearGradient()->grain;  // from nothing on
    grains = std::make_unique<S::PaintUseT>(*held_grain);
    s.tween(fade, P::Grain, span(6, 2), constant({0}), constant({0.75}));
    s.lies_on(arm, net);
    s.whole_picture(view, s.soft_picture(arm, {0.1, 0.1}));
    s.tween(plain, P::EdgeSoftness, span(4, 4), constant({0}), constant({0.3}));
    s.tween(shared + 2, P::EdgeSoftness, span(9, 2), constant({1}), constant({0.5}));
    s.tween(rubbed, P::Grain, span(12, 2), constant({0.5}), constant({0}));
    s.tween(leaf, P::Translation, span(15, 3), constant({0, 0, 0}), constant({2, 1, 0}));
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);

    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    std::vector<decltype(w.describe(0, {1}, d))> kept;
    const auto at = [&](std::int64_t f) {
      auto& desc = kept.emplace_back(w.describe(f, {1}, d));
      EXPECT_TRUE(desc) << messages(d);
      std::vector<Draw2> out;
      if (desc)
        for (const Draw2* x : desc->overlay[0]->draws)
          if (!x->stroke) out.push_back(*x);
          else EXPECT_FALSE(x->edge);
      return out;
    };
    if (name == "edges-zoomed") {  // where the geometry is re-based, so are the places and the grain
      bool rebased = false;
      for (const Draw2& x : at(19)) {
        if (x.place != Place::Own || !x.edge || x.edge->places.empty()) continue;
        rebased = true;
        const EdgePlace& p = x.edge->places[1];
        EXPECT_NEAR(x.transform[0] * p.at[0] + x.transform[2] * p.at[1] + x.transform[4], x.transform[0] * (x.entity == at(0)[0].entity ? 3 : 1), 1e-2);
      }
      EXPECT_TRUE(rebased);
      continue;
    }
    const auto first = at(0), grown = at(8), last = at(19);
    for (const auto* x : {&first, &grown, &last}) ASSERT_EQ(x->size(), 5u);
    ASSERT_TRUE(first[4].picture && first[4].picture->soft);
    EXPECT_FALSE(first[4].picture->soft->alpha);  // the colours across an edge are colours of the picture
    EXPECT_FALSE(first[3].edge);  // of no width it is as any path's
    ASSERT_TRUE(grown[3].edge);
    EXPECT_NEAR(grown[3].edge->softness, 0.3, 1e-12);
    EXPECT_EQ(first[0].edge->hash, first[1].edge->hash);
    EXPECT_NE(first[0].edge->hash, grown[0].edge->hash);
    EXPECT_EQ(first[0].edge->places[1].softness, 1);
    EXPECT_NEAR(last[0].edge->places[1].softness, 0.5, 1e-12);
    EXPECT_EQ(first[0].edge->grain.place, (Affine2d{0.25, 0, 0, -0.5, 0, 0.5}));
    ASSERT_TRUE(first[2].rest);  // its fill is one colour, and its grain lies on the drawing
    EXPECT_TRUE(first[2].edge->stops);
    EXPECT_FALSE(last[2].rest);
    EXPECT_TRUE(last[2].edge->grain.image.is_zero());
    EXPECT_FALSE(first[1].rest);
    EXPECT_TRUE(first[1].gradient->grain.image.is_zero());
    EXPECT_EQ(grown[1].gradient->grain.strength, 0.75);
    EXPECT_EQ(grown[1].gradient->grain.place, first[0].edge->grain.place);
  }
}

// Paints on drawings at rest (C2): two shapes on one net that bends with a mark, one of them moved; a picture and a grain
// there; a switch whose alternates bring their own net or paint; and all of it under a view group that zooms.
TEST(SceneCorpus, PaintsOnADrawingAtRest) {
  for (const std::string name : {"rest", "rest-zoomed"}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    if (name == "rest-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    S::NodeKindUnion kind;
    kind.Set(S::TrackerT{});
    const auto mark = s.add(std::move(kind), 0, "Tracker");
    s.base(mark, P::Value, constant({0, 0}));
    auto r = std::make_unique<S::ReadT>();
    r->node = mark, r->channel = S::ReadChannel::Property, r->property = P::Value, r->component = 0, r->frame = eval::kWorldFrame;
    s.pkg->composition->reads.push_back(std::move(r));
    const E zero = s.b.constant(0), one = s.b.constant(1), bent = s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
    const auto corners = eval::test::linear_data(4, {-1, 1, 1, -1, -1, -1, 1, 1}), upper = eval::test::linear_data(4, {0, 0, 1, 1}, true);
    const auto net = [&](float size, const E& x) {
      return s.rest_mesh({-size, -size, size, -size, size, size, -size, size}, {0, 1, 2, 0, 2, 3}, {{corners, {one, zero, zero, one}}, {upper, {x, zero}}}, view);
    };
    const auto bends = net(1, bent), stands = net(1, zero), large = net(8, bent);
    const auto outline = [&] { return s.linear(eval::test::path_verbs({S::PathVerb::MoveTo, S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::LineTo, S::PathVerb::Close}), {{corners, {one, zero, zero, one}}, {upper, {bent, zero}}}); };
    const auto source = [&] {
      S::PathSourceUnion u;
      u.Set(outline());
      return u;
    };
    const auto arm = s.path2d(view, source(), "Arm"), cuff = s.path2d(view, source(), "Cuff"), wall = s.path(view, unit_square());
    std::vector<S::PathSourceUnion> heads(3);
    for (auto& h : heads) h = source();
    const auto head = s.path_switch(view, std::move(heads));
    for (const auto n : {arm, cuff, wall, head}) styled(s, n);
    const auto stops = s.stop_list({{0, {1, 1, 0.8}}, {0.5, {1, 0.5, 0.2}}, {1, {0.1, 0.1, 0.3}, 0}});
    const auto shade = s.gradient<S::LinearGradientT>(stops, {0, 0, 0}, {1, 0, 0}), other = s.gradient<S::RadialGradientT>(stops, {0, 0, 0}, {0, 0, 1});
    const auto photo = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
    const std::array<double, 6> there{2, 0, 0, 2, -1, -1};
    s.lies_on(arm, bends), s.lies_on(cuff, bends), s.lies_on(wall, stands), s.lies_on(head, bends);
    s.paint_with(arm, true, shade, S::PaintUnit::Rest), s.paint_with(arm, false, photo, S::PaintUnit::Rest, there);
    s.paint_with(cuff, true, photo, S::PaintUnit::Rest, there), s.paint_with(wall, true, shade, S::PaintUnit::Rest);
    s.paint_with(head, true, shade, S::PaintUnit::Rest);
    auto& alternates = s.pkg->composition->nodes[head]->kind.AsPath2D()->source.AsPathSwitch()->alternates;
    alternates[1]->rest = large;
    alternates[2]->fill_paint = std::make_unique<S::PaintUseT>();
    alternates[2]->fill_paint->node = other;
    s.tween(mark, P::Value, span(2, 6), constant({0, 0}), constant({1, 0}));
    s.tween(cuff, P::Translation, span(10, 3), constant({0, 0, 0}), constant({2, 1, 0}));
    s.tween(shade, P::GradientTo, span(14, 2), constant({1, 0, 0}), constant({0.5, 0, 0}));
    s.base(head, P::Choice, constant({1}));
    for (const auto& [from, choice] : {std::pair{4, 2}, std::pair{8, 0}, std::pair{11, 3}, std::pair{17, 1}}) span.choose(head, from, choice);
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);

    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    std::vector<decltype(w.describe(0, {1}, d))> held;  // what its draws lie in
    const auto at = [&](std::int64_t f) {
      auto& desc = held.emplace_back(w.describe(f, {1}, d));
      EXPECT_TRUE(desc) << messages(d);
      std::vector<Draw2> out;
      if (desc)
        for (const Draw2* x : desc->overlay[0]->draws)
          if (x->paint != PaintKind::Solid) out.push_back(*x);
      return out;
    };
    if (name == "rest-zoomed") {  // where the geometry is re-based, so is the net, and it lies where the shape does
      bool rebased = false;
      for (const Draw2& x : at(19)) {
        ASSERT_TRUE(x.rest);
        EXPECT_EQ(x.rest->place, (Affine2d{1, 0, 0, 1, 0, 0}));
        if (x.place != Place::Own || x.rest->net->places[0][0] != -1) continue;
        rebased = true;
        EXPECT_NEAR(x.transform[1] * x.rest->corners[0][0] + x.transform[3] * x.rest->corners[0][1] + x.transform[5], -x.transform[3], 1e-3);
      }
      EXPECT_TRUE(rebased);
      continue;
    }
    const auto first = at(0), bend = at(5), none = at(9), other_paint = at(12), last = at(19);
    for (const auto* x : {&first, &bend, &other_paint, &last}) ASSERT_EQ(x->size(), 5u);  // the arm twice, the cuff, the wall, the head
    ASSERT_EQ(none.size(), 4u);
    for (const Draw2& x : first) ASSERT_TRUE(x.rest);
    EXPECT_EQ(bend[0].rest, bend[1].rest);
    EXPECT_EQ(bend[0].rest, bend[2].rest);  // one net, made once an instant
    EXPECT_NE(first[0].rest->hash, bend[0].rest->hash);
    EXPECT_EQ(first[0].rest->net->hash, last[0].rest->net->hash);
    EXPECT_EQ(first[3].rest->hash, last[3].rest->hash);
    EXPECT_EQ(last[0].rest->corners, (std::vector<Vec2>{{-1, -1}, {1, -1}, {2, 1}, {0, 1}}));
    EXPECT_EQ(first[2].picture->place[4], -1);  // where the picture lies at rest, whatever bends
    EXPECT_EQ(first[4].rest->net->hash, first[0].rest->net->hash);
    EXPECT_EQ(bend[4].rest->net->places[0], (Vec2{-8, -8}));
    EXPECT_EQ(other_paint[4].paint, PaintKind::Radial);
    EXPECT_FALSE(other_paint[4].rest);
    EXPECT_EQ(last[4].paint, PaintKind::Linear);
  }
}

// Light between the places of a lamp (C2): the lamp goes from one to the next, the light swells and goes soft, the shape
// it lies on moves, a second one uses the same light, and all of it is under a view group that zooms.
TEST(SceneCorpus, LightBetweenPlacesOfALamp) {
  for (const std::string name : {"fields", "fields-zoomed"}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    if (name == "fields-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    const auto face = s.path(view, unit_square()), hand = s.path(view, unit_square());
    styled(s, face), styled(s, hand);
    const auto light = s.field_paint(s.stop_list({{0, {1, 1, 0.8}}, {0.5, {1, 0.5, 0.2}}, {1, {0.1, 0.1, 0.3}, 0}}), {4, 4}, view);
    const auto a = s.field_set(light, eval::test::line_data(8, 4, 1), {-100, 100}, 1), b = s.field_set(light, eval::test::line_data(16, 4, 3), {-100, 100}, 0);
    auto& paint = *s.pkg->composition->nodes[light]->kind.AsFieldPaint();
    paint.grain = std::make_unique<S::PaintUseT>();
    paint.grain_strength = 0.5;
    paint.grain->node = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 255}));
    auto& paper = *s.pkg->composition->nodes[paint.grain->node]->kind.AsImagePaint();
    paper.wrap_u = S::Spread::Repeat, paper.wrap_v = S::Spread::Reflect;
    s.paint_with(face, true, light, S::PaintUnit::User, std::array<double, 6>{0.5, 0, 0, 0.5, -1, -1});
    s.paint_with(hand, true, light, S::PaintUnit::Box);
    s.tween(a, P::FieldWeight, span(2, 6), constant({1}), constant({0}));
    s.tween(b, P::FieldWeight, span(2, 6), constant({0}), constant({1}));
    s.tween(light, P::FieldOffset, span(9, 3), constant({0}), constant({0.5}));
    s.tween(light, P::FieldSoftness, span(12, 3), constant({0}), constant({1}));
    s.tween(face, P::Translation, span(15, 3), constant({0, 0, 0}), constant({3, 1, 0}));
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);

    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    const auto at = [&](std::int64_t f) {
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      std::vector<FieldUse> out;
      if (desc)
        for (const Draw2* x : desc->overlay[0]->draws)
          if (x->field) out.push_back(*x->field);
      return out;
    };
    const auto first = at(0), between = at(5), after = at(9), wide = at(12), soft = at(16);
    for (const auto* x : {&first, &between, &after, &wide, &soft}) ASSERT_EQ(x->size(), 2u);
    EXPECT_EQ(first[0].sets.size(), 1u);  // a set of weight 0 is none
    EXPECT_EQ(between[0].sets.size(), 2u);
    EXPECT_EQ(after[0].sets.size(), 1u);
    EXPECT_NE(first[0].sets[0].picture, after[0].sets[0].picture);
    EXPECT_NE(first[0].hash, between[0].hash);
    EXPECT_EQ(wide[0].offset, 0.5);
    EXPECT_EQ(soft[0].softness, 1);
    EXPECT_EQ(first[0].stops, first[1].stops);
    EXPECT_EQ(first[0].grain_strength, 0.5);
    EXPECT_EQ(first[0].grain_u, S::Spread::Repeat);
    EXPECT_EQ(first[0].grain_v, S::Spread::Reflect);
    if (name == "fields") {
      EXPECT_EQ(first[0].place, (Affine2d{0.5, 0, 0, 0.5, -1, -1}));
      EXPECT_EQ(first[1].place, (Affine2d{2, 0, 0, 2, -1, -1}));
      EXPECT_EQ(first[0].grain_place, (Affine2d{0.5, 0, 0, -1, 0, 1}));
    }
  }
}

// Pictures as paint (C2): the shadow and the inner glow of a walker that moves whole, then moves an arm, fades and goes;
// a badge blurred in place, by more and more; a picture in a picture; an image; and all of it under a view group that
// zooms, or on a card that turns in the world.
TEST(SceneCorpus, PicturesOfNodes) {
  for (const std::string name : {"pictures", "pictures-zoomed", "pictures-on-a-card"}) {
    const bool card = name == "pictures-on-a-card";
    Package s;
    Spans span{s, {}};
    if (card) s.base(s.camera(), P::Translation, constant({0, -5, 0}));
    const auto view = card ? s.group(0, S::Embedding::PlanarInWorld) : s.group();
    if (card) s.tween(view, P::Rotation, span(3, 9), constant({1, 0, 0, 0}), constant({0.8, 0.6, 0, 0}));
    if (name == "pictures-zoomed") {
      s.pkg->composition->view_group = view;
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({3000, 3000, 1}));
    }
    auto& nodes = s.pkg->composition->nodes;
    const auto shape = [&](std::uint32_t parent) {
      const auto n = s.path(parent, unit_square());
      styled(s, n);
      return n;
    };
    const auto stage = s.group(view);
    const auto shadow = s.whole_picture(stage, 0, 0.5);  // painted under what it is of
    const auto walker = s.group(stage);
    const auto body = shape(walker), arm = shape(walker);
    s.base(body, P::StrokeScale, constant({2}));
    s.paint_with(body, true, s.gradient<S::LinearGradientT>(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0}));
    nodes[shape(walker)]->part = S::Part::Clip;
    const auto inner = s.group(walker);
    shape(inner), shape(inner);
    s.base(inner, P::LayerOpacity, constant({0.5}));
    s.paint_with(shadow, true, s.soft_picture(walker, {0.2, 0.1}, true, false, view), S::PaintUnit::User, std::array<double, 6>{1, 0, 0, 1, 0.5, -0.5});
    s.base(shadow, P::FillColor, constant({0.1, 0, 0.2}));
    const auto window = shape(stage);
    s.paint_with(window, true, s.soft_picture(walker, {0.1, 0.1}, true, true));
    s.tween(walker, P::Translation, span(1, 7), constant({0, 0, 0}), constant({4, 1, 0}));
    s.tween(arm, P::Angle, span(8, 3), constant({0}), constant({1}));
    s.tween(walker, P::Opacity, span(12, 2), constant({1}), constant({0.5}));
    s.tween(inner, P::Opacity, span(8, 3), constant({1}), constant({0.25}));  // whole, in the frame and in the pictures
    const E there = select(lt(s.b.time(), s.b.constant(16.0 / 60)), s.b.constant(1.0), s.b.constant(0.0));
    s.base(walker, P::Visible, expr({there.id}));
    // The badge: its ink is a source, and what is painted is its blur, which holds a picture of its own.
    const auto badge = s.group(view), ink = s.group(badge);
    nodes[ink]->part = S::Part::Source;
    const auto dot = shape(ink);
    s.whole_picture(ink, s.soft_picture(dot, {0.05, 0}));
    const auto blur = s.soft_picture(ink, {0, 0});
    s.tween(blur, P::BlurSigma, span(2, 6), constant({0, 0}), constant({0.3, 0.3}));
    s.tween(blur, P::BlurGrowth, span(4, 6), constant({1, 0, 0}), constant({0.5, 0.25, -0.5})), s.base(blur, P::BlurHorizon, constant({0.125, 0}));
    s.whole_picture(badge, blur);
    s.tween(blur, P::Scale, span(5, 3), constant({1, 1, 1}), constant({1.5, 1.25, 1}));  // while nothing else of it moves
    s.tween(blur, P::Angle, span(15, 3), constant({0}), constant({0.5}));
    s.tween(badge, P::Translation, span(10, 4), constant({0, 0, 0}), constant({-3, 0, 0}));
    const auto photo = shape(view);
    const auto print = s.image_paint(eval::test::image_data(2, 1, {255, 0, 0, 255, 0, 0, 255, 128}), false, view);
    s.paint_with(photo, true, print, S::PaintUnit::Box);
    // It is there again across and mirrored along, and slides and turns within its box.
    nodes[print]->kind.AsImagePaint()->wrap_u = S::Spread::Repeat, nodes[print]->kind.AsImagePaint()->wrap_v = S::Spread::Reflect;
    s.tween(print, P::Translation, span(4, 8), constant({0, 0, 0}), constant({1, 0.5, 0}));
    s.tween(print, P::Angle, span(8, 4), constant({0}), constant({std::numbers::pi / 2}));
    span.finish(20);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);

    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    struct Seen {
      std::shared_ptr<const FrameDescription> held;  // whose block the pictures' uses are in
      std::vector<Draw2> pictures;
      const PictureUse& operator[](std::size_t k) const { return *pictures[k].picture; }
    };
    const auto at = [&](std::int64_t f) {
      Seen out;
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      if (desc && card)
        for (const Draw2& x : desc->scene3->cards.at(0).content->draws)
          if (x.picture) out.pictures.push_back(x);
      if (desc && !card)
        for (const Draw2* x : desc->overlay[0]->draws)
          if (x->picture) out.pictures.push_back(*x);
      out.held = desc;
      return out;
    };
    const Seen first = at(0), walked = at(8), waved = at(12), faded = at(14), gone = at(17);
    ASSERT_EQ(first.pictures.size(), 4u);  // the shadow, the glow, the badge, the photo
    ASSERT_EQ(walked.pictures.size(), 4u);
    const auto place = [](const PictureUse& u) { return std::array<double, 2>{u.place[4], u.place[5]}; };
    EXPECT_EQ(first[0].soft, walked[0].soft);  // one picture, moved
    EXPECT_EQ(place(first[0]), (std::array<double, 2>{0.5, -0.5}));
    EXPECT_EQ(place(walked[0]), (std::array<double, 2>{4.5, 0.5}));
    EXPECT_EQ(place(walked[1]), (std::array<double, 2>{4, 1}));
    EXPECT_NE(first[0].soft->hash, waved[0].soft->hash);
    EXPECT_EQ(waved[0].soft->content, faded[0].soft->content);
    EXPECT_EQ(first.pictures[0].geometry.kind, GeometryRef::Kind::Whole);
    EXPECT_EQ(first.pictures[1].geometry.kind, GeometryRef::Kind::Resource);
    EXPECT_TRUE(first[1].inverse);
    EXPECT_EQ(first.pictures[0].color, (Vec4{0.1f, 0, 0.2f, 0.5f}));
    EXPECT_EQ(faded.pictures[0].color[3], 0.25f);
    EXPECT_EQ(gone.pictures.size(), 2u);  // a hidden walker has no shadow, and lights nothing
    // What the walker's picture shows: its body, its arm and the inner group in their own places, clipped, over nothing.
    const PictureContent& c = *first[0].soft->content;
    ASSERT_EQ(c.draws.size(), 9u);  // the clip, and a fill and a stroke of four squares
    EXPECT_EQ(c.draws[2].stroke->width, 2 * c.draws[4].stroke->width);
    ASSERT_EQ(c.groups.size(), 2u);
    EXPECT_TRUE(c.groups[0].clipped);
    EXPECT_EQ(c.groups[1].opacity, 0.5f);
    // The badge's blur grows over what holds still.
    EXPECT_EQ(first[2].soft->content, walked[2].soft->content);
    EXPECT_NE(first[2].soft->sigma, walked[2].soft->sigma);
    ASSERT_EQ(first[2].soft->content->draws.size(), 3u);
    EXPECT_TRUE(first[2].soft->content->draws[2].picture);
    // The image stands upright in its user's box, (-1, -1) to (1, 1): its first pixel's corner is the box's upper left one.
    EXPECT_EQ(first[3].place, (Affine2d{1, 0, 0, -2, -1, 1}));
    EXPECT_FALSE(first[3].image.is_zero());
    EXPECT_EQ(first[3].wrap_u, S::Spread::Repeat);
    EXPECT_EQ(first[3].wrap_v, S::Spread::Reflect);
    // At 12 it has gone a whole picture across and half of one up, and stands a quarter turned about its lower left corner:
    // a pixel to the right is one up. The box is two wide and high.
    const Affine2d turned{0, 1, 2, 0, -1, 0};
    for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(waved[3].place[k], turned[k], 1e-12) << k;
  }
}

// A card is a sheet of its own: what lies on it takes the picture of a node, or the light of a lamp, that does not lie on it
// as if the two sheets lay on one another, wherever the card stands and whatever holds it (package.fbs SoftPicture).
TEST(SceneCorpus, OnACardTheSceneLiesAsOnTheCard) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, -9, 0}));
  auto& nodes = s.pkg->composition->nodes;
  const auto source = s.path(0, unit_square());
  styled(s, source);
  nodes[source]->part = S::Part::Source;
  s.base(source, P::Translation, constant({1, 0.5, 0}));
  const auto held = s.group();
  s.base(held, P::Translation, constant({7, 0, 0}));
  const auto card = s.group(held, S::Embedding::PlanarInWorld);
  s.base(card, P::Translation, constant({0, 4, 1}));
  s.tween(card, P::Rotation, span(0, 6), constant({1, 0, 0, 0}), constant({0.8, 0.6, 0, 0}));
  const auto user = s.path(card, unit_square());
  styled(s, user, 0);
  s.base(user, P::Translation, constant({0.25, 0, 0}));
  s.paint_with(user, true, s.soft_picture(source, {0.1, 0.1}));
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("sheets", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (const std::int64_t f : {0, 3, 7}) {
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const CardContent& c = *desc->scene3->cards.at(0).content;
    ASSERT_EQ(c.draws.size(), 1u);
    ASSERT_TRUE(c.draws[0].picture);
    EXPECT_EQ(c.draws[0].picture->place, (Affine2d{1, 0, 0, 1, 0.75, 0.5}));
  }
}

TEST(SceneCorpus, TrimAndDashIdentityAtOneShutterStepOnly) {
  // TrimEnd is 1 (the identity: the resource by its hash) up to a tenth into frame 10, and falls to 0.5
  // over ten frames, so frame 10's first shutter step (a sixteenth into it) draws the resource and its
  // later ones its cut: the frame goes out inline at every step (Impl::ops_on_resources).
  Package s;
  Spans span{s, {}};
  const auto r = s.path(0, eval::test::path_data({V::MoveTo, V::LineTo, V::CubicTo, V::Close},
                                                 {0, 0, 1.5, 0.25, 1.7, 1, 0.4, 1.3, -0.3, 0.9}));
  styled(s, r);
  s.base(r, P::TrimEnd, expr({(1.0 - min(max(s.b.time() * 3.0 - 0.505, s.b.constant(0.0)), s.b.constant(0.5))).id}));
  S::PathResourceT res;
  res.data = std::make_unique<S::ResourceRef>(
      s.ref(eval::test::path_data({V::MoveTo, V::LineTo, V::QuadTo}, {-2, -1, 0, -1.5, 1, -1.6, 2, 0.5})));
  S::Path2DT p;
  p.source.Set(std::move(res));
  p.dash = std::make_unique<S::DashT>();
  p.dash->count = 7;
  p.dash->ratio = 0.4;
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto dashed = s.add(std::move(k), 0, "DashedLine");
  styled(s, dashed, 0.03, 0);
  s.tween(dashed, P::DashOffset, span(4, 8), constant({0}), constant({0.5}));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("trim-and-dash", *built);
  // M3d: the worker writes a frame's steps in order on one scene, so its first step cannot know that
  // a later one draws the resource cut. Played in order at 8 steps, frame 10 alone is written again
  // from its first step (Writer::run), once; the frames after take the set from the frame before.
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  for (std::uint32_t steps : {1u, 8u}) {
    Worker w(o);
    std::vector<std::int64_t> again;
    for (std::int64_t f = 0; f < o->duration(); ++f) {
      const std::uint64_t before = w.counts().frames_written_again;
      ASSERT_TRUE(w.describe(f, {steps}, d)) << messages(d);
      if (w.counts().frames_written_again != before) again.push_back(f);
    }
    EXPECT_EQ(again, steps == 1 ? std::vector<std::int64_t>{} : std::vector<std::int64_t>{10}) << steps << " steps";
  }  // The guess decides only whether the frame is written again, never what it says: frame 5 (the
  // resource by its hash at every step) described cold, and after frame 15 (whose set holds it cut, a
  // larger guess), gives the same sections and the same digest, the second written again.
  Worker cold(o), warm(o);
  const auto a = cold.describe(5, {8}, d);
  ASSERT_TRUE(warm.describe(15, {8}, d)) << messages(d);
  const std::uint64_t before = warm.counts().frames_written_again;
  const auto b = warm.describe(5, {8}, d);
  ASSERT_TRUE(a && b) << messages(d);
  EXPECT_EQ(warm.counts().frames_written_again, before + 1);
  EXPECT_EQ(a->digest, b->digest);
  EXPECT_EQ(a->view->hash, b->view->hash);
  EXPECT_EQ(a->scene3->hash, b->scene3->hash);
  ASSERT_EQ(a->overlay.size(), b->overlay.size());
  for (std::size_t k = 0; k < a->overlay.size(); ++k) EXPECT_EQ(a->overlay[k]->hash, b->overlay[k]->hash) << k;
}

TEST(SceneCorpus, AGlyphThatChooses) {
  // One Glyph whose items 1 and 2 are its alternates (C3 AD9), its Choice stepping with time past
  // its choices (the empty choice), and a box read of it.
  Package s;
  auto outlines = std::vector<std::vector<std::uint8_t>>{
      unit_square(), eval::test::path_data({V::MoveTo, V::LineTo, V::CubicTo}, {-1, -1, 0, 1, 0.5, 1.5, 1, 0.5, 1, -1}),
      eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {-1, -1, 1, -1, 0, 1})};
  std::vector<std::array<double, 6>> placements = {{0.5, 0, 0, 0.5, -2, 0}, {0.5, 0, 0, 0.5, 0, 0}, {0.5, 0, 0, 0.5, 2, 0}};
  HandEquation h = hand_equation(s, outlines, placements, false);
  S::GlyphT g;
  g.source_start = 0;
  g.source_end = 1;
  g.alternates = {S::GlyphAlt(1, 2, 0, 0xFFFFFFFFu), S::GlyphAlt(2, 3, 0, 0xFFFFFFFFu)};  // the item unbound: the build binds it
  S::NodeKindUnion gu;
  gu.Set(std::move(g));
  const auto glyph = s.add(std::move(gu), h.node, "Glyph");
  s.pkg->composition->nodes[glyph]->key = "g0";
  styled(s, glyph);
  h.glyphs = {glyph};
  s.base(glyph, P::Choice, expr({floor(s.b.time() * 15.0).id}));
  const auto dot = s.path(0, unit_square());
  styled(s, dot);
  s.base(dot, P::Translation, expr({read(s, glyph, C::PointsBox, 3).id, s.b.constant(1).id, s.b.constant(0).id}));
  const auto stands = s.path(0, unit_square());  // where the chosen one is placed: by the glyph's transform alone
  styled(s, stands);
  s.base(stands, P::Translation, expr({read(s, glyph, C::World, 12).id, s.b.constant(-1).id, s.b.constant(0).id}));
  s.t().root = s.frames(24);
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  expect_same("glyph-choice", *built);
}

TEST(SceneCorpus, ObjectsThatChangeTheirShape) {
  // An object that becomes a triangle, from halfway through it a ring by an arc, and then its own square again, its
  // drawings with looks of their own, trimmed, moving and warped before; painted by a gradient over its box; a letter
  // that becomes the triangle and comes back; a dot on the object's box, one on the box of its square alone; and a
  // group that holds another change and moves.
  Package s;
  const auto square = eval::test::unit_square();
  const auto tri = s.path(0, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 2, 0, 1, 2}));
  const auto ring = s.path(0, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close, V::MoveTo,
                                                     V::LineTo, V::LineTo, V::LineTo, V::Close},
                                                    {-2, -2, 2, -2, 2, 2, -2, 2, -1, -1, 1, -1, 1, 1, -1, 1}));
  for (const auto n : {tri, ring}) s.base(n, P::Visible, constant({0}));
  std::vector<std::uint32_t> spans;
  const auto span = [&](std::int64_t from, std::int64_t length) {
    const auto iv = s.frames(length);
    spans.push_back(from ? s.seq({s.frames(from), iv}) : iv);
    return iv;
  };
  const auto progress = [&](std::uint32_t iv) {
    const auto t = tracker(s);
    s.tween(t, P::Value, iv, constant({0, 0}), constant({1, 0}));
    return read(s, t, C::Property, 0, P::Value);
  };
  const E zero = s.b.constant(0);
  const auto straight = [&](E a) { return std::vector<E>{1.0 - a, zero, zero, 1.0 - a, a, zero, zero, a}; };
  const auto one = span(3, 8), two = span(7, 6), home = span(15, 4), letters = span(4, 6);
  const E a = progress(one), b = progress(two), c = progress(home), l = progress(letters);
  // By an arc of a quarter turn: c1 = (1 - e^(i b pi/2)) / (1 - i).
  const E co = cos(b * (std::numbers::pi / 2)), si = sin(b * (std::numbers::pi / 2));
  const E re = (1.0 - co + si) * 0.5, im = (1.0 - co - si) * 0.5;
  const std::vector<E> arc = {1.0 - re, zero, zero, 1.0 - re, re, zero, zero, re, -im, zero, zero, -im, im, zero, zero, im};
  const auto node = std::uint32_t(s.pkg->composition->nodes.size());
  std::vector<S::PathSourceUnion> k(1);
  S::PathResourceT own;
  own.data = std::make_unique<S::ResourceRef>(s.ref(square));
  k[0].Set(std::move(own));
  k.push_back(s.captured({node, 1}, {tri}, one, straight(a)));
  k.push_back(s.captured({node, 2}, {ring}, two, arc));
  k.push_back(s.captured({node, 3}, {node, 1}, home, straight(c)));
  s.path_switch(0, std::move(k));
  styled(s, node);
  s.base(node, P::Choice, constant({1}));
  auto& alternates = s.pkg->composition->nodes[node]->kind.AsPath2D()->source.AsPathSwitch()->alternates;
  for (const std::size_t x : {2, 3}) {
    alternates[x]->look = std::make_unique<S::PathLookT>();
    alternates[x]->look->fill_rule = S::FillRule::EvenOdd;
    alternates[x]->look->join = x == 2 ? S::LineJoin::Round : S::LineJoin::Miter;
  }
  alternates[3]->look->dash = std::make_unique<S::DashT>();
  alternates[3]->look->dash->count = 7;
  s.tween(node, P::TrimEnd, span(9, 8), constant({0.6}), constant({1}));
  s.tween(node, P::Translation, span(0, 24), constant({-2, 0, 0}), constant({2, 1, 0}));
  {
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {(s.b.param(1) + s.b.param(0) * s.b.param(2) * 0.3).id, s.b.param(2).id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    s.clip(node, P::Geometry, span(1, 2), std::move(u));
  }
  const auto choose = [&](std::uint32_t n, std::int64_t frame, double choice) {
    s.tween(n, P::Choice, span(frame, 0), eval::test::from_current(), constant({choice}));
  };
  for (const auto& [frame, choice] : {std::pair{3, 2.0}, std::pair{7, 3.0}, std::pair{15, 4.0}, std::pair{19, 1.0}})
    choose(node, frame, choice);
  s.paint_with(node, true, s.gradient<S::LinearGradientT>(s.stop_list({{0, {1, 0, 0}}, {1, {0, 0, 1}}}), {0, 0, 0}, {1, 0, 0}),
               S::PaintUnit::Box);
  eval::test::HandEquation h = eval::test::three_items(s, true);
  s.base(h.node, P::Translation, constant({0, -2, 0}));
  auto& glyph = *s.pkg->composition->nodes[h.glyphs[1]]->kind.AsGlyph();
  glyph.outlines.push_back(std::make_unique<S::PathAlternateT>());
  glyph.outlines[0]->source = s.captured({h.glyphs[1], 0}, {tri}, letters, straight(l));
  choose(h.glyphs[1], 4, 1);
  choose(h.glyphs[1], 12, 0);
  for (const std::uint32_t drawing : {eval::kAnyDrawing, 1u}) {
    const auto dot = s.path(0, square);
    styled(s, dot);
    const E x = read(s, node, C::PointsBox, 3);
    s.pkg->composition->reads.back()->drawing = drawing;
    s.base(dot, P::Translation, expr({x.id, s.b.constant(3).id, zero.id}));
    s.base(dot, P::Scale, constant({0.1, 0.1, 1}));
  }
  const auto g = s.group();
  s.tween(g, P::Angle, span(2, 20), constant({0}), constant({1}));
  const auto between = s.mixture(g, tri, ring, one);
  styled(s, between);
  s.tween(between, P::Value, one, constant({0, 0}), constant({1, 0}));
  spans.push_back(s.frames(24));
  s.t().root = s.par(spans);
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  expect_same("changes-of-shape", *built);
}

/// A plot with a pole whose shape changes from frame 3 to 7 (a line, and back at 9), and one that a line becomes then,
/// beside one whose fill goes over those frames, at rest or under a group that moves: each is cut to the view where its own
/// drawing is drawn without a fill, and whole while the change runs. Every frame equals the evaluator's in every order, so
/// no record, cut or picture of one instant stays for another; with a view group too, where the deep zoom's form writes what
/// a whole plot draws from points near the frame.
TEST(SceneCorpus, APlotIsCutToTheViewOnlyWhileItStandsAtRest) {
  for (const auto& [name, moving, camera] : {std::tuple{"plots-at-rest", false, false}, std::tuple{"plots-moved", true, false},
                                             std::tuple{"plots-under-a-camera", true, true}}) {
    SCOPED_TRACE(name);
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    if (camera) s.pkg->composition->view_group = view;
    if (moving) s.tween(view, P::Translation, span(0, 14), constant({0, 0, 0}), constant({1, 2, 0}));
    const E t = s.b.param(0), zero = s.b.constant(0);
    const auto line = s.path(view, eval::test::path_data({V::MoveTo, V::LineTo}, {-1, 0, 1, 1}));
    s.base(line, P::Visible, constant({0}));
    const auto during = span(3, 4);
    const auto pole = [&] {
      S::ParametricCurveT c;
      c.x = t.id, c.y = (1.0 / t).id, c.t_min = -4, c.t_max = 4;
      S::PathSourceUnion u;
      u.Set(std::move(c));
      return u;
    };
    const auto choose = [&](std::uint32_t n, std::int64_t frame, double choice) {
      s.tween(n, P::Choice, span(frame, 0), constant({choice}), constant({choice}));
    };
    for (const bool into : {false, true}) {
      const auto n = std::uint32_t(s.pkg->composition->nodes.size());
      const E a = read(s, n, C::Property, 0, P::Value);
      std::vector<S::PathSourceUnion> k;
      k.push_back(pole());
      const Package::End plot{n, 1}, other{line};
      k.push_back(s.captured(into ? other : plot, into ? plot : other, during, {1.0 - a, zero, zero, 1.0 - a, a, zero, zero, a}));
      s.path_switch(view, std::move(k));
      styled(s, n, 0.03, 0);
      s.tween(n, P::Value, during, constant({0, 0}), constant({1, 0}));
      s.base(n, P::Choice, constant({into ? 0.0 : 1.0}));
      choose(n, 3, 2);
      choose(n, into ? 7 : 9, 1);
    }
    const auto filled = s.curve(view, t, 1.0 / t, 0.0, 4);
    styled(s, filled, 0.03, 0);
    s.tween(filled, P::FillOpacity, during, constant({0.5}), constant({0}));
    span.finish(14);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker forth(o), back(o);
    const auto reach = [&](Worker& w, std::int64_t f) {  // of each draw's points, the farthest
      const auto desc = w.describe(f, {1}, d);
      EXPECT_TRUE(desc) << messages(d);
      std::vector<float> out;
      for (const Draw2* x : desc->overlay[0]->draws) {
        out.push_back(0);
        for (const Vec2& p : x->geometry.path->points) out.back() = std::max(out.back(), std::fabs(p[1]));
      }
      return out;
    };
    std::vector<std::vector<float>> at(14);
    for (std::int64_t f = 0; f < 14; ++f) at[std::size_t(f)] = reach(forth, f);
    for (std::int64_t f = 13; f >= 0; --f) EXPECT_EQ(reach(back, f), at[std::size_t(f)]) << f;
    if (camera) continue;
    const auto cut = [](float y) { return y < 2000; };
    for (std::size_t f = 0; f < 14; ++f) {
      SCOPED_TRACE(f);
      // In paint order: the one that becomes a line, the one a line becomes from frame 3 on, and the filled one's draws.
      ASSERT_GE(at[f].size(), f < 3 ? 2u : 3u);
      if (f < 3 || f >= 9) EXPECT_TRUE(cut(at[f][0]));
      if (f > 3 && f < 7) EXPECT_FALSE(cut(at[f][0]) || cut(at[f][1]));
      if (f >= 7) EXPECT_TRUE(cut(at[f][1]));
      EXPECT_EQ(cut(at[f].back()), f < 3 || f >= 7);
    }
  }
}

TEST(SceneCorpus, AClipAndWhatAPictureIsOfThatChangeTheirShape) {
  // A clip and a square, each of which becomes a ring, drawn by a rule of its own; and the blurred picture of the square,
  // which shows it as it is drawn there, that rule with it.
  Package s;
  Spans span{s, {}};
  const auto ring = s.path(0, eval::test::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close, V::MoveTo,
                                                     V::LineTo, V::LineTo, V::LineTo, V::Close},
                                                    {-2, -2, 2, -2, 2, 2, -2, 2, -1, -1, 1, -1, 1, 1, -1, 1}));
  s.base(ring, P::Visible, constant({0}));
  const auto now = span(4, 0), change = span(4, 8);
  const auto changing = [&](std::uint32_t parent) {
    const auto n = std::uint32_t(s.pkg->composition->nodes.size());
    const E a = read(s, n, C::Property, 0, P::Value), zero = s.b.constant(0);
    std::vector<S::PathSourceUnion> k(1);
    S::PathResourceT own;
    own.data = std::make_unique<S::ResourceRef>(s.ref(eval::test::unit_square()));
    k[0].Set(std::move(own));
    k.push_back(s.captured({n, 1}, {ring}, change, {1.0 - a, zero, zero, 1.0 - a, a, zero, zero, a}));
    s.path_switch(parent, std::move(k));
    auto& look = s.pkg->composition->nodes[n]->kind.AsPath2D()->source.AsPathSwitch()->alternates[1]->look;
    look = std::make_unique<S::PathLookT>();
    look->fill_rule = S::FillRule::EvenOdd;
    look->join = S::LineJoin::Round;
    styled(s, n);
    s.base(n, P::Choice, constant({1}));
    s.tween(n, P::Choice, now, eval::test::from_current(), constant({2}));
    s.tween(n, P::Value, change, constant({0, 0}), constant({1, 0}));
    return n;
  };
  const auto g = s.group();
  s.pkg->composition->nodes[changing(g)]->part = S::Part::Clip;
  const auto shown = changing(g);
  s.whole_picture(0, s.soft_picture(shown, {0.2, 0.1}), 0.5);
  span.finish(16);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("changes-in-groups-and-pictures", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (const auto& [frame, changed] : {std::pair{3, false}, std::pair{4, true}, std::pair{15, true}}) {
    SCOPED_TRACE(frame);
    const auto desc = w.describe(frame, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const auto rule = changed ? S::FillRule::EvenOdd : S::FillRule::NonZero;
    const auto join = changed ? S::LineJoin::Round : S::LineJoin::Miter;
    std::size_t pictures = 0;
    for (const Draw2* x : desc->overlay[0]->draws) {
      if (!x->picture) {
        EXPECT_EQ(x->fill_rule, x->stroke ? S::FillRule::NonZero : rule);
        continue;
      }
      ++pictures;
      const auto& draws = x->picture->soft->content->draws;
      ASSERT_EQ(draws.size(), 2u);
      EXPECT_EQ(draws[0].fill_rule, rule);
      ASSERT_TRUE(draws[1].stroke);
      EXPECT_EQ(draws[1].stroke->join, join);
    }
    EXPECT_EQ(pictures, 1u);
  }
}

TEST(SceneCorpus, APictureWithoutABlurLaidAtopIsItsDraws) {
  // A line and its own shape in white over it, in a group of their own under a camera that zooms: the picture is the line's
  // draw, as wide as the line and where it is, while both move, the line fades, and the white comes. A disc with a rim, whose
  // two draws lie over one another, stays a picture where the white is faded and is its draws where it is whole.
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::StrokeScale, expr({s.b.op(eval::ExprOp::Abs, read(s, view, C::Property, 0, P::Scale)).id}));
  const auto whitened = [&](std::uint32_t alone, std::uint32_t source) {
    s.pkg->composition->nodes[alone]->isolate = true;
    const auto over = s.whole_picture(alone, s.soft_picture(source, {0, 0}, true), 0.5);
    s.base(over, P::FillColor, constant({1, 1, 1}));
    s.base(over, P::StrokeOpacity, constant({0}));  // one draw, that has the mode itself
    s.pkg->composition->nodes[over]->blend = S::BlendMode::Atop;
    return over;
  };
  const auto one = s.group(view), line = s.path(one, eval::test::path_data({V::MoveTo, V::LineTo}, {-1, 0, 1, 0.5}));
  styled(s, line, 0.05, 0);
  const auto white = whitened(one, line);
  const auto two = s.group(view), disc = s.path(two, eval::test::unit_square());
  styled(s, disc, 0.05, 1);
  const auto rim = whitened(two, disc);
  s.tween(view, P::Scale, span(2, 6), constant({1, 1, 1}), constant({2.5, 2.5, 1}));
  s.tween(one, P::Translation, span(4, 8), constant({0, 0, 0}), constant({-1.5, 0.75, 0}));
  s.tween(line, P::Angle, span(6, 4), constant({0}), constant({1}));
  s.tween(line, P::StrokeOpacity, span(9, 3), constant({1}), constant({0.25}));
  s.tween(white, P::FillOpacity, span(10, 3), constant({0.5}), constant({0.75}));
  s.tween(rim, P::FillOpacity, span(10, 3), constant({0.5}), constant({1}));
  span.finish(16);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("a-picture-atop", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 16; ++f) {
    SCOPED_TRACE(f);
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const auto& draws = desc->overlay[0]->draws;
    const bool whole = f >= 13;
    ASSERT_EQ(draws.size(), whole ? 6u : 5u);
    const Draw2 &under = *draws[0], &over = *draws[1];
    ASSERT_TRUE(over.stroke && under.stroke);
    EXPECT_EQ(over.geometry.hash, under.geometry.hash);
    EXPECT_EQ(over.blend, S::BlendMode::Atop);
    EXPECT_EQ(over.paint, PaintKind::Solid);
    EXPECT_EQ(over.color[0], 1);
    EXPECT_NEAR(over.width_in_view, under.width_in_view, 1e-8);
    for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(over.placement[k], under.placement[k], 1e-6);
    EXPECT_EQ(draws[4]->paint, whole ? PaintKind::Solid : PaintKind::Picture);
    if (whole) EXPECT_TRUE(draws[5]->stroke && draws[5]->blend == S::BlendMode::Atop);
  }
}

TEST(SceneCorpus, UnderAZoomingViewGroup) {
  // view_group_scene.h's content (a moving path, a trimmed and dashed path, a curve cut to the
  // view, a moving warp, a change of shape, glyphs, a box read in the group's frame) under a
  // view group that zooms and pans: every overlay draw carries its scene map; and a lattice.
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  ViewContent c = view_content(s, view, view);
  s.tween(view, P::Scale, c.a, constant({1, 1, 1}), constant({2.5, 2.5, 1}));
  s.tween(view, P::Translation, c.b, constant({0, 0, 0}), constant({-1.5, 0.75, 0}));
  S::LatticeLinesT l;
  l.origin = std::make_unique<S::Vec2>(0, 0);
  l.step = std::make_unique<S::Vec2>(1, 1);
  l.x_first = -7;
  l.x_last = 7;
  l.y_first = -3;
  l.y_last = 3;
  l.domain_min = std::make_unique<S::Vec2>(-64.0 / 9, -4);
  l.domain_max = std::make_unique<S::Vec2>(64.0 / 9, 4);
  l.follows_view = true;
  l.ratios = {2, 5};
  S::Path2DT p;
  p.source.Set(std::move(l));
  S::NodeKindUnion k;
  k.Set(std::move(p));
  const auto lattice = s.add(std::move(k), view, "LatticeLines");
  s.base(lattice, P::StrokeWidth, constant({0.02}));
  s.base(lattice, P::StrokeOpacity, constant({0.8}));
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
  ASSERT_TRUE(built);
  expect_same("view-group", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_GT(o->counts().inexact_nodes, 0u);  // the walk with D19 (Writer::overlay_step)
}

/// K5.d's re-based form, carried (D11, D18's eighth property). Under a view group that zooms from
/// 1 to 2,000 over frames 0 to 20, a square at its centre: in view below the switch, and past it
/// re-based about its anchor, own, per step, as production writes it (its stroke, beyond the frame,
/// culled). And a square that moves out to 2,000 frame units under a still group, and a still
/// square under a camera that pans 2,000 frame units away, each culled past the switch. Every frame
/// of every mode equals production.
/// A draw in view at exceptional values (compare.h's range): a factor of its placement or width
/// below the group, or of the header, outside the exponent range in which the registered bound's
/// derivation holds. Such a draw is written own, with production's width, transform and scene map,
/// at every step it is met again, and counted (own_by_range); every frame of every mode equals
/// production, so no key is split or merged. The cases, each a square under a group under the view
/// group (scales g at the group, a and b below it, width w):
/// - kept by production, dropped by the factored product (g 1e200, a and b 1e-200, w 1e200);
/// - dropped by production, kept by it (1e-200, 1e-200, 1e200, w 1e200);
/// - the first with g stepping to 1e200 under a still camera;
/// - two consecutive exceptional values of g (1e200, then 2e200: production's width 1, then 2), then
///   a pan, on one worker in order (in-order-s1), so a record kept from the first is caught;
/// - both widths showing, the reassociated product far off (g 2^1000, a 2^-600, b 3 x 2^-476,
///   w 2^74: production 0.75, the factored product 1);
/// - a stroke production never draws while g steps between 1e-200 and 0, whose frames production
///   keys alike.
TEST(SceneCorpus, ADrawInViewAtExceptionalValuesIsWrittenOwn) {
  struct Case {
    const char* name;
    double g, a, b, w;
    std::vector<std::pair<std::int64_t, double>> steps;  // (frame, g from then on)
    bool pan = false;
    bool own_records = true;  // production draws a record of it that is written own
  };
  const std::vector<Case> cases = {
      {"range-kept-by-production", 1e200, 1e-200, 1e-200, 1e200, {}},
      {"range-dropped-by-production", 1e-200, 1e-200, 1e200, 1e200, {}, false, false},
      {"range-stepped", 1, 1e-200, 1e-200, 1e200, {{4, 1e200}}},
      {"range-two-values-then-a-pan", 1e200, 1e-200, 1e-200, 1e200, {{3, 2e200}}, true},
      {"range-both-show", std::ldexp(1.0, 1000), std::ldexp(1.0, -600), 3 * std::ldexp(1.0, -476), std::ldexp(1.0, 74), {}},
      {"range-never-drawn", 1e-200, 1e-200, 1e200, 1e200, {{3, 0}, {6, 1e-200}}, false, false},
  };
  for (const Case& c : cases) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    s.base(view, P::StrokeScale, constant({c.g}));  // before the first step too
    if (!c.steps.empty()) {
      double from = c.g;
      for (const auto& [frame, to] : c.steps) {
        s.tween(view, P::StrokeScale, span(frame, 1), constant({from}), constant({to}));
        from = to;
      }
    }
    if (c.pan) s.tween(view, P::Translation, span(5, 3), constant({0, 0, 0}), constant({0.5, -0.25, 0}));
    const auto mid = s.group(view);
    s.base(mid, P::StrokeScale, constant({c.a}));
    const auto sq = s.path(mid, unit_square());
    styled(s, sq, c.w);
    s.base(sq, P::StrokeScale, constant({c.b}));
    styled(s, s.path(view, unit_square()));  // an ordinary draw in view beside it
    span.finish(10);
    auto built = build(s);
    ASSERT_TRUE(built) << c.name;
    expect_same(c.name, *built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    std::size_t own = 0;
    for (std::int64_t f = 0; f < 10; ++f) {
      ir::Diagnostics x;
      const auto desc = w.describe(f, {1}, x);
      ASSERT_TRUE(desc) << messages(x);
      for (const Draw2* r : desc->overlay[0]->draws) own += r->place == Place::Own;
    }
    // Where production draws no stroke of it, its stroke is written own and so left out, and its fill,
    // which reads no stroke scale, stays in view.
    EXPECT_EQ(own > 0, c.own_records) << c.name;
    EXPECT_GT(w.counts().own_by_range, 0u) << c.name;
  }
}

TEST(SceneCorpus, AFramePastKFiveDsSwitchIsWrittenReBased) {
  enum class Move { Zoom, Out, Pan };
  for (Move move : {Move::Zoom, Move::Out, Move::Pan}) {
    const bool zoom = move == Move::Zoom;
    const char* name = zoom ? "past-switch-zoom" : move == Move::Out ? "past-switch" : "past-switch-pan";
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    const auto square = s.path(view, unit_square());
    styled(s, square);
    if (zoom)
      s.tween(view, P::Scale, span(0, 20), constant({1, 1, 1}), constant({2000, 2000, 1}));
    else if (move == Move::Out)
      s.tween(square, P::Translation, span(0, 20), constant({0, 0, 0}), constant({2000, 0, 0}));
    else
      s.tween(view, P::Translation, span(0, 20), constant({0, 0, 0}), constant({-2000, 0, 0}));
    span.finish(24);
    auto built = build(s);
    ASSERT_TRUE(built);
    expect_same(name, *built);
    ir::Diagnostics d;
    // D18's second figure: past the switch both ways, the decision's form the same each way here
    // (the zoom's square written re-based; the others culled there, and so not counted).
    if (const auto c = view_form_counts(built->file, {1}, 0, -1, d)) {
      if (zoom) EXPECT_GT(c->past_switch_world, 0u) << name;
      EXPECT_EQ(c->past_switch_composed, c->past_switch_world) << name;
      EXPECT_EQ(c->other_form, 0u) << name;
    } else {
      ADD_FAILURE() << messages(d);
    }
    auto e = eval::SceneEvaluator::create(*built->container, d);
    ASSERT_TRUE(e) << messages(d);
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    const auto places = [&](std::int64_t f) {
      ir::Diagnostics x;
      const auto desc = w.describe(f, {1}, x);
      EXPECT_TRUE(desc) << messages(x);
      std::vector<Place> out;
      if (desc) {
        for (const Draw2* r : desc->overlay[0]->draws) out.push_back(r->place);
        // A step left with no draw in view (culled past the switch) carries no header.
        const bool in_view = std::count(out.begin(), out.end(), Place::InView) > 0;
        EXPECT_EQ(desc->overlay[0]->header.has_value(), in_view) << "frame " << f;
      }
      return out;
    };
    EXPECT_EQ(places(0), std::vector<Place>(2, Place::InView));
    EXPECT_EQ(eval::switched_draws(*e), 0u);
    ASSERT_TRUE(e->snapshot(22, {1}, d)) << messages(d);
    EXPECT_GT(eval::switched_draws(*e), 0u);  // trunk writes frame 22 with its draw past the switch
    EXPECT_EQ(places(22), zoom ? std::vector<Place>{Place::Own} : std::vector<Place>{}) << name;
    if (move != Move::Pan) continue;
    // The camera alone culls the square: at the first culled position the step has no header and
    // its draws differ from the neighbouring position's, so its hash does too (no merge by the
    // header's absence).
    std::int64_t culled = 1;
    for (ir::Diagnostics x; culled < 22; ++culled)
      if (const auto desc = w.describe(culled, {1}, x); desc && desc->overlay[0]->draws.empty()) break;
    ASSERT_LT(culled, 22);
    ir::Diagnostics x;
    const auto before = w.describe(culled - 1, {1}, x), at = w.describe(culled, {1}, x);
    ASSERT_TRUE(before && at) << messages(x);
    EXPECT_FALSE(before->overlay[0]->draws.empty());
    EXPECT_TRUE(before->overlay[0]->header);
    EXPECT_FALSE(at->overlay[0]->header);
    EXPECT_NE(before->overlay[0]->hash, at->overlay[0]->hash);
    EXPECT_NE(before->digest, at->digest);
  }
}

/// C3's three clipped plots at K5.d's switch (cpp/eval/tests/k5d_clip_fixtures.h, included from
/// where it is): the y-edge tie, the panned crossing (plain, then cut and re-based about frame 11)
/// and the turned world, each equal to production in every mode; their cuts' bounds come from the
/// clip, kept with the cut (D11).
TEST(SceneCorpus, CThreesClippedPlotsAtTheSwitchEqualProduction) {
  using Make = eval::test::K5dClipFixture (*)(Package&);
  for (const auto& [name, make] : {std::pair<const char*, Make>{"k5d-y-edge-tie", eval::test::k5d_y_edge_tie},
                                   {"k5d-panned-crossing", eval::test::k5d_panned_crossing},
                                   {"k5d-turned-world", eval::test::k5d_turned_world}}) {
    Package s;
    make(s);
    auto built = build(s);
    ASSERT_TRUE(built) << name;
    const std::vector<VerifyResult> r = expect_same(name, *built);
    if (std::string_view(name) != "k5d-panned-crossing") continue;
    // The crossing: in view while plain; past the switch the decision is re-based and the plot,
    // panned off the view, culled: no draw, as production writes none. A culled step carries no
    // header, so the camera panning over it splits no production key.
    for (const VerifyResult& x : r) EXPECT_EQ(x.split_view, 0u) << summary(x);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    std::set<Place> seen;
    std::size_t empty = 0;
    for (std::int64_t f = 0; f < 21; ++f)
      if (const auto desc = w.describe(f, {1}, d)) {
        const bool none = desc->overlay[0]->draws.empty();
        empty += none;
        if (none) EXPECT_FALSE(desc->overlay[0]->header) << "frame " << f;
        for (const Draw2* r : desc->overlay[0]->draws) seen.insert(r->place);
      }
    EXPECT_EQ(seen, std::set<Place>{Place::InView}) << messages(d);
    EXPECT_GT(empty, 0u);
  }
}

/// D11's reuse across frames: a clipped plot in view goes to K5.d's decision (its plain test is the
/// cut's bounds), which reads the cut before the narrowing memo is asked. A colour-only change
/// under a still camera writes its record again in every frame; the cut it reads is the worker's
/// cut memo's, keyed by what drawn_path reads, so the curve is cut once.
TEST(SceneCorpus, AColourChangeUnderAStillCameraCutsAClippedPlotOnce) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const E t = s.b.param(0);
  const auto plot = s.curve(view, t, sin(t * 3.0), -2, 2);
  styled(s, plot, 0.03, 0);
  s.tween(plot, P::StrokeColor, span(1, 10), constant({0.9, 0.9, 0.9}), constant({0.2, 0.9, 0.3}));
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("colour-over-a-clipped-plot", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  for (std::uint32_t steps : {1u, 8u}) {
    Worker w(o);
    ir::Diagnostics x;
    ASSERT_TRUE(w.describe(0, {steps}, x)) << messages(x);
    const std::uint64_t cut = w.counts().curves_cut, made = w.counts().records_made;
    EXPECT_GT(cut, 0u);
    for (std::int64_t f = 1; f < 12; ++f) ASSERT_TRUE(w.describe(f, {steps}, x)) << messages(x);
    EXPECT_GT(w.counts().records_made, made) << steps << " steps: the colour writes the record again";
    EXPECT_EQ(w.counts().curves_cut, cut) << steps << " steps";
    EXPECT_GT(w.counts().cut.hits, 0u) << steps << " steps";
  }
}

/// The same on a resident record: a constant square 3,000 frame units out under a still view
/// group, re-based in its record realized once, every frame equal to production.
TEST(SceneCorpus, AResidentDrawPastKFiveDsSwitchIsReBasedOnce) {
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto near = s.path(view, unit_square());
  styled(s, near);
  const auto far = s.path(view, unit_square());
  styled(s, far);
  s.base(far, P::Translation, constant({0, 3000, 0}));
  s.t().root = s.frames(6);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("past-switch-resident", *built);
  ir::Diagnostics d;
  const auto sheet = contact_sheet(built->file, 12, {1}, d);
  ASSERT_TRUE(sheet) << messages(d);
  EXPECT_EQ(sheet->requested, 12u);
  EXPECT_TRUE(sheet->ok());
  // A sheet of no frames, or of no shutter step, is refused rather than passed empty.
  for (const auto& [count, steps] : {std::pair{0u, 1u}, std::pair{12u, 0u}}) {
    ir::Diagnostics z;
    EXPECT_FALSE(contact_sheet(built->file, count, {steps}, z)) << count << " frames, " << steps << " steps";
    EXPECT_TRUE(z.has_errors()) << count << " frames, " << steps << " steps";
  }
}

/// A frame with a draw past the switch (a square 3,000 frame units out under the view group) and a
/// transform that is not finite (a square outside it at scale 1e200), which production refuses for
/// its own reason: refused by both, with the same messages, in every mode.
TEST(SceneCorpus, AFramePastTheSwitchThatProductionRefusesIsRefusedAlike) {
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto far = s.path(view, unit_square());
  styled(s, far);
  s.base(far, P::Translation, constant({0, 3000, 0}));
  const auto huge = s.path(0, unit_square());
  styled(s, huge);
  s.base(huge, P::Scale, constant({1e200, 1e200, 1}));
  s.t().root = s.frames(4);
  auto built = build(s);
  ASSERT_TRUE(built);
  for (const VerifyResult& r : expect_same("past-switch-and-not-finite", *built))
    EXPECT_EQ(r.refused_both, r.frames) << summary(r);
}

/// One draw both past the switch and not finite (a square and its parent under the view group, each
/// at x scale 1e200, so its world's x scale is infinite): K5.d keeps it plain (a world entry that is
/// not finite), production writes it plain and refuses it as not finite, and so does N1, alike.
TEST(SceneCorpus, ADrawPastTheSwitchWhoseTransformIsNotFiniteIsRefusedAlike) {
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto parent = s.group(view);
  s.base(parent, P::Scale, constant({1e200, 1, 1}));
  const auto square = s.path(parent, unit_square());
  styled(s, square);
  s.base(square, P::Scale, constant({1e200, 1, 1}));
  s.t().root = s.frames(4);
  auto built = build(s);
  ASSERT_TRUE(built);
  for (const VerifyResult& r : expect_same("past-switch-not-finite-one-draw", *built))
    EXPECT_EQ(r.refused_both, r.frames) << summary(r);
}

/// A step clip (C3 AD13, #284; D11): N1 opens with default EvaluatorOptions, so every StepClip
/// reads its package's bake through sample_step. `discrete`: a path whose Visible a StepClip steps
/// over [2, 6) (samples by hand); else its Translation stepped over [5, 9) between two tweens.
std::unique_ptr<Built> stepped(bool discrete, bool strip_bakes = false) {
  Package s;
  const std::int64_t F = s.frame;
  const auto a = s.frames(5), b = s.frames(4), c = s.frames(3);
  s.t().root = s.seq({a, b, c});
  const auto pre = s.frames(2), v = s.frames(4);
  s.t().root = s.par({s.t().root, s.seq({pre, v})});
  const auto node = s.path(0, unit_square());
  styled(s, node);
  const auto near = s.path(0, unit_square());  // a constant draw beside it
  styled(s, near, 0.02);
  s.base(near, P::Translation, constant({-2, 1, 0}));
  std::vector<HandBake> bakes;
  if (discrete) {
    s.step(node, P::Visible, v, {s.b.param(1).id});  // track 0
    bakes.push_back({0, 0, F, 1, {1, 0, 1, 1, 0}, {}});
  } else {
    s.tween(node, P::Translation, a, constant({0, 0, 0}), constant({1, 0, 0}));  // track 0
    std::vector<std::uint32_t> prev;
    for (std::uint32_t j = 0; j < 3; ++j) prev.push_back(s.b.param(1 + j).id);
    s.step(node, P::Translation, b, prev);
    s.tween(node, P::Translation, c, from_current(), constant({0, 0, 0}));
    bakes.push_back({0, 1, F, 3, {1, 0, 0, 1.1, -0.3, 2, 0.7, 0.2, 1e-9, 2.0 / 3, -5, 4, 0.25, 0.5, 0.125}, {}});
  }
  return build(s, [&](ir::PackageBuild& pb) {
    add_bakes(pb, bakes);
    if (strip_bakes) pb.object().baked->tracks.clear();
  });
}

/// Many step clips of a discrete property on one track (1,000 of 1 to 5 frames, with gaps, each sample another value than
/// the one before): every span's answer, indexed at open, equals the clips taken one by one (a clip's start or end inside
/// the span, or its sample index differing at the span's two ends), over spans inside a frame, of
/// one frame, of a few, of many, and all time; and the frames equal production's. Prints what a
/// query costs (untimed).
TEST(SceneCorpus, ManyStepClipsOnOneTrackAnswerAsEachClipAlone) {
  Package s;
  Spans span{s, {}};
  const auto node = s.path(0, unit_square());
  styled(s, node);
  std::int64_t at = 1;
  for (int k = 0; k < 1000; ++k) {
    const std::int64_t length = 1 + (k * 7) % 5, gap = (k * 3) % 4;
    s.step(node, P::Visible, span(at, length), {(1.0 - s.b.param(1)).id});
    at += length + gap;
  }
  span.finish(at + 2);
  auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  const scene::detail::EvalImpl& e = *o->impl().e;
  const std::int64_t F = e.grid.frame_start(1);
  std::vector<std::pair<std::int64_t, std::int64_t>> clips;
  for (const eval::TrackEval& tr : e.tracks)
    if (tr.node == node && tr.property == P::Visible)
      for (const eval::ClipEval& c : tr.clips) clips.emplace_back(c.start, c.end);
  ASSERT_EQ(clips.size(), 1000u);
  auto alone = [&](scene::detail::Span sp) {
    for (const auto& [start, end] : clips) {
      if ((sp.t0 < start && start <= sp.t1) || (sp.t0 < end && end <= sp.t1)) return true;
      const auto index = [&](std::int64_t t) {
        const std::int64_t local = t <= start ? 0 : t >= end ? end - start : t - start;
        return local / F;
      };
      if (index(sp.t0) != index(sp.t1)) return true;
    }
    return false;
  };
  const scene::detail::Varies& v = *o->impl().varies;
  scene::detail::Varies::Scratch scratch = v.scratch();
  std::vector<scene::detail::Span> spans{scene::detail::Span{}};
  for (std::int64_t f = 0; f < at; ++f) {
    const std::int64_t t = e.grid.frame_start(f);
    for (std::int64_t length : {F / 3, F, F + F / 2, 5 * F, 37 * F})
      spans.push_back(scene::detail::Span::between(t + (f % 3) * F / 4, t + length));
  }
  std::size_t varying = 0;
  for (const scene::detail::Span& sp : spans) {
    const bool want = alone(sp);
    varying += want;
    ASSERT_EQ(v.any(sp, scratch), want) << "span [" << sp.t0 << ", " << sp.t1 << "]";
  }
  EXPECT_GT(varying, spans.size() / 4);
  EXPECT_LT(varying, spans.size());
  const auto t0 = std::chrono::steady_clock::now();
  std::size_t sink = 0;
  for (int round = 0; round < 10; ++round)
    for (const scene::detail::Span& sp : spans) sink += v.any(sp, scratch);
  const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() /
                    double(10 * spans.size());
  std::printf("%zu spans over %zu step clips on one track: %.1f ns a query (%zu)\n", spans.size(), clips.size(), ns,
              sink % 2);
  for (std::uint32_t steps : {1u, 8u}) {
    VerifyMode m{"many-step-clips", {steps}, VerifyMode::Order::InOrder};
    ir::Diagnostics x;
    const auto r = verify(built->file, m, 0, 400, x);
    ASSERT_TRUE(r) << messages(x);
    EXPECT_TRUE(clean(*r));
  }
}

/// Both step clips: all ten modes, the thread deals over 1, 4 and 16 workers in each deal at 1 and 8
/// steps, and a contact sheet, each equal to production. A discrete step clip holds inside a frame
/// (D11), so at 8 steps a frame inside it is one step; a continuous one is eight (on one scene: M3d).
TEST(SceneCorpus, AStepClipOfADiscreteAndOfAContinuousProperty) {
  for (bool discrete : {true, false}) {
    const std::string name = discrete ? "step-clip-visible" : "step-clip-translation";
    auto built = stepped(discrete);
    ASSERT_TRUE(built);
    expect_same(name, *built);
    for (std::uint32_t threads : {1u, 4u, 16u})
      for (VerifyMode::Deal deal : {VerifyMode::Deal::Blocks, VerifyMode::Deal::Interleaved, VerifyMode::Deal::Claimed})
        for (std::uint32_t steps : {1u, 8u}) {
          VerifyMode m{name + "-deal", {steps}, VerifyMode::Order::Random};
          m.threads = threads;
          m.deal = deal;
          ir::Diagnostics x;
          const auto r = verify(built->file, m, 0, 14, x);
          ASSERT_TRUE(r) << messages(x);
          EXPECT_TRUE(clean(*r));
        }
    ir::Diagnostics d;
    for (std::uint32_t steps : {1u, 8u}) {
      const auto sheet = contact_sheet(built->file, 12, {steps}, d);
      ASSERT_TRUE(sheet) << messages(d);
      EXPECT_TRUE(sheet->ok()) << name;
    }
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    ir::Diagnostics x;
    ASSERT_TRUE(w.describe(discrete ? 3 : 6, {8}, x)) << messages(x);
    EXPECT_EQ(w.counts().scene_copies, 1u) << name;  // one scene whatever the steps (M3d)
    EXPECT_EQ(w.state_parts().kept_steps, discrete ? 1u : 8u) << name;
  }
}

/// A step clip whose bake is missing is refused at open, with the evaluator's message naming it.
TEST(SceneCorpus, AStepClipWithoutItsBakeIsRefusedAtOpen) {
  for (bool discrete : {true, false}) {
    auto built = stepped(discrete, true);
    ASSERT_TRUE(built);
    ir::Diagnostics d;
    EXPECT_FALSE(OpenedScene::open(built->file, d));
    EXPECT_NE(messages(d).find("the StepClip has no bake"), std::string::npos) << messages(d);
  }
}

/// C3 V7's trail (D11's third carry, its interim form): every mode at 1 and 8 steps over frames before
/// its first sample, inside each clip (a head point at the shutter steps), in the gap, and past the
/// end, equal to production, with the self-check comparing each worker's scene, the range included.
TEST(SceneCorpus, AStepTrail) {
  for (std::uint32_t keep : {3u, 0u}) {
    auto built = trailed(keep);
    ASSERT_TRUE(built);
    expect_same("step-trail-keep-" + std::to_string(keep), *built);
  }
}

/// A trail past K5.d's switch is a resource's case (keeps_plain, with its local bounds, the whole
/// polyline's; rebased_draws with its resource whole or its range materialised, as production's
/// Realizer): every frame of every mode equals production after composing. Its steps hold no draw
/// in view (the trails past the switch are written own or culled, and before the first sample they
/// draw nothing), so none carries a header.
TEST(SceneCorpus, AStepTrailPastKFiveDsSwitchEqualsProductionAfterComposing) {
  auto built = trailed(3, nullptr, true);
  ASSERT_TRUE(built);
  expect_same("step-trail-past-switch", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f : {0, 3, 7, 10, 14}) {
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << "frame " << f << "\n" << messages(d);
    for (const Draw2* r : desc->overlay[0]->draws) EXPECT_NE(r->place, Place::InView) << "frame " << f;
    EXPECT_FALSE(desc->overlay[0]->header) << "frame " << f;
  }
}

/// A trail in view under a panning camera (D18 with C3 V7): every frame of every mode equals
/// production after composing. A frame whose span overlaps a clip writes the trails' records again
/// (a running trail); every other frame is a camera frame and writes none (a finished or waiting
/// trail, kept as moved). Before the first sample the trails draw nothing and the step's only other
/// draw is outside the group, so it holds no draw in view and carries no header.
TEST(SceneCorpus, AStepTrailInViewUnderAPanningCamera) {
  std::vector<std::pair<std::int64_t, std::int64_t>> clips;
  auto built = trailed(3, &clips, false, true);
  ASSERT_TRUE(built);
  expect_same("step-trail-pan", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  for (std::uint32_t steps : {1u, 8u}) {
    Worker w(o);
    for (std::int64_t f = 0; f < 16; ++f) {
      const std::uint64_t made = w.counts().records_made;
      const auto desc = w.describe(f, {steps}, d);
      ASSERT_TRUE(desc) << "frame " << f << "\n" << messages(d);
      bool in_view = false;
      for (const auto& st : desc->overlay) {
        bool any = false;
        for (const Draw2* r : st->draws) any = any || r->place == Place::InView;
        EXPECT_EQ(st->header.has_value(), any) << "frame " << f << " at " << steps;
        in_view = in_view || any;
      }
      if (f == 0) EXPECT_FALSE(in_view) << "before the first sample, at " << steps;
      bool overlaps = f == 0;
      for (const auto& [start, stop] : clips) overlaps = overlaps || (start <= f && f <= stop);
      EXPECT_EQ(w.counts().records_made > made, overlaps) << "frame " << f << " at " << steps;
    }
  }
}

/// The trail fixtures as packages, for `pld-scene verify` on a build host: keep 3 and keep 0, past
/// the switch, and in view under a pan. PLD_TRAIL_WRITE names the directory.
TEST(SceneCorpus, DISABLED_WriteTrailPackages) {
  const char* dir = std::getenv("PLD_TRAIL_WRITE");
  ASSERT_TRUE(dir) << "PLD_TRAIL_WRITE names the directory the packages are written to";
  const std::pair<const char*, std::unique_ptr<Built>> made[] = {
      {"step_trail_keep3", trailed(3)},
      {"step_trail_keep0", trailed(0)},
      {"step_trail_past_switch", trailed(3, nullptr, true)},
      {"step_trail_pan", trailed(3, nullptr, false, true)}};
  for (const auto& [name, b] : made) {
    ASSERT_TRUE(b) << name;
    const std::string path = std::string(dir) + "/" + name + ".pldn";
    std::FILE* f = std::fopen(path.c_str(), "wb");
    ASSERT_TRUE(f) << path;
    ASSERT_EQ(std::fwrite(b->file.data(), 1, b->file.size(), f), b->file.size());
    std::fclose(f);
    std::printf("%s: %zu bytes\n", path.c_str(), b->file.size());
  }
}

/// A trail's geometry varies over a span exactly when the span overlaps a clip of its track: a
/// worker describing the frames in order writes its records (and its reader's) on the frames whose
/// span from the one before overlaps a clip, and keeps them on every other. With every step varying
/// it writes them on every frame, and the descriptions are the same bytes.
TEST(SceneCorpus, AStepTrailsRecordIsWrittenOnTheFramesThatOverlapAClipAndOnNoneElse) {
  std::vector<std::pair<std::int64_t, std::int64_t>> clips;
  auto built = trailed(3, &clips);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  OpenOptions every;
  every.every_step_varies = true;
  const auto plain = OpenedScene::open(built->file, d), all = OpenedScene::open(built->file, d, every);
  ASSERT_TRUE(plain && all) << messages(d);
  const auto e = eval::SceneEvaluator::create(*built->container, d);
  ASSERT_TRUE(e) << messages(d);
  const std::int64_t end = e->duration();
  for (std::uint32_t steps : {1u, 8u}) {
    Worker a(plain), b(all);
    std::size_t written = 0, kept = 0;
    for (std::int64_t f = 0; f <= end; ++f) {
      const std::uint64_t made_a = a.counts().records_made, made_b = b.counts().records_made;
      const auto x = a.describe(f, {steps}, d), y = b.describe(f, {steps}, d);
      ASSERT_TRUE(x && y) << messages(d);
      EXPECT_EQ(x->digest, y->digest) << "frame " << f << " at " << steps;
      // The span (frame f - 1, frame f]: a clip's start or end inside it, or a clip running at its
      // start (clips_vary); the first frame writes everything.
      bool overlaps = f == 0;
      for (const auto& [start, stop] : clips) overlaps = overlaps || (start <= f && f <= stop);
      const bool made = a.counts().records_made > made_a;
      EXPECT_EQ(made, overlaps) << "frame " << f << " at " << steps;
      EXPECT_GT(b.counts().records_made, made_b) << "frame " << f << " at " << steps;
      (made ? written : kept) += 1;
    }
    EXPECT_EQ(written, 11u);  // frame 0, frames 1-6 and 9-12
    EXPECT_EQ(kept, std::size_t(end + 1) - 11u);
  }
}

TEST(SceneCorpus, AStillViewGroupKeepsItsResidentRecords) {
  // The same content under a view group that never moves: its constant draws are resident (their
  // scene maps made at open, the records at first use).
  Package s;
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, constant({1.5, 1.5, 1}));
  ViewContent c = view_content(s, view, view, false);
  auto built = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
  ASSERT_TRUE(built);
  expect_same("still-view-group", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_GT(o->counts().resident_nodes, 0u);
  Worker w(o);
  ASSERT_TRUE(w.describe(0, {1}, d)) << messages(d);
  const SlotCounts first = o->slot_counts();
  EXPECT_GT(first.draws, 0u);
  EXPECT_EQ(first.held_draws, first.draws);
  EXPECT_EQ(first.held_paths, first.paths);
  // The control empties the generation: the counters over the scene's life stay, what is held is
  // nothing; the frame described again realizes the same again.
  o->empty_slots();
  const SlotCounts emptied = o->slot_counts();
  EXPECT_EQ(emptied.made, first.made);
  EXPECT_EQ(emptied.draws, first.draws);
  EXPECT_EQ(emptied.paths, first.paths);
  EXPECT_EQ(emptied.held_draws, 0u);
  EXPECT_EQ(emptied.held_paths, 0u);
  EXPECT_EQ(emptied.emptied, 1u);
  Worker w2(o);
  ASSERT_TRUE(w2.describe(0, {1}, d)) << messages(d);
  const SlotCounts again = o->slot_counts();
  EXPECT_EQ(again.made, 2 * first.made);
  EXPECT_EQ(again.draws, 2 * first.draws);
  EXPECT_EQ(again.held_draws, first.draws);
  EXPECT_EQ(again.held_paths, first.paths);
}

TEST(SceneCorpus, AFixedWarp) {
  Package s;
  Spans span{s, {}};
  const auto at = s.group();
  s.tween(at, P::Translation, span(2, 6), constant({0, 0, 0}), constant({1, 0, 0}));
  const auto w = s.path(at, unit_square());
  styled(s, w);
  const E x = s.b.param(1), y = s.b.param(2);
  S::WarpClipT warp;
  warp.map = std::make_unique<S::ExprRefT>();
  const E wx = x + y * y * 0.2, wy = y;
  warp.map->outputs = {wx.id, wy.id};
  S::ClipContentUnion u;
  u.Set(std::move(warp));
  s.clip(w, P::Geometry, span(6, 8), std::move(u));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("fixed-warp", *built);
}

// An identity warp holds its start path whatever the node's transform at the clip's start: here a
// scale that opens from zero over the clip (C3's Restore after ShrinkToCenter), active and held.
TEST(SceneCorpus, AnIdentityWarpOverAScaleThatOpensFromZero) {
  Package s;
  Spans span{s, {}};
  const auto w = s.path(0, unit_square());
  styled(s, w);
  s.base(w, P::Scale, constant({0, 0, 1}));
  s.tween(w, P::Scale, span(2, 8), constant({0, 0, 1}), constant({1, 1, 1}));
  S::WarpClipT warp;
  warp.map = std::make_unique<S::ExprRefT>();
  warp.map->outputs = {s.b.param(1).id, s.b.param(2).id};
  S::ClipContentUnion u;
  u.Set(std::move(warp));
  s.clip(w, P::Geometry, span(2, 8), std::move(u));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("identity-warp-from-zero", *built);
}

TEST(SceneCorpus, ACurvesPartialTrimUnderAWarpIsRefusedByNameInEveryMode) {
  // A traced curve's trim is measured on its parameter, which a warp does not keep (C3 V7): under
  // the warp, active and held, every frame that draws it is refused as PLOT_TRIM_UNDER_WARP, with
  // the snapshot's message, whether its trim moves (a varying node) or holds (resident records).
  for (const bool moving : {true, false}) {
    Package s;
    Spans span{s, {}};
    const E t = s.b.param(0);
    const auto plot = s.curve(0, t * 2.0 - 2.0, sin(t * 3.0), 0, 2);
    styled(s, plot, 0.03, 0);
    if (moving) s.tween(plot, P::TrimEnd, span(0, 12), constant({0.2}), constant({0.8}));
    else s.base(plot, P::TrimEnd, constant({0.5}));
    S::WarpClipT warp;
    warp.map = std::make_unique<S::ExprRefT>();
    const E x = s.b.param(1), y = s.b.param(2);
    const E wx = x + s.b.param(0) * y * 0.5, wy = y;
    warp.map->outputs = {wx.id, wy.id};
    S::ClipContentUnion u;
    u.Set(std::move(warp));
    s.clip(plot, P::Geometry, span(4, 4), std::move(u));
    span.finish(14);
    auto built = build(s);
    ASSERT_TRUE(built);
    const auto results = expect_same(moving ? "trim-under-warp" : "held-trim-under-warp", *built);
    ASSERT_FALSE(results.empty());
    EXPECT_GT(results[0].refused_both, 0u);
    ir::Diagnostics d;
    auto e = eval::SceneEvaluator::create(*built->container, d);
    ASSERT_TRUE(e);
    EXPECT_FALSE(e->snapshot(10, {1}, d));
    EXPECT_NE(messages(d).find("PLOT_TRIM_UNDER_WARP"), std::string::npos) << messages(d);
  }
}

TEST(SceneCorpus, CurvesAndExprPaths) {
  // A constant curve, one reading time, one reading a tracker that moves late, a long one cut to
  // the view under a moving parent, and an ExprPath whose points read time.
  Package s;
  Spans span{s, {}};
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  s.tween(t, P::Value, span(14, 6), from_current(), constant({1.5, 0}));
  const E x = s.b.param(0);
  styled(s, s.curve(0, x, x * x * 0.5, -1, 1), 0.03, 0);
  styled(s, s.curve(0, x, sin(x * 3.0 + s.b.time() * 2.0), -2, 2), 0.03, 0);
  styled(s, s.curve(0, x, read(s, t, C::Property, 0, P::Value) * x * x, 0, 2), 0.03, 0);
  const auto mover = s.group();
  s.tween(mover, P::Translation, span(0, 10), constant({0, 0, 0}), constant({3, 1, 0}));
  styled(s, s.curve(mover, x * 40.0, sin(x * 9.0), -1, 1), 0.04, 0);
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto ep = s.expr_path(0, eval::test::path_verbs({V::MoveTo, V::LineTo, V::LineTo, V::Close}),
                              {zero, zero, cos(s.b.time()), zero, one, sin(s.b.time())});
  styled(s, ep);
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("curves", *built);
}

TEST(SceneCorpus, ATrimmedPoleCurveUnderAMovingViewIsCut) {
  // C3 V7's A2: a trimmed curve is cut to the view after its trim (curve_clip.h). 1/x under a view
  // group that pans while its TrimEnd rises: plain while the view is centred, past K5.d's switch
  // once it moves, where the writer writes it re-based (rebased_draws) as production does.
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const E t = s.b.param(0);
  const auto plot = s.curve(view, t * (12.0 / 14.0), (1.0 / t) * 0.75, -7, 7);
  styled(s, plot, 0.04, 0);
  s.tween(plot, P::TrimEnd, span(0, 16), constant({0.05}), constant({1}));
  s.tween(view, P::Translation, span(8, 12), constant({0, 0, 0}), constant({0, 2, 0}));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("trimmed-pole-moving-view", *built);
  ir::Diagnostics d;
  const auto c = view_form_counts(built->file, {1}, 0, -1, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_GT(c->past_switch_world, 0u);
}

TEST(SceneCorpus, AClosedLoopCutToTheViewKeepsItsSeam) {
  // C3 V7's A2: a loop that leaves the clip's box and comes back to its seam (both ends exactly
  // (-2, -1)), stroked, is cut into one run through the seam (curve_clip.h, the closure):
  // untrimmed, and revealed by its TrimEnd, under a parent that pans.
  Package s;
  Spans span{s, {}};
  const auto pan = s.group();
  s.tween(pan, P::Translation, span(4, 12), constant({0, 0, 0}), constant({1.5, -0.5, 0}));
  const E t = s.b.param(0);
  const E u = 1.0 - t * t;
  for (int k = 0; k < 2; ++k) {
    const auto loop = s.curve(pan, -2.0 + 1000.0 * u * (1.0 + t), -1.0 + 1000.0 * u * (1.0 - t), -1, 1);
    styled(s, loop, 0.4, 0);
    if (k) s.tween(loop, P::TrimEnd, span(0, 10), constant({0}), constant({1}));
  }
  span.finish(20);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("closed-loop-seam", *built);
}

/// C3 V7's A2 under C12's condition 3: the clip's weld tests a cut loop's seam through the draw's
/// scene map, so every reuse of a cut keys on the map. Frames 0-1 and 2-3 hold the same world bits
/// split two ways: the view group at (1, 0) over an unmoved parent, then an unmoved view group over
/// the parent at (1, 0); the seam's ends, 5e-6 apart, fail the stroker's test at scene x 0 and pass
/// at scene x 1. Over frame 4 the view pans right by 200 while the parent moves left by as much: the
/// world keeps its bits within the frame and the map moves, so the weld changes between steps. The
/// U's second arm slants, so the welded run's two ends lie far apart at the box's edge: a run the
/// stroker would close is written open whatever the map (curve_clip.h, the closure). The map left
/// out of any one reuse (the frame's cut, the cut memo's key, the narrow memo's key, the
/// self-check's fresh cut) makes a frame here differ from production, or the self-check report a
/// defect.
std::unique_ptr<Built> cut_loop_weld() {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto parent = s.group(view);
  s.base(view, P::Translation, constant({1, 0, 0}));
  s.tween(view, P::Translation, span(2, 0), constant({1, 0, 0}), constant({0, 0, 0}));
  s.tween(parent, P::Translation, span(2, 0), constant({0, 0, 0}), constant({1, 0, 0}));
  s.tween(view, P::Translation, span(4, 1), constant({0, 0, 0}), constant({200, 0, 0}));
  s.tween(parent, P::Translation, span(4, 1), constant({0, 0, 0}), constant({-200, 0, 0}));
  styled(s, s.sampled(parent, 0, 1, 2, {0, 0, 0, 3000, 1000, 3000, 5e-6, 0}), 0.04, 0);
  span.finish(6);
  return build(s);
}

TEST(SceneCorpus, ACutLoopsWeldIsKeyedOnItsSceneMap) {
  auto built = cut_loop_weld();
  ASSERT_TRUE(built);
  expect_same("cut-loop-weld-scene-map", *built);
  // N1's view_forms gives the clip its map in both forms (the stroker reads the scene map whichever
  // world K5.d's decision tests): the two forms agree on every draw.
  ir::Diagnostics d;
  const auto c = view_form_counts(built->file, {1}, 0, -1, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_GT(c->draws, 0u);
  EXPECT_EQ(c->other_form, 0u);
}

TEST(SceneCorpus, AnInViewDrawsSceneMapIsTheMapTheClipsWeldReads) {
  // A draw in view stores its placement in binary64, and every consumer narrows it once for the
  // stroker's coincidence test (compose.h scene_units_map). The clip's weld reads
  // eval::draw_scene_map(world, &view map), which production writes as Draw2D.scene_map: the two
  // are one map, bit for bit, at every frame of the cut loop that is in view.
  auto built = cut_loop_weld();
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  auto e = eval::SceneEvaluator::create(*built->container, d);
  ASSERT_TRUE(e) << messages(d);
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::size_t checked = 0;
  for (std::int64_t f = 0; f < e->duration(); ++f) {
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << "frame " << f << "\n" << messages(d);
    const std::vector<std::uint8_t> bytes = snapshot_of(*e, f);
    ASSERT_FALSE(bytes.empty()) << "frame " << f;
    const S::FrameSnapshot& snap = eval::test::root(bytes);
    ASSERT_TRUE(snap.overlay() && snap.overlay()->steps() && snap.overlay()->steps()->size() == 1) << "frame " << f;
    const auto* want = snap.overlay()->steps()->Get(0)->draws();
    const OverlayStep& step = *desc->overlay[0];
    std::vector<const Draw2*> shown;  // as to_snapshot writes them: those that show after composing
    for (const Draw2* r : step.draws)
      if (r->place != Place::InView || composed_shows(*r, step.header)) shown.push_back(r);
    ASSERT_TRUE(want) << "frame " << f;
    ASSERT_EQ(shown.size(), want->size()) << "frame " << f;
    for (std::size_t j = 0; j < shown.size(); ++j) {
      if (shown[j]->place != Place::InView) continue;
      const S::Affine2f* map = want->Get(flatbuffers::uoffset_t(j))->scene_map();
      ASSERT_TRUE(map) << "frame " << f;
      const Affine2 got = scene_units_map(*shown[j]);
      for (std::size_t k = 0; k < 6; ++k)
        EXPECT_EQ(std::bit_cast<std::uint32_t>(got[k]), std::bit_cast<std::uint32_t>(map->m()->Get(flatbuffers::uoffset_t(k))))
            << "frame " << f << ", entry " << k;
      ++checked;
    }
  }
  EXPECT_GT(checked, 0u);
}

/// N1's twins of C3 V7's A2 seam cases past K5.d's switch (cpp/eval/tests/curve_clip_test.cpp): the
/// writer decides a cut's seams again on the re-based values only through the seams it keeps with
/// the cut and hands to decide_rebase (rebased_draws), so each is written as production writes it.
/// The review's rectangle (precision_rectangle there): sides at local x 2^19 and 2^19 + 0.025 under a
/// node at -2^19, under an identity view group. The plain form's narrowed points weld it; re-based,
/// its ends are 0.025 apart and the stroker leaves it open. Its colour changes in every frame, so its
/// record is written again from the worker's cut memo, whose hit carries the seams.
TEST(SceneCorpus, PastTheSwitchTheSeamIsDecidedOnTheRebasedPoints) {
  Package s;
  Spans span{s, {}};
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto node = s.group(view);
  s.base(node, P::Translation, constant({-0x1p19, 0, 0}));
  const double x0 = 0x1p19, x1 = 0x1p19 + 0.025;
  const auto plot = s.sampled(node, 0, 1, 2, {x0, 0, x0, 3000, x1 + 1000, 3000, x1, 0});
  k5d_clip_detail::stroke(s, plot);
  s.tween(plot, P::StrokeColor, span(1, 6), constant({1, 1, 0}), constant({0.2, 0.9, 0.3}));
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("rebased-seam-split", *built);
  ir::Diagnostics d;
  const auto c = view_form_counts(built->file, {1}, 0, -1, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_GT(c->past_switch_world, 0u);
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 8; ++f) ASSERT_TRUE(w.describe(f, {1}, d)) << messages(d);
  EXPECT_GT(w.counts().cut.hits, 0u);  // the seams came from the memo's entry
}

/// The other direction: sides at local x 2^19 + 1/32 -+ 4e-7, which float32 narrows 1/16 apart (the
/// plain form leaves it open); re-based about the nearer side they are 8e-7 apart and the stroker
/// joins it. The second side comes back from 1000 further out, so the welded run's ends do not close.
TEST(SceneCorpus, PastTheSwitchASeamThePlainFormLeftOpenIsJoined) {
  Package s;
  s.t().root = s.frames(2);
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  const auto node = s.group(view);
  s.base(node, P::Translation, constant({-0x1p19, 0, 0}));
  const double x0 = 0x1p19 + 0.03125 - 4e-7, x1 = 0x1p19 + 0.03125 + 4e-7;
  const auto plot = s.sampled(node, 0, 1, 2, {x0, 0, x0, 3000, x1 + 1000, 3000, x1, 0});
  k5d_clip_detail::stroke(s, plot);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("rebased-seam-join", *built);
  ir::Diagnostics d;
  const auto c = view_form_counts(built->file, {1}, 0, -1, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_GT(c->past_switch_world, 0u);
}

/// A seam's closing piece in the anchor and the cull: a 4 x 4 frame zoomed 1024 about (0, 2^17), the
/// node at (-2^19, 2^17), past the switch. Only the side at local x 2^19 + 0.001 is cut into the box;
/// the closing edge at x 2^19, whose ends (1.311 apart about y = 2^17) the stroker leaves open, is the
/// seam's closing piece, and it moves the re-based anchor's x from 0.001 to 0 whatever its decision
/// (decide_rebase reads it from the seams the writer hands over).
TEST(SceneCorpus, ASeamsClosingPieceCountsInTheAnchorAndTheCullWhateverItsDecision) {
  Package s;
  s.pkg->composition->frame_size = std::make_unique<S::Vec2>(4, 4);
  s.t().root = s.frames(2);
  const auto view = s.group();
  s.pkg->composition->view_group = view;
  s.base(view, P::Scale, constant({1024, 1024, 1}));
  s.base(view, P::Translation, constant({0, -0x1p27, 0}));
  const auto node = s.group(view);
  s.base(node, P::Translation, constant({-0x1p19, 0x1p17, 0}));
  const double h = 0.6555, X = 0x1p19;
  const auto plot = s.sampled(node, 0, 1, 2, {X, -h, X + 0.001, -h, X + 0.001, h, X + 1e4, h, X, h});
  k5d_clip_detail::stroke(s, plot);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("rebased-seam-closing-piece", *built);
  ir::Diagnostics d;
  const auto c = view_form_counts(built->file, {1}, 0, -1, d);
  ASSERT_TRUE(c) << messages(d);
  EXPECT_GT(c->past_switch_world, 0u);
}

/// C3 V7's A2 below K5.d's switch: the clip keeps a closed subpath's weld only where the chord the
/// stroker closes stays off the frame through narrowed_transform(world), while a draw in view is
/// placed by its step's header times its placement (compose.h), which associates otherwise.
/// Closed: the medium read of d364e1259's scene. A 4 x 4 frame, the view group at scale 2^32 and
/// y 512, a group below it at y 2^31, and a plot at y -2^31 and scale 2^-32 through (0, 0),
/// (-2, -1024), (2, -1024) and back. Production composes 2^63 + 512 to 2^63, so the plot's world is
/// the identity; the placement cancels first (2^31 - 2^31) and the header keeps its 512. The clip
/// cuts the loop at the box's edge, y -512, and welds it through its seam; the run's ends lie about
/// 2^-31 apart in scene units, so the stroker closes them, with a chord beyond three quarters of the
/// box at production's transform and through the frame at the composed one (and the self-check
/// reports the 512: compare.h's bound is taken on the composed placement). So the plot, whose cut
/// holds a seam, is written own (Writer::weld_placed_apart): every draw of it is placed as
/// production places it, bit for bit. Open: unit scales and y 0.1, 0.2 and -0.3, so the world's
/// translation is 2^-54 and the composed one 2^-55 (apart in float32, within the bound), and the
/// plot ends 0.5 short of its start in scene units: no seam, so it stays in view, composed apart.
TEST(SceneCorpus, AWeldInViewIsPlacedWhereTheGuardTestedItsChord) {
  for (const bool closed : {true, false}) {
    const char* name = closed ? "weld-in-view-placed-closed" : "weld-in-view-placed-open";
    Package s;
    s.pkg->composition->frame_size = std::make_unique<S::Vec2>(4, 4);
    s.t().root = s.frames(2);
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    const double scale = closed ? 0x1p32 : 1;
    s.base(view, P::Scale, constant({scale, scale, 1}));
    s.base(view, P::Translation, constant({0, closed ? 512 : 0.1, 0}));
    const auto mid = s.group(view);
    s.base(mid, P::Translation, constant({0, closed ? 0x1p31 : 0.2, 0}));
    const auto plot = s.sampled(mid, 0, 1, 2, {0, 0, -2, -1024, 2, -1024, 0, closed ? 0.0 : -0.5});
    s.base(plot, P::Translation, constant({0, closed ? -0x1p31 : -0.3, 0}));
    s.base(plot, P::Scale, constant({1 / scale, 1 / scale, 1}));
    styled(s, plot, 0.04, 0);
    auto built = build(s);
    ASSERT_TRUE(built) << name;
    expect_same(name, *built);
    ir::Diagnostics d;
    auto e = eval::SceneEvaluator::create(*built->container, d);
    ASSERT_TRUE(e) << messages(d);
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    Worker w(o);
    std::size_t placed = 0, apart = 0, in_view = 0;
    for (std::int64_t f = 0; f < e->duration(); ++f) {
      const auto desc = w.describe(f, {1}, d);
      ASSERT_TRUE(desc) << name << " frame " << f << "\n" << messages(d);
      const std::vector<std::uint8_t> bytes = snapshot_of(*e, f);
      ASSERT_FALSE(bytes.empty()) << name << " frame " << f;
      const S::FrameSnapshot& snap = eval::test::root(bytes);
      ASSERT_TRUE(snap.overlay() && snap.overlay()->steps() && snap.overlay()->steps()->size() == 1) << name;
      const auto* want = snap.overlay()->steps()->Get(0)->draws();
      const OverlayStep& step = *desc->overlay[0];
      std::vector<const Draw2*> shown;  // as to_snapshot writes them: those that show after composing
      for (const Draw2* r : step.draws)
        if (r->place != Place::InView || composed_shows(*r, step.header)) shown.push_back(r);
      ASSERT_TRUE(want) << name << " frame " << f;
      ASSERT_EQ(shown.size(), want->size()) << name << " frame " << f;
      for (std::size_t j = 0; j < shown.size(); ++j) {
        const Affine2 got = composed_transform(*shown[j], step.header);
        const auto* m = want->Get(flatbuffers::uoffset_t(j))->transform()->m();
        bool same = true;
        for (std::size_t k = 0; k < 6; ++k)
          same = same && std::bit_cast<std::uint32_t>(got[k]) == std::bit_cast<std::uint32_t>(m->Get(flatbuffers::uoffset_t(k)));
        ++placed;
        apart += !same;
        in_view += shown[j]->place == Place::InView;
      }
    }
    EXPECT_GT(placed, 0u) << name;
    if (closed) {
      EXPECT_EQ(apart, 0u) << name;  // written own: production's transform, which the guard read
      EXPECT_GT(w.counts().own_by_range, 0u) << name;
    } else {
      // No seam: A2 leaves its placement to N1, in view, where the scene composes apart.
      EXPECT_EQ(in_view, placed) << name;
      EXPECT_GT(apart, 0u) << name;
    }
  }
}

TEST(SceneCorpus, AnInWorldCardWhoseContentHoldsWhileItMoves) {
  Package s;
  Spans span{s, {}};
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, -6, 1}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.tween(card, P::Translation, span(2, 10), constant({0, 4, 1}), constant({1, 4, 2}));
  const auto label = s.path(card, unit_square());
  styled(s, label);
  const auto changing = s.path(card, unit_square());
  styled(s, changing);
  s.tween(changing, P::FillColor, span(14, 4), constant({0.2, 0.4, 0.8}), constant({0.8, 0.4, 0.2}));
  s.path(0, unit_square());
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("card", *built);
}

/// A mesh, a kernel surface reading time and a tracker, lights and an
/// environment, and a camera of `projection` that moves.
std::unique_ptr<Built> three_d(Package& s, S::Projection projection) {
  Spans span{s, {}};
  const auto cam = s.camera(0, projection);
  s.tween(cam, P::Translation, span(3, 10), constant({0, -5, 0}), constant({1, -4, 0.5}));
  if (projection == S::Projection::Orthographic) s.base(cam, P::OrthoHeight, constant({6}));
  const auto sun = s.light();
  s.tween(sun, P::Rotation, span(0, 12), constant({1, 0, 0, 0}), constant({0.92388, 0.38268, 0, 0}));
  const auto env = s.light(0, S::LightKind::Environment);
  s.base(env, P::Illuminance, constant({0.3}));
  const auto t = tracker(s);
  s.base(t, P::Value, constant({1, 0}));
  s.tween(t, P::Value, span(16, 4), from_current(), constant({2, 0}));
  const auto mesh = s.mesh(0);
  s.tween(mesh, P::Opacity, span(6, 6), constant({1}), constant({0.5}));
  const E u = s.b.param(0), v = s.b.param(1);
  const E k = read(s, t, C::Property, 0, P::Value) + 0.5;
  s.surface(0, u, v, (u * u + v * v) * k * sin(s.b.time()));
  const auto unlit = s.mesh(0);
  s.pkg->composition->nodes[unlit]->domain = S::RadiometricDomain::DisplayReferred;
  span.finish(24);
  return build(s);
}

TEST(SceneCorpus, MeshKernelLightsAndAPerspectiveCamera) {
  Package s;
  auto built = three_d(s, S::Projection::Perspective);
  ASSERT_TRUE(built);
  expect_same("3d-perspective", *built);
}

TEST(SceneCorpus, ColoursAtVerticesSurviveTheFrameCheck) {
  // No shader or other feature that would already ask for the description's own oracle.
  Package s;
  s.camera();
  s.mesh(0);
  S::MeshDataT mesh;
  mesh.positions = {0, 0, 0, 1, 0, 0, 0, 1, 0};
  mesh.indices = {0, 1, 2};
  mesh.colors = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  flatbuffers::FlatBufferBuilder fb;
  s.resources.back() = eval::test::finish(fb, S::MeshData::Pack(fb, &mesh));
  Spans{s, {}}.finish(1);
  const auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  const auto e = eval::SceneEvaluator::create(*built->container, d);
  ASSERT_TRUE(e) << messages(d);
  ir::Diagnostics refused;
  EXPECT_FALSE(e->snapshot(0, {1}, refused)) << "a snapshot would silently drop the vertex colours";
  EXPECT_TRUE(refused.has_errors());
  Worker worker(o);
  const auto frame = worker.describe(0, {1}, d);
  ASSERT_TRUE(frame && frame->scene3) << messages(d);
  ASSERT_EQ(frame->scene3->draw_count, 1u);
  EXPECT_TRUE(frame->scene3->draw(0).vertex_colors);
}

TEST(SceneCorpus, AnOrthographicCamera) {
  Package s;
  auto built = three_d(s, S::Projection::Orthographic);
  ASSERT_TRUE(built);
  expect_same("3d-orthographic", *built);
}

TEST(SceneCorpus, LampsASkyAndAFillThatMoveWithinTheShutter) {
  Package s;
  Spans span{s, {}};
  s.camera();
  s.mesh(0);
  const auto shy = s.mesh(0);
  s.pkg->composition->nodes[shy]->kind.AsSurface()->casts_shadows = false;
  const auto pair = s.group();
  s.mesh(pair), s.mesh(pair);
  const auto carrier = s.group();
  s.tween(carrier, P::Translation, span(2, 8), constant({0, 0, 1}), constant({1, 2, 3}));
  const auto panel = s.light(carrier, S::LightKind::Rectangle);
  auto& l = *s.pkg->composition->nodes[panel]->kind.AsLight();
  l.width = 2, l.height = 1, l.two_sided = true;
  s.base(panel, P::Power, constant({900}));
  s.tween(panel, P::LightColor, span(6, 6), constant({1, 1, 1}), constant({0, 0, 0}));  // out
  const auto shade = s.group(carrier);  // a ball in a thing of its own, which goes along and opens its cone
  s.mesh(shade);
  const auto bulb = s.light(carrier, S::LightKind::Ball);
  s.pkg->composition->nodes[bulb]->kind.AsLight()->stands_in = shade;
  s.base(bulb, P::Power, constant({400})), s.base(bulb, P::LampRadius, constant({0.05}));
  s.tween(bulb, P::ConeAngle, span(4, 6), constant({0.5}), constant({6.283185307179586}));
  const auto sun = s.light();
  s.pkg->composition->nodes[sun]->kind.AsLight()->angular_size = 0.2;
  auto lit = std::make_unique<S::ThingsT>(), casts = std::make_unique<S::ThingsT>();  // each lamp for some of them
  lit->only = {pair, shy}, casts->but = {pair};
  s.pkg->composition->nodes[panel]->kind.AsLight()->lights = std::move(lit);
  s.pkg->composition->nodes[sun]->kind.AsLight()->casts = std::move(casts);
  s.tween(sun, P::Rotation, span(8, 8), constant({1, 0, 0, 0}), constant({0.92388, 0.38268, 0, 0}));
  const auto sky = s.light(0, S::LightKind::Sky);
  s.base(sky, P::LightColor, constant({0.1, 0.2, 0.6}));
  s.base(sky, P::HorizonColor, constant({0.5, 0.5, 0.6}));
  s.base(sky, P::GroundColor, constant({0.1, 0.1, 0.1}));
  s.tween(sky, P::Illuminance, span(0, 5), constant({1}), constant({2}));
  const auto fill = s.light(0, S::LightKind::Fill);
  auto& f = *s.pkg->composition->nodes[fill]->kind.AsLight();
  f.automatic = true;
  f.mean_color = std::make_unique<S::Vec3>(0.5, 0.4, 0.3);
  f.area = 12;
  f.middle = std::make_unique<S::Vec3>(0.5, 0, 1), f.reach = 2;
  s.pkg->composition->look = S::Look::Vivid;
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("lamps", *built);
}

// The frames of `--light all` (WorkerOptions::all_light) have no fill, and are checked as such.
TEST(SceneCorpus, AllTheLightWithoutAFillThatTheSnapshotHas) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  s.tween(s.mesh(0), P::Translation, span(2, 6), constant({0, 0, 0}), constant({1, 0, 0}));
  s.base(s.light(), P::Illuminance, constant({2}));
  s.base(s.light(0, S::LightKind::Sky), P::Illuminance, constant({1}));
  const auto fill = s.light(0, S::LightKind::Fill);
  s.tween(fill, P::Illuminance, span(4, 6), constant({0.3}), constant({0.6}));  // which moves alone in the last frames
  span.finish(12);
  const auto built = build(s);
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  for (const std::uint32_t steps : {1u, 2u, 8u}) {
    VerifyMode m{"all-light-s" + std::to_string(steps), {steps}};
    m.all_light = true;
    const auto r = verify(built->file, m, 0, 14, d);
    ASSERT_TRUE(r) << messages(d);
    EXPECT_TRUE(clean(*r)) << (r->examples.empty() ? "" : r->examples[0]);
    WorkerOptions all;
    all.all_light = true;
    const SelfCheckAs on(true);  // and as a worker checks its own frames
    const auto lit = Worker(o, all).describe(3, {steps}, d), plain = Worker(o).describe(3, {steps}, d);
    ASSERT_TRUE(lit && plain) << messages(d);
    EXPECT_TRUE(lit->scene3->fill.dark());
    EXPECT_FALSE(plain->scene3->fill.dark());
    EXPECT_FALSE(lit->scene3->sky.dark());
  }
}

// Suns with an automatic fill beside them have a little daylight from all round (frame_light.h's kDaylight): with all the light as a sky, even
// all round. Beside a fill that the author states there is none.
TEST(SceneCorpus, DaylightIsASkyWithAllTheLight) {
  for (const bool stated : {false, true}) {
    Package s;
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    s.mesh(0);
    s.base(s.light(), P::Illuminance, constant({8}));
    const auto fill = s.light(0, S::LightKind::Fill);
    S::LightT& l = *s.pkg->composition->nodes[fill]->kind.AsLight();
    l.automatic = true, l.mean_color = std::make_unique<S::Vec3>(0, 0, 0), l.area = 20, l.middle = std::make_unique<S::Vec3>(0, 0, 0), l.reach = 1;
    s.base(fill, P::Illuminance, constant({.5}));
    if (stated) s.base(s.light(0, S::LightKind::Fill), P::Illuminance, constant({2}));
    s.t().root = s.frames(1);
    const auto built = build(s);
    ASSERT_TRUE(built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    WorkerOptions all;
    all.all_light = true;
    const SelfCheckAs on(true);
    const auto lit = Worker(o, all).describe(0, {1}, d);
    ASSERT_TRUE(lit) << messages(d);
    EXPECT_TRUE(lit->scene3->fill.dark());
    ASSERT_EQ(lit->scene3->sky.dark(), stated);
    if (stated) continue;
    const SkyValue& sky = lit->scene3->sky.at(0);
    const auto light = ir::to_light(eval::kDaylightColor);
    for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(sky.overhead[k], eval::kDaylight * 8 / std::numbers::pi * .5 * light[k], 1e-6);
    EXPECT_EQ(sky.horizon, sky.overhead);
    EXPECT_EQ(sky.ground, sky.overhead);
  }
}

TEST(SceneCorpus, LayoutPosesAndTravels) {
  Package s;
  const auto row = s.group();
  const auto sq = s.path(row, unit_square());
  styled(s, sq);
  const auto moved = s.path(0, unit_square());
  styled(s, moved);
  s.t().root = s.frames(24);
  auto built = build(s, [&](ir::PackageBuild& pb) {
    for (auto [frame, x] : {std::pair{0, 1.0}, std::pair{8, 2.5}, std::pair{15, -1.0}}) {
      auto box = std::make_unique<S::LayoutBoxT>();
      box->node = sq;
      box->frame = frame;
      box->origin = std::make_unique<S::Vec2>(x, 0);
      box->min = std::make_unique<S::Vec2>(x - 0.5, -0.5);
      box->max = std::make_unique<S::Vec2>(x + 0.5, 0.5);
      pb.object().baked->layout.push_back(std::move(box));
    }
    auto travel = std::make_unique<S::LayoutTravelT>();
    travel->node = moved;
    travel->start = 4;
    travel->end = 12;
    travel->until = 12;
    travel->from = std::make_unique<S::Vec2>(0, 0);
    travel->to = std::make_unique<S::Vec2>(2, 1);
    pb.object().baked->layout_travel.push_back(std::move(travel));
  });
  ASSERT_TRUE(built);
  expect_same("layout", *built);
}

TEST(SceneCorpus, AnimatedPaintOrderWithNaN) {
  // ZIndex and PaintRank tweened across siblings, each NaN over a span (NaN sorts as 0).
  Package s;
  Spans span{s, {}};
  std::vector<std::uint32_t> nodes;
  for (int k = 0; k < 4; ++k) {
    const auto n = s.path(0, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({0.3 * k, 0.2 * k, 0}));
    nodes.push_back(n);
  }
  s.tween(nodes[0], P::ZIndex, span(2, 8), constant({0}), constant({3}));
  s.tween(nodes[1], P::PaintRank, span(6, 8), constant({2}), constant({-1}));
  const E nan = s.b.constant(0.0) / s.b.constant(0.0);
  s.base(nodes[2], P::ZIndex, expr({select(lt(s.b.time(), s.b.constant(0.2)), nan, s.b.constant(1.0)).id}));
  s.base(nodes[3], P::PaintRank, expr({select(lt(s.b.time(), s.b.constant(0.1)), s.b.constant(0.5), nan).id}));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("paint-order", *built);
}

TEST(SceneCorpus, MoversAmongConstantSiblingsNestedAndHidden) {
  // D6's paint walk with movers (a node whose ZIndex or PaintRank can vary) among constant
  // siblings: a mover at the roots; movers crossing constant ranks, and tying with one (the
  // sibling index decides); a mover group holding a mover and constant ranks of its own; a mover
  // under a parent whose visibility varies, and one under a parent hidden at every instant; a
  // mover whose own visibility varies; a rank that is NaN over a span (NaN sorts as 0); and a
  // rank stepped once outside every tween's interval.
  Package s;
  Spans span{s, {}};
  auto square = [&](std::uint32_t parent, double x, double y) {
    const auto n = s.path(parent, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({x, y, 0}));
    return n;
  };
  const auto left = s.group();
  std::vector<std::uint32_t> a;
  for (int k = 0; k < 6; ++k) a.push_back(square(left, 0.2 * k, 0));
  s.base(a[2], P::ZIndex, constant({1}));
  s.base(a[4], P::ZIndex, constant({2}));
  const auto m1 = square(left, 0.1, 0.3);  // crosses a[2] and a[4], ties a[4] at the end
  s.tween(m1, P::ZIndex, span(2, 10), constant({-1}), constant({2}));
  const auto m2 = s.group(left);  // a mover group, with a mover and constant ranks inside
  s.tween(m2, P::PaintRank, span(4, 6), constant({0}), constant({-2}));
  std::vector<std::uint32_t> b;
  for (int k = 0; k < 4; ++k) b.push_back(square(m2, 0.2 * k, -0.4));
  s.base(b[3], P::ZIndex, constant({-1}));
  s.tween(b[0], P::ZIndex, span(6, 12), constant({0}), constant({5}));
  const E nan = s.b.constant(0.0) / s.b.constant(0.0);
  s.base(b[1], P::PaintRank, expr({select(lt(s.b.time(), s.b.constant(0.3)), nan, s.b.constant(-3.0)).id}));
  a.push_back(square(left, 1.4, 0));  // a constant sibling after the movers
  const auto blink = s.group();       // visibility varies: its mover is skipped while hidden
  s.base(blink, P::Visible, expr({lt(sin(s.b.time() * 20.0), s.b.constant(0.0)).id}));
  std::vector<std::uint32_t> c;
  for (int k = 0; k < 3; ++k) c.push_back(square(blink, 0.2 * k, -0.8));
  s.tween(c[1], P::ZIndex, span(3, 9), constant({0}), constant({4}));
  const auto hidden = s.group();  // hidden at every instant: its mover never draws
  s.base(hidden, P::Visible, constant({0}));
  const auto h = square(hidden, 0, 1);
  square(hidden, 0.2, 1);
  s.tween(h, P::ZIndex, span(2, 10), constant({0}), constant({3}));
  const auto root_mover = square(0, -0.5, -1);  // at the roots, before and after `left`
  s.tween(root_mover, P::ZIndex, span(8, 8), constant({-1}), constant({1}));
  s.tween(root_mover, P::Visible, span(14, 1), constant({1}), constant({0}));
  const auto stepped = square(0, 1, 1);  // a rank that changes once, between tweens
  s.tween(stepped, P::PaintRank, span(16, 0), constant({0}), constant({-4}));
  for (int k = 0; k < 3; ++k) square(0, -1 + 0.3 * k, 1.2);
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("movers", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_FALSE(o->counts().paint_order_static);
}

/// A mover whose ancestor's visibility changes while the mover's rank step does not run: the
/// mover's draw drops out and comes back, equal to the oracle, with no mover placed from the scene
/// while it holds (its place kept from the instant its rank last ran; its ancestors' visibility read
/// every step) but on the frame it shows again: nothing present read its rank while it was hidden
/// (the presence row), so its rank step runs again there, once.
TEST(SceneCorpus, AMoverUnderAnAncestorThatHidesKeepsItsPlace) {
  Package s;
  Spans span{s, {}};
  const auto parent = s.group();
  s.tween(parent, P::Visible, span(10, 1), constant({1}), constant({0}));
  s.tween(parent, P::Visible, span(14, 1), constant({0}), constant({1}));
  std::vector<std::uint32_t> squares;
  for (int k = 0; k < 4; ++k) {
    squares.push_back(s.path(parent, unit_square()));
    styled(s, squares.back());
    s.base(squares.back(), P::Translation, constant({0.3 * k, 0, 0}));
  }
  s.tween(squares[0], P::ZIndex, span(2, 4), constant({0}), constant({1}));
  styled(s, s.path(0, unit_square()));  // beside the group: drawn throughout
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("mover-under-a-hiding-ancestor", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::vector<std::size_t> drawn;
  for (std::int64_t f = 0; f < 24; ++f) {
    const std::uint64_t placed = w.counts().movers_placed;
    ir::Diagnostics x;
    const auto desc = w.describe(f, {1}, x);
    ASSERT_TRUE(desc) << messages(x);
    drawn.push_back(desc->overlay[0]->draws.size());
    if (f >= 8) EXPECT_EQ(w.counts().movers_placed - placed, f == 14 ? 1u : 0u) << "frame " << f;
  }
  EXPECT_LT(drawn[12], drawn[8]);   // hidden with its parent
  EXPECT_EQ(drawn[20], drawn[8]);   // and back
}

/// A mover whose rank tweens while an ancestor hides it: nothing present reads its rank while it is
/// hidden, so its rank step does not run there (the presence row) and no frame places it; the frame
/// it shows again runs the step and places it once, and no frame after does (D6's settled steps).
TEST(SceneCorpus, AMoverWhoseRankMovesWhileHiddenIsPlacedOnceWhenItShowsAgain) {
  Package s;
  Spans span{s, {}};
  const auto parent = s.group();
  s.tween(parent, P::Visible, span(10, 1), constant({1}), constant({0}));
  s.tween(parent, P::Visible, span(16, 1), constant({0}), constant({1}));
  std::vector<std::uint32_t> squares;
  for (int k = 0; k < 3; ++k) {
    squares.push_back(s.path(parent, unit_square()));
    styled(s, squares.back());
    s.base(squares.back(), P::Translation, constant({0.3 * k, 0, 0}));
  }
  s.tween(squares[0], P::ZIndex, span(12, 2), constant({0}), constant({3}));
  styled(s, s.path(0, unit_square()));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("mover-ranked-while-hidden", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::uint64_t while_hidden = 0;
  std::vector<std::size_t> drawn;
  for (std::int64_t f = 0; f < 24; ++f) {
    const std::uint64_t placed = w.counts().movers_placed;
    ir::Diagnostics x;
    const auto desc = w.describe(f, {1}, x);
    ASSERT_TRUE(desc) << messages(x);
    drawn.push_back(desc->overlay[0]->draws.size());
    const std::uint64_t now = w.counts().movers_placed - placed;
    if (f >= 11 && f < 16) while_hidden += now;
    if (f >= 16) EXPECT_EQ(now, f == 16 ? 1u : 0u) << "frame " << f;
  }
  EXPECT_EQ(while_hidden, 0u);
  EXPECT_LT(drawn[13], drawn[8]);   // hidden with its parent
  EXPECT_EQ(drawn[20], drawn[8]);   // and back
}

/// Only ranks move (two siblings' ZIndex and PaintRank tweened across each other, over a span that
/// holds inside some frames' shutter intervals and crosses others): a rank's step writes no record
/// again, so every record of a frame is kept or resident, and every description equals the oracle
/// at 1 and 8 shutter steps under the self-check. Fails if a record ever comes to read a rank.
TEST(SceneCorpus, AFrameWhereOnlyARankMovesKeepsItsRecords) {
  Package s;
  Spans span{s, {}};
  std::vector<std::uint32_t> n;
  for (int k = 0; k < 3; ++k) {
    n.push_back(s.path(0, unit_square()));
    styled(s, n.back());
    s.base(n.back(), P::Translation, constant({0.3 * k, 0.1 * k, 0}));
  }
  s.tween(n[0], P::ZIndex, span(2, 10), constant({0}), constant({2}));
  s.tween(n[2], P::PaintRank, span(4, 8), constant({0}), constant({-3}));
  span.finish(16);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("only-ranks", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  for (std::uint32_t steps : {1u, 8u}) {
    Worker w(o);
    ir::Diagnostics x;
    // By frame 4 every shutter-step scene exists and has written its records once.
    for (std::int64_t f = 0; f <= 4; ++f) ASSERT_TRUE(w.describe(f, {steps}, x)) << messages(x);
    const std::uint64_t made = w.counts().records_made, placed = w.counts().movers_placed;
    for (std::int64_t f = 5; f < 16; ++f) ASSERT_TRUE(w.describe(f, {steps}, x)) << messages(x);
    EXPECT_EQ(w.counts().records_made, made) << steps << " steps: a rank's step wrote a record again";
    EXPECT_GT(w.counts().movers_placed, placed) << steps << " steps";
  }
}

/// A mover inside an in-world card's content. A card's content is not ordered by the overlay's
/// paint walk: Writer::card sorts its content with the sort-everything walk (paint()) and writes it
/// whole in every frame (D3: a kind of record without a list), so it keeps no paint-order state and
/// equals the oracle as it did.
TEST(SceneCorpus, AMoverInsideACardsContent) {
  Package s;
  Spans span{s, {}};
  const auto cam = s.camera();
  s.base(cam, P::Translation, constant({0, -6, 1}));
  const auto card = s.group(0, S::Embedding::PlanarInWorld);
  s.base(card, P::Translation, constant({0, 4, 1}));
  std::vector<std::uint32_t> items;
  for (int k = 0; k < 4; ++k) {
    items.push_back(s.path(card, unit_square()));
    styled(s, items.back());
    s.base(items.back(), P::Translation, constant({0.3 * k, 0, 0}));
  }
  s.tween(items[1], P::ZIndex, span(2, 10), constant({-1}), constant({2}));
  span.finish(16);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("mover-in-a-card", *built);
}

/// Nodes drawn beside others by name (package.fbs Node.order_by, Order), at rest and changed by steps, with ranks and
/// visibility that change too, in random trees (eval's order_scene.h, whose own test holds the snapshot to the rule).
TEST(SceneCorpus, NodesDrawnBesideOthersInRandomTrees) {
  const std::uint32_t seeds = kSanitized ? 6 : 60;
  std::size_t movers = 0, at_rest = 0;
  for (std::uint32_t seed = 1; seed <= seeds; ++seed) {
    OrderScene o = order_scene(1000 + seed, 6 + seed % 30, 8, seed % 3 == 0, seed % 5 == 0);
    auto built = build(*o.package);
    ASSERT_TRUE(built) << seed;
    expect_same("orders-" + std::to_string(seed), *built);
    ir::Diagnostics d;
    const auto opened = OpenedScene::open(built->file, d);
    ASSERT_TRUE(opened) << messages(d);
    movers += !opened->counts().paint_order_static;
    at_rest += opened->counts().paint_order_static;
  }
  EXPECT_GT(movers, 0u);
  EXPECT_GT(at_rest, 0u);
}

/// A picture of a mask, and in it a node from outside: what fades the mask's group and the node alike fades whoever paints
/// with the picture, and nothing in the picture (package.fbs SoftPicture).
TEST(SceneCorpus, APictureOfAMaskIsFadedOnceByWhatIsAboveItsGroupAndANodeInIt) {
  Package s;
  Spans span{s, {}};
  const auto p = s.group(), g = s.group(p);
  s.tween(p, P::Opacity, span(2, 8), constant({1}), constant({0.25}));
  styled(s, s.path(g, unit_square()));
  const auto mask = s.group(g), hole = s.path(mask, unit_square()), other = s.path(p, unit_square());
  s.pkg->composition->nodes[g]->mask_kind = S::MaskKind::Alpha;
  s.pkg->composition->nodes[mask]->part = S::Part::Mask;
  styled(s, hole, 0), styled(s, other, 0);
  s.pkg->composition->nodes[other]->order_by.emplace_back(hole, S::OrderSide::InFront);
  s.base(other, P::Order, constant({1}));
  const auto user = s.whole_picture(0, s.soft_picture(mask, {0.1, 0.1}));
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("mask-picture", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  const auto e = eval::SceneEvaluator::create(*built->container, d);
  ASSERT_TRUE(o && e) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 12; ++f) {
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const Draw2* use = nullptr;
    for (const Draw2* x : desc->overlay[0]->draws)
      if (x->entity == e->entity(user)) use = x;
    ASSERT_TRUE(use) << f;
    EXPECT_FLOAT_EQ(use->color[3], float(e->evaluate(f * s.frame).nodes[p][P::Opacity][0])) << f;
    const PictureContent& c = *use->picture->soft->content;
    ASSERT_EQ(c.draws.size(), 2u) << f;
    for (const Draw2& x : c.draws) EXPECT_EQ(x.opacity, 1.0f) << f;
  }
}

/// Nodes beside others among layers (Node.part, isolate, blend, LayerOpacity), and pictures of some of the nodes, Sources first: a
/// picture holds the draws whose places its source holds, in their order and in the layers between, each where it is
/// from the source and as faded as it is under it; and it shows and fades as its source does where that stands.
TEST(SceneCorpus, LayersAndPicturesHoldWhatStandsInThem) {
  const std::uint32_t seeds = kSanitized ? 6 : 60;
  std::size_t seen = 0, joined = 0, departed = 0;
  for (std::uint32_t seed = 1; seed <= seeds; ++seed) {
    OrderScene o = order_scene(3000 + seed, 8 + seed % 30, 6, seed % 3 == 0, seed % 7 == 0, true);
    Package& s = *o.package;
    const std::uint32_t count = std::uint32_t(o.nodes.size());
    // A Source, the innermost nodes that another may join, and some of the rest.
    std::vector<std::uint32_t> of;
    const auto take = [&](std::uint32_t i, std::size_t most) {
      if (i != 0 && of.size() < most && o.nodes[i].part != S::Part::Clip && std::find(of.begin(), of.end(), i) == of.end())
        of.push_back(i);
    };
    for (std::uint32_t i = 1; i < count; ++i)
      if (o.nodes[i].part == S::Part::Source) take(i, 1);
    for (std::uint32_t i = 1; i < count; ++i)
      for (const auto& [n, behind] : o.nodes[i].by)
        if (const std::uint32_t up = std::uint32_t(o.nodes[n].parent); !o.holds(up, i)) take(up, 4);
    for (std::uint32_t i = 1 + seed % 3; i < count; i += 3) take(i, 5);
    std::vector<std::uint32_t> users;
    for (const std::uint32_t i : of) users.push_back(s.whole_picture(0, s.soft_picture(i, {0.1, 0.1})));
    auto built = build(s);
    ASSERT_TRUE(built) << seed;
    expect_same("layers-" + std::to_string(seed), *built);
    ir::Diagnostics d;
    const auto opened = OpenedScene::open(built->file, d);
    const auto e = eval::SceneEvaluator::create(*built->container, d);
    ASSERT_TRUE(opened && e) << messages(d);
    Worker w(opened);
    for (std::int64_t f = 0; f < o.frames; ++f) {
      const std::string where = "seed " + std::to_string(seed) + " frame " + std::to_string(f);
      const auto desc = w.describe(f, {1}, d);
      ASSERT_TRUE(desc) << where << "\n" << messages(d);
      const eval::EvaluatedScene at = e->evaluate(f * s.frame);
      const auto value = [&](std::uint32_t i, P id) { return at.nodes[i][id][0]; };
      for (std::size_t k = 0; k < of.size(); ++k) {
        const std::uint32_t source = of[k];
        const Draw2* use = nullptr;
        for (const Draw2* x : desc->overlay[0]->draws)
          if (x->entity == e->entity(users[k])) use = x;
        ASSERT_EQ(use != nullptr, o.shown(source, std::size_t(f))) << where << " source " << source;
        if (!use) continue;
        double fade = 1;
        for (std::uint32_t a : o.over(source, std::size_t(f)))
          if (a) fade *= value(a, P::Opacity);  // but the root's, which is its user's too
        std::set<std::uint32_t> over;  // each layer above its place, or above one that holds its place
        for (std::uint32_t p : o.place(source, std::size_t(f)))
          for (std::int32_t a = std::int32_t(p); a > 0; a = o.nodes[std::size_t(a)].parent) over.insert(std::uint32_t(a));
        for (std::uint32_t a : over) fade *= value(a, P::LayerOpacity);
        EXPECT_NEAR(use->color[3], fade, 1e-6) << where << " source " << source;

        const std::vector<std::uint32_t> want = o.drawn(std::size_t(f), source);
        const PictureContent& c = *use->picture->soft->content;
        ASSERT_EQ(c.draws.size(), want.size()) << where << " source " << source;
        const auto map = [&](std::uint32_t i) {  // node i's plane in the world, column by column
          const auto& m = at.nodes[i].world;
          return std::array<double, 6>{m[0], m[1], m[4], m[5], m[12], m[13]};
        };
        const std::array<double, 6> up = map(source);
        const double det = up[0] * up[3] - up[1] * up[2];
        for (std::size_t n = 0; n < want.size(); ++n) {
          const std::uint32_t i = want[n];
          const Draw2& x = c.draws[n];
          if (o.nodes[i].part != S::Part::Clip && !use->picture->soft->alpha) {  // else it holds no colour of its own
            EXPECT_EQ(x.color[0], float(double(i % 16) / 16)) << where << " source " << source << " draw " << n;
            EXPECT_EQ(x.color[1], float(double(i / 16) / 16)) << where << " source " << source << " draw " << n;
          }
          const std::array<double, 6> m = map(i);
          for (int col = 0; col < 3; ++col) {
            const double a = m[std::size_t(2 * col)] - (col == 2 ? up[4] : 0), b = m[std::size_t(2 * col + 1)] - (col == 2 ? up[5] : 0);
            EXPECT_NEAR(x.transform[std::size_t(2 * col)], (up[3] * a - up[2] * b) / det, 1e-4) << where << " node " << i;
            EXPECT_NEAR(x.transform[std::size_t(2 * col + 1)], (up[0] * b - up[1] * a) / det, 1e-4) << where << " node " << i;
          }
          joined += !o.holds(source, i);
          if (o.nodes[i].part == S::Part::Clip) continue;
          EXPECT_NEAR(x.opacity, o.within(i, std::size_t(f), source), 1e-6) << where << " source " << source << " node " << i;
        }
        for (std::uint32_t i = 1; i < count; ++i)
          departed += i != source && o.nodes[i].draws && o.holds(source, i) && o.shown(i, std::size_t(f)) &&
                      std::find(want.begin(), want.end(), i) == want.end();

        std::vector<DrawGroup> runs;
        const std::vector<std::uint32_t> held = o.place(source, std::size_t(f));
        for (OrderScene::Group g : o.groups(want, std::size_t(f), source)) {
          if (g.node == source) {  // its fade, its mode and what it left are its user's
            g.opacity = 1, g.blend = S::BlendMode::Normal;
            g.isolate = o.nodes[source].isolates && (g.clipped || o.mixes(source));
            if (!g.clipped && !g.isolate && g.mask == S::MaskKind::None) continue;
          } else if (std::find(held.begin(), held.end(), g.node) != held.end()) {
            continue;
          }
          DrawGroup r;
          r.first = g.first, r.last = g.last, r.mask_first = g.mask_first, r.mask = g.mask, r.clipped = g.clipped;
          r.isolate = g.isolate, r.blend = g.blend, r.opacity = g.opacity;
          runs.push_back(r);
        }
        std::vector<DrawGroup> got = c.groups;
        for (std::uint32_t n = 0; n < c.draws.size(); ++n)  // the mode of one draw is that of a run of it alone
          if (c.draws[n].blend != S::BlendMode::Normal) {
            DrawGroup r;
            r.first = n, r.last = n + 1, r.blend = c.draws[n].blend;
            got.push_back(r);
          }
        std::stable_sort(got.begin(), got.end(), [](const DrawGroup& a, const DrawGroup& b) {
          return std::tuple(a.first, ~a.last) < std::tuple(b.first, ~b.last);
        });
        const auto words = [](const std::vector<DrawGroup>& groups) {
          std::string out;
          for (const DrawGroup& g : groups)
            out += std::to_string(g.first) + "-" + std::to_string(g.last) + (g.clipped ? " clip" : "") + " mask " +
                   std::to_string(int(g.mask)) + "@" + std::to_string(g.mask_first) + (g.isolate ? " isolate" : "") + " blend " +
                   std::to_string(int(g.blend)) + " " + std::to_string(g.opacity) + "\n";
          return out;
        };
        EXPECT_EQ(words(got), words(runs)) << where << " source " << source;
        ++seen;
      }
    }
  }
  EXPECT_GT(seen, 300u / (kSanitized ? 10 : 1));
  EXPECT_GT(joined, 100u / (kSanitized ? 10 : 1));
  if (!kSanitized) EXPECT_GT(departed, 50u);  // the reduced corpus draws too few scenes to meet one
}

/// An order that never changes is part of the paint order made at open: where nothing else varies the overlay is one
/// resident realization, as without it.
TEST(SceneCorpus, AnOrderAtRestCostsNoWalk) {
  Package s;
  Spans span{s, {}};
  const auto hand = s.group();
  const auto thumb = s.path(hand, unit_square()), palm = s.path(hand, unit_square());
  const auto sword = s.path(0, unit_square());
  for (const auto n : {thumb, palm, sword}) styled(s, n);
  s.pkg->composition->nodes[sword]->order_by.emplace_back(thumb, S::OrderSide::InFront);
  s.base(sword, P::Order, constant({1}));
  span.finish(4);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("an-order-at-rest", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  EXPECT_TRUE(o->counts().paint_order_static);
  EXPECT_TRUE(o->counts().overlay_resident);
  Worker w(o);
  ir::Diagnostics x;
  const auto desc = w.describe(0, {1}, x);
  ASSERT_TRUE(desc) << messages(x);
  std::vector<std::uint32_t> drawn;
  for (const Draw2* one : desc->overlay[0]->draws)
    if (drawn.empty() || drawn.back() != one->entity) drawn.push_back(one->entity);
  const auto e = [&](std::uint32_t n) { return o->evaluator().entity(n); };
  EXPECT_EQ(drawn, (std::vector<std::uint32_t>{e(thumb), e(sword), e(palm)}));
}

/// An order that changes between two frames is placed at those two and at no other; one that an expression changes
/// inside a frame's shutter is drawn as it is at each step; and one whose named node is hidden, or whose named node's
/// parent is, as the evaluator has it.
TEST(SceneCorpus, AnOrderIsPlacedWhereItChanges) {
  Package s;
  Spans span{s, {}};
  const auto hand = s.group();
  std::vector<std::uint32_t> fingers;
  for (int k = 0; k < 5; ++k) {
    fingers.push_back(s.path(hand, unit_square()));
    styled(s, fingers.back());
  }
  const auto sword = s.group();
  for (int k = 0; k < 3; ++k) styled(s, s.path(sword, unit_square()));
  auto& by = s.pkg->composition->nodes[sword]->order_by;
  by.emplace_back(fingers[0], S::OrderSide::InFront);
  by.emplace_back(fingers[3], S::OrderSide::Behind);
  const auto pick = [&](std::int64_t f, double k) {
    const auto iv = s.fixed(0);
    span.roots.push_back(s.seq({s.frames(f), iv}));
    s.tween(sword, P::Order, iv, constant({k}), constant({k}));
  };
  pick(6, 1);
  pick(12, 2);
  s.tween(fingers[3], P::Visible, span(16, 1), constant({1}), constant({0}));  // its place stands
  s.tween(hand, P::Visible, span(20, 1), constant({1}), constant({0}));        // hidden with the picture it stands in
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("an-order-that-changes", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 24; ++f) {
    const std::uint64_t placed = w.counts().movers_placed;
    ir::Diagnostics x;
    const auto desc = w.describe(f, {1}, x);
    ASSERT_TRUE(desc) << messages(x);
    EXPECT_EQ(w.counts().movers_placed - placed, f == 0 || f == 6 || f == 12 ? 1u : 0u) << "frame " << f;
    if (f >= 21) EXPECT_TRUE(desc->overlay[0]->draws.empty()) << "frame " << f;
  }
}

/// What stands beside a node in a group that fades is not written again as the group fades: only whether the group
/// shows is in its place, and the fade in the group's own.
TEST(SceneCorpus, AFadeOfTheNamedNodesGroupWritesNothingOfWhatStandsBesideIt) {
  Package s;
  Spans span{s, {}};
  const auto hand = s.group();
  const auto thumb = s.path(hand, unit_square());
  const auto sword = s.group();
  styled(s, thumb);
  for (int k = 0; k < 3; ++k) styled(s, s.path(sword, unit_square()));
  s.pkg->composition->nodes[sword]->order_by.emplace_back(thumb, S::OrderSide::InFront);
  s.base(sword, P::Order, constant({1}));
  s.tween(hand, P::Opacity, span(2, 8), constant({1}), constant({0.25}));
  s.tween(hand, P::Visible, span(14, 1), constant({1}), constant({0}));  // and hides the sword with it
  span.finish(18);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("a-fade-beside-an-order", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 18; ++f) {
    const std::uint64_t made = w.counts().records_made;
    ir::Diagnostics x;
    const auto desc = w.describe(f, {1}, x);
    ASSERT_TRUE(desc) << messages(x);
    if (f > 2 && f < 10) EXPECT_EQ(w.counts().records_made - made, 2u) << "frame " << f << ": the thumb's fill and stroke";
    EXPECT_EQ(desc->overlay[0]->draws.empty(), f >= 15) << "frame " << f;
  }
}

TEST(SceneCorpus, AnOrderAnExpressionChangesInsideAFrame) {
  Package s;
  Spans span{s, {}};
  std::vector<std::uint32_t> n;
  for (int k = 0; k < 4; ++k) {
    n.push_back(s.path(0, unit_square()));
    styled(s, n.back());
  }
  auto& by = s.pkg->composition->nodes[n[0]]->order_by;
  by.emplace_back(n[1], S::OrderSide::InFront);
  by.emplace_back(n[2], S::OrderSide::InFront);
  const E swing = sin(s.b.time() * 90.0);
  s.base(n[0], P::Order, expr({select(lt(swing, s.b.constant(-0.3)), s.b.constant(1.0),
                                      select(lt(swing, s.b.constant(0.3)), s.b.constant(2.0), s.b.constant(0.0))).id}));
  s.pkg->composition->nodes[n[3]]->order_by.emplace_back(n[0], S::OrderSide::Behind);  // and one that goes along
  s.base(n[3], P::Order, constant({1}));
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("an-order-inside-a-frame", *built);
}

/// Many movers under one parent, crossing each other and constant siblings: 715 squares whose
/// ZIndex tweens from k to 714 - k, among 64 constant ones. Ordering movers at one position is a
/// sort of them; the walk equals the sort-everything walk at every step (the self-check) and the
/// oracle in every mode.
TEST(SceneCorpus, ManyMoversUnderOneParent) {
  Package s;
  Spans span{s, {}};
  const auto parent = s.group();
  for (int k = 0; k < 715 + 64; ++k) {
    const auto n = s.path(parent, unit_square());
    styled(s, n);
    s.base(n, P::Translation, constant({0.001 * k, 0, 0}));
    if (k < 715)
      s.tween(n, P::ZIndex, span(1, 6), constant({double(k)}), constant({double(714 - k)}));
    else
      s.base(n, P::ZIndex, constant({double((k - 715) * 11)}));
  }
  span.finish(8);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("many-movers-one-parent", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (std::int64_t f = 0; f < 8; ++f) {
    const WorkerCounts before = w.counts();
    ir::Diagnostics x;
    ASSERT_TRUE(w.describe(f, {1}, x)) << messages(x);
    const WorkerCounts now = w.counts();
    std::printf("715 movers under one parent, frame %lld: visits %llu, comparisons %llu, placed %llu\n",
                static_cast<long long>(f), static_cast<unsigned long long>(now.paint_visits - before.paint_visits),
                static_cast<unsigned long long>(now.mover_comparisons - before.mover_comparisons),
                static_cast<unsigned long long>(now.movers_placed - before.movers_placed));
    EXPECT_LE(now.paint_visits - before.paint_visits, 3u * 715 + 8) << "frame " << f;
  }
}

/// A rank whose expression is constant is a constant sibling's key, not a mover: each of two
/// packages that differ in that constant has a static order, and the order its constant gives.
TEST(SceneCorpus, ARankFromAConstantExpressionIsAStaticOrder) {
  const auto of = [](double z) {
    Package s;
    const auto a = s.path(0, unit_square());
    styled(s, a);
    s.base(a, P::ZIndex, expr({(s.b.constant(z) * 2.0 - 1.0).id}));
    const auto b = s.path(0, unit_square());
    styled(s, b);
    s.base(b, P::Translation, constant({0.5, 0, 0}));
    s.t().root = s.frames(6);
    return build(s);
  };
  SceneCache cache;
  std::vector<std::uint32_t> first;
  for (double z : {0.0, 1.0}) {
    const auto built = of(z);
    ASSERT_TRUE(built);
    expect_same(z == 0 ? "rank-constant-low" : "rank-constant-high", *built);
    ir::Diagnostics d;
    const auto o = cache.open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    EXPECT_TRUE(o->counts().paint_order_static) << z;
    Worker w(o);
    const auto desc = w.describe(0, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    ASSERT_EQ(desc->overlay[0]->draws.size(), 4u);  // a fill and a stroke each
    first.push_back(desc->overlay[0]->draws[0]->entity);
  }
  EXPECT_NE(first[0], first[1]);  // a under b at z = -1, above it at z = 1
  EXPECT_EQ(cache.counts().opened, 2u);
}

TEST(SceneCorpus, VisibilityAndInheritedOpacity) {
  Package s;
  Spans span{s, {}};
  const auto parent = s.group();
  s.tween(parent, P::Opacity, span(2, 10), constant({1}), constant({0}));
  const auto child = s.path(parent, unit_square());
  styled(s, child);
  const auto blinker = s.path(0, unit_square());
  styled(s, blinker);
  s.base(blinker, P::Visible, expr({lt(sin(s.b.time() * 20.0), s.b.constant(0.0)).id}));
  const auto hidden = s.group();
  s.tween(hidden, P::Visible, span(12, 1), constant({1}), constant({0}));
  styled(s, s.path(hidden, unit_square()));
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("visibility", *built);
}

TEST(SceneCorpus, ASpringZeroLengthStepsAndAReleasedClip) {
  Package s;
  Spans span{s, {}};
  const auto a = s.path(0, unit_square());
  styled(s, a);
  s.spring(a, P::Translation, span(2, 12), constant({2, 1, 0}), 80, 6);
  // Two zero-length steps at frame 8's instant, the second reading what the first left.
  const auto b = s.path(0, unit_square());
  styled(s, b);
  const auto at = span(8, 0);
  s.tween(b, P::Translation, at, from_current(), constant({1, 0, 0}));
  s.tween(b, P::Scale, at, from_current(), constant({0.5, 0.5, 1}));
  // A clip released at its end: the property is what it would be without it.
  const auto c = s.path(0, unit_square());
  styled(s, c);
  s.tween(c, P::FillColor, span(4, 6), constant({1, 0, 0}), constant({0, 1, 0}));
  s.track(c, P::FillColor).clips.back()->release = true;
  span.finish(24);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("spring-steps-release", *built);
}

TEST(SceneCorpus, RefusedFrames) {
  // A plot of more dashes than a path may have (PLOT_UNRESOLVED), shown from frame
  // 5 on (its opacity tweened in over that frame; its sampling is constant, so it is made once),
  // and a scale past float32's range from frame 9 (a transform that is not finite: SNAPSHOT_INVALID).
  // Every mode refuses the same frames with the same messages.
  Package s;
  Spans span{s, {}};
  const E t = s.b.param(0);
  const auto plot = s.curve(0, t, t, 0, 1);
  s.overdash(plot);
  styled(s, plot, 0.02, 0);
  s.tween(plot, P::Opacity, span(5, 1), constant({0}), constant({1}));
  const auto big = s.path(0, unit_square());
  styled(s, big);
  s.tween(big, P::Scale, span(9, 1), constant({1, 1, 1}), constant({1e200, 1, 1}));
  span.finish(12);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto results = expect_same("refused", *built);
  ASSERT_FALSE(results.empty());
  EXPECT_GT(results[0].refused_both, 0u);
}

TEST(SceneCorpus, UnresolvedPlotsAreDrawnAndSaidAsProductionSaysThem) {
  // An oscillation finer than the 64 doubles its parameter has, on a track that magnifies it, uncovered
  // by a trim, and one that never varies, on the screen, on an in-world card, and the last alone, when the
  // whole overlay is resident: every frame stands, and every mode says of each frame what the snapshot
  // says (expect_same compares the messages too).
  for (const char* name : {"loose", "loose-on-a-card", "loose-and-resident"}) {
    const bool on_card = std::string(name) == "loose-on-a-card", alone = std::string(name) == "loose-and-resident";
    Package s;
    Spans span{s, {}};
    const E x = (s.b.param(0) - 1.0) * 0x1p46;
    std::uint32_t parent = 0;
    if (on_card) {
      s.base(s.camera(), P::Translation, constant({0, -6, 1}));
      parent = s.group(0, S::Embedding::PlanarInWorld);
    }
    styled(s, s.curve(parent, x, sin(x * 100.0), 1, 1 + 0x1p-46), 0.02, 0);
    if (!alone) {
      const auto moving = s.curve(parent, x, sin(x * 100.0 + s.b.time()), 1, 1 + 0x1p-46);
      styled(s, moving, 0.02, 0);
      s.tween(moving, P::Scale, span(0, 4), constant({1, 1, 1}), constant({3, 3, 1}));
      s.tween(moving, P::TrimEnd, span(2, 4), constant({0.5}), constant({1}));
    }
    span.finish(8);
    auto built = build(s);
    ASSERT_TRUE(built);
    const auto results = expect_same(name, *built);
    ASSERT_FALSE(results.empty());
    EXPECT_EQ(results[0].refused_both, 0u);
    ir::Diagnostics d;
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    EXPECT_TRUE(e->snapshot(3, {2}, d));
    EXPECT_EQ(d.items().size(), alone ? 1u : 2u) << messages(d);
  }
}

TEST(SceneCorpus, AClipWithNoPointLeavesNothingOfWhatItClips) {
  // A logarithm of what is never positive, and a secant's slope with a step of 0 at frame 3, as clips: a frame that
  // could not draw them as shapes must not show what they clip whole.
  Package s;
  Spans span{s, {}};
  const E x = s.b.param(0), h = floor(s.b.time() * 60.0 + 0.25) - 3.0;
  const auto cut = [&](E y) {
    const auto g = s.group();
    styled(s, s.path(g, unit_square()));
    const auto clip = s.curve(g, x, y, 0, 1);
    s.pkg->composition->nodes[clip]->part = S::Part::Clip;
  };
  cut(log(-1.0 - x * x));
  cut((sin(h + 1.0) - std::sin(1.0)) / h * x);
  span.finish(6);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto results = expect_same("empty-clips", *built);
  ASSERT_FALSE(results.empty());
  EXPECT_EQ(results[0].refused_both, 0u);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  for (const std::int64_t f : {2, 3}) {
    const auto desc = w.describe(f, {1}, d);
    ASSERT_TRUE(desc) << messages(d);
    const OverlayStep& step = *desc->overlay[0];
    ASSERT_EQ(step.groups.size(), 2u) << f;
    for (std::size_t g = 0; g < 2; ++g) {
      EXPECT_TRUE(step.groups[g].clipped);
      const auto& path = step.draws[step.groups[g].first]->geometry.path;
      ASSERT_TRUE(path);
      EXPECT_EQ(path->verbs.empty(), g == 0 || f == 3) << f;
    }
    EXPECT_EQ(desc->loose.size(), f == 3 ? 2u : 1u);
  }
}

TEST(SceneCorpus, ALoosePlotInAPictureIsDrawnThereAndNamedItself) {
  // The shadow of a group that holds a plot no sampling resolves and one with no point, painted twice, once through a
  // picture of a picture; while the group moves whole, so that its picture is kept, and while the plot changes in it.
  Package s;
  Spans span{s, {}};
  const auto stage = s.group();
  const auto shadow = s.whole_picture(stage, 0, 0.5);
  const auto of = s.group(stage);
  const E x = (s.b.param(0) - 1.0) * 0x1p46, t = s.b.param(0);
  const E turn = select(lt(s.b.time(), s.b.constant(5.5 / 60)), s.b.constant(0.0), s.b.time());
  const auto loose = s.curve(of, x, sin(x * 100.0 + turn), 1, 1 + 0x1p-46), none = s.curve(of, t, log(-1.0 - t * t), 0, 1);
  styled(s, loose, 0.02, 0), styled(s, none, 0.02, 0);
  s.paint_with(shadow, true, s.soft_picture(of, {0.1, 0.1}, true));
  const auto ink = s.group(stage);
  s.pkg->composition->nodes[ink]->part = S::Part::Source;
  s.whole_picture(ink, s.soft_picture(of, {0.05, 0}));
  s.whole_picture(stage, s.soft_picture(ink, {0, 0.2}));
  s.tween(of, P::Translation, span(1, 4), constant({0, 0, 0}), constant({2, 1, 0}));
  span.finish(10);
  auto built = build(s);
  ASSERT_TRUE(built);
  const auto results = expect_same("loose-in-a-picture", *built);
  ASSERT_FALSE(results.empty());
  EXPECT_EQ(results[0].refused_both, 0u);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::shared_ptr<const SoftPicture> before;
  for (std::int64_t f = 0; f < 9; ++f) {
    const auto desc = w.describe(f, {2}, d);
    ASSERT_TRUE(desc) << f << ": " << messages(d);
    std::vector<std::uint32_t> named;
    for (const eval::IncompleteDraw& y : desc->loose) named.push_back(y.node);
    std::sort(named.begin(), named.end());
    EXPECT_EQ(named, (std::vector<std::uint32_t>{loose, none})) << f;
    for (const Draw2* y : desc->overlay[0]->draws)
      if (y->picture) {
        EXPECT_FALSE(y->picture->soft->content->draws.empty()) << f;
        if (f > 0 && f < 5) EXPECT_EQ(y->picture->soft->content->hash, before->content->hash) << f;  // moved whole
        before = y->picture->soft;
        break;
      }
  }
}

TEST(SceneCorpus, PlotsWithNoPointAreDrawnAsNothingAndSaidAsProductionSaysThem) {
  // One that never has a point, and a secant whose step passes 0 at frame 3, so that its slope is 0 / 0 there: on
  // the screen, on an in-world card, and the first alone, when the whole overlay is resident.
  for (const char* name : {"empty", "empty-on-a-card", "empty-and-resident"}) {
    const bool on_card = std::string(name) == "empty-on-a-card", alone = std::string(name) == "empty-and-resident";
    Package s;
    Spans span{s, {}};
    const E x = s.b.param(0);
    std::uint32_t parent = 0;
    if (on_card) {
      s.base(s.camera(), P::Translation, constant({0, -6, 1}));
      parent = s.group(0, S::Embedding::PlanarInWorld);
    }
    styled(s, s.curve(parent, x, log(-1.0 - x * x), 0, 1), 0.02, 0);
    if (!alone) {
      const E h = floor(s.b.time() * 60.0 + 0.1) - 3.0;
      const auto secant = s.curve(parent, x, (sin(h + 1.0) - std::sin(1.0)) / h * x, 0, 1);
      styled(s, secant, 0.02, 0);
      s.tween(secant, P::Scale, span(0, 4), constant({1, 1, 1}), constant({3, 3, 1}));
    }
    span.finish(8);
    auto built = build(s);
    ASSERT_TRUE(built);
    const auto results = expect_same(name, *built);
    ASSERT_FALSE(results.empty());
    EXPECT_EQ(results[0].refused_both, 0u);
    auto e = evaluator(*built);
    ASSERT_TRUE(e);
    for (const std::int64_t f : {2, 3}) {
      ir::Diagnostics d;
      EXPECT_TRUE(e->snapshot(f, {2}, d));
      EXPECT_EQ(d.items().size(), alone || f == 2 ? 1u : 2u) << messages(d);
      for (const auto& x : d.items()) EXPECT_EQ(x.code->code, "PLOT_EMPTY") << messages(d);
    }
  }
}

TEST(SceneCorpus, LightThatIsNotFiniteIsRefusedWithOneMessage) {
  // At one instant (1/time, at the first frame), past what a float holds, and in the colours of a sky and a fill.
  const auto refused = [](const char* name, bool every, const std::function<void(Package&)>& light, std::int64_t frames = 6) {
    Package s;
    Spans span{s, {}};
    s.camera();
    s.mesh(0);
    light(s);
    span.finish(frames);
    auto built = build(s);
    ASSERT_TRUE(built) << name;
    const auto results = expect_same(name, *built);
    ASSERT_FALSE(results.empty()) << name;
    EXPECT_GT(results[0].refused_both, 0u) << name;
    EXPECT_EQ(results[0].refused_both == results[0].frames, every) << name;
  };
  refused("sun-at-no-time", false, [](Package& s) {
    s.base(s.light(), P::Illuminance, expr({(s.b.constant(1) / s.b.time()).id}));
  });
  refused("sun-past-floats", true, [](Package& s) { s.base(s.light(), P::Illuminance, constant({1e39})); });
  // A panel sheared in frame 1 alone, which is not one of the 61 frames at which the build looks.
  refused("panel-sheared-for-a-moment", false, [](Package& s) {
    const auto group = s.group();
    const E t = s.b.time(), one = s.b.constant(1);
    const double frame = double(s.frame) / double(eval::kFlicksPerSecond);
    const E in = select(lt(t, s.b.constant(1.9 * frame)), s.b.constant(2), one);
    const E here = select(lt(t, s.b.constant(0.9 * frame)), one, in);
    s.base(group, P::Scale, expr({here.id, one.id, one.id}));
    const auto panel = s.light(group, S::LightKind::Rectangle);
    auto& l = *s.pkg->composition->nodes[panel]->kind.AsLight();
    l.width = 2, l.height = 1;
    s.base(panel, P::Power, constant({900}));
    s.base(panel, P::Rotation, constant({0, 0, 0.38268343236508977, 0.9238795325112867}));
  }, 183);
  refused("sky-past-floats", true, [](Package& s) {
    const auto sky = s.light(0, S::LightKind::Sky);
    s.base(sky, P::LightColor, constant({0.1, 0.2, 0.6}));
    s.base(sky, P::GroundColor, constant({0, 1e39, 0}));
  });
  refused("fill-past-floats", true, [](Package& s) {
    s.base(s.light(0, S::LightKind::Fill), P::LightColor, constant({1e39, 0, 0}));
  });
}

// 0/0, at the first frame, in the colours of the paints that hold a list of stops of their own (C2).
TEST(SceneCorpus, APaintWhoseColourIsNoNumberIsRefused) {
  const auto refused = [](const char* name, const std::function<void(Package&, std::uint32_t, std::uint32_t, std::vector<std::uint32_t>)>& with) {
    Package s;
    Spans span{s, {}};
    const auto n = s.path(0, unit_square());
    styled(s, n);
    const E t = s.b.time(), none = t / t;
    with(s, n, s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}}), {none.id, none.id, none.id});
    span.finish(3);
    auto built = build(s);
    ASSERT_TRUE(built) << name;
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << name << messages(d);
    Worker w(o);
    EXPECT_TRUE(w.describe(1, {1}, d)) << name << messages(d);
    EXPECT_FALSE(w.describe(0, {1}, d)) << name;
    ASSERT_EQ(d.items().size(), 1u) << name;
    EXPECT_EQ(d.items()[0].code->code, "SNAPSHOT_INVALID") << name;
  };
  using Ids = std::vector<std::uint32_t>;
  const auto turn = [](Package& s, std::uint32_t n, P property, Ids to) {
    std::erase_if(s.pkg->composition->nodes[n]->properties, [&](const auto& p) { return p->id == property; });
    s.base(n, property, expr(to));
  };
  const auto form = [](Package& s, std::uint32_t n, std::uint32_t stops) {
    const E zero = s.b.constant(0), one = s.b.constant(1);
    const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
    s.form_light(paint, s.form_lamp({1, 1, 2}), stops);
    s.paint_with(n, true, paint);
    return paint;
  };
  refused("form-base-no-number", [&](Package& s, std::uint32_t n, std::uint32_t stops, Ids none) { turn(s, form(s, n, stops), P::FillColor, none); });
  refused("form-stop-no-number", [&](Package& s, std::uint32_t n, std::uint32_t stops, Ids none) { form(s, n, stops), turn(s, stops + 1, P::FillColor, none); });
  refused("form-stop-nowhere", [&](Package& s, std::uint32_t n, std::uint32_t stops, Ids none) { form(s, n, stops), turn(s, stops + 2, P::StopOffset, {none[0]}); });
  refused("field-stop-no-number", [&](Package& s, std::uint32_t n, std::uint32_t stops, Ids none) {
    const auto light = s.field_paint(stops, {4, 4});
    s.field_set(light, eval::test::line_data(8, 4, 1), {-1, 1});
    s.paint_with(n, true, light);
    turn(s, stops + 1, P::FillColor, none);
  });
}

// A lamp that grows from nothing lights nothing at first; one without a reach lights as far as ever (C2).
TEST(SceneCorpus, ALampGrownFromNothingIsDarkAtFirst) {
  Package s;
  Spans span{s, {}};
  const auto n = s.path(0, unit_square()), flame = s.group();
  styled(s, n);
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {0, 0, 1});
  const auto stops = s.stop_list({{0, {1, 1, 0}}, {1, {1, 0, 0}, 0}});
  const auto near = s.form_lamp({1, 1, 2}, flame), wide = s.form_lamp({1, 1, 2}, flame);
  s.base(near, P::LampReach, constant({3}));
  s.form_light(paint, near, stops), s.form_light(paint, wide, stops);
  s.paint_with(n, true, paint);
  s.tween(flame, P::Scale, span(0, 2), constant({0, 0, 1}), constant({1, 1, 1}));
  span.finish(5);
  auto built = build(s);
  ASSERT_TRUE(built);
  expect_same("lamp-from-nothing", *built);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(built->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  const auto lights = [&](std::int64_t f) {
    const auto desc = w.describe(f, {1}, d);
    EXPECT_TRUE(desc) << messages(d);
    return desc->overlay[0]->draws[0]->form->lights;
  };
  const auto first = lights(0), late = lights(4);
  ASSERT_EQ(first.size(), 1u);  // the one without a reach
  EXPECT_EQ(first[0].reach, 0);
  ASSERT_EQ(late.size(), 2u);
  EXPECT_EQ(late[0].reach, 3);
}

TEST(SceneCorpus, AStrokeOnlyPlotThatCannotBeDrawnIsRefusedWhereProductionDrawsIt) {
  // A stroke-only plot of more dashes than a path may have, under a view group whose StrokeScale tweens to 0
  // and back: production draws it, and refuses the frame, only where its stroke shows at the width the
  // group's scale composes (Realizer::draws' gate before the refusal). Under a still camera
  // the scale's steps move the plot without writing it again, so its decision is read again at each
  // step (Kept::Node::by_width); under a panning one its sampling runs again.
  for (const bool pan : {false, true}) {
    Package s;
    Spans span{s, {}};
    const auto view = s.group();
    s.pkg->composition->view_group = view;
    if (pan) s.tween(view, P::Translation, span(0, 12), constant({0, 0, 0}), constant({1.5, -0.75, 0}));
    s.tween(view, P::StrokeScale, span(3, 2), constant({1}), constant({0}));
    s.tween(view, P::StrokeScale, span(8, 2), constant({0}), constant({1}));
    const E t = s.b.param(0);
    const auto plot = s.curve(s.group(view), t, t, 0, 1);
    s.overdash(plot);  // so it is no clipped plot: the group's scale moves it (Impl::moves_only)
    styled(s, plot, 0.02, 0);
    styled(s, s.path(view, unit_square()));
    span.finish(12);
    auto built = build(s);
    ASSERT_TRUE(built);
    const auto results = expect_same(pan ? "unresolved-stroke-under-a-scale-pan" : "unresolved-stroke-under-a-scale", *built);
    ASSERT_FALSE(results.empty());
    EXPECT_GT(results[0].refused_both, 0u);
    EXPECT_LT(results[0].refused_both, results[0].frames);
  }
}

TEST(SceneCorpus, AConstantPlotThatCannotBeDrawnIsRefusedFromItsResidentRecords) {
  // A plot of more dashes than a path may have, that never varies: its records are made at open, flagged, and
  // every frame that draws it is refused with the snapshot's message at each shutter step's time;
  // alone (the whole overlay resident), and beside a node that moves (its records resident).
  // And on an in-world card, where Tier 1 names the frame's first instant (Realizer's scenes_[0]).
  for (int variant = 0; variant < 3; ++variant) {
    const bool moving = variant == 1, on_card = variant == 2;
    Package s;
    const E t = s.b.param(0);
    std::uint32_t parent = 0;
    if (on_card) {
      s.base(s.camera(), P::Translation, constant({0, -6, 1}));
      parent = s.group(0, S::Embedding::PlanarInWorld);
    }
    const auto plot = s.curve(parent, t, t, 0, 1);
    s.overdash(plot);
    styled(s, plot, 0.02, 0);
    if (moving) {
      const auto m = s.path(0, unit_square());
      styled(s, m);
      s.tween(m, P::Translation, s.frames(4), constant({0, 0, 0}), constant({1, 0, 0}));
    }
    s.t().root = s.frames(6);
    auto built = build(s);
    ASSERT_TRUE(built);
    const auto results =
        expect_same(on_card ? "unresolved-on-a-card" : moving ? "unresolved-beside-a-move" : "unresolved-alone", *built);
    ASSERT_FALSE(results.empty());
    EXPECT_EQ(results[0].refused_both, results[0].frames);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    EXPECT_EQ(o->counts().varying_nodes, moving ? 1u : 0u);  // the plot is resident: it draws nothing, flagged
    EXPECT_EQ(o->counts().overlay_resident, !moving);
    if (on_card) EXPECT_EQ(o->counts().varying_steps, 0u);  // the resident scene serves every frame
  }
}

}  // namespace
}  // namespace palladion::scene::test
