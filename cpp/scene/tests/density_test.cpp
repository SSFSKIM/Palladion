// What a frame says of the light and the mist in its air (package.fbs Density), from a package to its description: each
// kind's amount and shape, where it stands at each step, and what is not there at all. Every mode of verify agrees on them.
#include <cmath>
#include <numbers>

#include "corpus.h"
#include "palladion/scene/clouds.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

using eval::test::Rows;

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

/// A lamp from which the camera goes away, over 40 frames, and a page beside it. Its mesh is flat, and faces the camera.
struct Lamp {
  Package s;
  Spans span{s, {}};
  std::uint32_t eye, lamp;
  explicit Lamp(bool spreads = true) {
    eye = s.camera();
    s.base(eye, P::VerticalFov, constant({0.4}));
    lamp = s.mesh(0);
    s.base(lamp, P::Emission, constant({500, 400, 300}));
    const auto page = s.mesh(0);
    s.base(page, P::Emission, constant({.5, .5, .5}));
    s.base(page, P::Translation, constant({5, 0, 0}));
    s.tween(eye, P::Translation, span(0, 40), constant({0, 0, 100}), constant({0, 0, 1000}));
    s.base(s.picture_finish(), spreads ? P::Halation : P::Contrast, constant({.15}));
  }
};
const Draw3& brightest(const FrameDescription& d) {
  const Draw3* found = nullptr;
  for (const auto& r : d.scene3->runs)
    for (const Draw3& x : r.run->draws)
      if (!found || x.material.emission[0] > found->material.emission[0]) found = &x;
  return *found;
}

// A lamp that is seen smaller than six 1080ths of the picture's height hands the eye its light by a soft ball as it shrinks to four, so
// that it holds still as it moves. It keeps the light itself, for the mirrors that show it.
TEST(SceneDensity, ASmallSolidThatShinesHandsItsLightToABall) {
  for (const bool spreads : {true, false}) {
    SCOPED_TRACE(spreads);
    Lamp l(spreads);
    const Air a = air(l.s, l.span, 40);
    ASSERT_TRUE(a.scene);
    Worker w(a.scene);
    double before = 0;
    int seen = 0;
    for (std::int64_t f = 0; f < 40; ++f) {
      const auto d = described(w, f);
      const Draw3& lamp = brightest(*d);
      EXPECT_EQ(lamp.material.emission, (Vec3{500, 400, 300})) << f;
      const double share = lamp.material.in_air;
      EXPECT_GE(share, before) << f;
      before = share;
      ASSERT_EQ(d->scene3->densities.size(), share > 0 ? 1u : 0u);
      if (!(share > 0)) continue;
      ++seen;
      const Density& ball = d->scene3->densities[0];
      EXPECT_EQ(ball.kind, Density::Kind::Ball);
      EXPECT_EQ(ball.color, lamp.material.emission);
      // Its light, over what it covers, is what the lamp has over its triangle, whose area is a half. It lies a little before that.
      const auto& t = ball.pose[0].turn;
      const double covers = std::numbers::pi * std::hypot(t[1] * t[6] - t[2] * t[5], t[2] * t[4] - t[0] * t[6], t[0] * t[5] - t[1] * t[4]) * 2 / 7;
      const double far = std::hypot(ball.pose[0].at[0], ball.pose[0].at[1], ball.pose[0].at[2] - (100 + 900 * f / 40.));
      const double lamps_far = std::hypot(.5, .5, 100 + 900 * f / 40.);
      EXPECT_NEAR(ball.amount * covers / (far * far), share * .5 / (lamps_far * lamps_far), .02 * share * .5 / (lamps_far * lamps_far)) << f;
      EXPECT_GT(std::abs(t[8]) + std::abs(t[9]) + std::abs(t[10]), 1e-3) << "a flat one too has a ball of some depth";
    }
    EXPECT_EQ(seen > 5 && seen < 38, spreads) << seen;
    if (spreads) EXPECT_GT(before, .99);
  }
}

