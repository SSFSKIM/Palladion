// The light of a scene, its look and what a surface says of both (C5; package.fbs Light, Look, SurfaceLines), from a
// package to a frame's snapshot: what a frame holds, and what is refused by name.
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <numbers>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../src/frame_light.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/sent_light_kept.h"
#include "palladion/eval/view_scene.h"
#include "palladion/ir/blobs.h"
#include "palladion/ir/container.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/light.h"
#include "palladion/ir/shape_block.h"
#include "palladion/ir/snapshot.h"
#include "rig_build.h"
#include "scene_build.h"
#include "table_build.h"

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
  // It is whole; what things keep off and send on of it is measured beside it.
  for (const S::Vec3f& side : {sky.overhead(), sky.horizon(), sky.ground()}) is_light(of(side), {.75, .75, 1});
  EXPECT_EQ(t.fill(), nullptr);
  EXPECT_EQ(root(bytes).view()->look(), S::Look::Film);
  EXPECT_TRUE(t.draws()->Get(0)->casts_shadows());
}

TEST(Lights, APanelIsHeldInMetresAndLumensFromByTheCamera) {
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
  EXPECT_EQ((Floats{m.Get(12), m.Get(13), m.Get(14)}), (Floats{1, 2, 4}));  // from (0, 0, 4), the cell next to the camera (lens.h)
  EXPECT_EQ(m.Get(0), 3);  // its scale is of its size
}

