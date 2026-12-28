// Which moments of its scene a frame's clouds are read from (src/walked.h): the same whoever describes the frame and whichever
// frames were asked for before, near where a camera comes near, and none where nothing changes or a cloud is another one.
#include <algorithm>
#include <cmath>
#include <map>

#include "corpus.h"
#include "palladion/scene/compose.h"
#include "table_build.h"
#include "walked.h"

namespace palladion::scene::test {
namespace {

using eval::test::Rows;

/// Two clouds of ten metres, one beside the other, before a camera that looks along y from (0, 0, 0): they lie `far` ahead of it.
struct Sky : Rows {
  Spans span{*this, {}};
  std::uint32_t eye, table;
  std::array<std::uint32_t, 2> clouds{};
  explicit Sky(double far = 1000) {
    eye = camera();
    base(eye, P::Rotation, constant({std::sqrt(.5), 0, 0, std::sqrt(.5)}));
    table = this->Rows::table(4);
    std::vector<float> place, radius;
    for (int k = 0; k < 4; ++k) place.insert(place.end(), {3.f * float(k) - 5, 0, 1}), radius.push_back(3);
    constants(table, "place", S::ColumnKind::Place, 3, place), constants(table, "radius", S::ColumnKind::Number, 1, radius);
    for (int k = 0; k < 2; ++k) clouds[std::size_t(k)] = cloud(40. * k - 20, far, 0);
  }
  std::uint32_t cloud(double x, double y, double z) {
    const auto i = density(S::DensityKind::Cloud, true);
    S::CloudOfT c;
    c.table = table, c.heads_wide = 2, c.edge = .1, c.thick = 4, c.base = true, c.place = 0, c.radius = 1;
    pkg->composition->nodes[i]->kind.AsDensity()->cloud = std::make_unique<S::CloudOfT>(c);
    base(i, P::Translation, constant({x, y, z}));
    return i;
  }
  struct Opened {
    std::unique_ptr<Built> built;
    std::shared_ptr<const OpenedScene> scene;
  };
  Opened open(std::int64_t frames) {
    span.finish(frames);
    Opened out;
    out.built = build(*this);
    ir::Diagnostics d;
    if (out.built) out.scene = OpenedScene::open(out.built->file, d);
    EXPECT_TRUE(out.scene) << messages(d);
    return out;
  }
};
std::shared_ptr<const FrameDescription> described(const std::shared_ptr<const OpenedScene>& o, std::int64_t frame, eval::Shutter shutter = {}) {
  ir::Diagnostics d;
  Worker w(o);
  auto out = w.describe(frame, shutter, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

TEST(SceneWalked, AFrameTakesTheTwoMomentsAboutIt) {
  Sky s;
  s.tween(s.eye, P::Translation, s.span(0, 40), constant({0, 0, 0}), constant({40, 0, 0}));  // a metre a frame, a thousand from them
  const auto a = s.open(60);
  ASSERT_TRUE(a.scene);
  expect_same("a camera that goes by clouds", *a.built);
  std::map<ir::Hash, int> moments;
  for (std::int64_t f = 0; f < 40; ++f) {
    const auto d = described(a.scene, f);
    ASSERT_TRUE(d->walked) << f;
    const auto& w = *d->walked;
    for (const auto& k : w.at) {
      ++moments[k->digest];
      EXPECT_EQ(k->scene3->densities.size(), 2u);
    }
    ASSERT_EQ(w.on.size(), 1u);
    if (f == 0) {
      EXPECT_EQ(w.at.size(), 1u) << "none is before the first";
      continue;
    }
    ASSERT_EQ(w.at.size(), 2u) << f;
    // The middles of the frames 0, 16, 32: where the camera was then tells which they are.
    const auto x = [](const FrameDescription& of) { return -double(of.view->steps[0].view_from_world[12]) + of.scene3->origin[0]; };
    const std::int64_t before = (f - 1) / 16 * 16;
    EXPECT_NEAR(x(*w.at[0]), std::min(before + .5, 40.), 1e-3) << f;
    EXPECT_NEAR(x(*w.at[1]), std::min(before + 16.5, 40.), 1e-3) << f;
    EXPECT_NEAR(w.on[0], (double(f) - double(before) - .5) / 16, 1e-6) << f;
  }
  EXPECT_EQ(moments.size(), 4u) << "of 40 frames";
  EXPECT_FALSE(described(a.scene, 50)->walked) << "nothing moves: its own walk is every frame's";
  const auto plain = without_walked(described(a.scene, 13));
  EXPECT_FALSE(plain->walked);
  EXPECT_NE(plain->digest, described(a.scene, 13)->digest);
}

TEST(SceneWalked, AShutterHasATimeForEachStep) {
  Sky s;
  s.tween(s.clouds[0], P::Translation, s.span(0, 32), constant({-20, 1000, 0}), constant({-10, 1000, 0}));
  s.tween(s.clouds[1], P::Translation, s.span(0, 32), constant({20, 1000, 0}), constant({30, 1000, 0}));
  const auto a = s.open(32);
  ASSERT_TRUE(a.scene);
  expect_same("a sky that drifts", *a.built);
  const auto d = described(a.scene, 12, {4, 180});
  ASSERT_TRUE(d->walked);
  ASSERT_EQ(d->walked->on.size(), 4u);
  for (std::size_t k = 0; k < 4; ++k) EXPECT_NEAR(d->walked->on[k], (12 + (k + .5) / 8 - .5) / 16, 1e-5);
}

TEST(SceneWalked, NearerMomentsWhereTheCameraIsNear) {
  const auto apart = [](double metres_a_frame) {
    Sky s(100);
    s.tween(s.eye, P::Translation, s.span(0, 64), constant({0, 0, 0}), constant({64 * metres_a_frame, 0, 0}));
    const auto a = s.open(64);
    const auto d = a.scene ? described(a.scene, 5) : nullptr;
    if (!d || !d->walked || d->walked->at.size() != 2) return 0.;
    const auto x = [](const FrameDescription& of) { return -double(of.view->steps[0].view_from_world[12]) + of.scene3->origin[0]; };
    return std::round((x(*d->walked->at[1]) - x(*d->walked->at[0])) / metres_a_frame);
  };
  EXPECT_EQ(apart(.1), 16);
  EXPECT_EQ(apart(1.2), 8);
  EXPECT_EQ(apart(2.4), 4);
  EXPECT_EQ(apart(4), 2);
  EXPECT_EQ(apart(9), 0) << "it is walked through as it is";
}

TEST(SceneWalked, WhatIsOutOfSightIsNotNear) {
  const auto apart = [](double x, double y, double z) {
    Sky s;
    s.cloud(x, y, z);
    s.tween(s.eye, P::Translation, s.span(0, 40), constant({0, 0, 0}), constant({20, 0, 0}));  // half a metre a frame
    const auto a = s.open(40);
    const auto d = a.scene ? described(a.scene, 5) : nullptr;
    if (!d || !d->walked || d->walked->at.size() != 2) return 0.;
    const auto at = [](const FrameDescription& of) { return -double(of.view->steps[0].view_from_world[12]) + of.scene3->origin[0]; };
    return std::round((at(*d->walked->at[1]) - at(*d->walked->at[0])) / .5);
  };
  EXPECT_EQ(apart(0, 0, 25), 16) << "overhead";
  EXPECT_EQ(apart(0, -40, 0), 16) << "behind";
  EXPECT_EQ(apart(0, 25, 0), 4) << "before the camera";
}

TEST(SceneWalked, CloudsThatPartAreWalkedThroughAsTheyAre) {
  Sky s;
  s.tween(s.clouds[0], P::Translation, s.span(0, 32), constant({-20, 1000, 0}), constant({30, 1000, 0}));
  const auto a = s.open(32);
  ASSERT_TRUE(a.scene);
  EXPECT_FALSE(described(a.scene, 12)->walked);
}

TEST(SceneWalked, NothingIsReadAcrossAJump) {
  Sky s;
  s.tween(s.eye, P::Translation, s.span(0, 12), constant({0, 0, 0}), constant({6, 0, 0}));
  s.tween(s.eye, P::Translation, s.span(12, 12), constant({900, 0, 0}), constant({906, 0, 0}));
  const auto a = s.open(24);
  ASSERT_TRUE(a.scene);
  expect_same("a camera that jumps", *a.built);
  for (const std::int64_t f : {10, 11, 12, 13}) {
    const auto d = described(a.scene, f);
    if (!d->walked) continue;
    for (const auto& k : d->walked->at) {
      const auto x = [](const FrameDescription& of) { return -double(of.view->steps[0].view_from_world[12]) + of.scene3->origin[0]; };
      EXPECT_LT(std::fabs(x(*k) - x(*d)), 10) << f;
    }
  }
}

TEST(SceneWalked, AFlashBetweenTwoMomentsIsTheFramesOwn) {
  Sky s;
  const auto sun = s.light(0, S::LightKind::Directional);
  s.tween(s.eye, P::Translation, s.span(0, 32), constant({0, 0, 0}), constant({3.2, 0, 0}));
  s.tween(sun, P::Illuminance, s.span(10, 1), constant({1000}), constant({50000}));
  s.tween(sun, P::Illuminance, s.span(11, 1), constant({50000}), constant({1000}));
  const auto a = s.open(32);
  ASSERT_TRUE(a.scene);
  EXPECT_FALSE(described(a.scene, 11)->walked);
  EXPECT_TRUE(described(a.scene, 20)->walked);
}

}  // namespace
}  // namespace palladion::scene::test
