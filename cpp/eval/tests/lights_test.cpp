// The light of a scene, its look and what a surface says of both (C5; package.fbs Light, Look, SurfaceLines), from a
// package to a frame's snapshot: what a frame holds, and what is refused by name.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <numbers>
#include <string>
#include <utility>
#include <vector>

#include "../src/frame_light.h"
#include "palladion/ir/light.h"
#include "palladion/ir/snapshot.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using K = S::LightKind;

S::LightT& light_of(Package& s, std::uint32_t n) { return *s.pkg->composition->nodes[n]->kind.AsLight(); }

std::uint32_t panel(Package& s, double lumens, std::uint32_t parent = 0) {
  const auto n = s.light(parent, K::Rectangle);
  light_of(s, n).width = 2, light_of(s, n).height = 1;
  s.base(n, P::Power, constant({lumens}));
  return n;
}

/// A camera, a surface at the origin and `frames` frames, which every scene here has.
void stage(Package& s, std::int64_t frames = 4) {
  s.camera();
  s.mesh(0);
  s.t().root = s.frames(frames);
}

/// The frame's snapshot, validated.
std::vector<std::uint8_t> frame(const Built& b, std::int64_t f = 0, std::uint32_t steps = 1) {
  const auto e = evaluator(b);
  auto bytes = snapshot_of(*e, f, steps);
  EXPECT_EQ(messages(ir::validate_snapshot(bytes, steps)), "");
  return bytes;
}

std::string refusal(Package& s) {
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  return messages(d);
}

using Floats = std::array<float, 3>;
Floats of(const S::Vec3f& v) { return {v.x(), v.y(), v.z()}; }

/// Light as a frame holds it, of a colour as it is stated.
void is_light(const Floats& got, std::array<double, 3> stated, double times = 1) {
  const auto want = ir::to_light(stated);
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(got[k], times * want[k], 1e-6 * std::max(1., times)) << k;
}

TEST(Lights, APackageThatStatesNoneOfItHoldsWhatItDid) {
  Package s;
  stage(s);
  const auto sun = s.light(), env = s.light(0, K::Environment), more = s.light(0, K::Environment);
  s.base(sun, P::Illuminance, constant({3}));
  s.base(env, P::LightColor, constant({0.25, 0.5, 1}));
  s.base(more, P::LightColor, constant({0.5, 0.25, 0}));  // several environments add up
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b, 0, 4);
  const S::Tier1Section& t = *root(bytes).tier1();
  ASSERT_EQ(t.lamps()->size(), 1u);
  const S::Lamp& l = *t.lamps()->Get(0);
  EXPECT_EQ(l.kind(), K::Directional);
  EXPECT_EQ(l.angular_size(), float(ir::kSunAngularSize));
  EXPECT_TRUE(l.casts_shadows());
  ASSERT_EQ(l.values()->size(), 1u);
  EXPECT_FALSE(l.steps() && l.steps()->size());  // still, however many steps the shutter has
  EXPECT_EQ(of(*l.values()->Get(0)->direction()), (Floats{0, 0, 1}));
  EXPECT_EQ(l.values()->Get(0)->strength(), 3);
  const S::SkyValue& sky = *t.sky()->values()->Get(0);
  // What things send on of it is a fill; the two are what it was.
  const double open = 1 - kSkySentOn;
  for (const S::Vec3f& side : {sky.overhead(), sky.horizon(), sky.ground()}) is_light(of(side), {.75, .75, 1}, open);
  is_light(of(*t.fill()->values()->Get(0)), {.75, .75, 1}, kSkySentOn);
  EXPECT_EQ(root(bytes).view()->look(), S::Look::Film);
  EXPECT_TRUE(t.draws()->Get(0)->casts_shadows());
}

TEST(Lights, APanelIsHeldInMetresAndLumensFromTheCamera) {
  Package s;
  stage(s);
  s.base(1, P::Translation, constant({0, 0, 5}));  // the camera
  const auto n = panel(s, 1200);
  s.base(n, P::Translation, constant({1, 2, 8}));
  s.base(n, P::Scale, constant({3, 1, 1}));
  s.base(n, P::LightColor, constant({1, 0.5, 0.25}));
  light_of(s, n).two_sided = true;
  light_of(s, n).casts_shadows = false;
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b);
  const S::Lamp& l = *root(bytes).tier1()->lamps()->Get(0);
  EXPECT_EQ(l.kind(), K::Rectangle);
  EXPECT_EQ(l.width(), 2);
  EXPECT_EQ(l.height(), 1);
  EXPECT_EQ(l.angular_size(), 0);
  EXPECT_TRUE(l.two_sided());
  EXPECT_FALSE(l.casts_shadows());
  const S::LampValue& v = *l.values()->Get(0);
  EXPECT_EQ(v.strength(), 1200);
  is_light(of(*v.color()), {1, 0.5, 0.25});
  EXPECT_EQ(of(*v.direction()), (Floats{0, 0, 0}));
  const auto& m = *v.place()->m();
  EXPECT_EQ((Floats{m.Get(12), m.Get(13), m.Get(14)}), (Floats{1, 2, 3}));
  EXPECT_EQ(m.Get(0), 3);  // its scale is of its size
}