TEST(Lights, ABallIsHeldInMetresFromByTheCameraWithItsConeAndWhatItStandsIn) {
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
  EXPECT_EQ(of(*v.at()), (Floats{1, 2, 4}));  // from (0, 0, 4), the cell next to the camera (lens.h)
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

/// What a surface at `x` that faces `n`, with all open about it, gets of what a frame says surfaces send on.
std::array<double, 3> sent_at(const S::SentAround& sent, const std::array<double, 3>& x, const std::array<double, 3>& n) {
  double all = 0;
  std::array<double, 3> sum{};
  for (std::uint32_t k = 0; k < sent.places()->size(); ++k) {
    const S::Vec3f& p = *sent.places()->Get(k);
    const double dx = p.x() - x[0], dy = p.y() - x[1], dz = p.z() - x[2], far = double(ir::kSentFar) * sent.reaches()->Get(k), v = std::pow(std::max(1 - (dx * dx + dy * dy + dz * dz) / (far * far), 0.), 3) / (far * far);
    all += v;
    for (std::uint32_t c = 0; c < 3; ++c) {
      const auto at = [&](std::uint32_t j) { return double(sent.values()->Get(k * 15 + c * 5 + j)); };
      sum[c] += v * (at(0) + at(1) * n[0] + at(2) * n[1] + at(3) * n[2]);
    }
  }
  for (double& c : sum) c = std::max(c / all, 0.);
  return sum;
}
S::LightT& automatic(Package& s) {
  S::LightT& l = light_of(s, s.light(0, K::Fill));
  l.automatic = true, l.mean_color = std::make_unique<S::Vec3>(0, 0, 0), l.area = 20, l.middle = std::make_unique<S::Vec3>(0, 0, 0), l.reach = 1;
  return l;
}

TEST(Lights, AStatedFillIsItsOwnColour) {
  Package s;
  stage(s);
  const auto n = s.light(0, K::Fill);
  s.base(s.light(), P::Illuminance, constant({8}));
  s.base(n, P::LightColor, constant({0.5, 0.25, 0.125}));
  s.base(n, P::Illuminance, constant({2}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto bytes = frame(*b);
  is_light(of(*root(bytes).tier1()->fill()->values()->Get(0)), {1, .5, .25});
  EXPECT_EQ(root(bytes).tier1()->sent(), nullptr) << "nobody asked for it";
}

// What shines lights what is round it where some light of the scene throws shadows, or there is none but it. Where none throws any, it
// is only seen, and the scene has the same light from all round with it as without: none.
TEST(Lights, AGlowLightsOthersWhereSomeLightThrowsShadows) {
  struct Case {
    const char* what;
    bool measured, said;
    std::function<void(Package&)> lights;
    bool throws = true;  // on others
  };
  const auto lamp = [](K kind, bool casts) {
    return [=](Package& s) { light_of(s, s.light(0, kind)).casts_shadows = casts; };
  };
  for (const Case& c : {Case{"alone", true, false, [](Package&) {}}, Case{"a sun that casts", true, false, lamp(K::Directional, true)}, Case{"a sun that casts none", false, true, lamp(K::Directional, false)},
                        Case{"an environment that casts none", false, true, lamp(K::Environment, false)}, Case{"a sky that casts", true, false, lamp(K::Sky, true)},
                        Case{"an automatic fill beside a sun that casts none", true, false, [&](Package& s) { automatic(s), lamp(K::Directional, false)(s); }},
                        Case{"a sun that casts none, and it lights nothing by its own word", false, false, lamp(K::Directional, false), false}})
    for (const bool shines : {true, false}) {
      Package s;
      s.camera();
      s.base(1, P::Translation, constant({0, 0, 5}));
      const auto floor = s.mesh(0), lantern = s.mesh(0);
      s.base(floor, P::Scale, constant({6, 6, 1}));
      s.base(lantern, P::Translation, constant({0, 0, 1}));
      s.pkg->composition->nodes[lantern]->kind.AsSurface()->lights_others = c.throws ? 1 : 0;
      if (shines) s.base(lantern, P::Emission, constant({.01, .01, .008}));
      s.t().root = s.frames(1);
      c.lights(s);
      ir::Diagnostics said;
      const auto b = ir::build_package(s.wire(), said);
      ASSERT_TRUE(b) << c.what << messages(said);
      const auto package = ir::parse_container(b->file, ir::Verify::Full, said);
      ASSERT_TRUE(package) << c.what << messages(said);
      const auto& baked = *package->package()->baked();
      const bool asked = c.measured && (shines || std::string_view(c.what) == "a sky that casts" || std::string_view(c.what).starts_with("an automatic"));
      EXPECT_EQ(baked.sent_light() != nullptr, asked) << c.what << shines;
      EXPECT_EQ(said.contains("GLOW_LIGHTS_NOTHING"), c.said && shines) << c.what << messages(said);
      EXPECT_FALSE(said.has_errors());
      if (asked && shines)
        EXPECT_TRUE(std::ranges::any_of(*baked.sent_light()->lights(), [](const S::SentLightKey* k) { return k->of() == S::SentLightOf::Glow || k->of() == S::SentLightOf::Shine; })) << c.what;
    }
}

// With suns alone an eighth of what they give comes from far off as well, in a clear sky's colour. Beside a fill that the author
// states it does not: that is then all there is from far off.
TEST(Lights, AStatedFillStandsBesideAnAutomaticOneInThePlaceOfDaylight) {
  std::array<double, 3> got[2]{};
  for (const bool stated : {false, true}) {
    Package s;
    s.camera();  // it sees one floor in the open, which gets nothing from itself
    s.base(1, P::Translation, constant({0, 0, 5}));
    s.mesh(0);
    s.t().root = s.frames(1);
    s.base(s.light(), P::Illuminance, constant({8}));
    automatic(s);
    if (stated) {
      const auto mine = s.light(0, K::Fill);
      s.base(mine, P::LightColor, constant({0.5, 0.25, 0.125}));
      s.base(mine, P::Illuminance, constant({2}));
    }
    const auto b = build(s);
    ASSERT_TRUE(b) << (b ? "" : refusal(s));
    const auto bytes = frame(*b);
    const S::Tier1Section& t = *root(bytes).tier1();
    ASSERT_EQ(t.fill() != nullptr, stated);
    if (stated) is_light(of(*t.fill()->values()->Get(0)), {1, .5, .25});
    if (t.sent()) got[stated] = sent_at(*t.sent(), {0, 0, -5}, {0, 0, 1});
  }
  const auto sky = ir::to_light(kDaylightColor);
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(got[0][k], kDaylight * 8 / std::numbers::pi * sky[k], 1e-3);
    EXPECT_NEAR(got[1][k], 0, 1e-6);
  }
}

// What was measured is kept by what the measuring read: the same numbers to the bit, whoever builds, for no ray; and another scene's
// are never taken for it. `moves`: a thing goes over the floor, so the moments are chosen as it is measured.
TEST(Lights, WhatWasMeasuredIsKeptByWhatWasRead) {
  struct Of {
    bool moves = false, writes = false, dims = false;
    double red = .8, aside = 0;
    std::function<void(Package&, std::uint32_t floor, std::uint32_t thing, std::uint32_t sun)> more = {};
  };
  const auto package = [](const Of& of) {
    Package s;
    s.camera();
    s.base(1, P::Translation, constant({of.aside, 0, 5}));
    const auto floor = s.mesh(0), thing = s.mesh(0);
    s.base(floor, P::Scale, constant({6, 6, 1}));
    s.base(thing, P::Translation, constant({0, 0, 1}));
    s.base(thing, P::BaseColor, constant({of.red, .2, .1}));
    if (of.moves) s.tween(thing, P::Translation, s.frames(16), constant({-1, 0, 1}), constant({3, 0, 1}));
    s.t().root = s.frames(16);
    const auto sun = s.light();
    s.base(sun, P::Illuminance, constant({of.dims ? 4. : 8.}));
    if (of.writes) s.base(s.path(0, unit_square()), P::Translation, constant({9, 9, 0}));  // flat, and no light falls on it
    if (of.more) of.more(s, floor, thing, sun);  // without a fill the build itself measures nothing
    auto b = build(s);
    EXPECT_TRUE(b) << (b ? "" : refusal(s));
    return b ? b->file : std::vector<std::uint8_t>{};
  };
  const auto read = [](const std::vector<std::uint8_t>& file) {
    ir::Diagnostics d;
    return ir::parse_container(file, ir::Verify::Full, d);
  };
  const auto same = [](const SentLight& a, const SentLight& b) {
    return a.places == b.places && a.reaches == b.reaches && a.near == b.near && a.frames == b.frames && a.numbers == b.numbers && a.gone == b.gone && a.lights.size() == b.lights.size();
  };
  for (const bool moves : {false, true}) {
    KeptSentLight kept;
    const auto measure = [&](const Of& of, bool with, bool* found = nullptr) {
      const auto file = package(of);
      const auto p = read(file);
      ir::Diagnostics d;
      SentLightOptions::Times t;
      const auto out = p ? bake_sent_light(*p, d, {.kept = with ? &kept : nullptr, .threads = 3, .most_places = 4, .still = 1024, .moving = 256, .times = &t}) : std::nullopt;
      EXPECT_TRUE(out) << messages(d);
      if (found) *found = t.kept;
      return out.value_or(SentLight{});
    };
    const Of of{.moves = moves};
    bool found = true;
    const SentLight afresh = measure(of, false), first = measure(of, true, &found);
    EXPECT_FALSE(found);
    EXPECT_TRUE(same(afresh, first));
    ASSERT_EQ(first.frames.size() > 1, moves);
    EXPECT_TRUE(same(afresh, measure(of, true, &found)));
    EXPECT_TRUE(found);
    // Something flat beside it moves the nodes' numbers, and nothing else.
    Of other = of;
    other.writes = true;
    EXPECT_TRUE(same(afresh, measure(other, true, &found)));
    EXPECT_TRUE(found);
    for (const Of& one : {Of{.moves = moves, .dims = true}, Of{.moves = moves, .red = .7}, Of{.moves = moves, .aside = .01}, Of{.moves = !moves}}) {
      EXPECT_TRUE(same(measure(one, false), measure(one, true, &found)));
      EXPECT_FALSE(found);
    }
    // Whatever else the rays read, each by itself.
    const auto based = [](P id, std::vector<double> v) { return [=](Package& s, std::uint32_t, std::uint32_t thing, std::uint32_t) { s.base(thing, id, constant(v)); }; };
    using N = std::uint32_t;
    for (const auto& [what, more] : std::vector<std::pair<const char*, decltype(Of::more)>>{
             {"its size", based(P::Scale, {1, 1.01, 1})},
             {"its turn", based(P::Rotation, {0, std::sin(.01), 0, std::cos(.01)})},
             {"its opacity", based(P::Opacity, {.99})},
             {"its metalness", based(P::Metalness, {.1})},
             {"its roughness", based(P::Roughness, {.4})},
             {"its glow", based(P::Emission, {.01, .01, .01})},
             {"how much that lights", [](Package& s, N, N thing, N) { s.base(thing, P::Emission, constant({.01, .01, .01})), s.pkg->composition->nodes[thing]->kind.AsSurface()->lights_others = .5; }},
             {"its shadow", [](Package& s, N, N thing, N) { s.pkg->composition->nodes[thing]->kind.AsSurface()->casts_shadows = false; }},
             {"its corners", [](Package& s, N, N thing, N) { s.pkg->composition->nodes[thing]->kind.AsSurface()->source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(s.ref(mesh_data({0, 0, 0, 1, 0, 0, 0, 1, .01}, {0, 1, 2}))); }},
             {"whom the sun lights", [](Package& s, N floor, N, N sun) {
                auto only = std::make_unique<S::ThingsT>();
                only->only = {floor};
                light_of(s, sun).lights = std::move(only);
              }},
             {"where the sun stands", [](Package& s, N, N, N sun) { s.base(sun, P::Rotation, constant({std::sin(.2), 0, 0, std::cos(.2)})); }},
             {"the sun's colour", [](Package& s, N, N, N sun) { s.base(sun, P::LightColor, constant({1, .9, .8})); }},
             {"a panel besides", [](Package& s, N, N, N) { s.base(panel(s, 100), P::Translation, constant({0, 0, 3})); }}}) {
      const Of one{.moves = moves, .more = more};
      EXPECT_TRUE(same(measure(one, false), measure(one, true, &found))) << what;
      EXPECT_FALSE(found) << what;
      EXPECT_TRUE(same(measure(one, false), measure(one, true, &found))) << what;
      EXPECT_TRUE(found) << what;
    }
    // Several at once: one measures, the others wait for it.
    const std::size_t before = kept.counts().found, held = kept.counts().held;
    const auto file = package({.moves = moves, .red = .5});
    const auto p = read(file);
    ASSERT_TRUE(p);
    std::array<std::optional<SentLight>, 4> got;
    {
      std::vector<std::jthread> all;
      for (auto& to : got)
        all.emplace_back([&] {
          ir::Diagnostics d;
          to = bake_sent_light(*p, d, {.kept = &kept, .threads = 2, .most_places = 4, .still = 1024, .moving = 256});
        });
    }
    for (const auto& g : got) EXPECT_TRUE(g && same(*got[0], *g));
    EXPECT_EQ(kept.counts().found, before + 3);
    EXPECT_EQ(kept.counts().held, held + 1);
  }
}

// A jump is where the whole picture is seen or lit otherwise than in the frame before: a cut of the camera, a lamp that is switched or
// stands elsewhere. An even way is none, however fast, nor where one begins or ends; nor does a body jump, wherever it goes.
TEST(SceneWatch, TheFramesAtWhichSomethingJumps) {
  using Jumps = std::vector<std::int64_t>;
  struct Case {
    const char* what;
    Jumps jumps;
    bool moves;  // what the light meets
    std::function<void(Package&, std::uint32_t thing, std::uint32_t sun)> make;
  };
  const auto from = [](Package& s, double frame, double before, double after) { return select(lt(s.b.time() * 60.0, s.b.constant(frame - .5)), s.b.constant(before), s.b.constant(after)); };
  // A sheet that leans by a number, though nothing of its node's own is another.
  const auto bends = [](Package& s, const E& by) {
    const auto x = s.b.param(0), y = s.b.param(1), z = s.b.param(2);
    auto& to = s.pkg->composition->nodes[s.surface(0, x, y, x * 0.0)]->kind.AsSurface()->bend = std::make_unique<S::ExprRefT>();
    to->outputs = {x.id, y.id, (z + x * by).id};
  };
  const std::vector<Case> cases{
      {"nothing", {}, false, [](Package&, std::uint32_t, std::uint32_t) {}},
      {"a formula steps", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::Translation, expr({from(s, 40, -1, 1).id, s.b.constant(0).id, s.b.constant(1).id})); }},
      {"on its way", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::Translation, expr({(from(s, 33, -1, 1) + s.b.time()).id, s.b.constant(0).id, s.b.constant(1).id})); }},
      {"fast and even", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::Translation, expr({(s.b.time() * 20.0).id, s.b.constant(0).id, s.b.constant(1).id})); }},
      {"it begins to move, and ends", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::Translation, expr({(min(max(s.b.time(), s.b.constant(.2)), s.b.constant(.7)) * 4.0).id, s.b.constant(0).id, s.b.constant(1).id})); }},
      {"it comes, and goes", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::Opacity, expr({(from(s, 20, 0, 1) - from(s, 64, 0, 1)).id})); }},
      {"it fades in", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::Opacity, expr({min(max(s.b.time() - .3, s.b.constant(0)), s.b.constant(1)).id})); }},
      {"another colour", {}, true, [&](Package& s, std::uint32_t thing, std::uint32_t) { s.base(thing, P::BaseColor, expr({from(s, 65, .1, .8).id, s.b.constant(.2).id, s.b.constant(.2).id})); }},
      {"it stands and bends", {}, true, [&](Package& s, std::uint32_t, std::uint32_t) { bends(s, s.b.time()); }},
      {"it bends by what another says", {}, true, [&](Package& s, std::uint32_t, std::uint32_t) {
         const auto other = s.group();
         s.base(other, P::Opacity, expr({(s.b.time() * .5).id}));
         auto r = std::make_unique<S::ReadT>();
         r->node = other, r->channel = S::ReadChannel::Property, r->property = P::Opacity;
         s.pkg->composition->reads.push_back(std::move(r));
         bends(s, s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)));
       }},
      {"the camera cuts", {32}, false, [&](Package& s, std::uint32_t, std::uint32_t) { s.base(1, P::Translation, expr({from(s, 32, 0, 2).id, s.b.constant(0).id, s.b.constant(5).id})); }},
      {"the sun is switched on", {31}, false, [&](Package& s, std::uint32_t, std::uint32_t sun) { s.base(sun, P::Illuminance, expr({from(s, 31, 0, 8).id})); }},
      {"the sun stands elsewhere", {27}, true, [&](Package& s, std::uint32_t, std::uint32_t sun) { s.base(sun, P::Rotation, expr({from(s, 27, 0, 1).id, s.b.constant(0).id, s.b.constant(0).id, from(s, 27, 1, 0).id})); }},
      {"it grows light", {}, false, [&](Package& s, std::uint32_t, std::uint32_t sun) { s.base(sun, P::Illuminance, expr({(s.b.time() * 8.0).id})); }}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    Package s;
    s.camera();
    s.base(1, P::Translation, constant({0, 0, 5}));
    const auto thing = s.mesh(0);
    s.base(thing, P::Translation, constant({0, 0, 1}));
    s.t().root = s.frames(80);
    const auto sun = s.light();
    s.base(sun, P::Illuminance, constant({8}));
    c.make(s, thing, sun);
    for (auto& n : s.pkg->composition->nodes) {  // what the case says in place of what was said before
      auto& held = n->properties;
      for (std::size_t i = 0; i < held.size(); ++i)
        if (std::any_of(held.begin() + std::ptrdiff_t(i) + 1, held.end(), [&](const auto& x) { return x->id == held[i]->id; })) held.erase(held.begin() + std::ptrdiff_t(i--));
      std::ranges::sort(held, {}, [](const auto& x) { return x->id; });
    }
    const auto b = build(s);
    ASSERT_TRUE(b) << refusal(s);
    const auto held = jumps(*b->container->package());
    EXPECT_EQ(Jumps(held.begin(), held.end()), c.jumps);
    const SceneWatch by_one = watch_scene(*b->container, 1), by_more = watch_scene(*b->container, 5);
    EXPECT_EQ(by_one.moved, by_more.moved);
    EXPECT_EQ(by_one.jumps, by_more.jumps);
    const SceneWatch whole = watch_scene(*b->container, 2, {}, nullptr, nullptr, false, true);
    EXPECT_EQ(by_one.moved, whole.moved);
    EXPECT_EQ(by_one.jumps, whole.jumps);
    ASSERT_EQ(by_one.moved.size(), 80u);
    EXPECT_EQ(std::ranges::any_of(by_one.moved, [](float x) { return x > 0; }), c.moves);
  }
  const std::vector<std::int64_t> at{4, 9};
  EXPECT_TRUE(jumps_between(at, 3, 4));
  EXPECT_TRUE(jumps_between(at, 4, 3));
  EXPECT_FALSE(jumps_between(at, 4, 8));
  EXPECT_FALSE(jumps_between(at, 9, 9));
  EXPECT_FALSE(jumps_between(at, 9, 12));
}

