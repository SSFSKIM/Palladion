// Which cards stand as sheets in the way of the lamps' light, where, and with maps of what size (src/views.h).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "palladion/scene/hashes.h"
#include "views.h"

namespace palladion::render::source {
namespace {

using U = std::uint32_t;
using Domain = schema::RadiometricDomain;
constexpr U kWide = 1920, kHigh = 1080;

struct Of {
  std::vector<scene::Card> cards;
  bool lamp = true, casts = true, floor = true;
  bool ball = false;  // and the lamp in the last of the cards
  std::vector<std::uint16_t> lamps_of{};
  float eye = 10;  // along z, looking back along it
};
// A card whose drawing, a rectangle from (1, 2) to (3, 2.5), stands `z` off.
scene::Card card(bool casts, float z = 0, Domain domain = Domain::SceneReferred) {
  scene::Card c;
  c.plane = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 0, z, 1}};
  c.domain = domain, c.casts_shadows = casts, c.entity = 7;
  return c;
}
std::shared_ptr<const scene::FrameDescription> frame(const Of& o) {
  using V = schema::PathVerb;
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = {16, 9};
  scene::CameraStep eye;
  eye.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -o.eye, 1};
  eye.vertical_fov = float(2 * std::atan(.5)), eye.near = .1f, eye.far = 1000;  // a metre at a metre is as high as the picture
  v.steps = {eye};
  b.view(std::move(v));
  b.origin({100, 0, 0});
  if (o.floor) {
    scene::Draw3 d;
    d.mesh = scene::unit_sheet(), d.model = {scene::Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 100, 0, 0, 1}}, d.domain = Domain::SceneReferred, d.casts_shadows = true;
    b.draw3(d);
  }
  for (const scene::Card& c : o.cards) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({std::uint8_t(V::MoveTo), std::uint8_t(V::LineTo), std::uint8_t(V::LineTo), std::uint8_t(V::LineTo), std::uint8_t(V::Close)}, {{1, 2}, {3, 2}, {3, 2.5f}, {1, 2.5f}}));
    d.color = {1, 1, 1, 1}, d.opacity = .5f;
    b.card(c, {d});
  }
  if (o.lamp) {
    scene::Lamp l;
    l.casts_shadows = o.casts;
    scene::LampValue value;
    value.direction = {0, 0, 1}, value.color = {1, 1, 1}, value.strength = 1;
    if (o.ball) l.kind = schema::LightKind::Ball, l.angular_size = 0, l.in_cards = {U(o.cards.size()) - 1}, value.direction = {}, value.at = {0, 0, 1}, value.radius = .1f;
    l.value.values = {value};
    b.lamp(l);
  }
  if (!o.lamps_of.empty()) b.draw_lamps({{0, 1}, {1, 0}}, o.lamps_of);
  return b.finish();
}
using Box = std::array<double, 4>;
PlacedViews placed(const Of& o, bool boxes = true, const Box& box = {1, 2, 3, 2.5}, U width = kWide, U height = kHigh) {
  static MeshSpreads meshes;
  static const regions::ResourceFn none = [](const ir::Hash&) { return std::span<const std::uint8_t>{}; };
  OnSurfaces on{none, meshes, {}};
  if (boxes) on.box = [&](const scene::PictureContent&) { return std::optional(box); };
  return place_views(frame(o), width, height, on);
}

TEST(Covers, AFrameIsAsItWasWithoutACardWhoseShadowFallsOnSomething) {
  const auto same = [](const Of& o, bool boxes = true) {
    const auto got = placed(o, boxes);
    return got.covers.empty() && got.frame->covers.empty() && got.frame->digest == frame(o)->digest && got.frame->scene3->draw_count == U(o.floor);
  };
  EXPECT_TRUE(same({}));
  EXPECT_TRUE(same({.cards = {card(false), card(false, 1, Domain::DisplayReferred)}}));
  EXPECT_TRUE(same({.cards = {card(true)}, .lamp = false}));
  EXPECT_TRUE(same({.cards = {card(true)}, .casts = false}));
  EXPECT_TRUE(same({.cards = {card(true, 0, Domain::DisplayReferred)}, .floor = false}));
  EXPECT_TRUE(same({.cards = {card(true)}}, false));
  EXPECT_TRUE(same({.cards = {card(true)}, .lamps_of = {0, 2}}));  // in no lamp's way, by its row
  EXPECT_FALSE(same({.cards = {card(true)}, .lamps_of = {0, 1}}));
  EXPECT_FALSE(same({.cards = {card(true)}, .floor = false}));  // on another card, or none
  EXPECT_FALSE(same({.cards = {card(true, 0, Domain::DisplayReferred)}}));
}

