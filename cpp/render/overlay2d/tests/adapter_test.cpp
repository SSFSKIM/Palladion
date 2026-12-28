// The adapter's display lists, each field against the value its definition gives (adapter.h: s = width / frame width,
// pixel (s x + width / 2, height / 2 - s y), colour premultiplied by alpha x opacity), worked out here by hand in numbers
// that binary32 holds; what it refuses; and that its path cache parses a resource once.
#include <gtest/gtest.h>

#include <algorithm>

#include "fixtures.h"
#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::render::overlay2d::test {
namespace {

/// The list of one step of `draws` under `header`, 640 x 360 over the frame of 8 x 4.5: s = 80.
StepList list_of(std::vector<Draw2> draws, const Resources& resources = {},
                 std::optional<scene::OverlayHeader> header = std::nullopt) {
  scene::DescriptionBuilder b;
  b.view(view());
  b.overlay_step(std::move(draws), header);
  const auto d = b.finish();
  PathCache cache;
  StepList out;
  display_list(*d->overlay[0], 0, d->view->frame_size, 640, 360, resources, cache, tier0::kFlattenTolerance, out);
  return out;
}

constexpr scene::Affine2 kIdentity{1, 0, 0, 1, 0, 0};

/// The smallest box that holds the draw's points, in pixels.
struct Box {
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
};
Box box(const tier0::Draw& d) {
  Box b;
  for (const curve::Point& p : d.path->points()) {
    const curve::Point q = d.transform.apply(p);
    b.x0 = std::min(b.x0, q.x), b.y0 = std::min(b.y0, q.y), b.x1 = std::max(b.x1, q.x), b.y1 = std::max(b.y1, q.y);
  }
  return b;
}

void expect_transform(const curve::Affine& t, const std::array<float, 6>& want) {
  EXPECT_EQ((std::array<float, 6>{t.a, t.b, t.c, t.d, t.e, t.f}), want);
}

// A picture of a part of what is laid out: the drawing of a card, or a view's part that the frame shows.
TEST(Adapter, AViewLooksAtItsMiddle) {
  scene::DescriptionBuilder b;
  auto v = view();
  v.middle = {1, -.5f};
  b.view(v), b.overlay_step({fill(star(), kIdentity, {1, 1, 1, 1}, 1, 1)});
  const auto d = b.finish();
  PathCache cache;
  StepList l;
  display_list(*d->overlay[0], 0, d->view->frame_size, 640, 360, {}, cache, tier0::kFlattenTolerance, l, d->view->middle);
  expect_transform(l.list.draws.at(0).transform, {80, 0, 0, -80, 240, 140});
}

TEST(Adapter, AFillIsItsPathItsRuleItsEntityItsPremultipliedColourAndItsPlaceInPixels) {
  const StepList l = list_of({fill(star(), {0.5f, 0.25f, -0.75f, 1.5f, -2.f, 1.f}, {0.5f, 0.25f, 1.f, 0.5f}, 0.5f, 7, S::FillRule::EvenOdd),
                              fill(star(0.5f), kIdentity, {1, 1, 1, 1}, 1, 9)});
  EXPECT_EQ(l.list.width, 640);
  EXPECT_EQ(l.list.height, 360);
  ASSERT_EQ(l.list.draws.size(), 2u);
  const tier0::Draw& d = l.list.draws[0];
  expect_transform(d.transform, {40, -20, -60, -120, 160, 100});
  EXPECT_EQ((std::array<float, 4>{d.color[0], d.color[1], d.color[2], d.color[3]}),
            (std::array<float, 4>{0.125f, 0.0625f, 0.25f, 0.25f}));
  EXPECT_EQ(d.rule, tier0::FillRule::EvenOdd);
  EXPECT_EQ(d.entity, 7u);
  const auto want = star();
  ASSERT_EQ(d.path->points().size(), want->points.size());
  for (std::size_t i = 0; i < want->points.size(); ++i) {
    EXPECT_EQ(d.path->points()[i].x, want->points[i][0]);
    EXPECT_EQ(d.path->points()[i].y, want->points[i][1]);
  }
  EXPECT_EQ(l.list.draws[1].rule, tier0::FillRule::NonZero);
  EXPECT_EQ(l.list.draws[1].entity, 9u);
}

TEST(Adapter, AStrokeIsItsOutlineInPixelsFilledNonZero) {
  // From (-1, 1) to (1, 1) at a width of 0.5: 160 px long and 40 px wide about (320, 100).
  const auto line = scene::make_path32({M, L}, {{-1, 1}, {1, 1}});
  const auto stroked = [&](S::LineCap cap) {
    return stroke(fill(line, kIdentity, {1, 1, 1, 1}, 1, 3, S::FillRule::EvenOdd), 0.5f, cap, S::LineJoin::Miter);
  };
  const StepList l = list_of({stroked(S::LineCap::Butt), stroked(S::LineCap::Square)});
  ASSERT_EQ(l.list.draws.size(), 2u);
  for (const tier0::Draw& d : l.list.draws) {
    EXPECT_EQ(d.rule, tier0::FillRule::NonZero);
    EXPECT_EQ(d.entity, 3u);
    const Box b = box(d);
    const float over = &d == &l.list.draws[0] ? 0.f : 20.f;
    EXPECT_NEAR(b.x0, 240 - over, 1e-3f);
    EXPECT_NEAR(b.x1, 400 + over, 1e-3f);
    EXPECT_NEAR(b.y0, 80, 1e-3f);
    EXPECT_NEAR(b.y1, 120, 1e-3f);
  }
}

TEST(Adapter, ADrawInViewIsComposedUnderItsHeaderAndOneTooThinToShowIsLeftOut) {
  // The header's map after the draw's placement: the origin goes to (0.5, 0.25), then to (2, 0), and lengths double.
  const auto line = scene::make_path32({M, L}, {{0, 0}, {1, 0}});
  const Draw2 white = fill(line, kIdentity, {1, 1, 1, 1}, 1, 1);
  const auto butt = [](Draw2 d) { return stroke(std::move(d), 0, S::LineCap::Butt, S::LineJoin::Miter); };
  Draw2 filled = in_view(white, {1, 0, 0, 1, 0.5, 0.25}), thin = in_view(butt(white), {1, 0, 0, 1, 0, 0}, 1e-50),
        thick = in_view(butt(white), {1, 0, 0, 1, 0.5, 0.25}, 0.125);
  thin.entity = 2, thick.entity = 3;
  const StepList l = list_of({filled, thin, thick}, {}, header(2, 1, -0.5, 2));
  ASSERT_EQ(l.list.draws.size(), 2u);
  EXPECT_EQ(l.list.draws[0].entity, 1u);
  expect_transform(l.list.draws[0].transform, {160, 0, 0, -160, 480, 180});
  EXPECT_EQ(l.list.draws[1].entity, 3u);
  const Box b = box(l.list.draws[1]);  // 0.125 under the header's stroke scale of 2: 20 px
  EXPECT_NEAR(b.x0, 480, 1e-3f);
  EXPECT_NEAR(b.x1, 640, 1e-3f);
  EXPECT_NEAR(b.y0, 170, 1e-3f);
  EXPECT_NEAR(b.y1, 190, 1e-3f);
}

TEST(Adapter, APathResourceIsDrawnAsTheSamePathGivenInline) {
  PathStore store;
  const ir::Hash h = store.add({M, L, Q, C, Z}, {0, 0, 1.5, 0, 2, 1, 1.5, 2, 0.5, 2, -0.5, 1, -0.25, 0.5});
  const auto inlined = scene::make_path32({M, L, Q, C, Z}, {{0, 0}, {1.5f, 0}, {2, 1}, {1.5f, 2}, {0.5f, 2}, {-0.5f, 1}, {-0.25f, 0.5f}});
  const StepList l = list_of({fill(scene::GeometryRef::resource(h), kIdentity, {1, 1, 1, 1}, 1, 1), fill(inlined, kIdentity, {1, 1, 1, 1}, 1, 1)},
                             [&](const ir::Hash& k) { return store(k); });
  ASSERT_EQ(l.list.draws.size(), 2u);
  EXPECT_EQ(l.list.draws[0].path->verbs(), l.list.draws[1].path->verbs());
  EXPECT_EQ(l.list.draws[0].path->points(), l.list.draws[1].path->points());
}

// A gradient, a blend mode and a base are refused by name.
TEST(Adapter, RefusesTheGradientsAndBlendModesItDoesNotDraw) {
  scene::Draw2 plain;
  plain.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{0, 0}, {1, 0}, {0, 1}}));
  plain.color = {1, 1, 1, 1};
  plain.opacity = 1;
  const auto says = [](scene::Draw2 d, std::optional<scene::Vec3> base) -> std::string {
    scene::DescriptionBuilder b;
    b.overlay_step({std::move(d)}, std::nullopt, base);
    PathCache cache;
    StepList out;
    try {
      display_list(*b.finish()->overlay[0], 0, {16, 9}, 320, 180, {}, cache, 0.25f, out);
    } catch (const std::invalid_argument& e) {
      return e.what();
    }
    return "";
  };
  EXPECT_EQ(says(plain, std::nullopt), "");
  scene::Draw2 graded = plain, blended = plain;
  graded.paint = scene::PaintKind::Linear;
  graded.gradient = std::make_shared<scene::Gradient>();
  blended.blend = schema::BlendMode::Plus;
  EXPECT_NE(says(graded, std::nullopt).find("overlay.steps[0].draws[0]: is painted by a gradient"), std::string::npos);
  EXPECT_NE(says(blended, std::nullopt).find("overlay.steps[0].draws[0]: blends by Plus"), std::string::npos);
  EXPECT_NE(says(blended, scene::Vec3{1, 1, 1}).find("overlay.steps[0]: lies on a base"), std::string::npos);
}

TEST(Adapter, APathResourceIsParsedOncePerHash) {
  PathStore res;
  const ir::Hash h = res.add({M, L, L, Z}, {0, 0, 1, 0, 0, 1});
  PathCache cache;
  const auto lookup = [&](const ir::Hash& k) { return res(k); };
  auto a = cache.get(h, lookup, "x");
  auto b = cache.get(h, lookup, "x");
  EXPECT_EQ(a, b);
  EXPECT_EQ(cache.parses(), 1u);
  ir::Hash missing;
  missing.bytes[0] = 7;
  EXPECT_THROW(cache.get(missing, lookup, "overlay.steps[0].draws[2]"), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