TEST(Lights, ABallIsHeldInMetresFromTheCameraWithItsConeAndWhatItStandsIn) {
  Package s;
  stage(s);  // node 1 the camera, 2 the floor
  s.base(1, P::Translation, constant({0, 0, 5}));
  const auto lantern = s.group();
  const auto glass = s.mesh(lantern);
  s.mesh(0);  // not in it
  s.base(lantern, P::Translation, constant({1, 2, 8}));
  s.base(lantern, P::Scale, constant({2, 2, 2}));
  const auto n = s.light(lantern, K::Ball), bare = s.light(0, K::Ball);
  light_of(s, n).stands_in = glass;
  s.base(n, P::Power, constant({400})), s.base(n, P::LampRadius, constant({0.25}));
  s.base(n, P::ConeAngle, constant({1.5})), s.base(n, P::ConeSoftness, constant({0.5}));
  s.base(bare, P::Power, constant({100}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b);
  const auto& lamps = *root(bytes).tier1()->lamps();
  ASSERT_EQ(lamps.size(), 2u);
  const S::Lamp& l = *lamps.Get(0);
  EXPECT_EQ(l.kind(), K::Ball);
  EXPECT_EQ(std::vector<std::uint32_t>(l.stands_in()->begin(), l.stands_in()->end()), (std::vector<std::uint32_t>{1}));
  const S::LampValue& v = *l.values()->Get(0);
  EXPECT_EQ(of(*v.at()), (Floats{1, 2, 3}));
  EXPECT_FLOAT_EQ(v.radius(), .5f);  // as its parents make a ball
  EXPECT_EQ(v.angle(), 1.5f);
  EXPECT_EQ(v.softness(), .5f);
  EXPECT_EQ(of(*v.direction()), (Floats{0, 0, 1}));
  EXPECT_EQ(v.strength(), 400);
  // Without a cone it has no way, and nothing shuts it in.
  const S::LampValue& w = *lamps.Get(1)->values()->Get(0);
  EXPECT_FALSE(lamps.Get(1)->stands_in() && lamps.Get(1)->stands_in()->size());
  EXPECT_EQ(of(*w.direction()), (Floats{0, 0, 0}));
  EXPECT_EQ(w.angle(), float(2 * std::numbers::pi));
}

// The cone lets out what its share says: the mean of its factor over all directions.
TEST(Lights, AConesShareIsItsMeanOverAllDirections) {
  for (const double angle : {.3, 1.5, 4., 6.2831})
    for (const double soft : {0., .3, 1.}) {
      const auto c = ir::Cone::of(angle, soft);
      double sum = 0;
      for (int k = 0; k < 100000; ++k) sum += c.at(-1 + (k + .5) / 50000);
      EXPECT_NEAR(sum / 100000, c.share(), 2e-5) << angle << " " << soft;
    }
  const FillSurfaces on{true, {.5, .5, .5}, 12, {1, 2, 3}, 2};
  const auto half = ir::Cone::of(std::numbers::pi, 0);
  const auto from = [&](double away, double down) { return lands(on, {1, 2, 3 + away}, {0, 0, down}, false, &half); };
  EXPECT_NEAR(from(1, -1), .5 / 12, 1e-15);
  EXPECT_NEAR(from(10, -1), 1 / (16 * std::numbers::pi * 100), 1e-15);
  EXPECT_EQ(from(10, 1), 0);
}

TEST(Lights, ALampThatMovesHoldsEachValueOnceInTheOrderOfTheSteps) {
  // Out and back within one frame: four steps over the whole of it, where the light is bright at the middle two.
  Package s;
  stage(s);
  const auto n = s.light(), still = s.light();
  s.base(still, P::Illuminance, constant({7}));
  const E t = s.b.time() * 60;  // frames
  s.base(n, P::Illuminance, expr({select(lt(abs(t - 0.5), s.b.constant(0.2)), s.b.constant(5.0), s.b.constant(1.0)).id}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ir::Diagnostics d;
  const auto got = e->snapshot(0, {4, 360}, d);
  ASSERT_TRUE(got) << messages(d);
  EXPECT_EQ(messages(ir::validate_snapshot(*got, 4)), "");
  const auto& lamps = *root(*got).tier1()->lamps();
  ASSERT_EQ(lamps.size(), 2u);
  const S::Lamp& l = *lamps.Get(0);
  ASSERT_EQ(l.values()->size(), 2u);
  EXPECT_EQ(l.values()->Get(0)->strength(), 1);
  EXPECT_EQ(l.values()->Get(1)->strength(), 5);
  EXPECT_EQ(std::vector<int>(l.steps()->begin(), l.steps()->end()), (std::vector<int>{0, 1, 1, 0}));
  EXPECT_EQ(lamps.Get(1)->values()->size(), 1u);
  const auto after = snapshot_of(*e, 1, 4);  // still there
  EXPECT_EQ(root(after).tier1()->lamps()->Get(0)->values()->size(), 1u);
}

TEST(Lights, WhatGivesNoLightIsNotInTheFrame) {
  Package s;
  stage(s);
  const auto dark = s.light(), hidden = s.light(), black = s.light(0, K::Sky), lit = s.light();
  s.base(dark, P::Illuminance, constant({0}));
  s.base(hidden, P::Visible, constant({0}));
  for (const P side : {P::LightColor, P::HorizonColor, P::GroundColor}) s.base(black, side, constant({0, 0, 0}));
  s.base(lit, P::Illuminance, constant({2}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b);
  const S::Tier1Section& t = *root(bytes).tier1();
  ASSERT_EQ(t.lamps()->size(), 1u);
  EXPECT_EQ(t.lamps()->Get(0)->values()->Get(0)->strength(), 2);
  EXPECT_EQ(t.sky(), nullptr);
  EXPECT_EQ(t.fill(), nullptr);
}

TEST(Lights, AnAutomaticFillFollowsTheLampsAndAStatedOneItsOwnColour) {
  for (const std::array<double, 3> mean : {std::array{0.5, 0.5, 1.}, {0.02, 0.01, 0.03}, {}}) {
    const bool automatic = mean[0] > 0;
    Package s;
    stage(s);
    const auto sun = s.light(), n = s.light(0, K::Fill);
    const bool sided = mean[0] == 0.5;  // else the panel shines both ways, and is of none
    light_of(s, panel(s, 60)).two_sided = !sided;
    s.base(sun, P::LightColor, constant({1, 0.5, 0}));
    s.base(sun, P::Illuminance, constant({8}));
    s.base(n, P::LightColor, constant({0.5, 0.25, 0.125}));
    s.base(n, P::Illuminance, constant({2}));
    S::LightT& l = light_of(s, n);
    l.automatic = automatic;
    if (automatic) l.mean_color = std::make_unique<S::Vec3>(mean[0], mean[1], mean[2]), l.area = 20, l.middle = std::make_unique<S::Vec3>(0, 0, 0), l.reach = 1000;
    const auto b = build(s);
    ASSERT_TRUE(b);
    const auto bytes = frame(*b);
    const Floats got = of(*root(bytes).tier1()->fill()->values()->Get(0));
    // A quarter of the sun's lux and the panel's lumens over the area, by the surfaces' colour, all round, of which kFillHue
    // keeps its hue.
    std::array<double, 3> want = ir::to_light(std::array<double, 3>{1, 0.5, 0.25});  // what is stated in sRGB, as light
    const std::array<double, 3> sun_gives = ir::to_light(std::array<double, 3>{2, 1, 0});
    if (automatic) {
      std::array<double, 3> sent = ir::to_light(mean);
      for (std::size_t k = 0; k < 3; ++k) sent[k] *= sun_gives[k] + 3;
      for (std::size_t k = 0; k < 3; ++k) want[k] = 2 / std::numbers::pi * std::lerp(ir::light_luminance(sent), sent[k], kFillHue);
    }
    for (std::size_t k = 0; k < 3; ++k) EXPECT_FLOAT_EQ(got[k], float(want[k]));
    // More of it goes the way that the lamps' light does, by their share of all the light: of the panel's it is 3.
    const auto* lean = root(bytes).tier1()->fill()->lean();
    ASSERT_EQ(lean != nullptr, automatic);
    if (!automatic) continue;
    const Floats way = of(*lean->Get(0));
    EXPECT_EQ(way[0], 0);
    EXPECT_EQ(way[1], 0);
    const double of_sun = ir::light_luminance(sun_gives);
    EXPECT_FLOAT_EQ(way[2], float(-kFillLean * (sided ? 1 : of_sun / (of_sun + 3))));
  }
}

// Of a panel's lumens all land on the surfaces where it stands among them; from far only what a thing of their size has of
// them there, a quarter of the lux on what faces it; and nothing jumps as it moves from the one to the other.
TEST(Lights, APanelFillsByWhatOfItReachesTheSurfaces) {
  const FillSurfaces on{true, {.5, .5, .5}, 12, {1, 2, 3}, 2};
  const auto from = [&](double away, bool two_sided = false) { return lands(on, {1, 2, 3 + away}, {0, 0, -1}, two_sided); };
  for (const double away : {0., 1., 2.}) EXPECT_DOUBLE_EQ(from(away), 1 / 12.);
  for (const double away : {4., 7., 100.}) {
    EXPECT_NEAR(from(away), 1 / (4 * std::numbers::pi * away * away), 1e-15);
    EXPECT_NEAR(from(away, true), from(away) / 2, 1e-15);
    EXPECT_EQ(from(-away), 0) << "it shines the other way";
    EXPECT_NEAR(from(-away, true), from(away) / 2, 1e-15);
    EXPECT_NEAR(lands(on, {1 + away, 2, 3}, {-.6, 0, .8}, false), .6 * from(away), 1e-15);
  }
  for (double away = 2; away < 5; away += .001) EXPECT_NEAR(from(away), from(away + .001), 1e-4);
  EXPECT_LE(lands({true, {}, 1000, {}, .001}, {0, 0, .01}, {0, 0, -1}, false), 1 / 1000.) << "never more than there is";
  EXPECT_EQ(lands({true, {}, 0, {}, 0}, {0, 0, 1}, {0, 0, -1}, false), 0);
}

// In the open an environment is what is stated and so is a sky, whose underside gets no less than what things send on of its
// mean; where all of the sky is shut out, that is left.
TEST(Lights, WhatThingsSendOnOfTheSkyIsAFill) {
  const std::array<double, 3> above{0.4, 0.62, 1}, level{0.72, 0.84, 1};  // as they are stated
  const auto overhead = ir::to_light(above), horizon = ir::to_light(level);
  for (const bool sky : {false, true})
    for (const float below : {0.9f, 0.02f}) {
      Package s;
      stage(s);
      const auto n = s.light(0, sky ? K::Sky : K::Environment);
      s.base(n, P::LightColor, constant({above[0], above[1], above[2]}));
      if (sky) s.base(n, P::HorizonColor, constant({level[0], level[1], level[2]})), s.base(n, P::GroundColor, constant({below, below, below}));
      s.base(n, P::Illuminance, constant({2}));
      const auto b = build(s);
      ASSERT_TRUE(b);
      const auto bytes = frame(*b);
      const S::Tier1Section& t = *root(bytes).tier1();
      const S::SkyValue& open = *t.sky()->values()->Get(0);
      const Floats shut = of(*t.fill()->values()->Get(0));
      EXPECT_EQ(t.fill()->lean(), nullptr);  // the same on all sides
      for (std::size_t k = 0; k < 3; ++k) {
        const double mean = sky ? (overhead[k] + horizon[k]) / 2 + below : 2 * overhead[k];  // twice it, of 2 lux
        EXPECT_NEAR(shut[k], kSkySentOn * mean, 1e-6);
        EXPECT_GT(shut[k], 0);
        const auto all = [&](const S::Vec3f& side) { return of(side)[k] + shut[k]; };
        EXPECT_NEAR(all(open.overhead()), std::max<double>(2 * overhead[k], shut[k]), 1e-6);
        EXPECT_NEAR(all(open.horizon()), std::max<double>(2 * (sky ? horizon : overhead)[k], shut[k]), 1e-6);
        EXPECT_NEAR(all(open.ground()), std::max<double>(2 * (sky ? below : overhead[k]), shut[k]), 1e-6);
      }
    }
  // Beside an automatic fill, which leans as the lamps shine, by its share of the two.
  Package s;
  stage(s);
  s.base(s.light(), P::Illuminance, constant({8}));
  s.light(0, K::Environment);
  S::LightT& l = light_of(s, s.light(0, K::Fill));
  l.automatic = true, l.mean_color = std::make_unique<S::Vec3>(0.5, 0.5, 0.5), l.area = 20, l.middle = std::make_unique<S::Vec3>(0, 0, 0), l.reach = 1;
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b);
  const auto& fill = *root(bytes).tier1()->fill();
  const double sent = 1 / std::numbers::pi;
  EXPECT_FLOAT_EQ(of(*fill.values()->Get(0))[1], float(sent + kSkySentOn));
  EXPECT_FLOAT_EQ(of(*fill.lean()->Get(0))[2], float(-kFillLean * sent / (sent + kSkySentOn)));
}

// One that casts no shadows is what is stated, and there is no fill, by which alone a frame is darkened; but beside a fill,
// where both are.
TEST(Lights, ASkyThatCastsNoShadowsIsWholeUnlessTheSceneHasAFill) {
  for (const auto kind : {K::Sky, K::Environment})
    for (const bool filled : {false, true}) {
      Package s;
      stage(s);
      const auto n = s.light(0, kind);
      s.base(n, P::LightColor, constant({0.4, 0.62, 1}));
      s.base(n, P::Illuminance, constant({2}));
      if (kind == K::Sky) s.base(n, P::HorizonColor, constant({0.72, 0.84, 1})), s.base(n, P::GroundColor, constant({0.1, 0.2, 0.3}));
      light_of(s, n).casts_shadows = false;
      if (filled) s.base(s.light(0, K::Fill), P::Illuminance, constant({0}));
      const auto b = build(s);
      ASSERT_TRUE(b);
      const auto bytes = frame(*b);
      const S::Tier1Section& t = *root(bytes).tier1();
      ASSERT_EQ(t.fill() != nullptr, filled);
      if (filled) continue;
      const S::SkyValue& sky = *t.sky()->values()->Get(0);
      is_light(of(sky.overhead()), {.4, .62, 1}, 2);
      is_light(of(sky.horizon()), kind == K::Sky ? std::array{.72, .84, 1.} : std::array{.4, .62, 1.}, 2);
      is_light(of(sky.ground()), kind == K::Sky ? std::array{.1, .2, .3} : std::array{.4, .62, 1.}, 2);
    }
}

TEST(Lights, InkThrowsNoShadowWhateverHoldsIt) {
  Package s;
  stage(s);
  s.pkg->composition->nodes[2]->domain = S::RadiometricDomain::DisplayReferred;
  const auto scene = s.group(0, S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
  const auto ink = s.mesh(scene), lit = s.mesh(scene), quiet = s.mesh(scene);  // ink among surfaces, by its own domain
  s.pkg->composition->nodes[ink]->domain = S::RadiometricDomain::DisplayReferred;
  s.pkg->composition->nodes[quiet]->kind.AsSurface()->casts_shadows = false;
  s.light();
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b);
  std::map<std::uint32_t, bool> casts;
  for (const S::Tier1Draw* d : *root(bytes).tier1()->draws()) casts[d->entity()] = d->casts_shadows();
  EXPECT_EQ(casts, (std::map<std::uint32_t, bool>{{3, false}, {ink + 1, false}, {lit + 1, true}, {quiet + 1, false}}));
}

TEST(Lights, ALookIsInTheFrameWhereLightIsAndNowhereElse) {
  for (const S::Look look : {S::Look::Film, S::Look::Vivid, S::Look::Soft}) {
    Package s, flat, ink;
    stage(s);
    s.light();
    flat.path(0, path_data({S::PathVerb::MoveTo, S::PathVerb::LineTo}, {0, 0, 1, 1}));
    flat.t().root = flat.frames(1);
    stage(ink);
    ink.light();
    ink.pkg->composition->nodes[2]->domain = S::RadiometricDomain::DisplayReferred;
    for (Package* p : {&s, &flat, &ink}) p->pkg->composition->look = look;
    const auto a = build(s), b = build(flat), c = build(ink);
    ASSERT_TRUE(a && b && c);
    EXPECT_EQ(root(frame(*a)).view()->look(), look);
    EXPECT_EQ(root(frame(*b)).view()->look(), S::Look::Film);
    EXPECT_EQ(root(frame(*c)).view()->look(), S::Look::Film);
    EXPECT_FALSE(root(frame(*c)).tier1()->lamps() && root(frame(*c)).tier1()->lamps()->size());  // nor its lamp
  }
}

/// What a frame says of its lamps and its draws: the rows, and each draw's place among them.
struct Reach {
  std::vector<std::array<std::uint64_t, 2>> rows;
  std::vector<int> of;
  friend bool operator==(const Reach&, const Reach&) = default;
  friend void PrintTo(const Reach& r, std::ostream* o) {
    for (const auto& row : r.rows) *o << '{' << row[0] << ',' << row[1] << '}';
    for (const int k : r.of) *o << ' ' << k;
  }
};
Reach reach_of(const Built& b) {
  const auto bytes = frame(b);
  const S::Tier1Section& t = *root(bytes).tier1();
  Reach out;
  if (t.draw_lamps())
    for (const S::DrawLamps* r : *t.draw_lamps()) out.rows.push_back({r->lights(), r->casts()});
  for (const S::Tier1Draw* d : *t.draws()) out.of.push_back(d->lamps());
  return out;
}

/// A lamp's things are nodes with all that is below them. By which draws it lights and which stand in its way, a bit a lamp.
TEST(Lights, ALampIsForSomeThingsAlone) {
  using Ids = std::vector<std::uint32_t>;
  const auto things = [](Ids only, Ids but = {}) {
    auto out = std::make_unique<S::ThingsT>();
    out->only = std::move(only), out->but = std::move(but);
    return out;
  };
  // Draws: 0 the floor, 1 her head, 2 her hair in a group of its own, 3 the wall. Two lamps, of which the second is for all.
  struct Scene {
    Package s;
    std::uint32_t her, floor, wall, hair, lamp, other;
  };
  const auto made = [&](const std::function<void(Scene&, S::LightT&)>& edit) {
    Scene c;
    stage(c.s);
    c.floor = 2;  // the stage's
    c.her = c.s.group();
    c.s.mesh(c.her);
    const auto strands = c.s.group(c.her);
    c.hair = c.s.mesh(strands);
    c.wall = c.s.mesh(0);
    c.lamp = c.s.light(), c.other = c.s.light();
    edit(c, light_of(c.s, c.lamp));
    const auto b = build(c.s);
    EXPECT_TRUE(b);
    return b ? reach_of(*b) : Reach{};
  };
  const Reach none{{}, {0, 0, 0, 0}};
  EXPECT_EQ(made([](Scene&, S::LightT&) {}), none);
  // What it doesn't light throws no shadow of it either.
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.her}); }), (Reach{{{2, 2}}, {1, 0, 0, 1}}));
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({}, {c.her}); }), (Reach{{{2, 2}}, {0, 1, 1, 0}}));
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.her}, {c.hair}); }), (Reach{{{2, 2}}, {1, 0, 1, 1}}));
  // Unless that is said apart: everything, or some.
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.her}), l.casts = things({}); }), (Reach{{{2, 3}}, {1, 0, 0, 1}}));
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.her}), l.casts = things({c.wall}); }), (Reach{{{2, 2}, {3, 2}, {2, 3}}, {1, 2, 2, 3}}));
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.casts = things({}, {c.wall}); }), (Reach{{{3, 2}}, {0, 0, 0, 1}}));
  // A lamp without shadows is blocked by nothing, and nothing is told of that.
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.her}), l.casts_shadows = false; }), (Reach{{{2, 3}}, {1, 0, 0, 1}}));
  // Sets that come to everything are none: a frame of them holds the bytes of one without.
  EXPECT_EQ(made([&](Scene&, S::LightT& l) { l.lights = things({0}), l.casts = things({}); }), none);
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.floor, c.her, c.wall}); }), none);
  // Ink takes no light and what casts no shadow is in no way, so neither tells of it.
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) {
              l.lights = things({c.her});
              c.s.pkg->composition->nodes[c.wall]->domain = S::RadiometricDomain::DisplayReferred;
              c.s.pkg->composition->nodes[c.floor]->kind.AsSurface()->casts_shadows = false;
            }), (Reach{{{2, 3}}, {1, 0, 0, 0}}));
  // Of the lamps that shine in the frame alone.
  EXPECT_EQ(made([&](Scene& c, S::LightT& l) { l.lights = things({c.her}), c.s.base(c.lamp, P::Illuminance, constant({0})); }), none);
}