TEST(Covers, ACardIsASheetThatNoViewShows) {
  const Of o{.cards = {card(true), card(false), card(true, 4)}, .ball = true, .lamps_of = {0, 1, 0, 0}};
  const auto got = placed(o);
  const scene::FrameDescription& d = *got.frame;
  EXPECT_NE(d.digest, frame(o)->digest);
  ASSERT_EQ(d.scene3->draw_count, 3u);
  EXPECT_EQ(d.scene3->lamps_of, (std::vector<std::uint16_t>{0, 1, 0, 1, 0, 0}));
  EXPECT_EQ(d.scene3->lamps[0].stands_in, (std::vector<U>{2}));
  ASSERT_EQ(d.covers.size(), got.covers.size());
  for (U k = 1; k < 3; ++k) {
    const scene::Draw3& s = d.scene3->draw(k);
    EXPECT_TRUE(s.unseen && s.casts_shadows && s.translucent && s.double_sided);
    EXPECT_EQ(s.domain, Domain::SceneReferred);
    EXPECT_EQ(s.entity, 7u);
    ASSERT_EQ(s.maps.size(), 1u);
    const auto map = std::ranges::find(d.covers, s.maps[0].image, &scene::ViewMap::image);
    ASSERT_NE(map, d.covers.end());
    // All of the drawing and two clear pixels round it, whose size its corners say.
    const double unit = map->width / double(s.model[0].turn[0]);
    EXPECT_NEAR(map->height / double(s.model[0].turn[5]), unit, 1e-4 * unit);
    EXPECT_EQ(map->width, U(std::ceil(2 * unit - 1e-6)) + 4);
    EXPECT_EQ(map->height, U(std::ceil(.5 * unit - 1e-6)) + 4);
    EXPECT_NEAR(s.model[0].at[0] + .5 * s.model[0].turn[0], 100 + 5 + 2, 1e-5);
    EXPECT_NEAR(s.model[0].at[1] + .5 * s.model[0].turn[5], 2.25, 1e-5);
    EXPECT_EQ(s.model[0].at[2], k == 1 ? 0 : 4);
    EXPECT_NEAR(s.pivot[0] * s.model[0].turn[0] + s.model[0].at[0], 105, 1e-4);
    EXPECT_NEAR(s.pivot[1] * s.model[0].turn[5] + s.model[0].at[1], 0, 1e-4);
    EXPECT_EQ(map->view->frame->overlay.at(0)->draws.size(), 1u);
  }
  const scene::Run3& run = *d.scene3->runs.back().run;
  EXPECT_TRUE(run.unseen && run.casts && !run.lit && !run.display && !run.images);
  EXPECT_EQ(run.opaque, 2u);
  EXPECT_EQ(d.scene3->hash, scene::scene3_hash(*d.scene3));
}

TEST(Covers, AMapIsTwiceAsFineAsTheCardIsSeenInStepsOfARootOfTwo) {
  const auto wide = [](float z) { return placed({.cards = {card(true, z)}}).covers.at(0).width; };
  EXPECT_EQ(wide(-900), 512u + 4);  // far off
  // From the eye to its nearest corner, (6, 2) aside: 1080 pixels at a metre, twice.
  for (const float z : {0.f, 5.f, 14.f, 16.f}) {  // the last two behind the eye, where it is as large as it would be before it
    const double unit = 2 * 1080 / std::hypot(6., 2., z - 10), map = wide(z) - 4;
    EXPECT_GE(map, std::floor(2 * unit)) << z;
    EXPECT_LE(map, std::ceil(2 * unit * std::sqrt(2.)) + 1) << z;
    const double steps = 2 * std::log2(map / 2);
    EXPECT_NEAR(steps, std::round(steps), .02) << z;
  }
  // No more than twice the frame each way.
  Of near{.cards = {card(true)}, .eye = .001f};
  near.cards[0].plane[0][12] = -2, near.cards[0].plane[0][13] = -2.25f;
  EXPECT_EQ(placed(near).covers.at(0).width, 2 * kWide + 4);
}

TEST(Covers, CardsWithOneDrawingShareItsMap) {
  const auto got = placed({.cards = {card(true), card(true, .01f), card(true, 0, Domain::DisplayReferred)}});
  EXPECT_EQ(got.covers.size(), 1u);
  EXPECT_EQ(got.frame->scene3->draw_count, 4u);
}
// Which has as many pixels as it was asked for: here the drawing with its clear pixels is as large to a float's last bit at two sizes.
TEST(Covers, OneDrawingAtTwoSizesHasTwoMaps) {
  const double wide = 2 * 145. / 129, high = 140.3 / 256;
  const auto got = placed({.cards = {card(true, 1), card(true, -900)}}, true, {1, 2, 1 + wide, 2 + high});
  ASSERT_EQ(got.covers.size(), 2u);
  EXPECT_EQ(got.covers[0].seen->digest, got.covers[1].seen->digest);
  EXPECT_EQ((std::array{got.covers[0].width, got.covers[1].width}), (std::array{580u, 516u}));
  EXPECT_NE(got.frame->scene3->draw(1).maps[0].image, got.frame->scene3->draw(2).maps[0].image);
}
TEST(Covers, NoMapIsLargerThanATexture) {
  bool full = false;
  for (int k = 10; k < 40; ++k) {
    const double wide = k / 10.;
    Of near{.cards = {card(true)}, .eye = .001f};
    near.cards[0].plane[0][12] = float(-1 - .5 * wide), near.cards[0].plane[0][13] = -2.05f;
    const U across = placed(near, true, {1, 2, 1 + wide, 2.1}, 8192, 4608).covers.at(0).width;
    EXPECT_LE(across, 16384u) << wide;
    full = full || across == 16384;
  }
  EXPECT_TRUE(full);
}

}  // namespace
}  // namespace palladion::render::source
