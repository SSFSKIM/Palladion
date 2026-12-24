// A small film with a sun, a sky and a fill through the frame loop: each frame is the same bytes whoever draws it, and its
// key views are lit once.
#include <algorithm>
#include <cmath>
#include <set>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"
#include "surfaces_here.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;
using eval::test::constant;
using P = schema::PropertyId;
namespace S = schema;

/// Rests, then the camera goes along while a box slides for a while, then rests: 60 frames.
struct Film : eval::test::Package {
  std::uint32_t block(std::array<double, 3> at, std::array<double, 3> half, std::array<double, 3> color, double opacity = 1) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const std::vector<std::uint32_t> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    base(n, P::Scale, constant({half[0], half[1], half[2]}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    if (opacity < 1) base(n, P::Opacity, constant({opacity}));
    return n;
  }
  std::shared_ptr<const scene::OpenedScene> open() {
    const auto eye = camera();
    base(eye, P::Translation, constant({-1, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    base(light(), P::Illuminance, constant({2}));
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1})), base(fill, P::Illuminance, constant({.3}));
    block({0, 0, -.5}, {8, 6, .5}, {.7, .7, .7});
    block({0, 2, 1}, {6, .2, 1}, {.5, .6, .7});
    block({2, .6, .6}, {.4, .5, .6}, {.3, .5, .8}, .5);
    const auto mover = block({-1, .4, .7}, {.6, .6, .7}, {.8, .4, .2});
    const auto pan = frames(40), slide = frames(18), end = frames(60);
    t().root = par({end, seq({frames(10), pan}), seq({frames(22), slide})});
    tween(eye, P::Translation, pan, constant({-1, 0, 9}), constant({1.5, .3, 8.5}));
    tween(mover, P::Translation, slide, constant({-1, .4, .7}), constant({.6, .2, .7}));
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};
std::vector<std::int64_t> run_of(std::int64_t first, std::int64_t end) {
  std::vector<std::int64_t> out;
  for (; first < end; ++first) out.push_back(first);
  return out;
}

TEST(SkyFrames, TheSameBytesWhoeverDraws) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const auto all = run_of(0, 60);
  std::vector<ir::Hash> want;
  bool film = false, lit = false;  // whether the light from all round is drawn here
  const auto draw = [&](gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t window, FramesMade& out) {
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    lit = view3d::test::surfaces_refusal(*dev).empty();
    out = make_frames(*dev, workers, frames, {640, 360, film ? 8u : 1u, "", threads, window, film, {}});
    ASSERT_EQ(out.failure, "");
    EXPECT_TRUE(tk::noErrors(*dev));
  };
  const auto same = [&](const char* how, const std::vector<std::int64_t>& frames, const FramesMade& made) {
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how;
    std::printf("[sky] %-24s %zu frames, %u key views lit\n", how, frames.size(), made.key_lights);
  };
  const gpu::DeviceOptions plain = tk::options();
  FramesMade made;
  ASSERT_NO_FATAL_FAILURE(draw(plain, all, 0, 0, made));
  if (IsSkipped()) return;
  want = made.bytes;
  EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.begin() + 10).size(), 1u) << "a rest is one picture";
  EXPECT_EQ(std::set<ir::Hash>(want.begin() + 51, want.end()).size(), 1u) << "a rest is one picture";
  std::set<ir::Hash> keys;
  scene::Worker w(scene);
  for (const std::int64_t f : all) {
    ir::Diagnostics d;
    const auto desc = w.describe(f, {}, d);
    ASSERT_TRUE(desc && desc->around);
    for (const auto& k : desc->around->keys) keys.insert(k.seen->digest);
  }
  // Not for every frame that reads it: again only where the room it had was too small, or nobody was known to want it yet.
  EXPECT_LE(made.key_lights, 3 * keys.size());
  same("in order", all, made);

  ASSERT_NO_FATAL_FAILURE(draw(plain, all, 1, 1, made));
  same("one thread, one at a time", all, made);
  std::vector<std::int64_t> back(all.rbegin(), all.rend());
  ASSERT_NO_FATAL_FAILURE(draw(plain, back, 0, 0, made));
  same("backwards", back, made);
  ASSERT_NO_FATAL_FAILURE(draw(plain, run_of(17, 43), 0, 0, made));
  same("a shard", run_of(17, 43), made);
  for (const std::int64_t f : {15, 23, 39}) {
    ASSERT_NO_FATAL_FAILURE(draw(plain, {f}, 0, 0, made));
    same("alone", {f}, made);
  }
  gpu::DeviceOptions small = plain;
  small.budgets.derived = 24ull << 20;  // no room for the light of two key views
  ASSERT_NO_FATAL_FAILURE(draw(small, all, 0, 0, made));
  same("nothing kept for long", all, made);
  if (lit) EXPECT_GT(made.key_lights, keys.size()) << "none was put away";
  // Whatever its memory held before.
  gpu::DeviceOptions poisoned = plain;
  poisoned.poison = true, poisoned.poisonPattern = 0x7f7fffffu;
  ASSERT_NO_FATAL_FAILURE(draw(poisoned, all, 0, 0, made));
  same("poisoned", all, made);
  // And blurred, where a frame that moves is two views of its own, over the same key views.
  film = true;
  const std::vector<ir::Hash> sharp = want;
  ASSERT_NO_FATAL_FAILURE(draw(plain, all, 0, 0, made));
  want = made.bytes;
  EXPECT_NE(want[25], sharp[25]) << "nothing is blurred";
  EXPECT_EQ(want[55], sharp[55]) << "a rest is another picture";
  ASSERT_NO_FATAL_FAILURE(draw(plain, back, 1, 1, made));
  same("blurred, backwards, one thread", back, made);
  ASSERT_NO_FATAL_FAILURE(draw(poisoned, run_of(17, 43), 0, 0, made));
  same("blurred, a shard, poisoned", run_of(17, 43), made);
}