TEST(Lights, WhatIsWrongWithALightIsRefusedByName) {
  struct Case {
    K kind;
    std::function<void(Package&, std::uint32_t)> edit;
    std::string says;
  };
  const auto set = [](auto member, auto value) {
    return [=](Package& s, std::uint32_t n) { light_of(s, n).*member = value; };
  };
  const auto property = [](P id, std::vector<double> value) {
    return [=](Package& s, std::uint32_t n) { s.base(n, id, constant(value)); };
  };
  const double nan = std::nan("");
  const std::vector<Case> cases = {
      {K::Directional, set(&S::LightT::angular_size, -0.1), "not from 0 to pi"},
      {K::Directional, set(&S::LightT::angular_size, 3.2), "not from 0 to pi"},
      {K::Directional, set(&S::LightT::angular_size, nan), "not from 0 to pi"},
      {K::Sky, set(&S::LightT::angular_size, 0.5), "states an angular_size"},
      {K::Directional, set(&S::LightT::width, 1.0), "states a size"},
      {K::Fill, set(&S::LightT::two_sided, true), "a second side"},
      {K::Rectangle, set(&S::LightT::height, 0.0), "both finite and above 0"},
      {K::Rectangle, set(&S::LightT::width, nan), "both finite and above 0"},
      {K::Fill, set(&S::LightT::casts_shadows, false), "states casts_shadows"},
      {K::Sky, set(&S::LightT::automatic, true), "only a Fill can be"},
      {K::Fill, set(&S::LightT::automatic, true), "without the surfaces' mean colour"},
      {K::Fill, set(&S::LightT::area, 3.0), "and is none"},
      {K::Directional, property(P::Power, {100}), "power is a Rectangle or a Ball light's"},
      {K::Rectangle, property(P::Illuminance, {3}), "its Power is, in lumens"},
      {K::Ball, set(&S::LightT::width, 1.0), "states a size"},
      {K::Ball, set(&S::LightT::stands_in, 99u), "stands in node 99, which there is not"},
      {K::Rectangle, set(&S::LightT::stands_in, 0u), "which a Ball can"},
      {K::Directional, property(P::LampRadius, {1}), "lamp_radius"},
      {K::Rectangle, property(P::ConeAngle, {1}), "cone_angle"},
      {K::Environment, property(P::HorizonColor, {1, 1, 1}), "horizon_color is a Sky's"},
      {K::Fill, property(P::GroundColor, {1, 1, 1}), "ground_color is a Sky's"},
      {K::Sky, [](Package& s, std::uint32_t n) { light_of(s, n).lights = std::make_unique<S::ThingsT>(); }, "it comes from all round"},
      {K::Directional, [](Package& s, std::uint32_t n) { light_of(s, n).lights = std::make_unique<S::ThingsT>(), light_of(s, n).lights->only = {99}; }, "which there is not"},
      {K::Directional, [](Package& s, std::uint32_t n) { light_of(s, n).casts = std::make_unique<S::ThingsT>(), light_of(s, n).casts_shadows = false; }, "what casts its shadows, and has none"},
      {K::Sky, [](Package& s, std::uint32_t) { s.light(0, K::Sky); }, "a second Sky"},
      {K::Fill, [](Package& s, std::uint32_t) { s.light(0, K::Fill); }, "a second Fill"},
      {K::Sky, [](Package& s, std::uint32_t) { s.light(0, K::Environment); }, "state one of them"},
      {K::Environment, [](Package& s, std::uint32_t) { s.light(0, K::Sky); }, "state one of them"},
  };
  for (const Case& c : cases) {
    Package s;
    stage(s);
    const auto n = c.kind == K::Rectangle ? panel(s, 100) : s.light(0, c.kind);
    c.edit(s, n);
    const std::string said = refusal(s);
    EXPECT_NE(said.find(c.says), std::string::npos) << c.says << "\n  said: " << said;
  }
}