// Keep all non-row shader arguments constant. The watcher asks for no shading, only a call's identity.
struct Fixed : SurfaceAnswers {
  struct Same : Call {
    void at(std::span<const SurfacePoint>, std::span<SurfaceAnswer>) const override { ADD_FAILURE(); }
    std::shared_ptr<const Call> with(std::span<const Own>) const override { ADD_FAILURE(); return {}; }
  };
  std::shared_ptr<const Call> call(std::uint32_t, const EvaluatedScene&) override { return std::make_shared<Same>(); }
};

// What a shader answers comes of what was looked at before, and nobody asks it who finds what is kept: a film whose moments are chosen
// as it is measured is found again also where a shader glows.
TEST(Lights, WhatWasMeasuredWithAGlowingShaderIsFoundAgain) {
  struct Glows : SurfaceAnswers {
    struct One : Call {
      void at(std::span<const SurfacePoint>, std::span<SurfaceAnswer> to) const override {
        for (SurfaceAnswer& a : to) a = {true, {.2f, .2f, .2f}, {0, 0, 0}, {30, 12, 3}, .5f, 1, 10};
      }
      std::shared_ptr<const Call> with(std::span<const Own>) const override { return {}; }
    };
    std::shared_ptr<const Call> call(std::uint32_t, const EvaluatedScene&) override { return std::make_shared<One>(); }
  };
  Package s;
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  s.base(s.mesh(0), P::Scale, constant({8, 8, 1}));
  const auto ember = s.mesh(0), thing = s.mesh(0);
  const auto shader = s.shader(S::ShaderPoint::SurfaceMaterial, "Ember", "ember");
  s.pkg->composition->nodes[ember]->kind.AsSurface()->shader = shader;
  s.base(ember, P::Translation, constant({0, 0, 3})), s.base(ember, P::Rotation, constant({0, 1, 0, 0}));
  s.base(thing, P::BaseColor, constant({.9, .1, .1})), s.base(thing, P::Scale, constant({2, 2, 1}));
  s.tween(thing, P::Translation, s.frames(100), constant({-9, 0, 1}), constant({9, 0, 1}));
  s.t().root = s.frames(100);
  s.light();
  const auto b = build(s, [](ir::PackageBuild& pb) { add_shaders(pb, {{"Ember", {}}}); });
  ASSERT_TRUE(b) << refusal(s);
  KeptSentLight kept;
  std::array<std::optional<SentLight>, 2> out;
  std::array<SentLightOptions::Times, 2> t;
  for (std::size_t k = 0; k < 2; ++k) {
    ir::Diagnostics d;
    out[k] = bake_sent_light(*b->container, d, {.kept = &kept, .threads = 3, .answers = [](const auto&, const auto&) { return std::make_unique<Glows>(); }, .most_places = 4, .still = 1024, .moving = 256, .times = &t[k]});
    ASSERT_TRUE(out[k]) << messages(d);
  }
  EXPECT_GT(t[0].answers, 0u);
  EXPECT_GT(out[0]->frames.size(), 2u);
  EXPECT_FALSE(t[0].kept);
  EXPECT_TRUE(t[1].kept);
  EXPECT_EQ(out[0]->numbers, out[1]->numbers);
  EXPECT_EQ(out[0]->frames, out[1]->frames);
}

// Two copies in the same place take turns being the one of nonzero size. Neither tint changes
// in its own row. Only the shader arguments of the body that is there tell the frames apart.
TEST(SceneWatch, TheCopyOfNonzeroSizeGivesItsShaderArguments) {
  for (const bool formula : {false, true}) {
    SCOPED_TRACE(formula);
    Rows s;
    s.t().root = s.frames(4);
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    const auto table = s.table(2);
    s.constants(table, "tint", Kind::Number, 1, {.25f, .75f});
    const auto first = select(lt(s.b.time() * 60.0, s.b.constant(1.5)), s.b.constant(1), s.b.constant(0));
    s.formula(table, "size", {select(lt(s.b.param(0), s.b.constant(.5)), first, s.b.constant(1) - first)});
    if (formula) s.formula(table, "mixed", {s.b.column(s.reads(table, 0)) * .5});
    S::CopiesT c;
    c.table = table, c.size = 1;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const auto tile = s.mesh(s.add(std::move(k), 0, "Copies"));
    const auto shader = s.shader(S::ShaderPoint::SurfaceMaterial, "Tile", "tile");
    s.pkg->composition->nodes[tile]->kind.AsSurface()->shader = shader;
    const auto tint = s.shader_value(shader, "tint", {0});
    s.pkg->composition->nodes[tint]->properties.clear();
    const auto zero = s.b.constant(0).id;
    s.base(tint, P::ShaderElement, expr({s.b.column(s.reads(table, formula ? 2 : 0)).id, zero, zero, zero}));
    const auto b = build(s, [](ir::PackageBuild& pb) { add_shaders(pb, {{"Tile", {shader_field("tint", S::ShaderFieldType::Float)}}}); });
    ASSERT_TRUE(b) << refusal(s);
    const auto watched = watch_scene(*b->container, 1, [](const auto&, const auto&) { return std::make_unique<Fixed>(); });
    EXPECT_EQ(watched.moved, (std::vector<float>{0, 0, 1e-6f, 0}));
  }
}

// A colour changes at a different instant for each copy, including the last one of a short group of rows.
// Even at a boundary between stretches of frames the change belongs to just that row and frame.
void watch_property(P property) {
  SCOPED_TRACE(S::EnumNamePropertyId(property));
  Rows s;
  s.t().root = s.frames(70);
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  constexpr std::uint32_t n = 131;
  const auto table = s.table(n);
  std::vector<float> when(n, 100);
  when.front() = 7, when[65] = 32, when.back() = 65;
  s.constants(table, "when", Kind::Number, 1, when);
  s.formula(table, "place", {s.b.param(0), s.b.constant(0), s.b.constant(0)}, Kind::Place);
  S::CopiesT c;
  c.table = table, c.place = 1;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const auto tile = s.mesh(s.add(std::move(k), 0, "Copies"));
  const E at = s.b.column(s.reads(table, 0));
  const E red = select(lt(s.b.time() * 60.0 + .5, at), s.b.constant(.25), s.b.constant(.75));
  s.pkg->composition->nodes[tile]->domain = S::RadiometricDomain::SceneReferred;
  const auto zero = s.b.constant(0).id;
  if (property == P::ShaderElement) {
    const auto shader = s.shader(S::ShaderPoint::SurfaceMaterial, "Stone", "stone"), v = s.shader_value(shader, "rough", {0});
    s.pkg->composition->nodes[tile]->kind.AsSurface()->shader = shader;
    s.pkg->composition->nodes[v]->properties.clear();
    s.base(v, property, expr({red.id, zero, zero, zero}));
  } else if (property == P::Emission || property == P::BaseColor) s.base(tile, property, expr({red.id, zero, zero}));
  else s.base(tile, property, expr({red.id}));
  const auto b = build(s, [&](ir::PackageBuild& pb) {
    if (property == P::ShaderElement) add_shaders(pb, {{"Stone", {shader_field("rough", S::ShaderFieldType::Float)}}});
  });
  ASSERT_TRUE(b) << refusal(s);
  const bool shader = property == P::ShaderElement;
  std::vector<float> changes(70);
  changes[7] = changes[32] = changes[65] = shader ? 1e-6f : property == P::Emission ? 2.f / 3 : .5f;
  for (const unsigned workers : {1, 4}) {
    const auto watched = watch_scene(*b->container, workers, [](const auto&, const auto&) { return std::make_unique<Fixed>(); });
    EXPECT_TRUE(watched.jumps.empty());  // a jump is the camera's or a light's
    EXPECT_EQ(watched.moved, changes);
  }
}

TEST(SceneWatch, EachCopyChangesWhenItsOwnColumnSays) {
  for (const auto p : {P::BaseColor, P::Roughness, P::Opacity, P::Emission, P::ShaderElement}) watch_property(p);
}