// Every ray of a frame with all light finds the lamp itself, and that renderer has nothing in the air.
TEST(SceneDensity, WithAllLightASmallSolidThatShinesStaysOne) {
  Lamp l;
  const Air a = air(l.s, l.span, 40);
  ASSERT_TRUE(a.scene);
  WorkerOptions all;
  all.all_light = true;
  Worker w(a.scene, all);
  const auto d = described(w, 39);
  EXPECT_TRUE(d->scene3->densities.empty());
  EXPECT_EQ(brightest(*d).material.in_air, 0);
}

// What the camera cuts off shows no light in the air either.
TEST(SceneDensity, ASmallSolidThatShinesIsCutOffAsItIs) {
  Lamp l;
  l.s.base(l.eye, P::NearClip, constant({950}));
  l.s.base(l.eye, P::FarClip, constant({5000}));
  const Air a = air(l.s, l.span, 40);
  ASSERT_TRUE(a.scene);
  Worker w(a.scene);
  EXPECT_TRUE(described(w, 36)->scene3->densities.empty()) << "910 away";
  EXPECT_EQ(described(w, 39)->scene3->densities.size(), 1u) << "977 away";
}

// A frame that moves keeps its blur, which knows of nothing in the air, unless there is something in it already.
TEST(SceneDensity, ASmallSolidThatShinesChangesNoFramesBlur) {
  for (const bool haze : {false, true}) {
    Lamp l;
    if (haze) l.s.base(l.s.density(Kind::Haze, true), P::Strength, constant({1e-4}));
    const Air a = air(l.s, l.span, 40);
    ASSERT_TRUE(a.scene);
    Worker w(a.scene);
    EXPECT_EQ(described(w, 38, 4)->scene3->densities.size(), haze ? 2u : 0u);
    EXPECT_EQ(described(w, 38)->scene3->densities.size(), haze ? 2u : 1u);
  }
}

/// A cloud of the rows of a table: `heap` puts constants there; what it has beside place and radius is named like CloudOf's columns.
S::CloudOfT& cloud(Rows& s, std::uint32_t table, std::uint32_t& i) {
  i = s.density(Kind::Cloud, true);
  S::CloudOfT c;
  c.table = table, c.heads_wide = .2, c.edge = .01, c.thick = 40, c.base = true;
  std::uint32_t k = 0;
  for (const auto& x : s.of(table).columns) {
    for (const auto& [name, to] : {std::pair{"place", &c.place}, {"radius", &c.radius}, {"thin", &c.thin}, {"came", &c.came}, {"life", &c.life}, {"rises", &c.rises}, {"spreads", &c.spreads}, {"drawn", &c.drawn}})
      if (x->name == name) *to = k;
    ++k;
  }
  auto& a = *s.pkg->composition->nodes[i]->kind.AsDensity();
  a.cloud = std::make_unique<S::CloudOfT>(c);
  return *a.cloud;
}
/// A stack of 12 balls beside one of 6, which begin at two ages.
std::uint32_t heap(Rows& s) {
  const auto table = s.table(18);
  std::vector<float> place, radius, life, rises;
  for (int k = 0; k < 18; ++k) {
    const bool low = k >= 12;
    const float z = .1f + .08f * float(low ? k - 12 : k), top = low ? .5f : 1;
    place.insert(place.end(), {low ? .4f : 0, .03f * float(k % 3), z}), radius.push_back(low ? .12f : .2f);
    life.insert(life.end(), low ? std::initializer_list<float>{.4f, 1.3f, 1.1f, 1.6f} : std::initializer_list<float>{0, 1.2f, 1.2f, 1.8f}), rises.insert(rises.end(), {0, 0, top});
  }
  s.constants(table, "place", S::ColumnKind::Place, 3, place), s.constants(table, "radius", S::ColumnKind::Number, 1, radius);
  s.constants(table, "life", S::ColumnKind::Number, 4, life), s.constants(table, "rises", S::ColumnKind::Number, 3, rises);
  return table;
}