// What the schema has for later says so, whether as a value, a clip, an image or a field: nothing takes it for drawn.
TEST(Lights, WhatNothingDrawsYetIsRefusedByName) {
  const auto with = [](const char* says, auto&& edit) {
    Package s;
    stage(s);
    const auto surface = std::uint32_t(std::find_if(s.pkg->composition->nodes.begin(), s.pkg->composition->nodes.end(), [](const auto& n) { return n->kind.type == S::NodeKind::Surface; }) - s.pkg->composition->nodes.begin());
    edit(s, surface, *s.pkg->composition->nodes[surface]->kind.AsSurface());
    const std::string said = refusal(s);
    EXPECT_NE(said.find(says), std::string::npos) << says << "\n  said: " << said;
  };
  with("states coat, which nothing draws yet", [](Package& s, std::uint32_t n, S::SurfaceT&) { s.base(n, P::Coat, constant({1})); });
  with("states sheen, which nothing draws yet", [](Package& s, std::uint32_t n, S::SurfaceT&) { s.tween(n, P::Sheen, s.frames(30), constant({0, 0, 0}), constant({1, 1, 1})); });
  with("states light_specular, which nothing draws yet", [](Package& s, std::uint32_t, S::SurfaceT&) { s.base(s.light(0, K::Directional), P::LightSpecular, constant({0})); });
  with("states inside_share, which nothing draws yet", [](Package& s, std::uint32_t n, S::SurfaceT&) { s.base(n, P::InsideShare, constant({0})); });
  with("is a strand of hair", [](Package&, std::uint32_t, S::SurfaceT& x) { x.strand = true; });
  with("lights_others", [](Package&, std::uint32_t, S::SurfaceT& x) { x.lights_others = 0; });
}

