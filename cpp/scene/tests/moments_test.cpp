// An overlay described at two moments, at as many as its motion asks for (moments.h).
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <cmath>

#include "palladion/scene/hashes.h"
#include "palladion/scene/moments.h"
#include "palladion/scene/rest.h"

namespace palladion::scene {
namespace {

constexpr double kPixels = 100;  // a unit

Draw2 square(float x, float alpha = 1) {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32({0, 1, 1, 1, 4}, {{0, 0}, {1, 0}, {1, 1}, {0, 1}}));
  d.transform = {1, 0, 0, 1, x, 0};
  d.color = {1, 1, 1, 1};
  d.opacity = alpha;
  d.entity = 7;
  return d;
}

std::shared_ptr<const FrameDescription> two(std::vector<Draw2> a, std::vector<Draw2> b, std::optional<OverlayHeader> ha = {}, std::optional<OverlayHeader> hb = {}) {
  DescriptionBuilder d;
  d.view(View{});
  d.overlay_step(std::move(a), ha);
  d.overlay_step(std::move(b), hb);
  return d.finish();
}
auto moments(const FrameDescription& d) {
  return overlay_moments(d, kPixels, [](const Hash&) { return std::optional<std::array<float, 4>>({0, 0, 1, 1}); });
}

// `px` in the whole shutter, so half of it between the two moments.
std::size_t count(float px) { return moments(*two({square(0)}, {square(px / 2 / float(kPixels))})).size(); }

TEST(SceneMoments, AsManyAsTheMotionAsksFor) {
  EXPECT_EQ(count(0.4f), 1u);
  EXPECT_EQ(count(0.9f), 2u);
  EXPECT_EQ(count(1.9f), 4u);
  EXPECT_EQ(count(3.9f), 8u);
  EXPECT_EQ(count(50), 8u);
}

TEST(SceneMoments, EachStandsInTheMiddleOfItsPart) {
  const auto d = two({square(0)}, {square(1)});  // 2 units in the shutter, from -0.5 on
  const auto steps = moments(*d);
  ASSERT_EQ(steps.size(), 8u);
  for (std::size_t m = 0; m < 8; ++m) EXPECT_FLOAT_EQ(steps[m]->draws[0]->transform[4], float((double(m) + 0.5) / 4 - 0.5));
  const auto one = moments(*two({square(0)}, {square(0.001f)}));
  ASSERT_EQ(one.size(), 1u);
  EXPECT_FLOAT_EQ(one[0]->draws[0]->transform[4], 0.0005f);
  // Two are the two that are given.
  const auto same = two({square(0)}, {square(0.004f)});
  EXPECT_EQ(moments(*same), same->overlay);
}

TEST(SceneMoments, OneBetweenThemIsAsTheFifthOfEight) {
  const auto d = two({square(0)}, {square(1)});
  const auto extent = [](const Hash&) { return std::optional<std::array<float, 4>>({0, 0, 1, 1}); };
  const auto middle = overlay_middle(d->overlay[0], d->overlay[1], extent);
  ASSERT_TRUE(middle);
  EXPECT_EQ(middle->hash, moments(*d)[4]->hash);
  const auto more = two({square(0)}, {square(0), square(1)});
  EXPECT_EQ(overlay_middle(more->overlay[0], more->overlay[1], extent), nullptr);
}

TEST(SceneMoments, AnOutlinesPointsAndTheCameraGoOnStraightLines) {
  Draw2 wider = square(0);
  wider.geometry = GeometryRef::generated(make_path32({0, 1, 1, 1, 4}, {{0, 0}, {2, 0}, {2, 1}, {0, 1}}));
  const auto shape = moments(*two({square(0)}, {wider}));
  ASSERT_EQ(shape.size(), 8u);
  EXPECT_FLOAT_EQ(shape[5]->draws[0]->geometry.path->points[1][0], 1.875f);
  EXPECT_NE(shape[5]->hash, shape[4]->hash);

  Draw2 held = square(0);
  held.place = Place::InView, held.transform = {}, held.placement = {1, 0, 0, 1, 0, 0};
  const auto moved = moments(*two({held}, {held}, OverlayHeader{{1, 0, 0, 1, 0, 0}, 1}, OverlayHeader{{1, 0, 0, 1, 1, 0}, 1}));
  ASSERT_EQ(moved.size(), 8u);
  EXPECT_EQ(moved[7]->header->transform[4], 1.375);
  EXPECT_EQ(moved[7]->list, moved[0]->list);
}

TEST(SceneMoments, OtherThingsAreNoMotion) {
  Draw2 other = square(0);
  other.geometry = GeometryRef::generated(make_path32({0, 1, 1, 4}, {{0, 0}, {1, 0}, {1, 1}}));
  EXPECT_TRUE(moments(*two({square(0)}, {other})).empty());
  EXPECT_TRUE(moments(*two({square(0)}, {square(0), square(1)})).empty());
  Draw2 stranger = square(0.5f);
  stranger.entity = 8;
  EXPECT_TRUE(moments(*two({square(0)}, {stranger})).empty());
}

// Dashes that run along a line, and the ends of a trimmed outline: a piece is the one that the two moments show there.
TEST(SceneMoments, PiecesThatHaveTakenEachOthersPlacesAreOthers) {
  const auto dashes = [](float along) {
    std::vector<Vec2> at;
    for (float i = 0; i < 4; ++i) at.push_back({i + along, 0}), at.push_back({i + along + .5f, 0});
    Draw2 d = square(0);
    d.geometry = GeometryRef::generated(make_path32({0, 1, 0, 1, 0, 1, 0, 1}, at));
    return d;
  };
  EXPECT_EQ(moments(*two({dashes(.1f)}, {dashes(.3f)})).size(), 8u);
  EXPECT_TRUE(moments(*two({dashes(.9f)}, {dashes(.05f)})).empty());
  EXPECT_TRUE(moments(*two({dashes(.05f)}, {dashes(.9f)})).empty());
  // A window on a square's outline, whose two ends pass a corner each.
  const auto window = [](Vec2 from, Vec2 corner, Vec2 to) {
    Draw2 d = square(0);
    d.geometry = GeometryRef::generated(make_path32({0, 1, 1}, {from, corner, to}));
    return d;
  };
  EXPECT_FALSE(moments(*two({window({.5f, 0}, {1, 0}, {1, .5f})}, {window({.6f, 0}, {1, 0}, {1, .6f})})).empty());
  EXPECT_TRUE(moments(*two({window({.9f, 0}, {1, 0}, {1, .9f})}, {window({1, .1f}, {1, 1}, {.9f, 1})})).empty());
}

// A picture that slides over a draw that stands still, or takes it along, counts by how far it goes.
TEST(SceneMoments, WhatADrawIsPaintedWithMovesToo) {
  const auto painted = [](double x, GeometryRef on) {
    Draw2 d = square(0);
    d.geometry = std::move(on), d.paint = PaintKind::Picture, d.color = {0, 0, 0, 1};
    PictureUse use;
    use.image.bytes[0] = 1, use.place = {.1, 0, 0, .1, x, 0};
    d.picture = std::make_shared<const PictureUse>(use);
    return d;
  };
  const auto sheet = square(0).geometry;
  EXPECT_EQ(moments(*two({painted(0, sheet)}, {painted(.002, sheet)})).size(), 1u);
  EXPECT_EQ(moments(*two({painted(0, sheet)}, {painted(.5, sheet)})).size(), 8u);
  EXPECT_EQ(moments(*two({painted(0, GeometryRef::whole())}, {painted(.5, GeometryRef::whole())})).size(), 8u);
}

// And one by a shader whose values change has the frame described at each step.
TEST(SceneMoments, AShadersValuesAreOtherThings) {
  const auto shaded = [](std::uint32_t value, double x) {
    Draw2 d = square(x);
    d.paint = PaintKind::Shader, d.color = {0, 0, 0, 1};
    auto call = std::make_shared<ShaderCall>();
    call->hash.bytes[0] = std::uint8_t(value);
    d.shader = make_shader_use({std::move(call), {1, 0, 0, 1, 0, 0}, {0, 0, 1, 1}, {}});
    return d;
  };
  EXPECT_EQ(moments(*two({shaded(1, 0)}, {shaded(1, .5)})).size(), 8u);
  EXPECT_TRUE(moments(*two({shaded(1, 0)}, {shaded(2, 0)})).empty());
}

TEST(SceneMoments, WhatTurnsGoesOnItsCircle) {
  const auto arm = [](double t) {
    Draw2 d = square(0);
    const float c = float(std::cos(1.2 * t)), n = float(std::sin(1.2 * t));
    d.transform = {c, n, -n, c, float(t), 0};
    return d;
  };
  const auto steps = moments(*two({arm(.25)}, {arm(.75)}));
  ASSERT_EQ(steps.size(), 8u);
  for (std::size_t m = 0; m < 8; ++m)
    for (std::size_t k = 0; k < 6; ++k) EXPECT_NEAR(steps[m]->draws[0]->transform[k], arm((double(m) + .5) / 8).transform[k], 1e-6) << m;
}

TEST(SceneMoments, APathsExtentHasItsLastPoint) {
  flatbuffers::FlatBufferBuilder b;
  const std::vector<std::uint8_t> verbs{0, 1};
  const std::vector<double> points{0, 0, 0, 3};
  b.Finish(schema::CreatePathDataDirect(b, &verbs, &points));
  EXPECT_EQ(path_extent({b.GetBufferPointer(), b.GetSize()}), (std::array<float, 4>{0, 0, 0, 3}));
  EXPECT_FALSE(path_extent({}));
}

TEST(SceneMoments, AFadeStaysVisibleAndWithinItsRange) {
  const auto in = moments(*two({square(0, 0.02f)}, {square(0, 0.9f)}));
  ASSERT_EQ(in.size(), 8u);
  EXPECT_GT(in[0]->draws[0]->opacity, 0);
  EXPECT_EQ(in[7]->draws[0]->opacity, 1);
  EXPECT_EQ(moments(*two({square(0, 0.5f)}, {square(0, 0.51f)})).size(), 1u);
}

TEST(SceneMoments, ABrightnessGoesOnAsAFadeDoes) {
  const auto lit = [](float brightness) {
    Draw2 d = square(0);
    d.brightness = brightness;
    return d;
  };
  const auto in = moments(*two({lit(0.25f)}, {lit(0.75f)}));
  ASSERT_EQ(in.size(), 8u);
  for (std::size_t m = 0; m < 8; ++m) EXPECT_FLOAT_EQ(in[m]->draws[0]->brightness, float((double(m) + .5) / 8));
  EXPECT_EQ(moments(*two({lit(0.1f)}, {lit(1)}))[7]->draws[0]->brightness, 1) << "what stays below white does not pass it";
  EXPECT_FLOAT_EQ(moments(*two({lit(4)}, {lit(8)}))[7]->draws[0]->brightness, 9.5f);
}

TEST(Between, TurnsAndGrowsAboutAnOriginThatGoesStraight) {
  const auto place = [](double t) {
    const double a = 4.7 * t, size = 1 + .4 * t, c = std::cos(a) * size, n = std::sin(a) * size;
    return Between::Place{c, n, 0, 0, -n * .3, c * .3, 0, 0, 0, 0, size, 0, 3 * t, 1 - t, .5 * t, 1};
  };
  const Between between(place(.25), place(.75));
  for (int k = 0; k <= 16; ++k)
    for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(between.at(k)[i], place(k / 16.)[i], 1e-9) << k << ' ' << i;
  // From one time to another, back as well as on.
  for (const auto& [from, to] : {std::pair{4, 0}, {4, 8}, {12, 8}, {12, 16}, {8, 0}, {8, 16}, {16, 0}, {8, 8}}) {
    const auto way = between.way(from, to), p = between.at(from), q = between.at(to);
    for (std::size_t c = 0; c < 4; ++c)
      for (std::size_t r = 0; r < 4; ++r) {
        double is = 0;
        for (std::size_t k = 0; k < 4; ++k) is += way[4 * k + r] * p[4 * c + k];
        EXPECT_NEAR(is, q[4 * c + r], 1e-9) << from << ' ' << to << ' ' << c << ' ' << r;
      }
  }
}

TEST(Between, WhatComesFromNothingGrowsByAsMuchInEqualTimes) {
  // From nothing as the shutter opens; from nearly nothing at its first moment, turning; and away again.
  const auto place = [](double size, double a) {
    const double c = std::cos(a) * size, n = std::sin(a) * size;
    return Between::Place{c, n, 0, 0, -n, c, 0, 0, 0, 0, size, 0, 0, 0, 0, 1};
  };
  for (const auto& [from, to, turn] : {std::array{.25, .75, 0.}, {.02, .52, 0.}, {.001, .5, .7}, {.5, .02, -.4}, {.5, .0001, 0.}}) {
    const Between between(place(from, 0), place(to, turn));
    for (int k = 0; k <= 16; ++k) {
      const double t = (k - 4) / 8.;
      const auto is = between.at(k), want = place(from + (to - from) * t, turn * t);
      for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(is[i], want[i], 1e-9) << from << ' ' << to << ' ' << k << ' ' << i;
    }
  }
  // Along one of its axes alone, through nothing to its mirror image.
  Between::Place slim = place(1, .3), mirrored = slim;
  for (std::size_t r = 0; r < 3; ++r) mirrored[r] *= -1;
  EXPECT_NEAR(Between(slim, mirrored).at(8)[0], 0, 1e-12);
  EXPECT_NEAR(Between(slim, mirrored).at(8)[5], slim[5], 1e-12);
}

TEST(Between, AFlatThingTurnsWhicheverSideItsThicknessLiesOn) {
  const auto place = [](double a) {  // about an upright axis
    return Between::Place{std::cos(a), 0, -std::sin(a), 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
  };
  for (double at = -3; at < 3; at += .1) {
    const auto is = Between(place(at - .2), place(at + .2)).at(16), want = place(at + .4);
    for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(is[i], want[i], 1e-9) << at << ' ' << i;
  }
}

TEST(Between, WhatHasNoTurnIsStillSomewhere) {
  const auto facing = [](double x) { return Between::Place{x, 0, 0, 0, 0, x, 0, 0, 0, 0, 1, 0, 2, 0, 0, 1}; };
  for (const Between& b : {Between(facing(1), facing(-1)), Between(facing(0), facing(1)), Between(facing(0), facing(0))}) {
    EXPECT_NEAR(b.at(8)[12], 2, 1e-12);
    for (int k = 0; k <= 16; ++k)
      for (const auto& place : {b.at(k), b.way(4, k)})
        for (const double v : place) EXPECT_TRUE(std::isfinite(v));
  }
  EXPECT_NEAR(Between(facing(0), facing(1)).at(8)[0], .5, 1e-12);
}

TEST(Between, TwoMomentsDoNotTellWhenSomethingComesOrGoes) {
  // Of the three sizes at the one moment and at the other.
  const auto tells = [](const Vec3& a, const Vec3& b, bool card = false) {
    const auto place = [](const Vec3& by) { return Mat4{0, by[0], 0, 0, -by[1], 0, 0, 0, 0, 0, by[2], 0, 3, 0, 0, 1}; };
    DescriptionBuilder d;
    d.view(View{});
    Draw3 still;
    still.mesh.bytes[0] = 1, still.model = {place({})};  // hidden all the while
    d.draw3(still);
    if (card) {
      d.card({place(a), place(b)}, schema::RadiometricDomain::DisplayReferred, {square(0)});
    } else {
      still.model = {place(a), place(b)};
      d.draw3(still);
    }
    return !comes_or_goes(*d.finish()->scene3);
  };
  for (const bool card : {false, true}) {
    EXPECT_FALSE(tells({}, {1, 1, .2f}, card));
    EXPECT_FALSE(tells({.3f, .3f, .3f}, {}, card));
    EXPECT_FALSE(tells({1e-4f, 1e-4f, 1e-4f}, {1, 1, 1}, card));
    EXPECT_FALSE(tells({0, 0, 1}, {1, 1, 1}, card)) << "a line shows as little as a point";
    EXPECT_TRUE(tells({.05f, .05f, .05f}, {1, 1, 1}, card));
    EXPECT_TRUE(tells({1, 1, 0}, {1, 1, 1}, card)) << "a flat thing shows";
    EXPECT_TRUE(tells({}, {}, card));
  }
}

TEST(Between, AMiddleStepHasWhatLiesBetween) {
  DescriptionBuilder b;
  View v;
  v.steps = {CameraStep{.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10, 1}, .vertical_fov = .5f, .near = 1, .far = 100}};
  b.view(v);
  const Mat4 here{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Mat4 there = here;
  there[12] = 2;
  Draw3 still, wave;
  still.mesh.bytes[0] = 1, still.model = {here};
  wave.kind = Draw3::Kind::Kernel, wave.kernel.leaf_count = 2, wave.kernel.params = {1, 5, 3, 5}, wave.model = {here};
  b.draw3(still), b.draw3(wave);
  b.card({here, there}, schema::RadiometricDomain::DisplayReferred, {square(0)});
  const auto two = b.finish();
  const auto three = with_middle(*two);
  EXPECT_EQ(moving_steps(*three), 3u);
  EXPECT_EQ(three->view, two->view);
  EXPECT_EQ(three->scene3->draw(1).kernel.params, (std::vector<float>{1, 5, 2, 5, 3, 5}));
  EXPECT_EQ(three->scene3->draw(1).model.size(), 1u);
  ASSERT_EQ(three->scene3->cards[0].plane.size(), 3u);
  EXPECT_EQ(three->scene3->cards[0].plane[1][12], 1);
  EXPECT_NE(three->scene3->hash, two->scene3->hash);
  EXPECT_NE(three->digest, two->digest);
}

TEST(ShapeChanges, ByItsLeavesOrByAFieldThatAShaderMakes) {
  const auto field = [](std::uint8_t of) {
    auto f = std::make_shared<MadeField>();
    f->hash.bytes[0] = of;
    FrameTexture t;
    t.field = std::move(f);
    return t;
  };
  Draw3 d;
  d.kind = Draw3::Kind::Kernel;
  EXPECT_FALSE(shape_changes(d));
  d.kernel.leaf_count = 1, d.kernel.params = {2, 2};
  EXPECT_FALSE(shape_changes(d));
  d.kernel.params[1] = 3;
  EXPECT_TRUE(shape_changes(d));
  d.kernel.leaf_count = 0, d.kernel.params.clear();  // a sea under a camera that stands still has no leaf that moves
  d.kernel.texture_count = 1, d.kernel.textures = {field(1), field(1)};
  EXPECT_FALSE(shape_changes(d));
  d.kernel.textures[1] = field(2);
  EXPECT_TRUE(shape_changes(d));
}

// The light of a frame at two moments, held still at its mean over eight steps: each colour weighs by how much of it there is, a
// sun that turns stands halfway, and a lamp that is out at both moments stands where it shines, seen from the frame's own origin.
TEST(StillLight, IsTheMeanOfEveryStep) {
  const auto turned = [](double a, float x) {
    const float c = float(std::cos(a)), s = float(std::sin(a));
    return Mat4{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, x, 0, 3, 1};
  };
  struct Of {
    Within<LampValue> sun, panel;
    Within<SkyValue> sky;
    Within<FillValue> fill;
    Vec3d origin;
    Within<LampValue> ball;
    Within<PictureValue> picture;
    Within<ir::SentValue> sent;
  };
  const auto frame = [&](const Of& of) {
    DescriptionBuilder b;
    b.view(View{}), b.origin(of.origin);
    Draw3 still;
    still.mesh.bytes[0] = 1, still.model = {Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
    b.draw3(still);
    b.lamp({.value = of.sun});
    b.lamp({.kind = schema::LightKind::Rectangle, .angular_size = 0, .width = 1, .height = 2, .value = of.panel});
    b.lamp({.value = {{{{0, 0, 1}, {}, {1, 1, 1}, 5}}, {}}});
    b.lamp({.kind = schema::LightKind::Ball, .angular_size = 0, .value = of.ball});
    b.sky(of.sky), b.fill(of.fill);
    SkyPicture picture;
    picture.image.bytes[0] = 7, picture.value = of.picture;
    b.sent({.places = {{0, 0, 0}, {1, 0, 0}}, .reaches = {1, 1}, .light = of.sent});
    b.sky(picture);
    return b.finish();
  };
  const auto ball = [](float x, float radius, float strength, float specular = 1) { return LampValue{{0, 0, 1}, {}, {1, 1, 1}, strength, {x, 0, 3}, radius, radius + 1, radius / 2, specular}; };
  const auto round = [](double a) {
    const float c = float(std::cos(a)), s = float(std::sin(a));
    return std::array<float, 9>{c, s, 0, -s, c, 0, 0, 0, 1};
  };
  const auto sent = [](float much) {
    ir::SentValue v;
    v.at[1][2][0] = much;
    return v;
  };
  const LampValue east{{1, 0, 0}, {}, {1, 0, 0}, 1}, north{{0, 1, 0}, {}, {0, 1, 0}, 3};
  // The sky flashes at the fourth of the eight steps alone, which neither moment sees.
  const auto two = frame({.sun = {{east, north}, {0, 1}},
                          .panel = {{{{}, turned(0, 2), {1, 1, 1}, 4}, {{}, turned(1, 4), {1, 1, 1}, 4}}, {0, 1}},
                          .sky = {{{{1, 0, 0}, {2, 0, 0}, {3, 0, 0}}}, {}},
                          .fill = {{{{1, 1, 1}, {0, 0, 1}, 1}, {{3, 3, 3}}}, {0, 1}},
                          .origin = {10, 0, 0},
                          .ball = {{ball(1, .25f, 10, 2), ball(3, .75f, 10, 0)}, {0, 1}},
                          .picture = {{{{1, 1, 1}, round(.2)}, {{3, 1, 1}, round(.6)}}, {0, 1}},
                          .sent = {{sent(2), sent(4)}, {0, 1}}});
  const auto every = frame({.sun = {{east, north}, {0, 0, 0, 0, 1, 1, 1, 1}},
                            .panel = {{{{}, turned(-.25, 1.5f), {1, 1, 1}, 4}, {{}, turned(1.25, 4.5f), {1, 1, 1}, 4}}, {0, 0, 0, 0, 1, 1, 1, 1}},
                            .sky = {{{{1, 0, 0}, {2, 0, 0}, {3, 0, 0}}, {{9, 0, 0}, {10, 0, 0}, {11, 0, 0}}}, {0, 0, 0, 1, 0, 0, 0, 0}},
                            .fill = {{{{1, 1, 1}, {0, 0, 1}, 1}, {{3, 3, 3}}}, {0, 0, 0, 0, 1, 1, 1, 1}},
                            .origin = {12, 0, 0},
                            .ball = {{ball(-1, .25f, 10, 2), ball(1, .75f, 30, 0)}, {0, 0, 0, 0, 1, 1, 1, 1}},
                            .picture = {{{{1, 1, 1}, round(.2)}, {{3, 1, 1}, round(.6)}, {{11, 1, 1}, round(.6)}}, {0, 0, 0, 1, 1, 1, 1, 2}},
                            .sent = {{sent(2), sent(4)}, {0, 0, 0, 0, 1, 1, 1, 1}}});
  const auto one = with_still_light(*two, *every);
  const Scene3& s = *one->scene3;
  EXPECT_EQ(light_steps(s), 1u);
  const LampValue& sun = s.lamps[0].value.at(0);
  const float half = float(std::sqrt(.5));
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(sun.direction[k], (Vec3{half, half, 0})[k], 1e-6);
  EXPECT_EQ(sun.strength, 2);
  EXPECT_EQ(sun.color, (Vec3{.25f, .75f, 0}));
  const LampValue& panel = s.lamps[1].value.at(0);
  for (std::size_t k = 0; k < 16; ++k) EXPECT_NEAR(panel.place[k], turned(.5, 3)[k], 1e-6) << k;
  EXPECT_TRUE(ir::square_panel(panel.place));
  EXPECT_EQ(panel.strength, 4);
  EXPECT_TRUE(ir::same_light(s.lamps[2].value.at(0), two->scene3->lamps[2].value.at(0)));
  const LampValue& bulb = s.lamps[3].value.at(0);
  EXPECT_EQ(bulb.at, (Vec3{2, 0, 3}));
  EXPECT_EQ(bulb.radius, .5f);
  EXPECT_EQ(bulb.angle, 1.5f);
  EXPECT_EQ(bulb.softness, .25f);
  EXPECT_EQ(bulb.strength, 20);
  ASSERT_TRUE(s.picture);
  EXPECT_EQ(s.picture->value.at(0).color, (Vec3{3.25f, 1, 1}));
  for (std::size_t k = 0; k < 9; ++k) EXPECT_NEAR(s.picture->value.at(0).turn[k], round(.4)[k], 1e-6) << k;
  EXPECT_EQ(s.sky.at(0).overhead, (Vec3{2, 0, 0}));
  EXPECT_EQ(s.sky.at(0).ground, (Vec3{4, 0, 0}));
  EXPECT_EQ(s.fill.at(0).color, (Vec3{2, 2, 2}));
  EXPECT_EQ(s.fill.at(0).mirrored, (Vec3{1.5f, 1.5f, 2})) << "of a step that says nothing of it, what the matte part gets";
  EXPECT_EQ(s.fill.at(0).apart, 1);
  EXPECT_EQ(s.sky.at(0).apart, 0);
  EXPECT_EQ(s.sent.light.at(0).at[1][2][0], 3);
  EXPECT_EQ(bulb.specular, .5f) << "by how much light each step is of";
  EXPECT_EQ(s.hash, scene3_hash(s));
  EXPECT_NE(one->digest, two->digest);
  EXPECT_EQ(with_still_light(*one, *one)->digest, one->digest) << "one that holds still is as it was";
}

TEST(Between, ALensMovesAsTheCameraDoes) {
  CameraStep a{.vertical_fov = .5f, .near = 1, .far = 100}, b = a;
  a.view_from_world = b.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  a.shift = {-.5f, 0}, b.shift = {.5f, 0};
  b.aperture = .25f, b.focus = 6;
  const CameraStep middle = EyeBetween({a, b}).lens(8);
  EXPECT_EQ(middle.shift, Vec2{});
  EXPECT_EQ(middle.aperture, .125f);
  EXPECT_EQ(middle.focus, 6) << "one without a lens has no focus";
}

// ---- Between more than two steps

using Places = std::vector<Along::Place>;
Along::Place standing(double x, double y = 0, double turn = 0, double size = 1) {
  const double c = std::cos(turn) * size, n = std::sin(turn) * size;
  return {c, n, 0, 0, -n, c, 0, 0, 0, 0, size, 0, x, y, 0, 1};
}
template <class F>
Places at_steps(const F& of) {
  Places out;
  for (int k = 0; k < 8; ++k) out.push_back(of(double(k)));
  return out;
}

TEST(Along, IsWhereTheStepsHaveItAndGoesOnTheirWayBetween) {
  // Once round a middle in a shutter, turning as fast, with a pace of its own.
  const auto place = [](double k) { return standing(100 * std::cos(.7 * k), 100 * std::sin(.7 * k), 1.1 * k, 1 + .1 * k); };
  const Along along(at_steps(place));
  for (int k = 0; k < 8; ++k)
    for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(along.at(k)[i], place(k)[i], 1e-9) << k << ' ' << i;
  for (double t = -.5; t <= 7.5; t += .125) {
    const auto is = along.at(t), want = place(t);
    // Straight from step to step it would be 6 off in the middle. Past the first and the last it goes on as it bends there.
    EXPECT_LT(std::hypot(is[12] - want[12], is[13] - want[13]), t < 0 || t > 7 ? 11 : t < 1 || t > 6 ? 2.5 : .8) << t;
    for (const std::size_t i : {0u, 1u, 4u, 5u, 10u}) EXPECT_NEAR(is[i], want[i], 1e-9) << t << ' ' << i;
  }
  // As a pose, whose place is as fine as the scene's.
  std::vector<Pose> poses;
  for (int k = 0; k < 8; ++k) {
    Pose p;
    p.turn = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    p.at = {1e7 + k * .001, 0, 0};
    poses.push_back(p);
  }
  EXPECT_NEAR(Along(poses).pose(3.25).at[0], 1e7 + .00325, 1e-8);
  EXPECT_EQ(Along(Places{standing(4)}).at(-.5), standing(4));
}

TEST(Along, WhatJumpsGoesNoWayBetween) {
  // Along a belt that begins again: two steps before its end, and at the shutter's ends.
  for (const double begins : {.4, 1.1, 5.3, 6.6}) {
    const auto place = [&](double k) { return standing(std::fmod(10 - begins + k, 10)); };
    const Along along(at_steps(place));
    for (int k = 0; k < 7; ++k) EXPECT_EQ(along.goes(k), !(k < begins && begins <= k + 1)) << begins << ' ' << k;
    const double at_end = begins < 1 ? -.5 : begins > 6 ? 7.5 : -1;  // where one step alone tells of its way, it stays there for half a step
    for (double t = -.5; t <= 7.5; t += .125) {
      const double x = along.at(t)[12];
      if (std::fabs(t - at_end) <= 1) {
        EXPECT_NEAR(std::fabs(std::remainder(x - place(t)[12], 10)), 0, .5 + 1e-9) << begins << ' ' << t;
        continue;
      }
      EXPECT_NEAR(std::remainder(x - place(t)[12], 10), 0, 1e-9) << begins << ' ' << t << ' ' << x;  // up to the middle it goes on past the end
      EXPECT_TRUE(x > -.5 - 1e-9 && x < 10.5) << begins << ' ' << t << ' ' << x;
    }
  }
  // What stops as the shutter opens, or sets out as it closes, comes and goes all the same.
  const Along stops(at_steps([](double k) { return standing(k == 0 ? -5 : 0); }));
  EXPECT_NEAR(stops.at(.5)[12], -1.875, 1e-9);
  const Along leaves(at_steps([](double k) { return standing(k == 7 ? 5 : 0); }));
  EXPECT_TRUE(leaves.goes(6));
  // Held, and at the next step elsewhere and held again: nothing goes there in a thousandth of a second.
  const Along pops(at_steps([](double k) { return standing(k < 4 ? 1 : 2); }));
  EXPECT_FALSE(pops.goes(3));
  EXPECT_EQ(pops.at(3.4), standing(1));
  EXPECT_EQ(pops.at(3.6), standing(2));
}

TEST(Along, WhatHasNoSizeIsNotThere) {
  const Along comes(at_steps([](double k) { return standing(3 * k, 0, 0, k < 3 ? 0 : 1); }));
  EXPECT_EQ(comes.at(2.4), standing(6, 0, 0, 0));
  const auto first = comes.at(2.6);  // on its way already, and as large as it is
  EXPECT_NEAR(first[12], 7.8, 1e-9);
  EXPECT_NEAR(first[0], 1, 1e-9);
}

TEST(Along, ACameraGoesLikewise) {
  std::vector<CameraStep> steps(8);
  for (std::size_t k = 0; k < 8; ++k) {
    const float a = .1f * float(k), c = std::cos(a), n = std::sin(a);
    steps[k].view_from_world = {c, 0, n, 0, 0, 1, 0, 0, -n, 0, c, 0, float(k), 2, -5, 1};
    steps[k].vertical_fov = .5f + .01f * float(k), steps[k].near = .1f, steps[k].far = 100;
  }
  const EyeAlong eye(steps);
  for (std::size_t k = 0; k < 8; ++k) {
    const CameraStep is = eye.at(double(k));
    for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(is.view_from_world[i], steps[k].view_from_world[i], 2e-6) << k << ' ' << i;
    EXPECT_NEAR(is.vertical_fov, steps[k].vertical_fov, 1e-6);
  }
  const CameraStep half = eye.at(3.5);
  EXPECT_NEAR(half.view_from_world[0], std::cos(.35), 1e-6);
  EXPECT_NEAR(half.view_from_world[12], 3.5, 2e-2);  // it is the camera that goes evenly, in the world
  EXPECT_NEAR(half.vertical_fov, .535, 1e-6);
  EXPECT_EQ(EyeAlong({steps[2]}).at(4).view_from_world, steps[2].view_from_world);
}

}  // namespace
}  // namespace palladion::scene