// A frame may be submitted before the verdict on a key view that it reads and another frame lights (Config::standsAfter).
// Here every third frame gives what it lights too little room, so what read it so early was drawn from a key view that
// is then thrown away. Those frames are drawn again, and all are the bytes of a run that waited for each verdict.
TEST(SkyFrames, AheadOfAWrongGuessTheSameBytes) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  std::vector<ir::Hash> want;
  for (const bool ahead : {false, true}) {
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{192, 108};
    ask.engine = [&](loop::EngineOptions& o) {
      o.startSmall = [](std::uint32_t pos) { return pos % 3 == 1; };
      o.core.standsAfter = o.core.standsAfterOverflow = ahead ? 0 : ~0u;
    };
    const FramesMade made = make_frames(*dev, workers, run_of(12, 32), ask);
    ASSERT_EQ(made.failure, "");
    EXPECT_TRUE(tk::noErrors(*dev));
    std::printf("[sky] %s: %llu drawn again for their own pools, %llu lost with what they read\n", ahead ? "ahead" : "waiting",
                (unsigned long long)made.retries, (unsigned long long)made.lost);
    EXPECT_GE(made.retries, 6u);
    if (ahead) EXPECT_GT(made.lost, 0u);
    if (want.empty()) want = made.bytes;
    EXPECT_EQ(made.bytes, want);
  }
}

/// Two small scenes as authors write them, that a camera sees from above and one side: a finely cut saddle under a fill, or
/// a ball on a floor under a sky and a fill. Or a ball alone under a sky that casts no shadows, with a faint panel or without.
struct Still : eval::test::Package {
  using V = std::array<double, 3>;
  static constexpr V kEye{4.96, -5.76, 3.36};
  /// As the camera sees it, which looks along -z here.
  static V seen(V p) {
    const double flat = std::hypot(kEye[0], kEye[1]), far = std::hypot(flat, kEye[2]);
    const V right{-kEye[1] / flat, kEye[0] / flat, 0}, back{kEye[0] / far, kEye[1] / far, kEye[2] / far};
    const V up{back[1] * right[2] - back[2] * right[1], back[2] * right[0] - back[0] * right[2], back[0] * right[1] - back[1] * right[0]};
    const auto along = [&](const V& a) { return p[0] * a[0] + p[1] * a[1] + p[2] * a[2]; };
    return {along(right), along(up), along(back)};
  }
  template <class At>
  void sheet(std::uint32_t wide, std::uint32_t high, At at, V color) {
    std::vector<double> p;
    std::vector<std::uint32_t> t;
    for (std::uint32_t j = 0; j <= high; ++j)
      for (std::uint32_t i = 0; i <= wide; ++i)
        for (const double x : seen(at(double(i) / wide, double(j) / high))) p.push_back(x);
    for (std::uint32_t j = 0; j < high; ++j)
      for (std::uint32_t i = 0; i < wide; ++i) {
        const std::uint32_t a = j * (wide + 1) + i, b = a + wide + 1;
        t.insert(t.end(), {a, a + 1, b, b, a + 1, b + 1});
      }
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    base(add(std::move(k), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred), P::BaseColor, constant({color[0], color[1], color[2]}));
  }
  std::shared_ptr<const scene::OpenedScene> open(bool saddle) {
    looks();
    base(light(0, S::LightKind::Fill), P::Illuminance, constant({.3}));
    const auto across = [](double x) { return 3 * x - 1.5; };
    if (saddle) {
      sheet(96, 96, [&](double u, double v) { return V{across(u), across(v), (across(u) * across(u) - across(v) * across(v)) / 2}; }, {.9, .1, .1});
    } else {
      const auto sky = light(0, S::LightKind::Sky);
      base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::Illuminance, constant({1}));
      sheet(1, 1, [](double u, double v) { return V{10 * u - 5, 10 * v - 5, 0}; }, {.7, .7, .7});
      ball(-1.6);
    }
    return built();
  }
  std::shared_ptr<const scene::OpenedScene> open_sky(bool panel) {
    looks();
    const auto sky = light(0, S::LightKind::Sky);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({1, .8, .5})), base(sky, P::GroundColor, constant({.1, .2, .1}));
    pkg->composition->nodes[sky]->kind.AsLight()->casts_shadows = false;
    if (panel) {
      const auto lamp = light(0, S::LightKind::Rectangle);
      auto& of = *pkg->composition->nodes[lamp]->kind.AsLight();
      of.width = of.height = 1, of.casts_shadows = true;
      base(lamp, P::Power, constant({1e-4})), base(lamp, P::Translation, constant({0, 0, 30}));
    }
    ball(0);
    return built();
  }

 private:
  void looks() {
    const auto eye = camera();
    base(eye, P::Translation, constant({0, 0, std::hypot(kEye[0], kEye[1], kEye[2])}));
    base(eye, P::ExposureEv100, constant({0}));
  }
  void ball(double x) {
    sheet(48, 24, [=](double u, double v) { return V{std::sin(M_PI * v) * std::cos(2 * M_PI * u) + x, std::sin(M_PI * v) * std::sin(2 * M_PI * u), 1 - std::cos(M_PI * v)}; }, {.3, .5, .8});
  }
  std::shared_ptr<const scene::OpenedScene> built() {
    t().root = frames(2);
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};
// Where a surface of the frame finds nothing of itself in a key view it asks for itself, in passes that run nowhere else;
// on a processor's driver a texture that one of them forgot to name ends the program.
TEST(SkyFrames, SmallScenesAreDrawnFromAnyPlace) {
  for (const bool saddle : {true, false}) {
    const auto scene = Still().open(saddle);
    ASSERT_TRUE(scene);
    gpu::DeviceOptions options = tk::options();
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    std::uint32_t lit = 0;
    const FramesMade made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, {320, 180, 1, "", 0, 0, false, [&](std::uint32_t, std::span<const std::uint8_t> b) {
      for (std::size_t i = 0; i + 3 < b.size(); i += 4) lit += b[i] + b[i + 1] + b[i + 2] > 60;
    }});
    EXPECT_EQ(made.failure, "");
    EXPECT_GT(lit, 320u * 180 / 20) << (saddle ? "the saddle" : "the ball and its floor") << " is not in the picture";
    EXPECT_TRUE(tk::noErrors(*dev));
  }
}