TEST(Lights, APanelThatItsParentsShearIsRefusedAndOneThatTheyTurnIsNot) {
  for (const int by : {0, 1, 2}) {  // nothing, an uneven scale, a skew
    const bool sheared = by != 0;
    Package s;
    stage(s, 90);
    const auto wide = s.group();
    s.base(wide, P::Scale, constant(by == 1 ? std::vector<double>{2, 1, 1} : std::vector<double>{2, 2, 2}));
    if (by == 2) s.base(wide, P::Skew, constant({.5, 0, 0}));
    const auto n = panel(s, 100, wide);
    const auto first = s.frames(60), then = s.frames(30);  // it turns in the last third alone
    s.tween(n, P::Rotation, then, constant({0, 0, 0, 1}), constant({0, 0, 0.38268343236508977, 0.9238795325112867}));
    s.t().root = s.seq({first, then});
    if (!sheared) {
      EXPECT_TRUE(build(s));
      continue;
    }
    const std::string said = refusal(s);
    EXPECT_NE(said.find("shears at frame"), std::string::npos) << said;
  }
}

/// A light whose picture is `width` by `height` halves, each `value`; 0x3C00 is 1.
void pictured(Package& s, std::uint32_t n, std::uint32_t width = 4, std::uint32_t height = 2, std::uint16_t value = 0x3C00, std::uint8_t channels = 3) {
  light_of(s, n).picture = std::make_unique<S::ResourceRef>(s.ref(half_data(width, height, std::vector<std::uint16_t>(width * height * channels, value), channels)));
}