// The look of copies is read from a field that a shader makes, and nothing but a number given to that shader changes: the processor has no
// texels to compare, but it is a change of the copies, in whichever stretch of frames.
TEST(SceneWatch, CopiesChangeWithWhatMakesTheFieldTheyRead) {
  Rows s;
  s.t().root = s.frames(70);
  s.base(s.camera(), P::Translation, constant({0, 0, 9}));
  const auto table = s.table(3);
  s.constants(table, "x", Kind::Number, 1, {.1f, .5f, .9f});
  s.formula(table, "place", {s.b.param(0), s.b.constant(0), s.b.constant(0)}, Kind::Place);
  const auto field = s.made_grid();
  const auto much = s.shader_value(s.pkg->composition->nodes[field]->kind.AsSampledField()->columns.back()->maker, "much", {0});
  s.pkg->composition->nodes[much]->properties.clear();
  const auto zero = s.b.constant(0).id;
  s.base(much, P::ShaderElement, expr({select(lt(s.b.time() * 60.0, s.b.constant(32.5)), s.b.constant(.2), s.b.constant(.6)).id, zero, zero, zero}));
  S::CopiesT c;
  c.table = table, c.place = 1;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const auto tile = s.mesh(s.add(std::move(k), 0, "Copies"));
  s.pkg->composition->nodes[tile]->domain = S::RadiometricDomain::SceneReferred;
  s.base(tile, P::Roughness, expr({s.b.field(nullptr, s.reads(field, 0), std::array{s.b.column(s.reads(table, 0)), s.b.constant(0)}).id}));
  const auto b = build(s, [](ir::PackageBuild& pb) { add_shaders(pb, {{"Maker", {shader_field("much", S::ShaderFieldType::Float)}}}); });
  ASSERT_TRUE(b) << refusal(s);
  std::vector<float> changes(70);
  changes[33] = .02f;
  EXPECT_EQ(watch_scene(*b->container, 1).moved, changes);
  EXPECT_EQ(watch_scene(*b->container, 4).moved, changes);
  EXPECT_EQ(watch_scene(*b->container, 2, {}, nullptr, nullptr, false, true).moved, changes);
}

// A scene in which only what stands still for the whole film is another finds the watch of the one before; one that moves otherwise doesn't.
TEST(SceneWatch, IsFoundAgainWhereNothingThatMovesIsAnother) {
  struct Of {
    std::array<double, 3> still{.5, .5, .5}, moves{.2, .4, .8};
    double far = 2, glow = 0, paint = .5, behind = 0;
    bool turns_red = false, paint_turns = false;
  };
  KeptSentLight kept;
  const auto watch = [&](const Of& of, bool look = true) {
    Package s;
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    const auto still = s.mesh(0), moves = s.mesh(0);
    s.base(still, P::BaseColor, constant({of.still[0], of.still[1], of.still[2]}));
    if (of.glow > 0) s.base(still, P::Emission, constant({of.glow, of.glow, of.glow}));
    s.base(moves, P::BaseColor, constant({of.moves[0], of.moves[1], of.moves[2]}));
    s.base(moves, P::Translation, expr({(s.b.time() * of.far).id, s.b.constant(0).id, s.b.constant(1).id}));
    light_of(s, s.light()).casts_shadows = false;  // so that nothing is measured, not of what shines either
    const auto shader = s.shader(S::ShaderPoint::SurfaceMaterial, "Crate", "crate"), paint = s.shader_value(shader, "paint", {of.paint, .2, .2, 1});
    s.pkg->composition->nodes[s.mesh(0)]->kind.AsSurface()->shader = shader;
    if (of.paint_turns) s.tween(paint, P::ShaderElement, s.frames(40), constant({.5, .2, .2, 1}), constant({1, 0, 0, 1}));
    s.pkg->composition->background = std::make_unique<S::Vec3>(of.behind, 0, 0);
    if (of.turns_red) s.tween(still, P::BaseColor, s.frames(40), constant({.5, .5, .5}), constant({1, 0, 0}));
    s.t().root = s.frames(80);
    const auto b = build(s, [](ir::PackageBuild& pb) { add_shaders(pb, {{"Crate", {shader_field("paint", S::ShaderFieldType::Float, 4)}}}); });
    EXPECT_TRUE(b) << refusal(s);
    if (!b) return SceneWatch{};
    const SceneWatch out = watch_scene(*b->container, 2, {}, nullptr, look ? &kept : nullptr), own = watch_scene(*b->container, 2);
    EXPECT_EQ(out.moved, own.moved);
    EXPECT_EQ(out.jumps, own.jumps);
    return out;
  };
  const SceneWatch first = watch({});
  EXPECT_EQ(kept.counts().watches, 1u);
  EXPECT_EQ(watch({.still = {1, 0, 0}}).moved, first.moved);
  watch({.moves = {0, 1, 0}}), watch({.glow = 2}), watch({.paint = .9}), watch({.behind = .3});
  EXPECT_EQ(kept.counts().watches, 1u);
  EXPECT_NE(watch({.far = 3}).moved, first.moved);
  EXPECT_EQ(kept.counts().watches, 2u);
  EXPECT_NE(watch({.turns_red = true}).moved, first.moved);
  watch({.still = {0, 1, 0}, .turns_red = true});  // by its base before the clip that turns it
  EXPECT_EQ(kept.counts().watches, 4u);
  watch({.paint_turns = true});  // what a shader is asked with changes: its surface is another then
  EXPECT_EQ(kept.counts().watches, 5u);
}

// How far a camera goes counts against how far away the things are that it sees: over a wide scene one that flies half a metre a frame goes
// evenly, and one that is suddenly ten metres on is a cut.
TEST(SceneWatch, ACameraThatFliesFastOverAWideSceneStillCuts) {
  using Jumps = std::vector<std::int64_t>;
  const auto made = [](double leaps) {
    Package s;
    const auto eye = s.camera();
    const auto cut = select(lt(s.b.time() * 60.0, s.b.constant(32 - .5)), s.b.constant(0), s.b.constant(leaps));
    s.base(eye, P::Translation, expr({(s.b.time() * 30.0 + cut).id, s.b.constant(0).id, s.b.constant(60).id}));
    for (const double x : {-20., 0., 20., 40.}) {
      const auto n = s.mesh(0);
      s.base(n, P::Translation, constant({x, 0, 1})), s.base(n, P::Scale, constant({8, 8, 8}));
    }
    s.t().root = s.frames(80);
    s.light();
    return build(s);
  };
  for (const double leaps : {0., 10.}) {
    const auto b = made(leaps);
    ASSERT_TRUE(b);
    const Jumps cuts = leaps > 0 ? Jumps{32} : Jumps{};
    const auto held = jumps(*b->container->package());
    EXPECT_EQ(Jumps(held.begin(), held.end()), cuts);
    EXPECT_EQ(watch_scene(*b->container, 2).jumps, cuts);                             // with the bodies
    EXPECT_EQ(watch_scene(*b->container, 2, {}, nullptr, nullptr, true).jumps, cuts);  // and by the camera and the lights alone
  }
}

// A view through another camera goes by that camera's cuts and not by the film's, and the film not by its.
TEST(SceneWatch, AViewHasTheJumpsOfItsOwnCamera) {
  using Jumps = std::vector<std::int64_t>;
  Package s;
  const auto film = s.camera();
  const auto cut = [&](std::uint32_t camera, double frame) {
    s.base(camera, P::Translation, expr({select(lt(s.b.time() * 60.0, s.b.constant(frame - .5)), s.b.constant(0), s.b.constant(2)).id, s.b.constant(0).id, s.b.constant(5).id}));
  };
  cut(film, 32);
  s.mesh(0);
  s.t().root = s.frames(80);
  const auto other = s.camera();
  cut(other, 50);
  S::ViewT v;
  v.camera = other, v.size = std::make_unique<S::Vec2>(4, 3);
  const auto shown = s.view(std::move(v));
  s.paint_with(s.path(0, unit_square()), true, s.video_paint(shown));
  const auto b = build(s);
  ASSERT_TRUE(b) << refusal(s);
  const auto own = jumps(*b->container->package());
  EXPECT_EQ(Jumps(own.begin(), own.end()), Jumps{32});
  ir::Diagnostics d;
  const auto bytes = view_scene(*b->container->package(), shown, d);
  ASSERT_TRUE(bytes);
  const auto its = jumps(*S::GetScenePackage(bytes->data()));
  EXPECT_EQ(Jumps(its.begin(), its.end()), Jumps{50});
}

