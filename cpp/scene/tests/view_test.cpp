// A view in a frame's description (package.fbs View): what it shows is a frame of its own, of the same scene through a camera
// or a frame of its own, without what shows it.
#include <algorithm>
#include <cmath>

#include "corpus.h"
#include "lens.h"
#include "palladion/eval/view_scene.h"

namespace palladion::scene::test {
namespace {

using Frame = std::shared_ptr<const FrameDescription>;

template <class V>
bool alike(const ir::Within<V>& a, const ir::Within<V>& b) {
  return a.steps == b.steps && std::ranges::equal(a.values, b.values, [](const V& x, const V& y) { return same_light(x, y); });
}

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

// The scene's own picture holds an inset with a camera of its own, for that camera sees no flat drawing, so neither the one on which that picture is
// shown; that the drawing's paint lies below it, as the SDK has it, is no reason to see it.
TEST(SceneView, AnInsetThroughAnotherCameraIsInTheScenesOwnPicture) {
  Scene2 s({}, false);
  s.s.video_paint(s.view, s.inset);
  const std::uint32_t eye = s.s.camera();
  s.s.base(eye, P::Translation, constant({0, 0, 9}));
  S::ViewT v;
  v.camera = eye;
  const auto on = s.s.path(s.group, unit_square());
  styled(s.s, on);
  s.s.paint_with(on, true, s.s.video_paint(s.s.view(std::move(v))), S::PaintUnit::Box);
  const auto o = s.open();
  ASSERT_TRUE(o);
  ASSERT_EQ(o->views().size(), 2u);
  EXPECT_EQ(o->views()[0].scene->views().size(), 1u);
}

// Nor do two insets with cameras of their own see each other, for all that the paint of each lies in the scene.
TEST(SceneView, InsetsThroughCamerasOfTheirOwnAreInNoneOfThem) {
  Scene2 s({}, false);
  s.s.camera();
  std::vector<std::uint32_t> views;
  for (const double z : {9., 12., 15.}) {
    const std::uint32_t eye = s.s.camera();
    s.s.base(eye, P::Translation, constant({0, 0, z}));
    S::ViewT v;
    v.camera = eye;
    const auto on = s.s.path(0, unit_square());
    styled(s.s, on);
    views.push_back(s.s.view(std::move(v)));
    s.s.paint_with(on, true, s.s.video_paint(views.back(), on), S::PaintUnit::Box);
  }
  s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view->camera = s.s.pkg->composition->nodes[views[0]]->kind.AsFootage()->view->camera;
  s.s.video_paint(s.view, s.inset);
  const auto o = s.open();
  ASSERT_TRUE(o);
  ASSERT_EQ(o->views().size(), 4u);
  for (const auto& v : o->views()) EXPECT_TRUE(v.scene->views().empty());
}

// Two cameras of one room count its places from one: what is made of where things stand, the structure for rays first of all,
// has one name for both.
TEST(SceneView, CamerasThatSeeOneRoomCountFromOnePlace) {
  constexpr std::array<double, 3> kOne{3, 2, 10}, kOther{-2, -3, 6};
  Scene2 s({}, false);
  const auto camera = [&](const std::array<double, 3>& at) {
    const std::uint32_t c = s.s.camera();
    s.s.base(c, P::Translation, constant({at[0], at[1], at[2]}));
    s.s.base(c, P::VerticalFov, constant({.8}));
    s.s.base(c, P::NearClip, constant({.05}));
    return c;
  };
  camera(kOne);
  s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view->camera = camera(kOther);
  s.s.light();
  s.s.surface(0, s.s.b.param(0) - .5, s.s.b.param(1) - .5, 0. * s.s.b.param(0) + 1.);
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view-one-place", *s.built);
  const Frame at = described(o, 0);
  const ViewUse* v = view_in(at);
  ASSERT_TRUE(v);
  ASSERT_EQ(at->scene3->draw_count, 1u);
  ASSERT_EQ(v->frame->scene3->draw_count, 1u);
  EXPECT_EQ(at->scene3->origin, v->frame->scene3->origin);
  EXPECT_NE(at->view->hash, v->frame->view->hash);
  const auto alone = [](const std::array<double, 3>& c) {
    return eval::counted_from({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, c[0], c[1], c[2], 1}, eval::nearest_height(S::Projection::Perspective, .8, .05, 0));
  };
  EXPECT_NE(alone(kOne), alone(kOther)) << "each by itself, as of two films";
}

// A square of the scene's, and beside it a Space with a square and a ball in it.
struct Beside : Scene2 {
  std::uint32_t space = 0, there = 0, lamp = 0;
  explicit Beside(bool framed, bool deep = false) : Scene2({}, false) {
    space = s.group();
    auto& g = *s.pkg->composition->nodes[space];
    g.kind.AsGroup()->space = std::make_unique<S::SpaceT>();
    g.kind.AsGroup()->space->background = std::make_unique<S::Vec3>(.25, .5, .75);
    s.base(space, P::Visible, constant({0}));
    there = s.path(space, unit_square()), styled(s, there);
    s.tween(there, P::Translation, span(8, 2), constant({0, 0, 0}), constant({1, 0, 0}));
    if (deep) lamp = s.light(space);
    auto& v = *s.pkg->composition->nodes[view]->kind.AsFootage()->view;
    v.sees = std::make_unique<S::ThingsT>();
    v.sees->only = {space};
    if (framed) v.frame = frame;
  }
};

TEST(SceneView, WhatIsInASpaceIsInTheViewsThatSeeItAlone) {
  for (const bool framed : {false, true}) {
    Beside s(framed);
    const auto o = s.open();
    ASSERT_TRUE(o);
    expect_same(framed ? "view-space-framed" : "view-space", *s.built);
    const Frame at = described(o, 6);
    EXPECT_EQ(at->overlay[0]->draws.size(), 6u);  // the scene's own three squares
    const ViewUse* v = view_in(at);
    ASSERT_TRUE(v);
    ASSERT_EQ(v->frame->overlay[0]->draws.size(), 2u);  // the one in it
    EXPECT_EQ(v->frame->view->background, (Vec3{.25, .5, .75}));
    EXPECT_NE(at->view->background, v->frame->view->background);
    if (framed) {
      ASSERT_TRUE(v->frame->overlay[0]->header);
      EXPECT_EQ(v->frame->overlay[0]->header->transform, (Affine2d{2, 0, 0, 2, 0, 0}));
    }
    // The scene's camera moves from 4 to 8, which is nothing to it, and what stands in it from 8 on.
    EXPECT_EQ(view_in(described(o, 5))->frame->digest, view_in(described(o, 7))->frame->digest);
    EXPECT_NE(view_in(described(o, 8))->frame->digest, view_in(described(o, 9))->frame->digest);
    EXPECT_FALSE(o->holds_between(8, 9, {}));
  }
}

// A morph reads where its group is, which may be the Space.
TEST(SceneView, WhatReadsTheSpaceItselfIsSeenThroughAFrameOnIt) {
  Beside s(true);
  const auto more = s.s.path(s.space, unit_square());
  styled(s.s, more);
  s.s.base(more, P::Translation, expr({read(s.s, s.space, C::World, 12).id, s.s.b.constant(1).id, s.s.b.constant(0).id}));
  const auto o = s.open();
  ASSERT_TRUE(o);
  const Frame at = described(o, 6);
  const ViewUse* v = view_in(at);
  ASSERT_TRUE(v);
  EXPECT_EQ(v->frame->overlay[0]->draws.size(), 4u);
}

// Its background is what a view of it has, whatever of it is left out.
TEST(SceneView, ASpaceWithNothingSeenInItHasItsBackground) {
  Beside s(false);
  s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view->sees->but = {s.there};
  const auto o = s.open();
  ASSERT_TRUE(o);
  const Frame seen_at_v = described(o, 6);
  const ViewUse* v = view_in(seen_at_v);
  ASSERT_TRUE(v);
  EXPECT_TRUE(v->frame->overlay[0]->draws.empty());
  EXPECT_EQ(v->frame->view->background, (Vec3{.25, .5, .75}));
}

// A fill in a Space darkens nothing in the scene, whose light is that of a scene without it; nor does the scene's one there.
TEST(SceneView, ASpacesLightIsItsOwn) {
  const auto made = [](bool scene, bool space) {
    Package s{60, 1};
    Spans span{s, {}};
    const std::uint32_t camera = s.camera();
    s.base(camera, P::Translation, constant({0, 0, 9}));
    const auto set = [&](std::uint32_t parent, bool filled) {
      const auto u = s.b.param(0), v = s.b.param(1);
      s.surface(parent, u * 2.0, v * 2.0, 0. * u, 4);
      s.pkg->composition->nodes[s.light(parent, S::LightKind::Environment)]->kind.AsLight()->casts_shadows = false;
      if (filled) s.light(parent, S::LightKind::Fill);
    };
    set(0, scene);
    const std::uint32_t room = s.group();
    s.pkg->composition->nodes[room]->kind.AsGroup()->space = std::make_unique<S::SpaceT>();
    s.base(room, P::Visible, constant({0}));
    set(room, space);
    S::ViewT seen;
    seen.camera = s.camera(room);
    s.base(seen.camera, P::Translation, constant({0, 0, 9}));
    seen.sees = std::make_unique<S::ThingsT>();
    seen.sees->only = {room};
    const std::uint32_t inset = s.path(0, unit_square());
    styled(s, inset);
    s.paint_with(inset, true, s.video_paint(s.view(std::move(seen))), S::PaintUnit::Box);
    span.finish(12);
    const auto built = build(s);
    ir::Diagnostics d;
    auto o = built ? OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << messages(d);
    if (built) expect_same("view-space-light", *built);
    return o ? described(o, 6) : nullptr;
  };
  const Frame none = made(false, false), scene = made(true, false), space = made(false, true);
  ASSERT_TRUE(none && scene && space);
  const auto fill = [](const Frame& f) { return f->scene3->fill; };
  const auto in = [](const Frame& f) { return view_in(f)->frame; };
  EXPECT_FALSE(alike(fill(none), fill(scene)));
  EXPECT_TRUE(alike(fill(none), fill(space)));
  EXPECT_TRUE(alike(fill(in(none)), fill(none)));
  EXPECT_TRUE(alike(fill(in(scene)), fill(none)));
  EXPECT_TRUE(alike(fill(in(space)), fill(scene)));
}

TEST(SceneView, WhatASpaceIsRefusedFor) {
  const auto refused = [](const std::function<void(Beside&)>& change, const std::string& what) {
    Beside s(false);
    change(s);
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::ScenePackage::Pack(fbb, s.s.pkg.get()));
    ir::Diagnostics d;
    EXPECT_FALSE(eval::check_views(*S::GetScenePackage(fbb.GetBufferPointer()), d));
    EXPECT_NE(messages(d).find(what), std::string::npos) << messages(d);
  };
  refused([](Beside& s) { s.s.pkg->composition->nodes[s.space]->properties.clear(); }, "SPACE_INVALID");
  refused([](Beside& s) { s.s.base(s.space, P::Translation, constant({1, 0, 0})); }, "SPACE_INVALID");
  refused([](Beside& s) { s.s.pkg->composition->nodes[s.space]->parent = std::int32_t(s.group); }, "SPACE_INVALID");
  refused([](Beside& s) { s.s.pkg->composition->camera = s.s.camera(s.space); }, "SPACE_INVALID");
  refused([](Beside& s) { s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view->sees->only = {s.space, s.thing}; }, "do not stand in one Space");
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

// A shader may read a view though nothing wears it: one that is done to the whole picture, or one that makes the numbers which a shape
// is worked out from. The shape then shows the view, which so has everything but it.
TEST(SceneView, OneThatAShaderAloneReadsIsSeen) {
  for (const bool shape : {false, true}) {
    SCOPED_TRACE(shape);
    Package s{60, 1};
    s.camera(), s.mesh(0);
    const auto view = s.view(S::ViewT{});
    if (shape) {
      const auto grid = s.grid({eval::test::axis(8), eval::test::axis(8)});
      const auto maker = s.shader(S::ShaderPoint::DataTexel, "Heights", "heights");
      s.shader_of(maker).width = 8, s.shader_of(maker).height = 8;
      s.shader_texture(maker, "seen", {}, view);
      S::ColumnT& c = s.grid_column(grid, "height", 1);
      c.source = S::ColumnSource::Made, c.maker = maker, c.least = {0}, c.greatest = {1};
      auto of = std::make_unique<S::ColumnReadT>();
      of->table = grid;
      s.pkg->composition->column_reads.push_back(std::move(of));
      const auto u = s.b.param(0), v = s.b.param(1);
      const std::array at{u * 7., v * 3.5, s.b.constant(0)};
      s.surface(0, u, v, s.b.field(nullptr, 0, at), 8);
    } else {
      const auto screen = s.shader(S::ShaderPoint::FrameEffect, "Screen", "screen");
      s.shader_texture(screen, "seen", {}, view);
      s.pkg->composition->effects = {screen};
    }
    s.t().root = s.frames(2);
    const auto built = build(s, [&](ir::PackageBuild& pb) {
      const std::vector<S::ShaderFieldT> seen{eval::test::shader_field("seen", S::ShaderFieldType::Texture)};
      eval::test::add_shaders(pb, {{"Screen", seen}, {"Heights", seen}}, "module shader;", "1");
    });
    ASSERT_TRUE(built);
    ir::Diagnostics d;
    const auto o = OpenedScene::open(built->file, d);
    ASSERT_TRUE(o) << messages(d);
    const auto frame = described(o, 0);
    ASSERT_TRUE(frame);
    std::vector<std::shared_ptr<const ViewUse>> read;
    each_texture(*frame, [&](const ShaderCall::Texture& t) {
      if (t.view) read.push_back(t.view);
    });
    ASSERT_EQ(read.size(), 1u);
    const auto solids = [](const FrameDescription& f) {
      std::size_t n = 0;
      for (const auto& p : f.scene3->runs) n += p.run->draws.size();
      return n;
    };
    EXPECT_EQ(solids(*frame), shape ? 2u : 1u);
    EXPECT_EQ(solids(*read[0]->frame), 1u);
    EXPECT_EQ(shows_views(*frame->scene3), shape);
  }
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
  refused([](Scene2&, S::ViewT& v) { v.shot = std::make_unique<S::ResourceRef>(0); }, "VIEW_INVALID");
}

/// A scene of its own at half the rate of the others, wider than they are high, with a view in it: its built package.
std::vector<std::uint8_t> another(double at = 0) {
  Scene2 s;
  s.s.pkg->frame_rate = std::make_unique<S::Rational>(30, 1);
  s.s.pkg->composition->frame_size = std::make_unique<S::Vec2>(8, 4);
  s.s.base(s.caption, P::Translation, constant({at, 0, 0}));
  const auto o = s.open();
  return o ? s.built->file : std::vector<std::uint8_t>{};
}
/// It is view `s.view` of `s`, at the second that is so far.
void shown_in(Scene2& s, std::vector<std::uint8_t> file) {
  S::ViewT& v = *s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view;
  v = {};
  v.shot = std::make_unique<S::ResourceRef>(s.s.ref(std::move(file)));
  v.size = std::make_unique<S::Vec2>(8, 4);
  s.s.base(s.view, P::SampleTime, expr({s.s.b.time().id}));
}

TEST(SceneView, AnotherSceneIsShownWholeAtItsOwnRate) {
  const auto file = another();
  ASSERT_FALSE(file.empty());
  ir::Diagnostics d;
  const auto own = OpenedScene::open(file, d);
  ASSERT_TRUE(own) << messages(d);
  Scene2 s;
  shown_in(s, file);
  const auto o = s.open();
  ASSERT_TRUE(o);
  expect_same("view-shot", *s.built);
  ASSERT_EQ(o->views().size(), 1u);
  EXPECT_EQ(o->views()[0].scene->package_hash(), own->package_hash());
  EXPECT_EQ(o->views()[0].scene->views().size(), 1u);
  EXPECT_EQ(o->packages().size(), 3u);  // its own, the other's, and that one's as its view has it
  for (const auto [now, then] : {std::pair{0, 0}, {4, 2}, {7, 3}, {11, 5}}) {  // of two as near the earlier
    const Frame at = described(o, now);
    const ViewUse* v = view_in(at);
    ASSERT_TRUE(v);
    EXPECT_EQ(v->size, (Vec2{8, 4}));
    EXPECT_EQ(v->frame->digest, described(own, then)->digest) << now;
  }
}

TEST(SceneView, AnotherSceneOfWhichTwoAreShownIsOpenedOnce) {
  const auto file = another(), other = another(1);
  Scene2 s;
  shown_in(s, file);
  S::ViewT v;
  v.shot = std::make_unique<S::ResourceRef>(s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view->shot->index());
  v.size = std::make_unique<S::Vec2>(8, 4);
  S::ViewT third;
  third.shot = std::make_unique<S::ResourceRef>(s.s.ref(other)), third.size = std::make_unique<S::Vec2>(8, 4);
  for (S::ViewT* x : {&v, &third}) {
    const std::uint32_t view = s.s.view(std::move(*x)), on = s.s.path(0, unit_square());
    s.s.base(view, P::SampleTime, constant({.1}));
    styled(s.s, on), s.s.paint_with(on, true, s.s.video_paint(view), S::PaintUnit::Box);
  }
  const auto o = s.open();
  ASSERT_TRUE(o);
  ASSERT_EQ(o->views().size(), 3u);
  EXPECT_EQ(o->views()[0].scene, o->views()[1].scene);
  EXPECT_NE(o->views()[0].scene, o->views()[2].scene);
  EXPECT_NE(o->views()[0].scene->views()[0].scene, o->views()[2].scene->views()[0].scene);  // by one index in two packages
}

TEST(SceneView, AnotherSceneThatIsNotBuiltOrOfAnotherSizeIsRefused) {
  const auto refused = [](const std::function<void(Scene2&)>& change) {
    Scene2 s;
    shown_in(s, another());
    change(s);
    s.span.finish(12);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.s.wire(), d));
    EXPECT_NE(messages(d).find("VIEW_INVALID"), std::string::npos) << messages(d);
  };
  const auto view = [](Scene2& s) -> S::ViewT& { return *s.s.pkg->composition->nodes[s.view]->kind.AsFootage()->view; };
  refused([&](Scene2& s) { view(s).size = std::make_unique<S::Vec2>(8, 8); });
  refused([&](Scene2& s) { view(s).frame = s.frame; });
  refused([&](Scene2& s) { s.s.pkg->composition->nodes[s.view]->properties.clear(); });
  refused([&](Scene2& s) { s.s.resources.back() = Scene2().s.wire(); });
}

}  // namespace
}  // namespace palladion::scene::test