// A sky that casts no shadows is there in either way of shading a surface, which the lamps beside it choose. The plain one takes
// it by a straight line between what faces up and what faces down (ir::OpenLight), and is some codes off on what faces the
// horizon where that has a colour of its own.
TEST(SkyFrames, ASkyThatNothingDarkensIsThereBesideAPanelToo) {
  std::vector<std::uint8_t> pictures[2];
  for (const bool panel : {false, true}) {
    const auto scene = Still().open_sky(panel);
    ASSERT_TRUE(scene);
    gpu::DeviceOptions options = tk::options();
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    const FramesMade made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, {320, 180, 1, "", 0, 0, false,
                                        [&](std::uint32_t, std::span<const std::uint8_t> b) { pictures[panel].assign(b.begin(), b.end()); }});
    ASSERT_EQ(made.failure, "");
    EXPECT_EQ(made.key_lights, 0u);
    EXPECT_TRUE(tk::noErrors(*dev));
  }
  ASSERT_EQ(pictures[0].size(), pictures[1].size());
  int worst = 0, low = 255, high = 0;
  for (std::size_t i = 0; i < pictures[0].size(); ++i) {
    worst = std::max(worst, std::abs(int(pictures[0][i]) - int(pictures[1][i])));
    if (i % 4 == 2 && pictures[0][i] > 8) low = std::min(low, int(pictures[0][i])), high = std::max(high, int(pictures[0][i]));
  }
  std::printf("[sky] whole: %d codes between the two ways, blue from %d to %d\n", worst, low, high);
  EXPECT_LE(worst, 16);
  EXPECT_GT(high, low + 40) << "it is the same on all sides";
}

// Where nothing moves while the shutter is open, no shutter is seen: a casting sun, a sky and a fill, and a pane.
TEST(SkyFrames, WhatHoldsStillIsOnePictureWhateverTheShutter) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  std::vector<ir::Hash> sharp;
  const FramesAsk small{.width = 320, .height = 180};
  FramesAsk plain = small, film = small;
  plain.steps = 4, film.steps = 8, film.film = true, film.angle = 90;
  using Shutter = std::pair<const char*, const FramesAsk*>;
  for (const auto& [how, its] : {Shutter{"no shutter", &small}, Shutter{"4 plain steps", &plain}, Shutter{"90 degrees, two views", &film}}) {
    const FramesMade made = make_frames(*dev, workers, {3, 25, 57}, *its);  // two rests, and a frame of the slide and the pan
    ASSERT_EQ(made.failure, "") << how;
    if (sharp.empty()) sharp = made.bytes;
    EXPECT_EQ(made.bytes[0], sharp[0]) << how;
    EXPECT_EQ(made.bytes[2], sharp[2]) << how;
    EXPECT_EQ(made.bytes[1] == sharp[1], its == &small) << how;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::sky::test