// What a thing sends on is where the thing is: where it leaps it goes over from one frame to the next, and before and after it keeps still.
// A lamp's light is sent back from the frame at which it comes on.
TEST(SentLight, WhatIsSentOnJumpsWithTheThing) {
  const auto light = [](bool switched, double red) {
    Package s;
    s.camera();
    s.base(1, P::Translation, constant({0, 0, 5}));
    const auto floor = s.mesh(0), thing = s.mesh(0);
    s.base(floor, P::Scale, constant({6, 6, 1}));
    s.base(thing, P::BaseColor, constant({red, .1, .1}));
    const E t = s.b.time() * 60.0, late = lt(s.b.constant(36.5), t);
    s.base(thing, P::Translation, switched ? constant({0, 0, 1}) : expr({select(late, s.b.constant(2), s.b.constant(-2)).id, s.b.constant(0).id, s.b.constant(1).id}));
    s.t().root = s.frames(64);
    const auto sun = s.light();
    s.base(sun, P::Illuminance, switched ? expr({select(late, s.b.constant(8), s.b.constant(0)).id}) : constant({8}));
    automatic(s);
    auto b = build(s);
    EXPECT_TRUE(b) << (b ? "" : refusal(s));
    return b;
  };
  {
    const auto b = light(false, .9);
    ASSERT_TRUE(b);
    std::string error;
    const auto sent = held_sent_light(*b->container, error);
    ASSERT_TRUE(sent) << error;
    ASSERT_GT(sent->frames.size(), 1u);
    const auto e = evaluator(*b);
    const auto at = [&](std::int64_t time) {
      const auto [one, next, share] = sent->between(e->grid(), time);
      std::vector<float> out;
      for (std::size_t l = 0; l < sent->lights.size(); ++l)
        for (std::size_t k = 0; k < sent->places.size(); ++k)
          for (std::size_t c = 0; c < 3; ++c)
            for (std::size_t x = 0; x < SentLight::kNumbers; ++x) {
              const float a = sent->at(one, l, k)[c][x], z = sent->at(next, l, k)[c][x];
              out.push_back(a + (z - a) * float(share));
            }
      return out;
    };
    const auto before = at(0), after = at(e->grid().frame_start(63));
    EXPECT_NE(before, after);
    for (const std::int64_t f : {1, 20, 35, 36}) EXPECT_EQ(at(e->grid().frame_start(f)), before) << f;
    for (const std::int64_t f : {37, 38, 50, 62}) EXPECT_EQ(at(e->grid().frame_start(f)), after) << f;
  }
  {
    const auto b = light(true, .9);
    ASSERT_TRUE(b);
    std::string error;
    const auto sent = held_sent_light(*b->container, error);
    ASSERT_TRUE(sent) << error;
    EXPECT_EQ(sent->frames.size(), 1u);  // for each lux it is the same all the while
    float most = 0;
    for (std::size_t k = 0; k < sent->places.size(); ++k) most = std::max(most, sent->at(0, 0, k)[0][0]);
    EXPECT_GT(most, .001F);
  }
}

// What there is no room for is measured again.
TEST(Lights, WhatWasMeasuredGoesWhereThereIsNoRoom) {
  KeptSentLight kept(1000);
  const auto of = [](int k) { return ir::blake3(std::array{std::uint8_t(k)}); };
  const auto result = [] {
    SentLight of;
    of.numbers.resize(10);
    return std::make_shared<const SentLight>(of);
  }();
  for (int k = 0; k < 4; ++k) kept.keep(of(k), {-1, result});
  EXPECT_FALSE(kept.find(of(0)));
  EXPECT_TRUE(kept.find(of(3)));
  EXPECT_EQ(kept.counts().held, 1u);
}

// A sky is what is stated, whatever stands beside it: what things keep off of it is told apart (scene::Around).
TEST(Lights, ASkyIsWholeBesideAFillToo) {
  for (const auto kind : {K::Sky, K::Environment})
    for (const bool filled : {false, true}) {
      Package s;
      stage(s);
      const auto n = s.light(0, kind);
      s.base(n, P::LightColor, constant({0.4, 0.62, 1}));
      s.base(n, P::Illuminance, constant({2}));
      if (kind == K::Sky) s.base(n, P::HorizonColor, constant({0.72, 0.84, 1})), s.base(n, P::GroundColor, constant({0.1, 0.2, 0.3}));
      light_of(s, n).casts_shadows = false;
      if (filled) s.base(s.light(0, K::Fill), P::Illuminance, constant({1}));
      const auto b = build(s);
      ASSERT_TRUE(b);
      const auto bytes = frame(*b);
      const S::Tier1Section& t = *root(bytes).tier1();
      ASSERT_EQ(t.fill() != nullptr, filled);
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
      {K::Directional, set(&S::LightT::width, 1.0), "a window far away"},
      {K::Sky, set(&S::LightT::width, 1.0), "states a size"},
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
      {K::Rectangle, [](Package& s, std::uint32_t) { automatic(s), automatic(s); }, "a second automatic Fill"},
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
  with("states inside_share, which nothing draws yet", [](Package& s, std::uint32_t n, S::SurfaceT&) { s.base(n, P::InsideShare, constant({0})); });
  with("coat is a Surface's", [](Package& s, std::uint32_t, S::SurfaceT&) { s.base(s.light(0, K::Directional), P::Coat, constant({1})); });
  with("sheen_roughness is a Surface's", [](Package& s, std::uint32_t, S::SurfaceT&) { s.base(s.light(0, K::Directional), P::SheenRoughness, constant({1})); });
  with("light_specular is a Light's", [](Package& s, std::uint32_t n, S::SurfaceT&) { s.base(n, P::LightSpecular, constant({0})); });
  with("specular is a Surface's", [](Package& s, std::uint32_t, S::SurfaceT&) { s.base(s.light(0, K::Directional), P::Specular, constant({0})); });
  with("is a strand of hair", [](Package&, std::uint32_t, S::SurfaceT& x) { x.strand = true; });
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

// Light round the horizon alone, as the red of a low sun's sky nearly is, gives an open floor what it does and no more.
TEST(Lights, AFloorGetsNoMoreThanASkyAtTheHorizonGives) {
  constexpr std::uint32_t kW = 256, kH = 128, kBand = 8;
  std::vector<std::uint16_t> v(kW * kH * 3);
  std::fill(v.begin() + (kH / 2 - kBand) * kW * 3, v.begin() + kH / 2 * kW * 3, std::uint16_t(0x3C00));
  const auto bytes = half_data(kW, kH, v);
  const auto [overhead, horizon, ground] = as_sky(sky_parts(*flatbuffers::GetRoot<S::ImageData>(bytes.data()), {}), {1, 0, 0, 0, 1, 0, 0, 0, 1});
  // The mean of the radiance times the height over the upper half: of the band, and of the line between the two colours.
  const double top = std::sin(std::numbers::pi * kBand / kH), want = top * top / 2;
  EXPECT_NEAR(horizon[0] / 6 + overhead[0] / 3, want, .05 * want);
  EXPECT_NEAR((horizon[0] + overhead[0]) / 2, top, .05 * top);
  EXPECT_NEAR(ground[0], 0, 1e-9);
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
  light.add(0, {0, 0, 0}, [&](std::uint32_t i) -> const EvaluatedNode& { return at.nodes[i]; }, [&](std::uint32_t i) -> const Mat4& { return at.nodes[i].world; });
  const FrameLight got = light.done();
  EXPECT_EQ(got.picture.at(0).color, (Floats{3, 1.5, .75}));
  const ir::SkyValue& sky = got.sky.at(0);
  for (const Floats& side : {sky.overhead, sky.horizon, sky.ground}) is_light(side, {1, .5, .25}, 6);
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
    for (const char* what : {"is one of 65 lamps that shine at frame 0", "\"lamp0\", \"lamp1\"", "\"lamp7\" and 57 more", "room for 64"})
      EXPECT_NE(said.find(what), std::string::npos) << said;
  }
}

TEST(Lights, LampsWithoutANameAreRefusedByTheLinesThatMadeThem) {
  Package s;
  stage(s, 30);
  for (std::uint32_t k = 0; k <= ir::kMostLamps; ++k) {
    const auto n = panel(s, 100);
    s.pkg->composition->nodes[n]->provenance = at_line(k < 2 ? 41 + k : 50);  // the others by one loop
  }
  s.t().root = s.frames(30);
  const std::string said = refusal(s);
  EXPECT_NE(said.find("(scene.py:41, scene.py:42, scene.py:50 makes 63)"), std::string::npos) << said;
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

// What a Cutter took from a body sends no light on and is in none's way, and the face that it leaves does as any skin: an orange block that
// is cut lights its surroundings as one that was made as large as what is left, whatever shape cuts it there.
TEST(SentLight, ABodyThatIsCutSendsOnWhatIsLeftOfIt) {
  const auto sent = [](std::optional<S::CutterShape> by, double until, std::array<double, 3> inside = {.9, .4, .05}, bool of = false) {
    Package s;
    const auto eye = s.camera();
    s.base(eye, P::Translation, constant({0, 0, 9}));
    const auto block = [&](std::array<double, 3> low, std::array<double, 3> high, std::vector<double> color) {
      std::vector<double> p;
      for (int k = 0; k < 8; ++k)
        for (std::size_t a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? high[a] : low[a]);
      const auto n = s.mesh(0);
      s.resources.back() = mesh_data(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5});
      s.pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      s.base(n, P::BaseColor, constant(color));
      return n;
    };
    block({-6, -4, -1}, {6, 4, 0}, {.7, .7, .7});
    block({1.4, -1.5, 0}, {1.6, 1.5, 2.5}, {.7, .7, .7});  // which the cut faces
    const auto solid = block({-1, -1, 0}, {until, 1, 2}, {.9, .4, .05});
    s.pkg->composition->nodes[solid]->kind.AsSurface()->body = true;
    if (by) {
      S::CutterT c;
      c.shape = *by;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      const auto cutter = s.add(std::move(k), 0, "Cutter");
      const double size = *by == S::CutterShape::Box ? 10 : 2000;
      if (*by == S::CutterShape::HalfSpace) s.base(cutter, P::Rotation, constant({.5, .5, .5, .5})), s.base(cutter, P::Translation, constant({.2, 0, 0}));  // its z along x
      else s.base(cutter, P::Scale, constant({size, size, size})), s.base(cutter, P::Translation, constant({.2 + size / 2, 0, 0}));
      s.pkg->composition->nodes[solid]->cut_by = {cutter};
      s.base(solid, P::CutColor, constant(of ? std::vector<double>{1, 0, 0} : std::vector<double>{inside[0], inside[1], inside[2]}));
    }
    if (of) {  // by an Inside, which goes before CutColor
      S::NodeKindUnion k;
      k.Set(S::InsideT{});
      const auto in = s.add(std::move(k), 0, "Inside");
      s.shader_value(in, "color", {inside[0], inside[1], inside[2]});
      s.pkg->composition->nodes[solid]->kind.AsSurface()->inside = in;
    }
    s.base(s.light(0, K::Sky), P::Illuminance, constant({1}));
    s.t().root = s.frames(1);
    const auto b = build(s);
    ir::Diagnostics d;
    const auto open = b ? ir::parse_container(b->file, ir::Verify::Full, d) : std::nullopt;
    // So few points that the same are drawn for all: one more or less, by a rounding, draws the others anew.
    const auto out = open ? bake_sent_light(*open, d, {.threads = 4, .most_places = 1, .still = 18432}) : std::nullopt;
    EXPECT_TRUE(out && out->places.size() == 1) << messages(d);
    return out ? out->numbers : std::vector<SentLight::Place>{};
  };
  // By the light of the sky, how far two are from each other, as a part of the one.
  const auto apart = [](const std::vector<SentLight::Place>& a, const std::vector<SentLight::Place>& b) {
    double off = 0, all = 0;
    for (std::size_t i = 0; i < 3 && i < std::min(a.size(), b.size()); ++i)
      for (std::size_t c = 0; c < 3; ++c)
        for (std::size_t k = 0; k < 4; ++k) off += std::abs(double(a[i][c][k] - b[i][c][k])), all += std::abs(double(b[i][c][k]));
    return off / all;
  };
  const auto made = sent(std::nullopt, .2), whole = sent(std::nullopt, 1);
  EXPECT_GT(apart(whole, made), .05);
  for (const auto by : {S::CutterShape::HalfSpace, S::CutterShape::Box, S::CutterShape::Ball, S::CutterShape::Cylinder}) EXPECT_LT(apart(sent(by, 1), made), .01) << S::EnumNameCutterShape(by);
  const auto blue = sent(S::CutterShape::HalfSpace, 1, {0, 0, 1});
  EXPECT_GT(apart(blue, made), .01) << "the face is in the colour that the body has inside";
  EXPECT_LT(apart(sent(S::CutterShape::HalfSpace, 1, {0, 0, 1}, true), blue), 1e-6);
}

// A floor under a ceiling, both grey and as good as without an end. What casts no shadow keeps no light off and still sends on what falls on it:
// the floor under such a ceiling gets all of an even sky and what the ceiling sends back of that, c f / (1 - c f). Where the sky casts none, the ceiling
// gets all of it from below, too: c (1 + f) / (1 - c f). A sun is as the first of the two, whichever casts none. With shadows it is dark in there.
// What the scene doesn't light is not among it at all.
TEST(SentLight, WhatCastsNothingIsInNoLightsWayAndSendsItsOwnOn) {
  enum class Ceiling { Casts, Not, Unlit };
  const auto sent = [](K kind, Ceiling ceiling, bool light) {
    Package s;
    const auto eye = s.camera();
    s.base(eye, P::Translation, constant({0, 0, 9}));
    const auto slab = [&](double low, double high) {
      std::vector<double> p;
      for (int k = 0; k < 8; ++k)
        for (int a = 0; a < 3; ++a) p.push_back(a == 2 ? ((k >> a & 1) ? high : low) : (k >> a & 1) ? 5000 : -5000);
      const auto n = s.mesh(0);
      s.resources.back() = mesh_data(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5});
      s.pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      s.base(n, P::BaseColor, constant({.5, .5, .5})), s.base(n, P::Specular, constant({0}));
      return n;
    };
    slab(-1, 0);
    const auto above = slab(50, 51);
    s.pkg->composition->nodes[above]->kind.AsSurface()->casts_shadows = ceiling == Ceiling::Casts;
    if (ceiling == Ceiling::Unlit) s.pkg->composition->nodes[above]->domain = S::RadiometricDomain::DisplayReferred;
    const auto n = s.light(0, kind);
    light_of(s, n).casts_shadows = light;
    s.base(n, P::Illuminance, constant({1}));
    s.t().root = s.frames(1);
    const auto b = build(s);
    ir::Diagnostics d;
    const auto open = b ? ir::parse_container(b->file, ir::Verify::Full, d) : std::nullopt;
    const auto out = open ? bake_sent_light(*open, d, {.threads = 4, .most_places = 1}) : std::nullopt;
    EXPECT_TRUE(out && out->places.size() == 1) << messages(d);
    double all = 0;  // where nothing near is in the way: the first number and the one along the normal
    for (std::size_t l = 0; out && l < out->lights.size(); ++l)
      if (const auto of = out->lights[l].of; kind == K::Directional ? of == SentLight::Of::Lamp : of == SentLight::Of::Overhead || of == SentLight::Of::Horizon || of == SentLight::Of::Ground)
        all += double(out->numbers[l][1][0] + out->numbers[l][1][3]);
    return all;
  };
  const double c = .5, round = 1 / (1 - c * c);
  EXPECT_LT(sent(K::Environment, Ceiling::Casts, true), .02);
  EXPECT_NEAR(sent(K::Environment, Ceiling::Not, true), c * c * round, .02);
  EXPECT_NEAR(sent(K::Environment, Ceiling::Casts, false), c * (1 + c) * round, .02);
  EXPECT_NEAR(sent(K::Environment, Ceiling::Not, false), c * (1 + c) * round, .02);
  EXPECT_LT(sent(K::Environment, Ceiling::Unlit, true), .02);
  EXPECT_LT(sent(K::Directional, Ceiling::Casts, true), .01);
  EXPECT_NEAR(sent(K::Directional, Ceiling::Not, true), c * c * round * std::numbers::inv_pi, .01);
  EXPECT_NEAR(sent(K::Directional, Ceiling::Casts, false), c * c * round * std::numbers::inv_pi, .01);
}