TEST(Lights, WhatIsWrongWithASkysPictureIsRefusedByName) {
  const auto cap = [](S::Vec3 to, double half, double level) {
    return [=](Package& s, std::uint32_t n) { pictured(s, n), light_of(s, n).caps = {S::SkyCap(to, half, level)}; };
  };
  const std::vector<std::tuple<K, std::function<void(Package&, std::uint32_t)>, std::string>> cases = {
      {K::Sky, [](Package& s, std::uint32_t n) { pictured(s, n); }, "which an Environment can have"},
      {K::Environment, [](Package& s, std::uint32_t n) { light_of(s, n).unseen = true; }, "and has none"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n, 4, 3); }, "twice as wide as high"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n, 4, 2, 0x7C00); }, "not finite or is below 0"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n, 4, 2, 0x7E01); }, "not finite or is below 0"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n, 4, 2, 0xBC00); }, "not finite or is below 0"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n, 4, 2, 0x3C00, 4); }, "three 16-bit floats a pixel"},
      {K::Environment, [](Package& s, std::uint32_t n) {
         light_of(s, n).picture = std::make_unique<S::ResourceRef>(s.ref(image_data(2, 1, std::vector<std::uint8_t>(8, 200))));
       }, "no picture of linear light"},
      {K::Environment, cap({0, 0, 0}, .1, 1), "direction is none"},
      {K::Environment, cap({0, 0, 1}, 0, 1), "at most 10 degrees"},
      {K::Environment, cap({0, 0, 1}, .2, 1), "at most 10 degrees"},
      {K::Environment, cap({0, 0, 1}, .1, -1), "level is not finite and at least 0"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n), light_of(s, n).caps.assign(9, S::SkyCap({0, 0, 1}, .1, 1)); }, "8 are the most"},
      {K::Environment, [](Package& s, std::uint32_t n) { pictured(s, n), pictured(s, s.light(0, K::Environment)); }, "a second light with a picture"},
  };
  for (const auto& [kind, edit, says] : cases) {
    Package s;
    stage(s);
    edit(s, s.light(0, kind));
    const std::string said = refusal(s);
    EXPECT_NE(said.find(says), std::string::npos) << says << "\n  said: " << said;
  }
  // Nothing else reads such a picture.
  Package s;
  stage(s);
  s.image_paint(half_data(4, 2, std::vector<std::uint16_t>(24, 0x3C00)));
  EXPECT_NE(refusal(s).find("only a sky's picture is read as"), std::string::npos);
  Package t;
  stage(t);
  pictured(t, t.light(0, K::Environment));
  EXPECT_TRUE(build(t));
}

