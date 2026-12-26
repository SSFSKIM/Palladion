// A view in a frame's description (package.fbs View): what it shows is a frame of its own, of the same scene through a camera
// or a frame of its own, without what shows it.
#include <algorithm>
#include <cmath>

#include "corpus.h"
#include "palladion/eval/view_scene.h"

namespace palladion::scene::test {
namespace {

using Frame = std::shared_ptr<const FrameDescription>;

struct Scene2 {
  Package s{60, 1};
  Spans span{s, {}};
  std::uint32_t group = 0, thing = 0, caption = 0, frame = 0, view = 0, inset = 0;
  explicit Scene2(S::ViewT v = {}, bool framed = true) {
    group = s.group(), s.pkg->composition->view_group = group;
    thing = s.path(group, unit_square()), styled(s, thing);
    caption = s.path(0, unit_square()), styled(s, caption);
    s.tween(group, P::Translation, span(4, 4), constant({0, 0, 0}), constant({3, 0, 0}));
    frame = s.group();
    s.base(frame, P::Scale, constant({2, 2, 1}));
    s.base(frame, P::StrokeScale, constant({2}));
    if (framed) v.frame = frame;
    view = s.view(std::move(v));
    inset = s.path(0, unit_square()), styled(s, inset);
    s.paint_with(inset, true, s.video_paint(view), S::PaintUnit::Box);
  }
  std::shared_ptr<const OpenedScene> open() {
    span.finish(12);
    built = build(s);
    if (!built) return nullptr;
    ir::Diagnostics d;
    auto o = OpenedScene::open(built->file, d);
    EXPECT_TRUE(o) << messages(d);
    return o;
  }
  std::unique_ptr<Built> built;
};

Frame described(const std::shared_ptr<const OpenedScene>& o, std::int64_t f, const eval::Shutter& shutter = {}) {
  ir::Diagnostics d;
  auto out = Worker(o).describe(f, shutter, d);
  EXPECT_TRUE(out) << messages(d);
  return out;
}
const ViewUse* view_in(const Frame& f) {
  for (const auto& step : f->overlay)
    for (const Draw2* d : step->draws)
      if (d->picture && d->picture->view) return d->picture->view.get();
  return nullptr;
}

TEST(SceneView, ItsFrameHoldsWhatTheCamerasGroupHoldsSeenThroughItsOwn) {
  Scene2 s;
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view", *s.built);
  ASSERT_EQ(o->views().size(), 1u);
  EXPECT_TRUE(o->views()[0].scene->views().empty());  // it doesn't show itself
  const Frame at = described(o, 6);
  EXPECT_EQ(at->overlay[0]->draws.size(), 6u);  // a fill and a stroke each
  const ViewUse* v = view_in(at);
  ASSERT_TRUE(v);
  ASSERT_EQ(v->frame->overlay[0]->draws.size(), 2u);  // the thing alone
  ASSERT_TRUE(v->frame->overlay[0]->header);
  EXPECT_EQ(v->frame->overlay[0]->header->transform, (Affine2d{2, 0, 0, 2, 0, 0}));  // not where the scene's camera is
  EXPECT_EQ(v->frame->overlay[0]->header->stroke_scale, 2);
}

TEST(SceneView, ItHasNothingOfTheScenesFinish) {
  Scene2 plain, s;
  s.s.picture_finish({}, std::uint32_t(-1));
  s.s.tween(s.s.pkg->composition->finish, P::Bloom, s.span(2, 6), constant({0}), constant({1}));
  const auto o = s.open(), without = plain.open();
  ASSERT_TRUE(o && without);
  expect_same("view-finish", *s.built);
  const Frame at = described(o, 6);
  EXPECT_TRUE(at->finish);
  EXPECT_FALSE(view_in(at)->frame->finish);
  EXPECT_EQ(view_in(at)->frame->digest, view_in(described(without, 6))->frame->digest);
}

TEST(SceneView, ItStandsStillWhereNothingThatItShowsMoves) {
  Scene2 s;
  const auto o = s.open();
  ASSERT_TRUE(o);
  EXPECT_EQ(view_in(described(o, 5))->frame->digest, view_in(described(o, 7))->frame->digest);
  const auto runs = o->runs(0, 12, {});
  ASSERT_GE(runs.size(), 3u);
  EXPECT_EQ(runs.front().length, 4);  // the camera moves from there on
  EXPECT_EQ(runs.back().first, 8);
}

TEST(SceneView, AStillFrameEndsWhereSomethingInAViewMoves) {
  // Named, so shown whatever it is fixed to; through the scene's own camera and frame.
  S::ViewT v;
  v.sees = std::make_unique<S::ThingsT>();
  v.sees->only = {2};
  Scene2 s(std::move(v), false);
  ASSERT_EQ(s.thing, 2u);
  s.s.tween(s.thing, P::Translation, s.span(9, 2), constant({0, 0, 0}), constant({1, 0, 0}));
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view-moves", *s.built);
  EXPECT_NE(view_in(described(o, 9))->frame->digest, view_in(described(o, 10))->frame->digest);
  EXPECT_FALSE(o->holds_between(9, 10, {}));
  EXPECT_FALSE(o->views()[0].scene->holds_between(9, 10, {}));
}

TEST(SceneView, AStatedTimeShowsAnotherMomentOfTheScene) {
  Scene2 s({}, false);
  s.s.base(s.view, P::SampleTime, constant({6. / 60}));
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view-at", *s.built);
  const Frame now = described(o, 1);
  const Frame then = described(o->views()[0].scene, 6);
  EXPECT_EQ(view_in(now)->frame->digest, then->digest);
  EXPECT_EQ(view_in(now)->frame->digest, view_in(described(o, 11))->frame->digest);
  EXPECT_TRUE(o->holds_between(0, 3, {}));
}

TEST(SceneView, AStatedTimeUnderAnotherShutterIsAnotherPicture) {
  Scene2 s({}, false);
  s.s.base(s.view, P::SampleTime, constant({6. / 60}));
  const auto o = s.open();
  ASSERT_TRUE(o);
  ir::Diagnostics d;
  Worker w(o);
  const eval::Shutter blurred{.steps = 8};
  const auto sharp = w.describe(0, {}, d), then = w.describe(0, blurred, d);
  ASSERT_TRUE(sharp && then);
  EXPECT_NE(view_in(sharp)->frame->digest, view_in(then)->frame->digest);
  EXPECT_EQ(then->digest, w.describe_oracle(0, blurred)->digest);
}

TEST(SceneView, TwoThatWouldShowEachOtherAreLeftOutOfEachOther) {
  Scene2 s({}, false);
  const auto second = s.s.view(S::ViewT{});
  const auto on = s.s.path(s.group, unit_square());  // under the camera's group, so in the first view but for this rule
  styled(s.s, on);
  s.s.paint_with(on, true, s.s.video_paint(second), S::PaintUnit::Box);
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view-two", *s.built);
  ASSERT_EQ(o->views().size(), 2u);
  // The first is fixed to the frame, so the second doesn't hold it, and may stand in it.
  EXPECT_EQ(o->views()[0].scene->views().size(), 1u);
  EXPECT_TRUE(o->views()[1].scene->views().empty());
  EXPECT_EQ(o->views()[0].scene->views()[0].scene, o->views()[1].scene);
}

TEST(SceneView, WhatIsLeftOutAsksForNoViewOfItsOwn) {
  Scene2 s({}, false);
  const auto wall = s.s.path(s.group, unit_square()), label = s.s.path(wall, unit_square());
  styled(s.s, wall), styled(s.s, label);
  s.s.paint_with(wall, true, s.s.video_paint(s.s.view(S::ViewT{})), S::PaintUnit::Box);
  auto& sees = s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view->sees;
  sees = std::make_unique<S::ThingsT>();
  sees->only = {label};  // it lies on what shows the other view, which this one doesn't see
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view-on-another", *s.built);
  const auto d = described(o, 3);
  const ViewUse* view = view_in(d);
  ASSERT_TRUE(view);
  EXPECT_FALSE(view_in(view->frame));
}

template <class V>
bool alike(const ir::Within<V>& a, const ir::Within<V>& b) {
  return a.steps == b.steps && std::ranges::equal(a.values, b.values, [](const V& x, const V& y) { return same_light(x, y); });
}

// What a lamp is for holds in a view as in the scene, of the lamps that the view has. Whatever it leaves out, a lamp, a fill or
// a solid, is as if it weren't there: the light from all round isn't darkened for a fill that is not seen.
TEST(SceneView, ItsLampsLightWhatTheyAreFor) {
  using Ids = std::vector<std::uint32_t>;
  const auto things = [](Ids only, Ids but) {
    auto out = std::make_unique<S::ThingsT>();
    out->only = std::move(only), out->but = std::move(but);
    return out;
  };
  const auto made = [&](bool view) {
    Package s{60, 1};
    Spans span{s, {}};
    const std::uint32_t camera = s.camera();
    s.base(camera, P::Translation, constant({0, 0, 9}));
    const auto u = s.b.param(0), v = s.b.param(1);
    const auto sheet = [&](double x) { return s.surface(0, u * 2.0 + x, v * 2.0, 0. * u, 4); };
    const std::uint32_t ball = sheet(-3), floor = sheet(0), wall = view ? sheet(3) : 0;
    const std::uint32_t lamp = s.light();
    S::LightT& l = *s.pkg->composition->nodes[lamp]->kind.AsLight();
    l.lights = things({ball}, {}), l.casts = things({floor}, {});
    const std::uint32_t sky = s.light(0, S::LightKind::Environment);
    s.pkg->composition->nodes[sky]->kind.AsLight()->casts_shadows = false;
    if (!view) s.light();  // for all of it
    if (view) {
      const std::uint32_t other = s.light(), fill = s.light(0, S::LightKind::Fill);
      s.base(other, P::Illuminance, constant({3}));
      s.light();
      S::ViewT seen;
      seen.camera = s.camera();
      s.base(seen.camera, P::Translation, constant({0, 0, 9}));
      seen.sees = things({}, {other, fill, wall});
      const std::uint32_t inset = s.path(0, unit_square());
      styled(s, inset);
      s.paint_with(inset, true, s.video_paint(s.view(std::move(seen))), S::PaintUnit::Box);
    }
    span.finish(12);
    const auto built = build(s);
    ir::Diagnostics d;
    auto o = built ? OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << messages(d);
    if (view && o) EXPECT_EQ(eval::views_past_white(*o->container().package()).size(), 1u);
    return o;
  };
  const auto scene = made(true), alone = made(false);
  ASSERT_TRUE(scene && alone);
  const Frame own = described(scene, 6), want = described(alone, 6);
  EXPECT_EQ(own->scene3->lamps.size(), 3u);
  ASSERT_TRUE(view_in(own));
  const Scene3 &a = *view_in(own)->frame->scene3, &b = *want->scene3;
  ASSERT_EQ(b.lamps.size(), 2u);
  ASSERT_EQ(a.lamps.size(), 2u);
  EXPECT_FALSE(b.lamps_of.empty());
  EXPECT_TRUE(a.draw_lamps == b.draw_lamps);
  EXPECT_EQ(a.lamps_of, b.lamps_of);
  for (std::size_t k = 0; k < 2; ++k) EXPECT_TRUE(alike(a.lamps[k].value, b.lamps[k].value)) << k;
  EXPECT_TRUE(alike(a.sky, b.sky));
  EXPECT_TRUE(alike(a.fill, b.fill));
  EXPECT_FALSE(alike(own->scene3->fill, a.fill));  // the scene's own is darkened
}

// Under a finish a drawing may be brighter than white. In a view it is white, and that is known of the view.
TEST(SceneView, WhatIsBrighterThanWhiteEndsThere) {
  for (const bool bright : {false, true}) {
    Scene2 s;
    if (bright) s.s.base(s.thing, P::Brightness, constant({3}));
    s.s.base(s.s.picture_finish({}, std::uint32_t(-1)), P::Bloom, constant({1}));
    const auto o = s.open();
    ASSERT_TRUE(o);
    const Frame at = described(o, 6);
    ASSERT_TRUE(view_in(at));
    EXPECT_EQ(at->overlay[0]->draws[0]->brightness, bright ? 3 : 1);
    EXPECT_EQ(view_in(at)->frame->overlay[0]->draws[0]->brightness, 1);
    EXPECT_EQ(eval::views_past_white(*o->container().package()).size(), bright);
  }
}

TEST(SceneView, WhatItIsRefusedFor) {
  const auto refused = [](const std::function<void(Scene2&, S::ViewT&)>& change, const std::string& code) {
    Scene2 s;
    change(s, *s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::ScenePackage::Pack(fbb, s.s.pkg.get()));
    ir::Diagnostics d;
    EXPECT_FALSE(eval::check_views(*S::GetScenePackage(fbb.GetBufferPointer()), d));
    EXPECT_NE(messages(d).find(code), std::string::npos) << messages(d);
  };
  refused([](Scene2& s, S::ViewT& v) { v.frame = s.group; }, "VIEW_INVALID");
  refused([](Scene2& s, S::ViewT& v) { v.camera = s.group; }, "VIEW_INVALID");
  refused([](Scene2&, S::ViewT& v) { v.size = std::make_unique<S::Vec2>(0, 1); }, "VIEW_INVALID");
  refused([](Scene2&, S::ViewT& v) { v.light = true; }, "VIEW_UNSUPPORTED");
  refused([](Scene2&, S::ViewT& v) { v.shot = 1; }, "VIEW_UNSUPPORTED");
}

}  // namespace
}  // namespace palladion::scene::test