// Copies that shine by their rows send that light on, each its own, as so many things that shine alike do; and as open as its row has it, so
// that one which doesn't show sends none.
TEST(SentLight, EachCopyShinesOnByItsOwnRow) {
  const auto sent = [](bool copies, std::vector<float> opacity = {}) {
    Rows s;
    s.t().root = s.frames(1);
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    s.base(s.light(0, K::Sky), P::Illuminance, constant({1}));
    const auto sheet = [&](std::uint32_t parent, std::vector<double> p, std::vector<double> color) {
      const auto n = s.mesh(parent);
      s.resources.back() = mesh_data(p, {0, 1, 2, 0, 2, 3});
      s.pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      s.pkg->composition->nodes[n]->kind.AsSurface()->double_sided = true;
      s.base(n, P::BaseColor, constant(color));
      return n;
    };
    sheet(0, {-5, -4, 0, 5, -4, 0, 5, 4, 0, -5, 4, 0}, {.7, .7, .7});
    const std::vector<double> small{-.5, -.5, 0, .5, -.5, 0, .5, .5, 0, -.5, .5, 0};
    const std::vector<float> at{-2, 0, 1, 2, 0, 1}, glow{30, 3, 0, 0, 3, 30};
    if (copies) {
      const auto rows = s.table(2);
      s.constants(rows, "at", Kind::Place, 3, at), s.constants(rows, "glow", Kind::Light, 3, glow);
      if (!opacity.empty()) s.constants(rows, "opacity", Kind::Number, 1, opacity);
      S::CopiesT c;
      c.table = rows, c.place = 0;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      const auto one = sheet(s.add(std::move(k), 0, "Copies"), small, {.2, .2, .2});
      s.base(one, P::Emission, expr({s.b.column(s.reads(rows, 1, 0)).id, s.b.column(s.reads(rows, 1, 1)).id, s.b.column(s.reads(rows, 1, 2)).id}));
      if (!opacity.empty()) s.base(one, P::Opacity, expr({s.b.column(s.reads(rows, 2, 0)).id}));
      // Roughness alone is unknown on the processor. The glow and the places are still known.
      const auto field = s.made_grid();
      const E x = s.b.column(s.reads(rows, 0));
      s.base(one, P::Roughness, expr({s.b.field(nullptr, s.reads(field, 0), std::array{x, s.b.constant(0)}).id}));
    } else {
      for (std::size_t k = 0; k < 2; ++k) {
        const auto one = sheet(0, small, {.2, .2, .2});
        s.base(one, P::Translation, constant({at[3 * k], at[3 * k + 1], at[3 * k + 2]})), s.base(one, P::Emission, constant({glow[3 * k], glow[3 * k + 1], glow[3 * k + 2]}));
        if (!opacity.empty()) s.base(one, P::Opacity, constant({opacity[k]}));
      }
    }
    const auto b = copies ? build(s, [](ir::PackageBuild& pb) { add_shaders(pb, {{"Maker", {}}}); }) : build(s);
    ir::Diagnostics d;
    const auto open = b ? ir::parse_container(b->file, ir::Verify::Full, d) : std::nullopt;
    auto out = open ? bake_sent_light(*open, d, {.threads = 4, .most_places = 1}) : std::nullopt;
    EXPECT_TRUE(out) << messages(d);
    EXPECT_EQ(messages(d).find("SHADER_NOT_SENT_ON") != std::string::npos, copies) << messages(d);
    return out;
  };
  for (const std::vector<float>& opacity : {std::vector<float>{}, {1, 0}, {1, .5f}}) {
    SCOPED_TRACE(opacity.empty() ? 1 : opacity[1]);
    const auto own = sent(false, opacity), rows = sent(true, opacity);
    ASSERT_TRUE(own && rows);
    ASSERT_EQ(rows->lights.size(), own->lights.size());
    ASSERT_EQ(rows->places.size(), 1u);
    const auto glow = std::size_t(std::ranges::find(own->lights, SentLight::Of::Glow, &SentLight::Light::of) - own->lights.begin());
    double most = 0;
    for (const auto& c : own->numbers.at(glow)) most = std::max(most, double(c[0]));
    ASSERT_GT(most, 0);
    for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(rows->numbers.at(glow)[c][0], own->numbers.at(glow)[c][0], .02 * most) << c;
  }
}

