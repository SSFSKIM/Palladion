// A surface that rests while the camera goes by is cut once for some frames together (chooser.h, Choice::scene).
#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <random>
#include <thread>

#include "palladion/render/patches/chooser.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"
#include "world.h"

namespace palladion::render::patches::testing {
namespace {
namespace et = palladion::eval::test;
namespace S = palladion::schema;
using P = S::PropertyId;

/// Waves under a camera, and frames of them.
struct Waves : et::Package {
  std::vector<std::uint32_t> roots;
  std::uint32_t eye, waves;
  std::shared_ptr<const scene::OpenedScene> scene;
  explicit Waves(bool perspective = true) {
    eye = camera(0, perspective ? S::Projection::Perspective : S::Projection::Orthographic);
    base(eye, P::Translation, et::constant({0, 0, 6}));
    base(eye, perspective ? P::VerticalFov : P::OrthoHeight, et::constant({perspective ? .8 : 4}));
    const auto u = b.param(0), v = b.param(1);
    waves = surface(0, (u - .5) * 6.0, (v - 1.0) * 3.0, .2 * sin(u * 20.0) * cos(v * 9.0), 65);
    auto& p = *pkg->composition->nodes[waves]->kind.AsSurface()->source.AsParametricSurface();
    p.u_patches = p.v_patches = 2;
  }
  void slide(std::uint32_t n, std::int64_t from, std::int64_t length, std::array<double, 3> a, std::array<double, 3> z) {
    const std::uint32_t iv = frames(length);
    roots.push_back(from ? seq({frames(from), iv}) : iv);
    tween(n, P::Translation, iv, et::constant({a[0], a[1], a[2]}), et::constant({z[0], z[1], z[2]}));
  }
  void open(std::int64_t length) {
    roots.push_back(frames(length));
    t().root = par(roots);
    const auto made = et::build(*this);
    ASSERT_TRUE(made);
    ir::Diagnostics d;
    scene = scene::OpenedScene::open(made->file, d);
    ASSERT_TRUE(scene) << et::messages(d);
  }
  std::shared_ptr<const scene::FrameDescription> frame(std::int64_t f, bool alone = false, std::uint32_t height = 540) const {
    scene::Worker w(scene);
    ir::Diagnostics d;
    const auto made = w.describe(f, {1}, d);
    EXPECT_TRUE(made) << et::messages(d);
    const Resources find = [&](const ir::Hash& h) { return scene->evaluator().resource(h).value_or(std::span<const std::uint8_t>()); };
    return by_the_picture(made, find, {height, 4, alone ? nullptr : scene.get(), f});
  }
  const scene::Patches& patches(std::int64_t f, bool alone = false) {
    kept.push_back(frame(f, alone));
    return *kept.back()->scene3->draw(0).kernel.patches;
  }
  std::vector<std::shared_ptr<const scene::FrameDescription>> kept;
};

TEST(HeldCut, FramesThatLieTogetherHaveOne) {
  for (const bool perspective : {true, false}) {
    Waves s(perspective);
    s.slide(s.eye, 0, 72, {0, 0, 6}, {1, .4, 5.5});
    s.open(72);
    const auto first = s.patches(0).hash;
    for (const int f : {1, 7, 23}) EXPECT_EQ(s.patches(f).hash, first) << f;
    EXPECT_NE(s.patches(24).hash, first);
    EXPECT_EQ(s.patches(24).hash, s.patches(47).hash);
    EXPECT_NE(s.patches(0, true).hash, s.patches(1, true).hash) << "each its own without the scene";
    // As fine wherever one of their cameras looks as that camera asks for, and hardly more than each alone.
    for (const int f : {0, 11, 23}) {
      EXPECT_GE(s.patches(f).count * 1.02 + 2, s.patches(f, true).count) << f;
      EXPECT_LE(s.patches(f).count, 1.25 * s.patches(f, true).count + 8) << f;
    }
  }
}

// Wherever a camera of several looks at a surface, its cells are at most as wide as those that it has by itself.
TEST(HeldCut, IsAsFineAsEachOfItsCamerasAsks) {
  const auto all = eval::testing::shapes();
  for (const char* name : {"sphere", "ripple"}) {
    const Shape& s = *std::ranges::find(all, name, &Shape::name);
    const Made m(s);
    std::vector<eval::Eye> eyes;
    for (int k = 0; k <= 4; ++k) eyes.push_back(eye_of(s.flight(.1 * k), 540));
    const Grid together = m.grid(s.time, eyes);
    std::size_t most = 0;
    for (const eval::Eye& e : eyes) most = std::max(most, m.grid(s.time, e).patches.size());
    EXPECT_GE(together.patches.size(), most) << name;
    EXPECT_EQ(m.grid(s.time, {&eyes[2], 1}).patches.size(), m.grid(s.time, eyes[2]).patches.size());
  }
}

TEST(HeldCut, WhatChangesHasItsOwn) {
  Waves s;
  s.slide(s.eye, 0, 72, {0, 0, 6}, {1, .4, 5.5});
  s.slide(s.waves, 30, 10, {0, 0, 0}, {0, 0, .5});
  s.open(72);
  EXPECT_EQ(s.patches(24).hash, s.patches(29).hash);
  EXPECT_NE(s.patches(29).hash, s.patches(30).hash);
  EXPECT_NE(s.patches(33).hash, s.patches(34).hash);
  EXPECT_EQ(s.patches(33).hash, s.patches(33, true).hash);
  EXPECT_EQ(s.patches(40).hash, s.patches(47).hash);
  EXPECT_NE(s.patches(40).hash, s.patches(24).hash);
}

// A camera that comes near fast asks for far more triangles at the end of some frames than at their beginning: fewer frames
// have one cut then, or each its own.
TEST(HeldCut, ACameraThatComesNearFastHasMoreOfThem) {
  Waves s;
  s.slide(s.eye, 0, 24, {0, 0, 60}, {0, 0, 1.5});
  s.open(72);
  std::vector<ir::Hash> all;
  for (int f = 0; f < 24; ++f) {
    all.push_back(s.patches(f).hash);
    EXPECT_LE(s.patches(f).count, 2. * s.patches(f, true).count + 12) << f;
  }
  EXPECT_GT(std::unique(all.begin(), all.end()) - all.begin(), 2);
  EXPECT_EQ(s.patches(24).hash, s.patches(47).hash);
}

// The same whoever asks, in whatever order, from several threads at once.
TEST(HeldCut, FollowsFromTheFrameAlone) {
  Waves s;
  s.slide(s.eye, 0, 40, {0, 0, 6}, {1, .4, 4});
  s.open(48);
  std::vector<ir::Hash> forward;
  for (unsigned round = 0; round < 3; ++round) {
    std::vector<int> order(48);
    std::iota(order.begin(), order.end(), 0);
    std::shuffle(order.begin(), order.end(), std::mt19937(round));
    std::vector<ir::Hash> again(48);
    std::vector<std::thread> threads;
    for (std::size_t t = 0; t < 4; ++t)
      threads.emplace_back([&, t] {
        for (std::size_t i = t; i < order.size(); i += 4) again[std::size_t(order[i])] = s.frame(order[i], false, 270)->digest;
      });
    for (auto& t : threads) t.join();
    if (!round)
      for (int f = 0; f < 48; ++f) forward.push_back(s.frame(f, false, 270)->digest);
    EXPECT_EQ(again, forward);
  }
}

}  // namespace
}  // namespace palladion::render::patches::testing
