// What is seen in clear solids, through the frame loop: against what is known of them (docs/doperpowers/specs/2026-12-24-3d-light-definition.md,
// "Known answers"), against many ways taken at random, and the same bytes whoever draws a frame.
#include <algorithm>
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
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts()); \
  if (const auto why = view3d::test::surfaces_refusal(*dev); !why.empty()) GTEST_SKIP() << why;

struct Body { double ior = 1.5, after = 0; };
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
    if (look.clear) s.clear = std::make_unique<S::ClearBodyT>(), s.clear->ior = look.clear->ior, s.clear->depth = look.clear->after;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({to[0], to[1], to[2]})), base(n, P::Scale, constant({size[0], size[1], size[2]}));
    base(n, P::BaseColor, constant({look.color[0], look.color[1], look.color[2]})), base(n, P::Metalness, constant({look.metal})), base(n, P::Roughness, constant({look.rough}));
    if (look.glow != V{}) base(n, P::Emission, constant({look.glow[0], look.glow[1], look.glow[2]}));
    return n;
  }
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
    EXPECT_LE(std::abs(o.mean), 1) << what;
    EXPECT_LE(o.fine, 2) << what;
    EXPECT_LE(o.worst, 4) << what;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ClearGpu, APaneLetsThroughWhatItsFacesDontSendBack) {
  PLD_CLEAR_OPEN(dev);
  const auto wall = [](double v, bool pane, double keeps) {
    Still s;
    s.block({0, .4, -8}, {9, 6, .1}, glows(v));
    if (pane) s.block({0, .4, 0}, {2, 1.2, .25}, clear(1.5, 0, {keeps, keeps, keeps}, .5));
    return s;
  };
  const auto middle = [](U x, U y) { return x >= kWide / 2 - 20 && x < kWide / 2 + 20 && y >= kHigh / 2 - 12 && y < kHigh / 2 + 12; };
  for (const auto& [keeps, lets] : {std::pair{1., .92308}, {.5, .46098}}) {
    const Off o = off(picture(*dev, wall(.4, true, keeps)), picture(*dev, wall(.4 * lets, false, 1)), middle);
    say(keeps == 1 ? "a pane" : "a pane that keeps half", o);
    EXPECT_LE(std::abs(o.mean), 1);
    EXPECT_LE(o.fine, 1.5);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ClearGpu, DISABLED_Probe) {
  PLD_CLEAR_OPEN(dev);
  const auto at = [&](const Picture& p) { double a = 0; for (int j = -8; j < 8; ++j) for (int k = -8; k < 8; ++k) a += p[4 * std::size_t((90 + j) * int(kWide) + 160 + k)]; return a / 256; };
  std::vector<std::pair<double, double>> curve;
  for (int k = 0; k <= 12; ++k) { Still s; s.block({0, .4, -1.2}, {8, 8, 1}, glows(.6 * k / 12)); curve.push_back({at(picture(*dev, std::move(s))), k / 12.}); }
  const auto light = [&](double c) { for (std::size_t k = 1; k < curve.size(); ++k) if (c <= curve[k].first) return curve[k - 1].second + (c - curve[k - 1].first) / std::max(curve[k].first - curve[k - 1].first, 1e-6) / 12; return 9.; };
  for (const auto& [ior, d] : {std::pair{1.0, .5}, {1.333, 0.}, {1.333, .5}, {1.333, .8}, {1.333, 1.}, {2.42, .8}, {4., .5}}) {
    const auto scene = [&](bool wet) { Still s; s.sky({.6, .6, .6}, {.6, .6, .6}, {.6, .6, .6}, 0); s.block({0, .4, -1.2}, {8, 8, 1}, {{d, d, d}, 0, 1, {}, {}}); if (wet) s.block({0, .4, -.2}, {8, 8, .4}, clear(ior)); return s; };
    const double t = ior < 1.01 ? 1 : 0; (void)t;
    std::printf("[probe] ior %.3f d %.1f: dry %.4f, form %.4f, exact of 24 %.4f, of 256 %.4f\n", ior, d, light(at(picture(*dev, scene(false)))), light(at(picture(*dev, scene(true)))), light(at(picture(*dev, scene(true), "24"))), light(at(picture(*dev, scene(true), "256"))));
    std::fflush(stdout);
  }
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
       }, 20, 14, 5},
      {"a stone", [](Still& s) { s.turned({{At{0, -.55}, At{.75, .1}}, {At{.75, .1}, At{.75, .16}}, {At{.75, .16}, At{.45, .42}}, {At{.45, .42}, At{0, .42}}}, 8, {0, 0, .4}, {1, 1, 1}, clear(2.42)); }, 40, 24, 8},
      {"a ball and a dull block", [](Still& s) { s.ball({-.8, .1, .3}, {.7, .7, .7}, clear(1.5)), s.block({.9, 0, .3}, {.5, .58, .2}, clear(1.5, .35, {.7, .95, .85})); }, 20, 14, 5},
      {"amber about a thing", [](Still& s) { s.ball({0, .1, .2}, {1.1, .65, .7}, clear(1.54, 0, {.9, .45, .05})), s.block({.1, .1, .2}, {.3, .12, .15}, {{.03, .03, .03}, 0, .4, {}, {}}); }, 20, 14, 5}};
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
