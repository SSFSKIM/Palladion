// A sky that is a picture (package.fbs Light.picture, description.h SkyPicture): what a frame says of it.
#include <gtest/gtest.h>

#include <cmath>

#include "corpus.h"
#include "palladion/ir/light_colour.h"
#include "scene_build.h"

namespace palladion::scene::test {
namespace {

using K = S::LightKind;
using P = S::PropertyId;

struct Harbour : eval::test::Package {
  std::uint32_t sky;
  std::int64_t frames_of = 5;
  explicit Harbour(bool seen = true, std::vector<double> color = {1, .5, .25}, bool with_camera = true, bool with_mesh = true) {
    if (with_camera) camera();
    if (with_mesh) mesh(0);
    sky = light(0, K::Environment);
    auto& l = *pkg->composition->nodes[sky]->kind.AsLight();
    l.picture = std::make_unique<S::ResourceRef>(ref(eval::test::half_data(4, 2, std::vector<std::uint16_t>(24, 0x3C00))));
    l.unseen = !seen;
    l.caps = {S::SkyCap({0, 3, 4}, .05, 2)};
    base(sky, P::LightColor, constant(std::move(color)));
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
  const auto b = eval::test::build(h);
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
  // It is 1 all round, so what it lights with is as even, and what surfaces send on is part of it: light, where the picture
  // and its colour are as they were stated.
  const Vec3 light = ir::to_light(p.value.at(0).color);
  const auto& all = d->scene3->sky.at(0);
  const auto& sent = d->scene3->fill.at(0).color;
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(all.overhead[k] + sent[k], light[k], 1e-5);
    EXPECT_NEAR(all.horizon[k], all.overhead[k], 1e-5);
    EXPECT_NEAR(all.ground[k], all.overhead[k], 1e-5);
  }
  EXPECT_TRUE(lit(*d->scene3));

  const auto blurred = o.at(1, 4);
  EXPECT_EQ(blurred->scene3->picture->value.values.size(), 4u);
  const auto later = o.at(3);
  const auto& turn = later->scene3->picture->value.at(0).turn;
  EXPECT_GT(turn[1], 0);  // its +X has gone towards +Y
  EXPECT_NEAR(turn[0] * turn[0] + turn[1] * turn[1], 1, 1e-6);
  EXPECT_NE(later->digest, d->digest);
}

TEST(SceneSkyPicture, TheCameraSeesItOnABoxThatGoesWithIt) {
  Harbour h;
  const auto o = open(h);
  ASSERT_TRUE(o.scene);
  const auto d = o.at(1, 2);
  const Scene3& s = *d->scene3;
  ASSERT_EQ(s.draw_count, 2u);
  const Draw3& sky = s.draw(1);  // behind the mesh, and after it
  ASSERT_TRUE(shows_sky(sky));
  EXPECT_FALSE(shows_sky(s.draw(0)));
  EXPECT_TRUE(s.runs.back().run->lit && !s.runs.back().run->display && s.runs.back().run->images);
  ASSERT_EQ(sky.model.size(), 2u);  // it turns meanwhile
  ASSERT_EQ(sky.maps.size(), 1u);
  EXPECT_EQ(sky.maps[0].image, s.picture->image);
  EXPECT_EQ(sky.material.emission, s.picture->value.at(0).color);
  for (std::size_t k = 0; k < 2; ++k) {
    for (std::size_t a = 0; a < 3; ++a) EXPECT_EQ(sky.model[k].at[a], s.origin[a] - d->view->steps[0].view_from_world[12 + a]) << "where the camera is, which isn't turned";
    const auto& turn = s.picture->value.at(k).turn;
    const float reach = d->view->steps[0].far / 2;
    for (std::size_t c = 0; c < 3; ++c)
      for (std::size_t r = 0; r < 3; ++r) EXPECT_FLOAT_EQ(sky.model[k].turn[4 * c + r], turn[3 * c + r] * reach);
  }
  Harbour unseen(false);
  const auto u = open(unseen);
  ASSERT_TRUE(u.scene);
  EXPECT_EQ(u.at(1)->scene3->draw_count, 1u);
}

bool draws_3d(Harbour& h) {
  const auto b = eval::test::build(h);
  ir::Diagnostics d;
  if (!b) return false;
  const auto e = eval::SceneEvaluator::create(*b->container, d);
  return e && e->draws_3d();
}

TEST(SceneSkyPicture, ASceneOfNothingElseIsDrawnIn3D) {
  Harbour h(true, {1, 1, 1}, true, false);
  const auto o = open(h);
  ASSERT_TRUE(o.scene);
  EXPECT_TRUE(draws_3d(h));  // so that a frame is described at each step of its shutter
  const auto d = o.at(1, 4);
  ASSERT_EQ(d->scene3->draw_count, 1u);
  EXPECT_EQ(d->scene3->draw(0).model.size(), 4u);
  Harbour unseen(false, {1, 1, 1}, false, false);
  const auto u = open(unseen);
  ASSERT_TRUE(u.scene);
  EXPECT_FALSE(draws_3d(unseen));

  Harbour none(true, {1, 1, 1}, false, false);
  const auto b = eval::test::build(none);
  ir::Diagnostics said;
  EXPECT_FALSE(b && OpenedScene::open(b->file, said, {}));
}

TEST(SceneSkyPicture, OneThatGivesNoLightIsStillBehindTheScene) {
  for (const bool seen : {true, false}) {
    Harbour h(seen, {0, 0, 0});
    const auto o = open(h);
    ASSERT_TRUE(o.scene);
    EXPECT_EQ(o.at(0)->scene3->picture.has_value(), seen);
  }
}

}  // namespace
}  // namespace palladion::scene::test