// A cloud that grows is another shape at each moment of its life, in a box that stays; full grown it is as its rows say.
TEST(SceneDensity, ACloudGrowsAndIsGone) {
  Rows s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto made = [&](std::uint32_t table, double opacity) {
    std::uint32_t i;
    cloud(s, table, i);
    s.base(i, P::Opacity, constant({opacity}));
    return i;
  };
  const auto table = heap(s);
  s.tween(made(table, 1), P::Age, span(0, 16), constant({0}), constant({2}));
  made(table, .5), made(heap(s), .25);
  const Air a = air(s, span, 18);
  ASSERT_TRUE(a.scene);
  expect_same("a cloud that grows", *a.built);
  Worker w(a.scene);
  const auto at = [&](std::int64_t frame) { return described(w, frame)->scene3->densities; };
  EXPECT_EQ(at(0).size(), 2u) << "nothing of it yet";
  EXPECT_EQ(at(17).size(), 2u) << "gone";
  const auto young = at(3), grown = at(8), old = at(12);
  ASSERT_EQ(grown.size(), 3u);
  EXPECT_EQ(grown[1].cloud, grown[2].cloud) << "the same rows, one shape";
  EXPECT_FALSE(grown[1].cloud->ages);
  EXPECT_TRUE(std::ranges::equal(grown[0].cloud->balls, grown[1].cloud->balls)) << "as its rows say";
  EXPECT_EQ(grown[1].cloud->balls.size(), 18u);
  const auto top = [](const Density& d) {
    double most = -1;
    for (const auto& b : d.cloud->balls) most = std::max(most, b.at[2] + double(b.radius));
    return most;
  };
  EXPECT_LT(top(young[0]), .85 * top(grown[0]));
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

// However fast a ball rises or whichever way it goes, the box of all ages has it.
TEST(SceneDensity, ACloudsBoxHasItAtEveryAge) {
  Puffs p;
  p.heads = .1f;
  p.all = {{.ball = {.at = {0, 0, 10}, .radius = .5f, .flat = .3f}, .life = {0, .02f, 1.2f, 1.8f}, .rises = {0, 0, 10}},
           {.ball = {.at = {3, 0, 1}, .radius = .4f, .sheet = 1}, .life = {.5f, 2.5f, 1, 3}, .rises = {2, -1, 1}, .spreads = {1, 2, -.5f}, .drawn = .5f},
           {.ball = {.at = {-2, 1, 0}, .radius = .2f}},
           {.ball = {.at = {5, 0, -3}, .radius = .2f, .flat = 10}, .life = {0, 1, 2, 3}}};
  const CloudBox box = cloud_box(p);
  double tight = INFINITY;
  std::size_t there = 0;
  for (int k = 0; k <= 4000; ++k) {
    const Cloud c = cloud_of(p, .001 * k, &box);
    for (const auto& b : c.balls)
      for (std::size_t a = 0; a < 3; ++a) {
        const double reach = (b.radius + .25 * p.heads * (1 - b.sheet)) * (a == 2 ? b.flat : 1.f) + p.heads;  // as it is drawn, and a head
        ASSERT_NEAR(reach, c.reach(b)[a == 2], 1e-6);
        ASSERT_GE(b.at[a] - reach, box.low[a] - 1e-4) << "at the age " << .001 * k;
        ASSERT_LE(b.at[a] + reach, box.high[a] + 1e-4) << "at the age " << .001 * k;
        if (a == 2) tight = std::min(tight, box.high[a] - b.at[a] - reach), ++there;
      }
  }
  EXPECT_GT(there, 4000u);
  EXPECT_LT(tight, .05) << "no larger than it has to be";
}

// Two clouds of soft mist that differ in where they end below are two shapes.
TEST(SceneDensity, ASoftCloudsFloorIsItsShape) {
  Puffs p;
  p.all = {{.ball = {.at = {0, 0, 0}, .radius = 1}}};
  const Cloud whole = cloud_of(p);
  p.base = true;
  const Cloud half = cloud_of(p);
  EXPECT_EQ(whole.balls, half.balls);
  EXPECT_NE(whole.hash, half.hash);
}

// The rows may be a simulation's, or a formula's. Of samples the engine knows how far each has come, so that its heads go with it.
TEST(SceneDensity, ACloudOfRowsThatGoAbout) {
  Rows s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto sampled = s.table(2);
  s.of(sampled).sample_step = 4 * s.frame;
  s.column(sampled, "place", S::ColumnKind::Place, 3, S::ColumnSource::Sampled);
  s.constants(sampled, "radius", S::ColumnKind::Number, 1, {.5f, .25f});
  const std::vector<std::uint32_t> second{1};
  s.samples(sampled, {{0, 0, 1, 2, 0, 1}});
  s.samples(sampled, {{4, 0, 1}}, 1, &second);
  s.along(sampled, s.b.time());  // whose samples lie farther apart than others'
  const auto formed = s.table(3);
  const E row = s.b.param(0), time = s.b.time();
  s.formula(formed, "place", {row, time * 0.0, time}, S::ColumnKind::Place);
  s.formula(formed, "radius", {row * 0.5});
  std::uint32_t i;
  cloud(s, sampled, i).base = false;
  cloud(s, formed, i).base = false;
  const Air a = air(s, span, 6);
  ASSERT_TRUE(a.scene);
  expect_same("clouds whose rows go about", *a.built);
  Worker w(a.scene);
  const auto first = described(w, 0)->scene3->densities, on = described(w, 2)->scene3->densities, last = described(w, 5)->scene3->densities;
  ASSERT_EQ(on.size(), 2u);
  ASSERT_EQ(on[0].cloud->balls.size(), 2u);
  EXPECT_NEAR(on[0].cloud->balls[1].at[0], 3, 1e-5);
  EXPECT_NEAR(on[0].cloud->balls[1].moved[0], 1, 1e-5) << "from where it was first";
  EXPECT_EQ(on[0].cloud->balls[0].moved, (std::array<float, 3>{}));
  ASSERT_EQ(last[0].cloud->balls.size(), 1u) << "the first row is there no more";
  EXPECT_NEAR(last[0].cloud->balls[0].at[0], 4, 1e-5);
  ASSERT_EQ(on[1].cloud->balls.size(), 2u) << "a row of no size is none";
  EXPECT_FLOAT_EQ(on[1].cloud->balls[1].at[0], 2);
  EXPECT_GT(on[1].cloud->balls[1].at[2], first[1].cloud->balls[1].at[2]);
  EXPECT_NE(first[0].cloud->hash, on[0].cloud->hash);
}

// A lamp told what it lights leaves the clouds out that it isn't told of; one that is told nothing lights them all.
// Smoke that a run has worked out: a sample every second frame, of which the first is empty. Each frame names the two round its moment and says
// from when to when its shutter is open between them; it lies in the scene, wherever its mouth goes.
TEST(SceneDensity, AGasStandsBetweenTwoOfItsSamples) {
  const auto package = [](bool empty) {
    auto s = std::make_unique<Package>();
    s->base(s->camera(), P::Translation, constant({0, 0, 9}));
    const auto gas = s->density(Kind::Gas, true);
    auto of = std::make_unique<S::GasOfT>();
    of->sample_step = 2 * s->frame;
    for (std::uint32_t k = 0; k < 4; ++k) {
      auto blob = std::make_unique<S::BlobT>();
      std::array<std::uint8_t, 32> digest{std::uint8_t(k + 1)};
      blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(digest));
      blob->size = 512, blob->role = "field";
      s->pkg->blobs.push_back(std::move(blob));
      auto m = std::make_unique<S::GasMomentT>();
      m->bricks = k;
      if (k && !empty) {
        m->low = std::make_unique<S::Vec3>(-1, -1, 0), m->high = std::make_unique<S::Vec3>(1, 1, double(k)), m->fastest = std::make_unique<S::Vec3>(0, 0, 3);
        m->cell = k == 2 ? .05f : .1f, m->thickest = 5 - float(k);
      }
      of->samples.push_back(std::move(m));
    }
    if (!empty) of->low = std::make_unique<S::Vec3>(-1, -1, 0), of->high = std::make_unique<S::Vec3>(1, 1, 3);
    s->pkg->composition->nodes[gas]->kind.AsDensity()->gas = std::move(of);
    s->base(gas, P::SampleTime, expr({s->b.time().id}));
    s->base(gas, P::Strength, constant({2})), s->base(gas, P::Opacity, constant({.5})), s->base(gas, P::LightColor, constant({.5, .5, .5}));
    Spans span{*s, {}};
    s->tween(gas, P::Translation, span(0, 9), constant({0, 0, 0}), constant({9, 0, 0}));
    span.finish(10);
    return s;
  };
  const auto s = package(false);
  Air a;
  a.built = build(*s);
  ir::Diagnostics told;
  ASSERT_TRUE(a.built);
  a.scene = OpenedScene::open(a.built->file, told);
  ASSERT_TRUE(a.scene) << messages(told);
  expect_same("smoke", *a.built);
  Worker w(a.scene);
  const auto named = [](std::uint32_t k) { return Hash{std::array<std::uint8_t, 32>{std::uint8_t(k + 1)}}; };
  const double frame = double(s->frame) / double(eval::kFlicksPerSecond);
  const auto at = [&](std::int64_t f, std::uint32_t steps, std::uint32_t was, std::uint32_t is, double opens, double closes, float cell) {
    SCOPED_TRACE(testing::Message() << "frame " << f << " in " << steps);
    const auto d = described(w, f, steps);
    ASSERT_TRUE(d);
    ASSERT_EQ(d->scene3->densities.size(), 1u);
    const Density& g = d->scene3->densities[0];
    ASSERT_TRUE(g.kind == Density::Kind::Cloud && g.lit && g.cloud && g.cloud->gas);
    EXPECT_EQ(g.cloud->gas->was, named(was)); EXPECT_EQ(g.cloud->gas->is, named(is));
    EXPECT_NEAR(g.cloud->gas->step, 2 * frame, 1e-6); EXPECT_NEAR(g.cloud->gas->opens, opens * frame, 1e-6); EXPECT_NEAR(g.cloud->gas->closes, closes * frame, 1e-6);
    EXPECT_EQ(g.cloud->gas->cell, cell); EXPECT_EQ(g.cloud->gas->most, 4); EXPECT_FLOAT_EQ(g.amount, 8); EXPECT_FLOAT_EQ(g.shape[1], .5f);
    EXPECT_EQ(g.pose.size(), 1u); EXPECT_EQ(g.pose[0].at, (Vec3d{})) << "it lies in the scene";
    EXPECT_LE(g.cloud->low[2], 0); EXPECT_GE(g.cloud->high[2], 3);
    EXPECT_EQ(messages(validate_description(*d, steps)), "");
  };
  EXPECT_TRUE(described(w, 0)->scene3->densities.empty()) << "nothing is there yet";
  at(1, 1, 0, 1, 1, 1, .1f);
  at(2, 1, 1, 1, 0, 0, .1f);
  at(3, 1, 1, 2, 1, 1, .05f);
  at(2, 4, 1, 2, 0, 1, .05f), at(3, 4, 1, 2, 1, 2, .05f);
  at(5, 8, 2, 3, 1, 2, .05f);
  at(6, 4, 3, 3, 0, 0, .1f), at(9, 1, 3, 3, 0, 0, .1f);  // after the last it is the last
  EXPECT_NE(described(w, 2)->digest, described(w, 3)->digest);
  EXPECT_EQ(described(w, 7)->digest, described(w, 8)->digest) << "it stands";
  const auto none = package(true);
  Air b;
  b.built = build(*none);
  ASSERT_TRUE(b.built);
  b.scene = OpenedScene::open(b.built->file, told);
  ASSERT_TRUE(b.scene) << messages(told);
  Worker nobody(b.scene);
  EXPECT_TRUE(described(nobody, 3, 4)->scene3->densities.empty()) << "a run that has given nothing yet";
}

TEST(SceneDensity, ALampLeavesACloudOut) {
  Rows s;
  Spans span{s, {}};
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto table = heap(s);
  std::uint32_t one, other;
  cloud(s, table, one), cloud(s, table, other);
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
