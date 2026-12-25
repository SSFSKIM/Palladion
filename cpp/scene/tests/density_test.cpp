// What a frame says of the light and the mist in its air (package.fbs Density), from a package to its description: each
// kind's amount and shape, where it stands at each step, and what is not there at all. Every mode of verify agrees on them.
#include <cmath>

#include "corpus.h"

namespace palladion::scene::test {
namespace {

using Kind = S::DensityKind;

std::shared_ptr<const FrameDescription> described(Worker& w, std::int64_t frame, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  auto out = w.describe(frame, {steps}, d);
  EXPECT_TRUE(out) << "frame " << frame << ": " << messages(d);
  return out;
}

struct Air {
  std::unique_ptr<Built> built;
  std::shared_ptr<const OpenedScene> scene;
};
Air air(Package& s, Spans& span, std::int64_t frames) {
  span.finish(frames);
  Air out;
  out.built = build(s);
  ir::Diagnostics d;
  if (out.built) out.scene = OpenedScene::open(out.built->file, d);
  EXPECT_TRUE(out.scene) << messages(d);
  return out;
}

TEST(SceneDensity, EachStatesHowMuchThereIsOfIt) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto halo = s.density(Kind::Halo);
  s.pkg->composition->nodes[halo]->kind.AsDensity()->core = 0.25;
  s.base(halo, P::Translation, constant({1, 2, 3}));
  s.base(halo, P::Scale, constant({2, 2, 2}));
  s.base(halo, P::LightColor, constant({4, 2, 1}));
  s.base(halo, P::Strength, constant({3}));
  s.base(halo, P::Opacity, constant({0.5}));
  const auto puff = s.density(Kind::Ball, true);
  s.pkg->composition->nodes[puff]->domain = S::RadiometricDomain::DisplayReferred;
  s.base(puff, P::Opacity, constant({0.75}));
  s.base(puff, P::Strength, constant({2}));
  const auto haze = s.density(Kind::Haze, true);
  s.pkg->composition->nodes[haze]->kind.AsDensity()->height = 1.5;
  s.base(haze, P::Strength, constant({0.04}));
  s.base(haze, P::Opacity, constant({0.5}));
  s.base(s.density(Kind::Ball), P::LightColor, constant({0, 0, 0}));  // adds nothing: not there
  s.base(s.density(Kind::Halo), P::Strength, constant({0}));
  s.base(s.density(Kind::Haze, true), P::Visible, constant({0}));
  const Air a = air(s, span, 4);
  ASSERT_TRUE(a.scene);
  expect_same("still air", *a.built);
  Worker w(a.scene);
  const auto d = described(w, 1, 4);
  const auto& got = d->scene3->densities;
  ASSERT_EQ(got.size(), 3u);
  EXPECT_EQ(got[0].kind, Density::Kind::Halo);
  EXPECT_FALSE(got[0].covers);
  EXPECT_EQ(got[0].domain, S::RadiometricDomain::SceneReferred);
  EXPECT_EQ(got[0].color, (Vec3{4, 2, 1}));
  EXPECT_FLOAT_EQ(got[0].amount, 1.5f);
  EXPECT_FLOAT_EQ(got[0].shape[0], 0.25f);
  ASSERT_EQ(got[0].pose.size(), 1u) << "what stands still is said once";
  EXPECT_EQ(got[1].domain, S::RadiometricDomain::DisplayReferred);
  EXPECT_TRUE(got[1].covers);
  EXPECT_FLOAT_EQ(got[1].amount, float(2 * std::log(4))) << "twice as thick as what hides three quarters";
  EXPECT_EQ(got[2].kind, Density::Kind::Haze);
  EXPECT_FLOAT_EQ(got[2].amount, 0.02f);
  EXPECT_FLOAT_EQ(got[2].shape[0], 1.5f);
  EXPECT_EQ(d->scene3->draw_count, 0u);
  EXPECT_NE(d->scene3->hash, Hash{});
}

TEST(SceneDensity, ItMovesFadesAndIsNamedByItsFrame) {
  // It flies through the first eight frames, and fades out over the last four.
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  s.mesh(0);
  const auto halo = s.density(Kind::Halo);
  s.tween(halo, P::Translation, span(0, 8), constant({0, 0, 0}), constant({8, 0, 0}));
  s.tween(halo, P::Opacity, span(12, 4), constant({1}), constant({0}));
  const Air a = air(s, span, 18);
  ASSERT_TRUE(a.scene);
  expect_same("moving air", *a.built);
  Worker w(a.scene);
  const auto moving = described(w, 2, 4);
  ASSERT_EQ(moving->scene3->densities.size(), 1u);
  const auto& pose = moving->scene3->densities[0].pose;
  ASSERT_EQ(pose.size(), 4u);
  for (std::size_t k = 1; k < pose.size(); ++k) EXPECT_GT(pose[k].at[0], pose[k - 1].at[0]);
  EXPECT_EQ(described(w, 9, 4)->digest, described(w, 10, 4)->digest) << "nothing moves";
  EXPECT_NE(described(w, 10)->digest, described(w, 13)->digest);
  EXPECT_LT(described(w, 14)->scene3->densities[0].amount, described(w, 13)->scene3->densities[0].amount);
  EXPECT_TRUE(described(w, 17)->scene3->densities.empty());
}

// A lamp that is seen smaller than six 1080ths of the picture's height hands its light to a soft ball as it shrinks to four, so
// that it holds still as it moves; what comes to the eye is the same.
TEST(SceneDensity, ASmallSolidThatShinesHandsItsLightToABall) {
  for (const bool spreads : {true, false}) {
  SCOPED_TRACE(spreads);
  Package s;
  Spans span{s, {}};
  const auto eye = s.camera();
  const double fov = 0.4;
  s.base(eye, P::VerticalFov, constant({fov}));
  const auto lamp = s.mesh(0);
  s.base(lamp, P::Emission, constant({500, 400, 300}));
  const auto page = s.mesh(0);
  s.base(page, P::Emission, constant({.5, .5, .5}));
  s.base(page, P::Translation, constant({5, 0, 0}));
  s.tween(eye, P::Translation, span(0, 40), constant({0, 0, 100}), constant({0, 0, 1000}));
  s.base(s.picture_finish(), spreads ? P::Halation : P::Contrast, constant({.15}));
  const Air a = air(s, span, 40);
  ASSERT_TRUE(a.scene);
  Worker w(a.scene);
  double before = -1;
  int seen = 0;
  for (std::int64_t f = 0; f < 40; ++f) {
    const auto d = described(w, f);
    float kept = 0;
    for (const auto& r : d->scene3->runs)
      for (const Draw3& x : r.run->draws) kept = std::max(kept, x.material.emission[0]);
    double share = 0;
    if (!d->scene3->densities.empty()) {
      ASSERT_EQ(d->scene3->densities.size(), 1u);
      const Density& ball = d->scene3->densities[0];
      EXPECT_EQ(ball.kind, Density::Kind::Ball);
      EXPECT_EQ(ball.color[0], 500);
      share = 1 - std::max(double(kept), .5) / 500, ++seen;
    }
    EXPECT_GE(share, before - 1e-6) << f;
    before = share;
  }
  if (!spreads) {
    EXPECT_EQ(seen, 0);
    continue;
  }
  EXPECT_GT(before, .99);
  EXPECT_GT(seen, 5);
  EXPECT_LT(seen, 38);
  }
}

}  // namespace
}  // namespace palladion::scene::test
