// A sky that is a picture (package.fbs Light.picture, description.h SkyPicture): what a frame says of it.
#include <gtest/gtest.h>

#include <cmath>

#include "corpus.h"
#include "scene_build.h"

namespace palladion::scene::test {
namespace {

using K = S::LightKind;
using P = S::PropertyId;

struct Harbour : eval::test::Package {
  std::uint32_t sky;
  std::int64_t frames_of = 5;
  explicit Harbour(bool seen = true) {
    camera();
    mesh(0);
    sky = light(0, K::Environment);
    auto& l = *pkg->composition->nodes[sky]->kind.AsLight();
    l.picture = std::make_unique<S::ResourceRef>(ref(eval::test::half_data(4, 2, std::vector<std::uint16_t>(24, 0x3C00))));
    l.unseen = !seen;
    l.caps = {S::SkyCap({0, 3, 4}, .05, 2)};
    base(sky, P::LightColor, constant({1, .5, .25}));
    // A quarter turn about the vertical, and out.
    const auto all = frames(frames_of);
    tween(sky, P::Rotation, all, constant({0, 0, 0, 1}), constant({0, 0, std::sqrt(.5), std::sqrt(.5)}));
    tween(sky, P::Illuminance, all, constant({2}), constant({0}));
    t().root = all;
  }
};

struct Opened {
  std::shared_ptr<const OpenedScene> scene;
  std::shared_ptr<const FrameDescription> at(std::int64_t frame, std::uint32_t steps = 1) const {
    Worker w(scene);
    ir::Diagnostics d;
    auto out = w.describe(frame, {steps}, d);
    EXPECT_TRUE(out) << messages(d);
    return out;
  }
};
Opened open(Harbour& h) {
  const auto b = eval::test::build(h, {}, true);
  EXPECT_TRUE(b);
  ir::Diagnostics d;
  Opened o{b ? OpenedScene::open(b->file, d, {}) : nullptr};
  EXPECT_TRUE(o.scene) << messages(d);
  return o;
}

TEST(SceneSkyPicture, AFrameHoldsItsImageItsCapsAndItsTurnByStep) {
  Harbour h;
  const auto o = open(h);
  ASSERT_TRUE(o.scene);
  const auto d = o.at(0);
  ASSERT_TRUE(d && d->scene3 && d->scene3->picture);
  const SkyPicture& p = *d->scene3->picture;
  EXPECT_TRUE(p.seen);
  ASSERT_EQ(p.caps.size(), 1u);
  EXPECT_EQ(p.caps[0], (SkyPicture::Cap{{0, .6f, .8f}, .05f, 2}));
  ASSERT_EQ(p.value.values.size(), 1u);
  EXPECT_EQ(p.value.at(0).color, (Vec3{2, 1, .5}));
  EXPECT_EQ(p.value.at(0).turn, (std::array<float, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1}));
  EXPECT_TRUE(d->scene3->sky.dark() && d->scene3->fill.dark());  // the picture's light is worked out where it is read
  EXPECT_TRUE(lit(*d->scene3));

  const auto blurred = o.at(1, 4);
  EXPECT_EQ(blurred->scene3->picture->value.values.size(), 4u);
  const auto later = o.at(3);
  const auto& turn = later->scene3->picture->value.at(0).turn;
  EXPECT_GT(turn[1], 0);  // its +X has gone towards +Y
  EXPECT_NEAR(turn[0] * turn[0] + turn[1] * turn[1], 1, 1e-6);
  EXPECT_NE(later->digest, d->digest);
}

TEST(SceneSkyPicture, OneThatGivesNoLightIsStillBehindTheScene) {
  for (const bool seen : {true, false}) {
    Harbour h(seen);
    h.base(h.sky, P::LightColor, constant({0, 0, 0}));
    const auto o = open(h);
    ASSERT_TRUE(o.scene);
    EXPECT_EQ(o.at(0)->scene3->picture.has_value(), seen);
  }
}

}  // namespace
}  // namespace palladion::scene::test
