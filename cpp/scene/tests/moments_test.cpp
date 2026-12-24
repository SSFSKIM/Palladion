// An overlay described at two moments, at as many as its motion asks for (moments.h).
#include <gtest/gtest.h>

#include <cmath>

#include "palladion/scene/moments.h"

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

TEST(SceneMoments, AFadeStaysVisibleAndWithinItsRange) {
  const auto in = moments(*two({square(0, 0.02f)}, {square(0, 0.9f)}));
  ASSERT_EQ(in.size(), 8u);
  EXPECT_GT(in[0]->draws[0]->opacity, 0);
  EXPECT_EQ(in[7]->draws[0]->opacity, 1);
  EXPECT_EQ(moments(*two({square(0, 0.5f)}, {square(0, 0.51f)})).size(), 1u);
}

TEST(Between, TurnsAndGrowsAboutAnOriginThatGoesStraight) {
  const auto place = [](double t) {
    const double a = 4.7 * t, size = std::exp(.4 * t), c = std::cos(a) * size, n = std::sin(a) * size;
    return Between::Place{c, n, 0, 0, -n * .3, c * .3, 0, 0, 0, 0, size, 0, 3 * t, 1 - t, .5 * t, 1};
  };
  const Between between(place(.25), place(.75));
  for (int k = 0; k <= 16; ++k)
    for (std::size_t i = 0; i < 16; ++i) EXPECT_NEAR(between.at(k)[i], place(k / 16.)[i], 1e-9) << k << ' ' << i;
  const Between coarse(place(.25), place(.75), 4);
  for (int k = 0; k <= 16; k += 4) EXPECT_EQ(coarse.at(k), between.at(k));
}

TEST(Between, WhatHasNoRootGoesStraight) {
  const auto facing = [](double x) { return Between::Place{x, 0, 0, 0, 0, x, 0, 0, 0, 0, 1, 0, 2, 0, 0, 1}; };
  for (const Between& b : {Between(facing(1), facing(-1)), Between(facing(0), facing(1))}) {
    EXPECT_NEAR(b.at(8)[12], 2, 1e-12);
    for (int k = 0; k <= 16; ++k)
      for (const double v : b.at(k)) EXPECT_TRUE(std::isfinite(v));
  }
  EXPECT_NEAR(Between(facing(0), facing(1)).at(8)[0], .5, 1e-12);
}

}  // namespace
}  // namespace palladion::scene
