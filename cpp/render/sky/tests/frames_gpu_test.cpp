// A small film with a sun, a sky and a fill through the frame loop: each frame is the same bytes whoever draws it, and its
// key views are lit once.
#include <algorithm>
#include <set>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"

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
  bool film = false;
  const auto draw = [&](gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t window, FramesMade& out) {
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    out = make_frames(*dev, workers, frames, {640, 360, film ? 8u : 1u, group_of(kQualities[0]), threads, window, film, {}});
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
  EXPECT_GT(made.key_lights, keys.size()) << "none was put away";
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

}  // namespace
}  // namespace palladion::render::sky::test
