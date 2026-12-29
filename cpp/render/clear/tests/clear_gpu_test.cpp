// What is seen in clear solids, through the frame loop: against what is known of them (docs/doperpowers/specs/2026-12-24-3d-light-definition.md,
// "Known answers"), against many ways taken at random, and the same bytes whoever draws a frame.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <numbers>

#include "../../sky/tests/frames.h"
#include "also.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/clear/clear.h"
#include "surfaces_here.h"
#include "table_build.h"

namespace palladion::render::clear::test {
namespace {
namespace tk = gpu::testkit;
using eval::test::constant;
using P = schema::PropertyId;
namespace S = schema;
using V = std::array<double, 3>;
using U = std::uint32_t;

#define PLD_CLEAR_OPEN(dev)                         \
  gpu::DeviceOptions dev##Options = tk::options();  \
  dev##Options.rays = true;                         \
  PLD_GPU_OPEN(dev, dev##Options);                  \
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone"; \
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

struct Body { double ior = 1.5, after = 0; bool thin = false; };
struct Look {
  V color{1, 1, 1};
  double metal = 0, rough = 1;
  V glow{};
  std::optional<Body> clear;
};

/// Things before a camera that looks along -z from (0, .4, 6).
struct Still : eval::test::Rows {
  Still() {
    const auto eye = camera();
    base(eye, P::Translation, constant({0, .4, 6})), base(eye, P::ExposureEv100, constant({0}));
  }
  U mesh(const std::vector<double>& at, const std::vector<double>* normals, const std::vector<U>& triangles, V to, V size, const Look& look) {
    flatbuffers::FlatBufferBuilder b;
    b.ForceDefaults(true);
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::finish(b, S::CreateMeshDataDirect(b, &at, normals, nullptr, &triangles))));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    if (look.clear) s.clear = std::make_unique<S::ClearBodyT>(), s.clear->ior = look.clear->ior, s.clear->depth = look.clear->thin ? 0 : look.clear->after, s.clear->thin = look.clear->thin;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({to[0], to[1], to[2]})), base(n, P::Scale, constant({size[0], size[1], size[2]}));
    base(n, P::BaseColor, constant({look.color[0], look.color[1], look.color[2]})), base(n, P::Metalness, constant({look.metal})), base(n, P::Roughness, constant({look.rough}));
    if (look.glow != V{}) base(n, P::Emission, constant({look.glow[0], look.glow[1], look.glow[2]}));
    return n;
  }
  U sheet(V to, V half, const Look& look) { return mesh({-1, -1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0}, nullptr, {0, 1, 2, 2, 1, 3}, to, half, look); }
  U block(V to, V half, const Look& look) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    return mesh(p, nullptr, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}, to, half, look);
  }
  /// What a closed line of (radius, height) sweeps about the upright, smooth but where a piece of it is told to be sharp: each piece has its own corners.
  struct At { double r, y; };
  U turned(const std::vector<std::vector<At>>& pieces, U round, V to, V size, const Look& look) {
    std::vector<double> at, normal;
    std::vector<U> t;
    for (const auto& piece : pieces) {
      const U first = U(at.size() / 3), rows = U(piece.size());
      for (U i = 0; i < rows; ++i) {
        const At a = piece[i ? i - 1 : 0], b = piece[std::min(i + 1, rows - 1)];
        const double nr = b.y - a.y, ny = a.r - b.r, l = std::max(std::hypot(nr, ny), 1e-12);
        for (U k = 0; k < round; ++k) {
          const double turn = 2 * std::numbers::pi * k / round, c = std::cos(turn), s = std::sin(turn);
          at.insert(at.end(), {piece[i].r * c, piece[i].y, piece[i].r * s}), normal.insert(normal.end(), {nr / l * c, ny / l, nr / l * s});
        }
      }
      for (U i = 0; i + 1 < rows; ++i)
        for (U k = 0; k < round; ++k) {
          const U a = first + i * round + k, b = first + i * round + (k + 1) % round, c = a + round, d = b + round;
          if (piece[i].r > 0) t.insert(t.end(), {a, c, b});
          if (piece[i + 1].r > 0) t.insert(t.end(), {b, c, d});
        }
    }
    return mesh(at, &normal, t, to, size, look);
  }
  U ball(V to, V size, const Look& look) {
    std::vector<At> line;
    for (int k = 0; k <= 48; ++k) {
      const double a = std::numbers::pi * (k / 48. - .5);
      line.push_back({k == 0 || k == 48 ? 0 : std::cos(a), std::sin(a)});
    }
    return turned({line}, 96, to, size, look);
  }
  void sky(V up, V side, V down, double fill) {
    const auto s = light(0, S::LightKind::Sky);
    base(s, P::LightColor, constant({up[0], up[1], up[2]})), base(s, P::HorizonColor, constant({side[0], side[1], side[2]})), base(s, P::GroundColor, constant({down[0], down[1], down[2]}));
    base(s, P::Illuminance, constant({1}));
    if (fill > 0) base(light(0, S::LightKind::Fill), P::Illuminance, constant({fill}));
  }
  std::shared_ptr<const scene::OpenedScene> open() {
    if (!t().root) t().root = frames(16);
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

using Picture = std::vector<std::uint8_t>;
constexpr U kWide = 320, kHigh = 180;
Picture picture(gpu::Device& d, Still&& s, const std::string& exact = {}, const std::string& quality = {}) {
  const auto scene = s.open();
  Picture out;
  if (!scene) return out;
  ask(quality, exact);
  sky::test::FramesAsk how{.width = kWide, .height = kHigh, .deliver = [&](U, std::span<const std::uint8_t> b) { out.assign(b.begin(), b.end()); }};
  const auto made = sky::test::make_frames(d, std::make_shared<source::SceneWorkers>(scene), {0}, how);
  ask({}, {});
  EXPECT_EQ(made.failure, "");
  const auto errors = d.errors(0).incidents;
  for (std::size_t k = 0; k < std::min<std::size_t>(errors.size(), 3); ++k) std::printf("[clear] %s\n", errors[k].text.c_str());
  if (const char* to = std::getenv("PLD_CLEAR_PICTURES")) {  // a folder for all of them, as they are made, 320 x 180 RGBA
    static int count = 0;
    std::ofstream(std::string(to) + "/" + std::to_string(count++) + ".rgba", std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
  }
  return out;
}
struct Off { double mean = 0, fine = 0, patch = 0, worst = 0; U pixels = 0; };
/// How far a picture is from another where `counts` says so, in codes: on the mean; by the pixel and over 4 x 4, root mean square; and the worst 8 x 8.
Off off(const Picture& got, const Picture& want, const std::function<bool(U, U)>& counts = [](U, U) { return true; }) {
  Off o;
  if (got.size() != std::size_t(kWide) * kHigh * 4 || want.size() != got.size()) { ADD_FAILURE() << "no picture"; return o; }
  for (const U side : {1u, 4u, 8u}) {
    double sum = 0, mean = 0;
    U n = 0;
    for (U y = 0; y + side <= kHigh; y += side)
      for (U x = 0; x + side <= kWide; x += side) {
        if (!counts(x, y) || !counts(x + side - 1, y + side - 1) || !counts(x, y + side - 1) || !counts(x + side - 1, y)) continue;
        for (U c = 0; c < 3; ++c) {
          double e = 0;
          for (U j = 0; j < side; ++j)
            for (U i = 0; i < side; ++i) { const std::size_t at = 4 * ((y + j) * kWide + x + i) + c; e += double(got[at]) - want[at]; }
          e /= side * side, sum += e * e, mean += e, ++n;
          if (side == 8) o.worst = std::max(o.worst, std::abs(e));
        }
      }
    if (!n) continue;
    if (side == 1) o.mean = mean / n, o.fine = std::sqrt(sum / n), o.pixels = n / 3;
    if (side == 4) o.patch = std::sqrt(sum / n);
  }
  return o;
}
void say(const char* what, const Off& o) { std::printf("[clear] %-44s %+.2f codes on the mean, %.2f by the pixel, %.2f by 4 x 4, %.2f at worst, %u pixels\n", what, o.mean, o.fine, o.patch, o.worst, o.pixels); }
Look glows(double v) { return {{0, 0, 0}, 0, 1, {v, v, v}, {}}; }
Look clear(double ior, double rough = 0, V tint = {1, 1, 1}, double after = 1) { return {tint, 0, rough, {}, Body{ior, after}}; }
Look thin(double ior, V tint = {1, 1, 1}) { return {tint, 0, 0, {}, Body{ior, 0, true}}; }

TEST(ClearGpu, WhatSwallowsNothingIsNotSeenInEvenLight) {
  PLD_CLEAR_OPEN(dev);
  const auto room = [](const std::function<void(Still&)>& with) {
    Still s;
    s.block({0, 0, 0}, {14, 14, 14}, glows(.4)), with(s);
    return s;
  };
  const Picture empty = picture(*dev, room([](Still&) {}));
  for (const auto& [what, with] : std::initializer_list<std::pair<const char*, std::function<void(Still&)>>>{
           {"a ball of glass", [](Still& s) { s.ball({0, .4, 0}, {1.2, 1.2, 1.2}, clear(1.5)); }},
           {"a block of diamond", [](Still& s) { s.block({.3, .3, 0}, {1.3, .8, .7}, clear(2.42)); }},
           {"a bubble in water", [](Still& s) { s.ball({0, .4, 0}, {1.5, 1.5, 1.5}, clear(1.333)), s.ball({.2, .5, .3}, {.5, .5, .5}, clear(1)); }},
           {"a dull ball", [](Still& s) { s.ball({0, .4, 0}, {1.2, 1.2, 1.2}, clear(1.5, .4)); }}}) {
    const Off o = off(picture(*dev, room(with)), empty);
    say(what, o);
    // A dull one's rim, seen almost along itself, is 18 codes too light over 8 pixels: a slope there sends more than the closed form has.
    const bool dull = std::string_view(what) == "a dull ball";
    EXPECT_LE(std::abs(o.mean), 1) << what;
    EXPECT_LE(o.fine, dull ? 3 : 2) << what;
    EXPECT_LE(o.worst, dull ? 20 : 4) << what;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ClearGpu, APaneLetsThroughWhatItsFacesDontSendBack) {
  PLD_CLEAR_OPEN(dev);
  const auto wall = [](double v, U pane, double keeps) {  // 1: a body; 2: a sheet that stands for one
    Still s;
    s.block({0, .4, -8}, {9, 6, .1}, glows(v));
    if (pane == 1) s.block({0, .4, 0}, {2, 1.2, .25}, clear(1.5, 0, {keeps, keeps, keeps}, .5));
    if (pane == 2) s.sheet({0, .4, 0}, {2, 1.2, 1}, thin(1.5, {keeps, keeps, keeps}));
    return s;
  };
  const auto middle = [](U x, U y) { return x >= kWide / 2 - 20 && x < kWide / 2 + 20 && y >= kHigh / 2 - 12 && y < kHigh / 2 + 12; };
  for (const U pane : {1u, 2u})
    for (const auto& [keeps, lets] : {std::pair{1., .92308}, {.5, .46098}}) {
      const Off o = off(picture(*dev, wall(.4, pane, keeps)), picture(*dev, wall(.4 * lets, 0, 1)), middle);
      say((std::string(pane == 1 ? "a pane" : "a thin pane") + (keeps == 1 ? "" : " that keeps half")).c_str(), o);
      EXPECT_LE(std::abs(o.mean), 1);
      EXPECT_LE(o.fine, 1.5);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// As a thing that grows from a point is in its first frame, with a lamp that would shine through it, alone and beside another.
TEST(ClearGpu, WhatIsScaledToAPointIsNotThere) {
  PLD_CLEAR_OPEN(dev);
  for (const bool beside : {false, true}) {
    const auto scene = [&](bool ball) {
      Still s;
      s.sky({.5, .5, .5}, {.5, .5, .5}, {.5, .5, .5}, 0), s.base(s.light(0, S::LightKind::Directional), P::Illuminance, constant({3}));
      if (beside) s.block({0, -1, 0}, {3, .2, 3}, {{.6, .6, .6}, 0, 1, {}, {}});
      if (ball) s.ball({0, .4, 0}, {0, 0, 0}, clear(1.5));
      return s;
    };
    EXPECT_EQ(picture(*dev, scene(true)), picture(*dev, scene(false))) << beside;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// d is as bright under a clear layer as light's page says, seen a little from the side: the engine takes the faces above it for a veil.
TEST(ClearGpu, AFloorUnderWaterIsDarker) {
  PLD_CLEAR_OPEN(dev);
  const auto floor = [](double d, double ior) {
    Still s;
    s.sky({.6, .6, .6}, {.6, .6, .6}, {.6, .6, .6}, 0);
    s.block({0, .4, -1.2}, {8, 8, 1}, {{d, d, d}, 0, 1, {}, {}});
    if (ior > 1) s.block({0, .4, -.2}, {8, 8, .4}, clear(ior));
    return s;
  };
  const auto middle = [](U x, U y) { return x >= kWide / 2 - 24 && x < kWide / 2 + 24 && y >= kHigh / 2 - 16 && y < kHigh / 2 + 16; };
  // Beside a wall that shines as much as the page's number says: a picture's codes aren't light's.
  const auto shines = [](double v) { Still s; s.block({0, .4, -1.2}, {8, 8, 1}, glows(v)); return s; };
  for (const auto& [ior, d, want] : {std::tuple{1.333, .2, .13411}, {1.333, .5, .35779}, {1.333, .8, .68416}, {1.5, .5, .31607}, {2.42, .8, .46184}}) {
    const Picture known = picture(*dev, shines(.6 * want));
    const Off dry = off(picture(*dev, floor(d, 1)), known, middle), wet = off(picture(*dev, floor(d, ior)), known, middle), exact = off(picture(*dev, floor(d, ior), "256"), known, middle);
    std::printf("[clear] a floor of %.1f under %.3f: %+.2f codes off what is known; by many ways %+.2f; dry it is %+.2f\n", d, ior, wet.mean, exact.mean, dry.mean);
    EXPECT_LE(std::abs(exact.mean), 3) << ior << " " << d;
    EXPECT_LE(std::abs(wet.mean), 6) << ior << " " << d;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

Still table() {
  Still s;
  s.sky({.5, .6, .8}, {.4, .4, .4}, {.2, .18, .16}, .2);
  const auto lamp = s.light(0, S::LightKind::Rectangle);
  auto& sides = *s.pkg->composition->nodes[lamp]->kind.AsLight();
  sides.width = 1.6, sides.height = 1.2;
  s.base(lamp, P::Translation, constant({-2.4, 3.4, 2.2})), s.base(lamp, P::Power, constant({120}));
  const double a = -.9, b = -.5;  // it looks down and to the right
  const auto turn = [](double x, double y, double z, double angle) { return std::array{std::sin(angle / 2) * x, std::sin(angle / 2) * y, std::sin(angle / 2) * z, std::cos(angle / 2)}; };
  const auto q = turn(1, 0, 0, a), r = turn(0, 1, 0, b);
  s.base(lamp, P::Rotation, constant({r[3] * q[0] + r[1] * q[2], r[3] * q[1] + r[1] * q[3], r[3] * q[2] - r[1] * q[0], r[3] * q[3] - r[1] * q[1]}));
  s.block({0, -1.1, 0}, {8, .5, 8}, {{.75, .72, .68}, 0, 1, {}, {}});
  for (int k = -8; k < 8; ++k) s.block({k * .5, -.6, -1}, {.08, .004, 4}, {{.1, .2, .6}, 0, 1, {}, {}});
  s.block({-1.6, .2, -2}, {.4, .8, .3}, {{.7, .1, .1}, 0, .8, {}, {}}), s.block({-.3, .3, -2.4}, {.5, .9, .3}, {{.1, .5, .25}, 0, .8, {}, {}}), s.block({1.3, .1, -2}, {.5, .7, .3}, {{.8, .6, .15}, 0, .8, {}, {}});
  return s;
}
// Glass that fades in: as much of it as its opacity says, and of its shadow and the light it throws.
TEST(ClearGpu, WhatFadesLetsALampBy) {
  PLD_CLEAR_OPEN(dev);
  const auto with = [&](double opacity) {
    Still s = table();
    if (opacity > 0) s.base(s.ball({0, .3, .5}, {.8, .8, .8}, clear(1.5, 0, {.5, .7, .6}, .4)), P::Opacity, constant({opacity}));
    return picture(*dev, std::move(s));
  };
  const Picture none = with(0);
  // Beside the ball, where the lamp's light behind it falls on the table.
  const auto thrown = [](U x, U y) { return y > kHigh * 2 / 3 && x > kWide * 3 / 5; };
  const Off full = off(with(1), none, thrown), half = off(with(.5), none, thrown), hardly = off(with(.01), none);
  say("a ball's shadow", full), say("one half there", half), say("a hundredth of a ball, in all of the picture", hardly);
  EXPECT_GT(full.patch, 2);
  EXPECT_GT(half.patch, .25 * full.patch);
  EXPECT_LT(half.patch, .8 * full.patch);
  EXPECT_LE(std::abs(hardly.mean), .5);
  EXPECT_LE(hardly.fine, 1.5);
  EXPECT_LE(hardly.worst, 6);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Water in an open cup gets the lamp's light from above, though it stands wholly in the cup's box: what it throws is what it throws where it
// stands a hair over the rim.
TEST(ClearGpu, WaterInACupThrowsItsLightToo) {
  PLD_CLEAR_OPEN(dev);
  const auto filled = [&](double top) {
    Still s;
    s.sky({.1, .1, .1}, {.1, .1, .1}, {.1, .1, .1}, 0);
    const auto lamp = s.light(0, S::LightKind::Rectangle);
    s.pkg->composition->nodes[lamp]->kind.AsLight()->width = s.pkg->composition->nodes[lamp]->kind.AsLight()->height = .5;
    s.base(lamp, P::Translation, constant({0, 5, .5})), s.base(lamp, P::Power, constant({200})), s.base(lamp, P::Rotation, constant({-std::sqrt(.5), 0, 0, std::sqrt(.5)}));  // it looks down
    s.block({0, -1.1, 0}, {8, .5, 8}, {{.75, .72, .68}, 0, 1, {}, {}});
    s.turned({{{0, -.5}, {.5, -.5}}, {{.5, -.5}, {.5, .5}}, {{.5, .5}, {.45, .5}}, {{.45, .5}, {.45, -.45}}, {{.45, -.45}, {0, -.45}}}, 64, {0, .3, .5}, {1.6, .5, 1.6}, clear(1.5));
    if (top > 0) s.turned({{{0, -.46}, {.46, -.46}}, {{.46, -.46}, {.46, top}}, {{.46, top}, {0, top}}}, 64, {0, .3, .5}, {1.6, .5, 1.6}, clear(1.33));
    return picture(*dev, std::move(s));
  };
  const auto thrown = [](U x, U y) { return y > kHigh * 2 / 3 && x > kWide / 4 && x < kWide * 3 / 4; };
  const Picture over = filled(.503);
  const Off in = off(filled(.497), over, thrown);
  say("water below the rim against over it", in);
  EXPECT_LT(in.patch, 1);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A window far away throws the light through glass that a panel does which looks as large from there and lights as much.
TEST(ClearGpu, AWindowFarAwayThrowsLightAsAPanelDoes) {
  PLD_CLEAR_OPEN(dev);
  constexpr double wide = .12, lux = 3, away = 400;
  const auto lit = [&](bool panel, bool ball) {
    Still s;
    s.sky({.1, .1, .1}, {.1, .1, .1}, {.1, .1, .1}, 0);
    const auto lamp = s.light(0, panel ? S::LightKind::Rectangle : S::LightKind::Directional);
    auto& of = *s.pkg->composition->nodes[lamp]->kind.AsLight();
    s.base(lamp, P::Rotation, constant({-std::sqrt(.5), 0, 0, std::sqrt(.5)}));  // it looks down
    const double t = std::tan(wide / 2), side = 2 * away * t, gives = 4 * t / std::hypot(1, t) * std::atan(t / std::hypot(1, t));
    of.width = of.height = panel ? side : wide;
    if (panel) s.base(lamp, P::Translation, constant({0, .3 + away, .5})), s.base(lamp, P::Power, constant({std::numbers::pi * side * side * lux / gives}));
    else s.base(lamp, P::Illuminance, constant({lux}));
    s.block({0, -1.1, 0}, {8, .5, 8}, {{.75, .72, .68}, 0, 1, {}, {}});
    if (ball) s.ball({0, .3, .5}, {.8, .8, .8}, clear(1.5));
    return picture(*dev, std::move(s));
  };
  const auto thrown = [](U x, U y) { return y > kHigh * 3 / 5; };
  const Picture panel = lit(true, true);
  const Off window = off(lit(false, true), panel, thrown), none = off(lit(true, false), panel, thrown);
  say("light thrown by a window beside a panel's", window), say("and without the ball", none);
  EXPECT_LE(std::abs(window.mean), .5);
  EXPECT_LE(window.patch, 1.5);
  EXPECT_LE(window.worst, 6);
  EXPECT_GT(none.patch, 5);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The camera sees the sky's picture through what neither bends nor swallows as it is without that.
TEST(ClearGpu, ASkysPictureIsSeenThroughClearThings) {
  PLD_CLEAR_OPEN(dev);
  constexpr U wide = 512, high = 256;
  std::vector<std::uint16_t> halves;
  for (U y = 0; y < high; ++y)
    for (U x = 0; x < wide; ++x) {
      const double turn = 2 * std::numbers::pi * ((x + .5) / wide - .5), up = std::numbers::pi * (.5 - (y + .5) / high);
      for (const double along : {std::sin(turn) * std::cos(up), std::cos(turn) * std::cos(up), std::sin(up)}) halves.push_back(std::bit_cast<std::uint16_t>(_Float16(.4 + .3 * std::sin(9 * along))));
    }
  const auto scene = [&](U what) {
    Still s;
    const auto sky = s.light(0, S::LightKind::Environment);
    s.pkg->composition->nodes[sky]->kind.AsLight()->picture = std::make_unique<S::ResourceRef>(s.ref(eval::test::half_data(wide, high, halves)));
    s.base(sky, P::Illuminance, constant({1}));
    if (what == 1) s.ball({0, .4, 0}, {1.2, 1.2, 1.2}, clear(1));
    if (what == 2) s.sheet({0, .4, 0}, {2, 1.2, 1}, thin(1));
    if (what == 3) s.ball({0, .4, 0}, {1.2, 1.2, 1.2}, clear(1.5));
    return s;
  };
  const Picture bare = picture(*dev, scene(0));
  for (const auto& [what, is] : {std::pair{1u, "a ball of air before a sky"}, {2u, "a sheet of air before a sky"}}) {
    const Off o = off(picture(*dev, scene(what)), bare);
    say(is, o);
    EXPECT_LE(std::abs(o.mean), .5) << is;
    EXPECT_LE(o.fine, 1.5) << is;
    EXPECT_LE(o.worst, 3) << is;
  }
  const Off glass = off(picture(*dev, scene(3)), bare), exact = off(picture(*dev, scene(3)), picture(*dev, scene(3), "1024"));
  say("a ball of glass before a sky", glass), say("the same beside many ways", exact);
  EXPECT_GT(glass.patch, 5) << "it turns the picture round";
  EXPECT_LE(std::abs(exact.mean), 1);
  EXPECT_LE(exact.patch, 4);
  // A glass that fades in alone: its faces send back less than counts for a caster, in the frame and in the key view alike.
  Still faint;
  faint.sky({.5, .6, .8}, {.4, .4, .4}, {.2, .18, .16}, 0), faint.base(faint.ball({0, .4, 0}, {1.2, 1.2, 1.2}, clear(1.5)), P::Opacity, constant({.05}));
  EXPECT_FALSE(picture(*dev, std::move(faint)).empty());
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What the form is off many ways at random by, as it was when these bars were set (320 x 180, 1,024 ways): half as much again fails.
TEST(ClearGpu, FewRaysShowWhatManyDo) {
  PLD_CLEAR_OPEN(dev);
  using At = Still::At;
  struct Case { const char* what; std::function<void(Still&)> with; double fine, patch, mean; };
  const Case cases[] = {
      {"water in a glass", [](Still& s) {
         s.turned({{At{0, -.55}, At{.7, -.55}}, {At{.7, -.55}, At{.85, .9}}, {At{.85, .9}, At{.78, .9}}, {At{.78, .9}, At{.64, -.4}}, {At{.64, -.4}, At{0, -.4}}}, 96, {0, 0, 0}, {1, 1, 1}, clear(1.5));
         s.turned({{At{0, -.402}, At{.642, -.402}}, {At{.642, -.402}, At{.722, .4}}, {At{.722, .4}, At{0, .4}}}, 96, {0, 0, 0}, {1, 1, 1}, clear(1.333));
         s.block({.2, .4, .1}, {.03, .78, .03}, {{.9, .3, .2}, 0, .6, {}, {}});
       }, 7, 4, 1.5},
      {"a stone", [](Still& s) { s.turned({{At{0, -.55}, At{.75, .1}}, {At{.75, .1}, At{.75, .16}}, {At{.75, .16}, At{.45, .42}}, {At{.45, .42}, At{0, .42}}}, 8, {0, 0, .4}, {1, 1, 1}, clear(2.42)); }, 23, 20, 5.5},
      {"a ball and a dull block", [](Still& s) { s.ball({-.8, .1, .3}, {.7, .7, .7}, clear(1.5)), s.block({.9, 0, .3}, {.5, .58, .2}, clear(1.5, .35, {.7, .95, .85})); }, 8, 5, 1},
      {"amber about a thing", [](Still& s) { s.ball({0, .1, .2}, {1.1, .65, .7}, clear(1.54, 0, {.9, .45, .05})), s.block({.1, .1, .2}, {.3, .12, .15}, {{.03, .03, .03}, 0, .4, {}, {}}); }, 7, 4, 1}};
  for (const Case& k : cases) {
    const auto scene = [&](bool with) { Still s = table(); if (with) k.with(s); return s; };
    const Picture without = picture(*dev, scene(false)), many = picture(*dev, scene(true), "1024"), few = picture(*dev, scene(true));
    if (without.empty() || many.empty()) { ADD_FAILURE() << k.what; continue; }
    const auto differs = [&](U x, U y) { const std::size_t at = 4 * (std::size_t(y) * kWide + x); return std::abs(int(many[at]) - int(without[at])) + std::abs(int(many[at + 1]) - int(without[at + 1])) + std::abs(int(many[at + 2]) - int(without[at + 2])) > 3; };
    const Off o = off(few, many, differs);
    say(k.what, o);
    EXPECT_GT(o.pixels, 1000u) << k.what;
    EXPECT_LE(o.fine, k.fine) << k.what;
    EXPECT_LE(o.patch, k.patch) << k.what;
    EXPECT_LE(std::abs(o.mean), k.mean) << k.what;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A tumbler and a block that stand on a table, face on face, look as they do a hair above it: which of the two faces a way meets first isn't left to rounding.
TEST(ClearGpu, WhatStandsOnATableIsSeenAsAHairAboveIt) {
  PLD_CLEAR_OPEN(dev);
  using At = Still::At;
  const auto stand = [&](std::optional<double> up) {
    Still s = table();
    s.block({0, -.5, .5}, {1.6, .1, .7}, {{.7, .35, .15}, 0, .6, {}, {}});
    if (!up) return s;
    s.turned({{At{0, 0}, At{.4, 0}}, {At{.4, 0}, At{.5, .8}}, {At{.5, .8}, At{.44, .8}}, {At{.44, .8}, At{.36, .1}}, {At{.36, .1}, At{0, .1}}}, 96, {-.75, -.4 + *up, .5}, {1, 1, 1}, clear(1.5));
    s.block({.75, -.05 + *up, .5}, {.4, .35, .3}, clear(1.5, 0, {.6, .9, .8}));
    return s;
  };
  const Picture bare = picture(*dev, stand({})), on = picture(*dev, stand(0)), above = picture(*dev, stand(5e-4));
  const Picture ways = picture(*dev, stand(0), "256"), above_ways = picture(*dev, stand(5e-4), "256");
  const auto there = [&](U x, U y) { const std::size_t at = 4 * (std::size_t(y) * kWide + x); return std::abs(int(above[at]) - int(bare[at])) + std::abs(int(above[at + 1]) - int(bare[at + 1])) + std::abs(int(above[at + 2]) - int(bare[at + 2])) > 3; };
  const Off o = off(on, above, there), many = off(ways, above_ways, there);
  say("on a table, beside a hair above it", o), say("the same by many ways", many);
  EXPECT_GT(o.pixels, 3000u);
  for (const Off& q : {o, many}) {
    EXPECT_LE(q.fine, 4);
    EXPECT_LE(q.worst, 5);
    EXPECT_LE(std::abs(q.mean), .5);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ClearGpu, TheSameBytesWhoeverDraws) {
  PLD_CLEAR_OPEN(dev);
  Still s = table();
  const auto ball = s.ball({-1, .2, .5}, {.6, .6, .6}, clear(1.5));
  s.block({.8, 0, .4}, {.3, .5, .3}, clear(1.5, .3, {.6, .9, .8}));
  const auto slide = s.frames(16);
  s.t().root = slide;
  s.tween(ball, P::Translation, slide, constant({-1, .2, .5}), constant({.6, .3, 1.2}));
  const auto scene = s.open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  for (const bool film : {false, true}) {
    sky::test::FramesAsk how{.width = kWide, .height = kHigh, .steps = film ? 8u : 1u, .film = film};
    const std::vector<std::int64_t> frames{0, 1, 2, 3, 4, 5}, back(frames.rbegin(), frames.rend());
    const auto all = sky::test::make_frames(*dev, workers, frames, how);
    ASSERT_EQ(all.failure, "");
    EXPECT_NE(all.bytes[0], all.bytes[5]);
    how.workers = 1, how.window = 1;
    const auto turned = sky::test::make_frames(*dev, workers, back, how), one = sky::test::make_frames(*dev, workers, {3}, how);
    ASSERT_EQ(turned.failure + one.failure, "");
    for (std::size_t k = 0; k < frames.size(); ++k) EXPECT_EQ(turned.bytes[5 - k], all.bytes[k]) << k << (film ? " of a film" : "");
    EXPECT_EQ(one.bytes[0], all.bytes[3]);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::clear::test