// A copy that stands and only grows duller is another at every moment, and its light is measured again.
TEST(SentLight, ACopysRoughnessIsAPartOfWhatItsLightFollows) {
  const auto made = [](bool dulls) {
    Rows s;
    s.t().root = s.frames(60);
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    s.base(s.light(0, K::Sky), P::Illuminance, constant({1}));
    const auto sheet = [&](std::uint32_t parent, std::vector<double> p) {
      const auto n = s.mesh(parent);
      s.resources.back() = mesh_data(p, {0, 1, 2, 0, 2, 3});
      s.pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      s.pkg->composition->nodes[n]->kind.AsSurface()->double_sided = true;
      s.base(n, P::BaseColor, constant({.8, .8, .8}));
      return n;
    };
    sheet(0, {-5, -4, 0, 5, -4, 0, 5, 4, 0, -5, 4, 0});
    const auto rows = s.table(1);
    s.constants(rows, "at", Kind::Place, 3, std::vector<float>{0, 0, 1}), s.constants(rows, "rough", Kind::Number, 1, std::vector<float>{.05f});
    S::CopiesT c;
    c.table = rows, c.place = 0;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const auto one = sheet(s.add(std::move(k), 0, "Copies"), {-1, 0, 0, 1, 0, 0, 1, 0, 2, -1, 0, 2});
    const E rough = s.b.column(s.reads(rows, 1, 0));
    s.base(one, P::Metalness, constant({1})), s.base(one, P::Roughness, expr({(dulls ? rough + s.b.time() * .9 : rough).id}));
    return build(s);
  };
  for (const bool dulls : {false, true}) {
    const auto b = made(dulls);
    ASSERT_TRUE(b);
    const auto moved = watch_scene(*b->container).moved;
    ir::Diagnostics d;
    const auto out = bake_sent_light(*b->container, d, {.threads = 4, .most_places = 4});
    ASSERT_TRUE(out) << messages(d);
    if (dulls) EXPECT_GT(*std::ranges::max_element(moved), .001f);
    else EXPECT_EQ(*std::ranges::max_element(moved), 0);
    EXPECT_EQ(out->frames.size() > 1, dulls);
  }
}

// The light that is stated for a body's inside is sent from where it is cut open whatever its skin does: beside a glow of the skin that changes
// it is counted as beside one that keeps still.
TEST(SentLight, WhatIsStatedForAnInsideIsNoPartOfAGlowThatChanges) {
  const auto sent = [](bool changes) {
    Package s;
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    const auto block = [&](std::array<double, 3> low, std::array<double, 3> high) {
      std::vector<double> p;
      for (int k = 0; k < 8; ++k)
        for (std::size_t a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? high[a] : low[a]);
      const auto n = s.mesh(0);
      s.resources.back() = mesh_data(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5});
      s.pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      s.base(n, P::BaseColor, constant({.7, .7, .7}));
      return n;
    };
    block({-6, -4, -1}, {6, 4, 0});
    block({1.4, -1.5, 0}, {1.6, 1.5, 2.5});  // which the cut faces
    const auto solid = block({-1, -1, 0}, {1, 1, 2});
    S::NodeKindUnion by, in;
    by.Set(S::CutterT{}), in.Set(S::InsideT{});
    const auto cutter = s.add(std::move(by), 0, "Cutter"), inside = s.add(std::move(in), 0, "Inside");
    s.base(cutter, P::Rotation, constant({.5, .5, .5, .5})), s.base(cutter, P::Translation, constant({.2, 0, 0}));  // its z along x
    s.pkg->composition->nodes[solid]->cut_by = {cutter};
    auto& of = *s.pkg->composition->nodes[solid]->kind.AsSurface();
    of.body = true, of.inside = inside;
    s.shader_value(inside, "light", {2, 30, 6});
    const E on = s.b.time() * 1e-9 + 1.0;
    s.base(solid, P::Emission, changes ? expr({on.id, on.id, on.id}) : constant({1, 1, 1}));
    s.base(s.light(0, K::Sky), P::Illuminance, constant({1}));
    s.t().root = s.frames(1);
    const auto b = build(s);
    ir::Diagnostics d;
    const auto out = b ? bake_sent_light(*b->container, d, {.threads = 4, .most_places = 1}) : std::nullopt;
    EXPECT_TRUE(out && out->places.size() == 1) << messages(d);
    return out;
  };
  const auto stands = sent(false), changes = sent(true);
  ASSERT_TRUE(stands && changes);
  ASSERT_EQ(changes->lights.size(), stands->lights.size() + 1) << "the skin's glow by itself";
  const auto glow = std::size_t(std::ranges::find(stands->lights, SentLight::Of::Glow, &SentLight::Light::of) - stands->lights.begin());
  std::array<double, 3> skin{};
  for (std::size_t c = 0; c < 3; ++c) {
    const double both = stands->numbers.at(glow)[c][0], inside = changes->numbers.at(glow)[c][0];
    skin[c] = changes->numbers.back()[c][0];
    EXPECT_NEAR(inside + skin[c], both, .05 * both) << c;  // each light by itself sends nowhere less than nothing
    EXPECT_GT(inside, 0) << c;
  }
  EXPECT_GT(changes->numbers.at(glow)[1][0], 2 * changes->numbers.at(glow)[0][0]) << "green, as it is stated";
  // Each colour is told best where the picture shows it, so white isn't the same three numbers.
  EXPECT_NEAR(skin[0], skin[1], .01 * changes->numbers.at(glow)[1][0]) << "and the skin's is none of it";
}