TEST(Lights, ASkysPictureLightsAsMuchAsItHolds) {
  // White above and dark below, with a sun of 100 whose cap leaves 1 of it.
  constexpr std::uint32_t kW = 256, kH = 128;
  std::vector<std::uint16_t> v(kW * kH * 3);
  for (std::uint32_t y = 0; y < kH; ++y)
    for (std::uint32_t x = 0; x < kW; ++x)
      for (std::uint32_t c = 0; c < 3; ++c)
        v[(y * kW + x) * 3 + c] = std::hypot(double(x) - 127.5, double(y) - 31.5) < 3 ? 0x5640 : y < kH / 2 ? 0x3C00 : 0;
  const auto bytes = half_data(kW, kH, v);
  const auto& image = *flatbuffers::GetRoot<S::ImageData>(bytes.data());
  const std::vector<std::array<double, 5>> caps{{0, std::sqrt(.5), std::sqrt(.5), .1, 1}};
  const auto parts = sky_parts(image, caps);
  const auto near = [](const std::array<double, 3>& a, double b) {
    for (const double x : a) EXPECT_NEAR(x, b, 2e-3);
  };
  const std::array<double, 9> upright{1, 0, 0, 0, 1, 0, 0, 0, 1}, over{1, 0, 0, 0, -1, 0, 0, 0, -1}, aside{1, 0, 0, 0, 0, 1, 0, -1, 0};
  auto [overhead, horizon, ground] = as_sky(parts, upright);
  near(overhead, 1), near(horizon, 1), near(ground, 0);
  std::tie(overhead, horizon, ground) = std::tuple_cat(as_sky(parts, over));
  near(overhead, 0), near(horizon, 0), near(ground, 1);
  std::tie(overhead, horizon, ground) = std::tuple_cat(as_sky(parts, aside));  // half of it on either side
  for (const auto& c : {overhead, horizon, ground}) EXPECT_NEAR(c[0], .5, .03);
}

