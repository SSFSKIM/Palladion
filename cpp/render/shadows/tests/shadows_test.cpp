// What a frame's shadows are made from, without a device: which lamps cast, their records, the points, and the nodes.
#include <algorithm>
#include <set>

#include "scenes.h"

namespace palladion::render::shadows::test {
namespace {

TEST(Shadows, OnlyAFrameWithALampAndASurfaceThatCastHasAny) {
  const Box thing{{0, 0, 1}, {.1f, .1f, .1f}};
  auto quiet = thing;
  quiet.casts = false;
  auto still = sun({0, 0, 1}, .01f), dark = still;
  still.casts_shadows = false;
  dark.value.values = {{}};
  EXPECT_TRUE(casts(*above({box(thing)}, {sun({0, 0, 1}, .01f)})));
  EXPECT_FALSE(casts(*above({box(quiet)}, {sun({0, 0, 1}, .01f)})));
  EXPECT_FALSE(casts(*above({box(thing)}, {still})));
  EXPECT_FALSE(casts(*above({box(thing)}, {dark})));
  EXPECT_FALSE(casts(*above({box(thing)}, {})));
  auto ink = box(thing);
  ink.domain = schema::RadiometricDomain::DisplayReferred;
  EXPECT_FALSE(casts(*above({ink}, {sun({0, 0, 1}, .01f)})));

  const auto d = above({box(thing)}, {still, sun({0, 0, 1}, .01f), panel(2, 1, 1), still, panel(3, 1, 1), sun({1, 0, 1}, .01f)});
  EXPECT_EQ(casting_lamps(*d->scene3), (std::vector<U>{1, 2, 4, 5}));
  EXPECT_EQ(view3d::shares_where(*d->scene3), 0x430210u);
}

TEST(Shadows, ALampsRecordIsWhereItsLightComesFrom) {
  const CastLamp s = cast_lamp(sun({3, 0, 4}, .02f), 0);
  EXPECT_EQ(s.kind, 0u);
  EXPECT_FLOAT_EQ(s.away[0], -.6f);
  EXPECT_FLOAT_EQ(s.away[2], -.8f);
  EXPECT_FLOAT_EQ(s.half_u, std::tan(.01f));
  EXPECT_GT(cast_lamp(sun({0, 0, 1}, 0), 0).half_u, 0);  // an edge without a width is one that nobody looks for
  auto l = panel(2, 1, .5f);
  l.value.values[0].place = {0, 3, 0, 0, -1, 0, 0, 0, 0, 0, 2, 0, 5, 6, 7, 1};
  const CastLamp p = cast_lamp(l, 0);
  EXPECT_EQ(p.kind, 1u);
  EXPECT_FLOAT_EQ(p.half_u, 1.5f);
  EXPECT_FLOAT_EQ(p.half_v, .25f);
  EXPECT_FLOAT_EQ(p.u[1], 1);
  EXPECT_FLOAT_EQ(p.v[0], -1);
  EXPECT_FLOAT_EQ(p.away[2], -1);
  EXPECT_FLOAT_EQ(p.at[1], 6);
  l.two_sided = true;
  EXPECT_EQ(cast_lamp(l, 0).kind, 2u);
}

// However its points are shared, a pixel's block has the lamp, the pixel and the shutter covered evenly.
TEST(Shadows, ThePointsOfABlockCoverTheLamp) {
  for (const U shared : {2u, 4u}) {
    Frame f{};
    put_points(shared, f);
    for (U block = 0; block < 4; ++block) {
      const U each = 16 * shared;
      double middle[5]{};
      std::set<U> moments;
      for (U k = block * each; k < (block + 1) * each; ++k) {
        const CastPoint &p = f.point[1][k], &s = f.point[0][k];
        for (const float v : {p.lamp[0], p.lamp[1], 2 * p.pixel[0], 2 * p.pixel[1]}) EXPECT_LE(std::abs(v), 1.f);
        EXPECT_LE(s.lamp[0] * s.lamp[0] + s.lamp[1] * s.lamp[1], 1.0001f);
        EXPECT_TRUE(p.moment >= 0 && p.moment < 1);
        const double v[5] = {p.lamp[0], p.lamp[1], p.pixel[0], p.pixel[1], p.moment - .5};
        for (int i = 0; i < 5; ++i) middle[i] += v[i] / each;
        moments.insert(U(p.moment * 8));
      }
      for (const double m : middle) EXPECT_LT(std::abs(m), .03);
      EXPECT_EQ(moments.size(), 8u);
    }
  }
}

TEST(Shadows, WhatAPresetMayAskFor) {
  EXPECT_EQ(refusal({}), "");
  EXPECT_NE(refusal({3, 16}), "");
  EXPECT_NE(refusal({4, 0}), "");
  EXPECT_NE(refusal({4, 65}), "");
}

}  // namespace
}  // namespace palladion::render::shadows::test