// The light inside a body is asked for as a glow of its skin is, whatever the skin wears: where something cuts the body, or what it stands
// in, for nobody sees it else.
TEST(SentLight, WhatShinesInsideABodyThatIsCutHasTheLightMeasured) {
  const auto wanted = [](bool shines, bool cut, float lights = 1) {
    Package s;
    s.camera();
    const auto group = s.group(), body = s.mesh(group);
    s.resources.back() = mesh_data({0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, {0, 2, 1, 0, 1, 3, 0, 3, 2, 1, 2, 3});
    auto& of = *s.pkg->composition->nodes[body]->kind.AsSurface();
    of.body = true, of.lights_others = lights;
    S::NodeKindUnion in, by;
    in.Set(S::InsideT{}), by.Set(S::CutterT{});
    of.inside = s.add(std::move(in), 0, "Inside");
    const auto cutter = s.add(std::move(by), 0, "Cutter");
    s.shader_value(of.inside, shines ? "light" : "color", {.2, .6, .1});
    if (cut) s.pkg->composition->nodes[group]->cut_by = {cutter};
    const auto lamp = s.light(0, K::Directional);
    s.pkg->composition->nodes[lamp]->kind.AsLight()->casts_shadows = true;
    s.t().root = s.frames(1);
    const auto b = build(s);
    ir::Diagnostics d;
    const auto open = b ? ir::parse_container(b->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_TRUE(open) << messages(d);
    return open && wants_sent_light(*open->package());
  };
  EXPECT_TRUE(wanted(true, true));
  EXPECT_FALSE(wanted(false, true));
  EXPECT_FALSE(wanted(true, false));
  EXPECT_FALSE(wanted(true, true, 0));
}

// An automatic fill of 0 leaves out what surfaces send on, so nothing is measured for it beside a sky that nothing keeps off; one that grows
// from 0 has it measured, and a sky that casts shadows does by itself.
TEST(SentLight, AFillOfNothingHasNothingMeasured) {
  const auto wanted = [](double fill, bool grows, bool casts) {
    Package s;
    s.camera(), s.mesh(0);
    const auto sky = s.light(0, K::Environment);
    light_of(s, sky).casts_shadows = casts;
    light_of(s, s.light(0, K::Directional)).casts_shadows = true;
    const auto n = s.light(0, K::Fill);
    auto& l = light_of(s, n);
    l.automatic = true, l.mean_color = std::make_unique<S::Vec3>(0, 0, 0), l.area = 20, l.middle = std::make_unique<S::Vec3>(0, 0, 0), l.reach = 1;
    if (grows) s.base(n, P::Illuminance, expr({s.b.time().id}));
    else s.base(n, P::Illuminance, constant({fill}));
    s.t().root = s.frames(2);
    const auto b = build(s);
    ir::Diagnostics d;
    const auto open = b ? ir::parse_container(b->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_TRUE(open) << messages(d);
    return open && wants_sent_light(*open->package());
  };
  EXPECT_FALSE(wanted(0, false, false));
  EXPECT_TRUE(wanted(.5, false, false));
  EXPECT_TRUE(wanted(0, true, false));
  EXPECT_TRUE(wanted(0, false, true));
}

// A body whose points are data over time sends light on, and is in its way, as the plain mesh that has the same points then; where it
// moves, more than one moment is measured. Without its blobs it is left out, and the build goes on.
TEST(SentLight, ABodyWhosePointsAreDataSendsOnAsAPlainMesh) {
  using Corners = std::vector<std::array<double, 3>>;
  struct Blocks final : ir::Blobs {
    std::map<ir::Hash, std::vector<std::uint8_t>> all;
    Held open(const ir::Hash& id, bool) const override {
      const auto it = all.find(id);
      if (it == all.end()) throw std::runtime_error("no blob");
      return {it->second, nullptr};
    }
  };
  const std::vector<std::uint32_t> faces{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
  const auto corners = [](double x) {
    Corners p;
    for (int k = 0; k < 8; ++k) p.push_back({(k & 1 ? 1 : -1) + x, k & 2 ? 1. : -1., k & 4 ? 2. : 0.});
    return p;
  };
  const auto flat = [](const Corners& p) {
    std::vector<double> out;
    for (const auto& c : p) out.insert(out.end(), c.begin(), c.end());
    return out;
  };
  enum class As { Plain, Data, Lost, Bent, Copied, Faded };
  KeptSentLight kept;
  // The block stands at `along` samples from x = -4 to x = 4, or goes there within the film. Bent, it stays at x = -4 and its bend
  // takes it there. Copied, it is one of the copies that a table shows, and is bent by a number of its row: another, which would stand
  // elsewhere, isn't shown, or, Faded, has no opacity. Held, its bend is of the time, and a group about it stands still at `along` seconds.
  const auto sent = [&](As as, std::optional<double> along, bool held = false) {
    Rows s;
    Blocks blobs;
    s.base(s.camera(), P::Translation, constant({0, 0, 9}));
    const auto body = [&](std::vector<double> p, std::vector<double> color, std::uint32_t parent = 0) {
      const auto n = s.mesh(parent);
      s.resources.back() = mesh_data(p, faces);
      s.pkg->composition->nodes[n]->domain = S::RadiometricDomain::SceneReferred;
      s.base(n, P::BaseColor, constant(color));
      return n;
    };
    body({-6, -4, -1, 6, -4, -1, -6, 4, -1, 6, 4, -1, -6, -4, 0, 6, -4, 0, -6, 4, 0, 6, 4, 0}, {.7, .7, .7});
    std::uint32_t copies = 0, rows = 0;
    const bool copied = as == As::Copied || as == As::Faded;
    if (held) {
      copies = s.group();
      auto& own = s.pkg->composition->nodes[copies]->own_time = std::make_unique<S::ExprRefT>();
      own->outputs = {s.b.constant(*along).id};
    }
    if (copied) {
      // More than there are forms for one by one: those of the rows that show nothing stand for no other.
      constexpr std::uint32_t kRows = 130;
      std::vector<float> shown(kRows), far(kRows);
      for (std::uint32_t i = 0; i < kRows; ++i) far[i] = float(i) / 16;
      shown.back() = 1, far.back() = along && !held ? float(8 * *along) : 8;
      rows = s.table(kRows);
      s.constants(rows, "at", Kind::Place, 3, std::vector<float>(3 * kRows)), s.constants(rows, "shown", Kind::Number, 1, shown), s.constants(rows, "far", Kind::Number, 1, far);
      S::CopiesT c;
      c.table = rows, c.place = 0;
      if (as == As::Copied) c.shown = 1;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      copies = s.add(std::move(k), copies, "Copies");
    }
    const auto block = body(flat(corners(-4 + 8 * along.value_or(0))), {.9, .4, .05}, copies);
    if (as != As::Plain) {
      flatbuffers::FlatBufferBuilder fbb;
      S::SampledMeshT m;
      m.mesh = std::make_unique<S::ResourceRef>(s.ref(finish(fbb, S::CreateShapeMeshDirect(fbb, 8, &faces))));
      m.sample_step = kFlicksPerSecond, m.between = S::ShapeBetween::Mixed;
      std::vector<std::pair<ir::Hash, S::ShapeSampleT>> samples;
      for (const double x : {-4., 4.}) {
        std::vector<float> places;
        for (const double v : flat(corners(x))) places.push_back(float(v));
        ir::ShapeHead h{};
        std::memcpy(h.magic, ir::kShapeMagic, sizeof h.magic);
        h.points = 8, h.places = ir::PlaceForm::Floats, h.places_at = sizeof h, h.bytes = sizeof h + 4 * places.size();
        for (std::size_t a = 0; a < 3; ++a) h.low[a] = places[a], h.high[a] = places[21 + a];
        std::vector<std::uint8_t> bytes(h.bytes);
        std::memcpy(bytes.data(), &h, sizeof h), std::memcpy(bytes.data() + sizeof h, places.data(), 4 * places.size());
        S::ShapeSampleT of;
        of.low = std::make_unique<S::Vec3>(h.low[0], h.low[1], h.low[2]), of.high = std::make_unique<S::Vec3>(h.high[0], h.high[1], h.high[2]);
        samples.emplace_back(ir::blake3(bytes), std::move(of));
        blobs.all.emplace(samples.back().first, std::move(bytes));
      }
      for (const auto& [id, bytes] : blobs.all) {  // the table is in order
        auto b = std::make_unique<S::BlobT>();
        b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::make_span(id.bytes)), b->size = bytes.size(), b->role = "shape";
        for (auto& k : samples)
          if (k.first == id) k.second.points = std::uint32_t(s.pkg->blobs.size());
        s.pkg->blobs.push_back(std::move(b));
      }
      for (auto& k : samples) m.samples.push_back(std::make_unique<S::ShapeSampleT>(std::move(k.second)));
      s.pkg->composition->nodes[block]->kind.AsSurface()->source.Set(std::move(m));
      const bool bent = as == As::Bent || copied, goes = !along || held;
      if (as == As::Faded) s.base(block, P::Opacity, expr({s.b.column(s.reads(rows, 1)).id}));
      s.base(block, P::SampleTime, bent ? constant({0}) : along ? constant({*along}) : expr({s.b.time().id}));
      if (bent) {
        auto& to = s.pkg->composition->nodes[block]->kind.AsSurface()->bend = std::make_unique<S::ExprRefT>();
        const auto far = copied ? goes ? s.b.time() * s.b.column(s.reads(rows, 2)) : s.b.column(s.reads(rows, 2)) : goes ? s.b.time() * 8.0 : s.b.constant(8 * *along);
        to->outputs = {(s.b.param(0) + far).id, s.b.param(1).id, s.b.param(2).id};
      }
    }
    s.base(s.light(0, K::Sky), P::Illuminance, constant({1}));
    s.t().root = s.frames(along ? 1 : 60);
    const ir::Blobs* given = as == As::Lost ? nullptr : &blobs;
    const auto b = build(s, {}, given);
    ir::Diagnostics d;
    const auto open = b ? ir::parse_container(b->file, ir::Verify::Full, d) : std::nullopt;
    const auto out = open ? bake_sent_light(*open, d, {.threads = 4, .blobs = given, .most_places = 4}) : std::nullopt;
    EXPECT_TRUE(out) << messages(d);
    for (int k = 0; out && k < 2; ++k) {  // kept as well: by its points as they are now, and by no other scene's
      SentLightOptions::Times t;
      const auto again = bake_sent_light(*open, d, {.kept = &kept, .threads = 4, .blobs = given, .most_places = 4, .times = &t});
      EXPECT_TRUE(again && again->places == out->places && again->frames == out->frames && again->numbers == out->numbers);
      EXPECT_TRUE(t.kept || k == 0);
    }
    return out.value_or(SentLight{});
  };
  const auto same = [](const SentLight& a, const SentLight& b) { return a.places == b.places && a.numbers.size() == b.numbers.size() && std::memcmp(a.numbers.data(), b.numbers.data(), a.numbers.size() * sizeof a.numbers[0]) == 0; };
  const SentLight plain = sent(As::Plain, .25);
  EXPECT_FALSE(plain.places.empty());
  EXPECT_TRUE(same(sent(As::Data, .25), plain));
  EXPECT_FALSE(same(sent(As::Data, .75), plain));
  EXPECT_FALSE(same(sent(As::Lost, .25), plain));
  EXPECT_GT(sent(As::Data, std::nullopt).frames.size(), 1u) << "it goes from one end to the other";
  EXPECT_TRUE(same(sent(As::Bent, .25), plain));
  EXPECT_FALSE(same(sent(As::Bent, .75), plain));
  EXPECT_GT(sent(As::Bent, std::nullopt).frames.size(), 1u) << "its bend takes it there";
  EXPECT_TRUE(same(sent(As::Copied, .25), plain));
  EXPECT_FALSE(same(sent(As::Copied, .75), plain));
  EXPECT_GT(sent(As::Copied, std::nullopt).frames.size(), 1u) << "its row's bend takes it there";
  EXPECT_TRUE(same(sent(As::Faded, .25), plain)) << "those that nobody sees stand for no other";
  EXPECT_TRUE(same(sent(As::Bent, .25, true), plain)) << "by the time of what holds it";
  EXPECT_TRUE(same(sent(As::Copied, .25, true), plain));
}

// And one that a rig bends: a camera that sees nothing else has light to measure, and other light once it is bent.
TEST(SentLight, ABodyThatARigBendsSendsOnToo) {
  BentSheet s;
  const auto& nodes = s.pkg->composition->nodes;
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (nodes[i]->kind.type == S::NodeKind::Camera) s.base(i, P::Translation, constant({.5, .5, 6}));
  s.surface().double_sided = true;
  nodes[s.mesh]->domain = S::RadiometricDomain::SceneReferred;
  s.base(s.mesh, P::BaseColor, constant({.9, .4, .05}));
  s.base(s.light(0, K::Sky), P::Illuminance, constant({1}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto open = ir::parse_container(b->file, ir::Verify::Full, d);
  ASSERT_TRUE(open) << messages(d);
  const auto out = bake_sent_light(*open, d, {.threads = 4, .most_places = 4});
  ASSERT_TRUE(out) << messages(d);
  EXPECT_FALSE(out->places.empty());
}

}  // namespace
}  // namespace palladion::eval::test