// What it lights with is light; its colour stays as it is stated, for the picture that it is multiplied with is so too.
TEST(Lights, ASkysPictureTimesItsColourIsTurnedWhole) {
  Package s;
  stage(s);
  const auto n = s.light(0, K::Environment);
  pictured(s, n, 4, 2, 0x4000);  // 2
  s.base(n, P::LightColor, constant({1, .5, .25}));
  s.base(n, P::Illuminance, constant({3}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  LightSteps light(impl_of(*e), std::array{n});
  const EvaluatedScene at = e->evaluate(0);
  light.add({0, 0, 0}, [&](std::uint32_t i) -> const EvaluatedNode& { return at.nodes[i]; }, [&](std::uint32_t i) -> const Mat4& { return at.nodes[i].world; });
  const FrameLight got = light.done();
  EXPECT_EQ(got.picture.at(0).color, (Floats{3, 1.5, .75}));
  const ir::SkyValue& sky = got.sky.at(0);
  const Floats fill = got.fill.at(0).color;
  for (const Floats& side : {sky.overhead, sky.horizon, sky.ground}) is_light({side[0] + fill[0], side[1] + fill[1], side[2] + fill[2]}, {1, .5, .25}, 6);
}

TEST(Lights, ASkysPictureTurnsAndIsNeverShearedNorMirrored) {
  struct Case {
    std::vector<double> parent, own;
    bool refused;
  };
  for (const Case& c : {Case{{1, 1, 1}, {1, 1, 1}, false}, {{2, 2, 2}, {.5, .5, .5}, false}, {{2, 1, 1}, {1, 1, 1}, true}, {{1, 1, 1}, {1, 2, 1}, false},
                        {{1, 1, 1}, {-1, 1, 1}, true}, {{-1, 1, 1}, {1, 1, 1}, true}, {{1, 1, 1}, {0, 0, 0}, true}}) {
    Package s;
    stage(s, 30);
    const auto over = s.group();
    s.base(over, P::Scale, constant(c.parent));
    const auto n = s.light(over, K::Environment);
    pictured(s, n);
    s.base(n, P::Scale, constant(c.own));
    const auto turn = s.frames(30);
    s.tween(n, P::Rotation, turn, constant({0, 0, 0, 1}), constant({0, 0, 0.38268343236508977, 0.9238795325112867}));
    s.t().root = turn;
    if (!c.refused) {
      EXPECT_TRUE(build(s)) << c.parent[0] << " " << c.own[1];
      continue;
    }
    const std::string said = refusal(s);
    EXPECT_NE(said.find("a sky's picture can only be turned"), std::string::npos) << said;
  }
}

TEST(Lights, MoreLampsThanAFrameHasRoomForAreRefusedByNameWhereTheyShineAtOnce) {
  for (const bool at_once : {true, false}) {
    Package s;
    stage(s, 90);
    const auto first = s.frames(30), then = s.frames(60);
    panel(s, 0);  // which gives no light
    for (std::uint32_t k = 0; k <= ir::kMostLamps; ++k) {
      const bool last = k == ir::kMostLamps;
      const auto n = k % 2 ? s.light() : panel(s, last && !at_once ? 0 : 100);
      s.pkg->composition->nodes[n]->key = "lamp" + std::to_string(k);
      light_of(s, n).casts_shadows = k < 3;
      if (k % 2) s.base(n, P::Illuminance, constant({1}));
      // The last begins to shine as the first goes out.
      if (!at_once && (k == 0 || last)) s.tween(n, P::Power, then, constant({last ? 100. : 0.}), constant({last ? 100. : 0.}));
    }
    s.t().root = s.seq({first, then});
    if (!at_once) {
      EXPECT_TRUE(build(s));
      continue;
    }
    const std::string said = refusal(s);
    for (const char* what : {"is one of 9 lamps that shine at frame 0", "\"lamp0\", \"lamp1\"", "room for 8"})
      EXPECT_NE(said.find(what), std::string::npos) << said;
  }
}

TEST(Lights, LampsWithoutANameAreRefusedByTheLinesThatMadeThem) {
  Package s;
  stage(s, 30);
  for (std::uint32_t k = 0; k <= ir::kMostLamps; ++k) {
    const auto n = panel(s, 100);
    s.pkg->composition->nodes[n]->provenance = at_line(k < 2 ? 41 + k : 50);  // the last seven by one loop
  }
  s.t().root = s.frames(30);
  const std::string said = refusal(s);
  EXPECT_NE(said.find("(scene.py:41, scene.py:42, scene.py:50 makes 7)"), std::string::npos) << said;
}

TEST(Lights, TheLinesOfASurfaceAreCheckedAndThoseOfAMeshRefused) {
  const auto lines = [] {
    auto l = std::make_unique<S::SurfaceLinesT>();
    l->u = 4;
    l->color = std::make_unique<S::Vec3>(1, 1, 1);
    l->opacity = 1;
    l->width = 0.01;
    return l;
  };
  const auto with = [&](bool mesh, const std::function<void(S::SurfaceLinesT&)>& edit) {
    auto s = std::make_unique<Package>();
    stage(*s);
    const E u = s->b.param(0), v = s->b.param(1);
    const auto n = mesh ? 2u : s->surface(0, u, v, u * v);
    auto l = lines();
    edit(*l);
    s->pkg->composition->nodes[n]->kind.AsSurface()->lines = std::move(l);
    return s;
  };
  EXPECT_TRUE(build(*with(false, [](auto&) {})));
  EXPECT_NE(refusal(*with(true, [](auto&) {})).find("a mesh has no u and v"), std::string::npos);
  EXPECT_NE(refusal(*with(false, [](auto& l) { l.u = 0; })).find("there are none"), std::string::npos);
  EXPECT_NE(refusal(*with(false, [](auto& l) { l.opacity = 1.5; })).find("outside [0, 1]"), std::string::npos);
  EXPECT_NE(refusal(*with(false, [](auto& l) { l.width = 0; })).find("above 0"), std::string::npos);
}

TEST(Lights, EveryKindIsDrawn) {
  for (const K kind : {K::Rectangle, K::Sky, K::Fill}) {
    Package s;
    stage(s);
    if (kind == K::Rectangle) panel(s, 100);
    else s.light(0, kind);
    ir::Diagnostics d;
    EXPECT_TRUE(ir::build_package(s.wire(), d)) << messages(d);
  }
  for (const double angle : {0., ir::kSunAngularSize, .3}) {
    Package s;
    stage(s);
    light_of(s, s.light()).angular_size = angle;
    ir::Diagnostics d;
    EXPECT_TRUE(ir::build_package(s.wire(), d)) << angle << ": " << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
