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

// A cloud that grows is another shape at each moment of its life, in a box that stays; full grown it is the cloud its words name.
TEST(SceneDensity, ACloudGrowsAndIsGone) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto cloud = [&](S::CloudKind kind, double opacity) {
    const auto i = s.density(Kind::Cloud, true);
    S::CloudWordsT w;
    w.kind = kind, w.seed = 5;
    s.pkg->composition->nodes[i]->kind.AsDensity()->cloud = std::make_unique<S::CloudWordsT>(w);
    s.base(i, P::Opacity, constant({opacity}));
    return i;
  };
  s.tween(cloud(S::CloudKind::Congestus, 1), P::Age, span(0, 16), constant({0}), constant({2}));
  cloud(S::CloudKind::Congestus, .5), cloud(S::CloudKind::Congestus, .25);
  const Air a = air(s, span, 18);
  ASSERT_TRUE(a.scene);
  expect_same("a cloud that grows", *a.built);
  Worker w(a.scene);
  const auto at = [&](std::int64_t frame) { return described(w, frame)->scene3->densities; };
  EXPECT_EQ(at(0).size(), 2u) << "nothing of it yet";
  EXPECT_EQ(at(17).size(), 2u) << "gone";
  const auto young = at(4), grown = at(8), old = at(13);
  ASSERT_EQ(grown.size(), 3u);
  EXPECT_EQ(grown[1].cloud, grown[2].cloud) << "the same words, one shape";
  EXPECT_FALSE(grown[1].cloud->ages);
  EXPECT_TRUE(std::ranges::equal(grown[0].cloud->balls, grown[1].cloud->balls)) << "as its words name it";
  const auto top = [](const Density& d) {
    double most = -1;
    for (const auto& b : d.cloud->balls) most = std::max(most, b.at[2] + double(b.radius));
    return most;
  };
  EXPECT_LT(top(young[0]), .8 * top(grown[0]));
  double thick = 0, thin = 0;
  for (const auto& b : grown[0].cloud->balls) thick += b.thin;
  for (const auto& b : old[0].cloud->balls) thin += b.thin;
  EXPECT_LT(thin, .5 * thick);
  for (const auto& d : {young[0], grown[0], old[0]}) {
    EXPECT_EQ(d.cloud->low, grown[0].cloud->low);
    EXPECT_EQ(d.cloud->high, grown[0].cloud->high);
    for (const auto& b : d.cloud->balls)
      for (std::size_t k = 0; k < 3; ++k) {
        const double reach = d.cloud->reach(b)[k == 2], slack = .1 * d.cloud->lump;
        EXPECT_GE(b.at[k] - reach, d.cloud->low[k] - slack);
        EXPECT_LE(b.at[k] + reach, d.cloud->high[k] + slack);
      }
  }
}

// A lamp told what it lights leaves the clouds out that it isn't told of; one that is told nothing lights them all.
TEST(SceneDensity, ALampLeavesACloudOut) {
  Package s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto cloud = [&] {
    const auto i = s.density(Kind::Cloud, true);
    s.pkg->composition->nodes[i]->kind.AsDensity()->cloud = std::make_unique<S::CloudWordsT>();
    return i;
  };
  const auto one = cloud();
  cloud();
  s.light();
  const auto rim = s.light();
  auto things = std::make_unique<S::ThingsT>();
  things->only = {one};
  s.pkg->composition->nodes[rim]->kind.AsLight()->lights = std::move(things);
  const Air a = air(s, span, 2);
  ASSERT_TRUE(a.scene);
  expect_same("a lamp for one cloud", *a.built);
  Worker w(a.scene);
  const auto d = described(w, 0);
  const auto& got = d->scene3->densities;
  ASSERT_EQ(got.size(), 2u);
  ASSERT_EQ(d->scene3->lamps.size(), 2u);
  EXPECT_EQ(got[0].lamps & 3, 3u);
  EXPECT_EQ(got[1].lamps & 3, 1u);
}

}  // namespace
}  // namespace palladion::scene::test
