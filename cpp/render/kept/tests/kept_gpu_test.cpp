// A small film whose light is read from key instants, through the frame loop: each frame is the same bytes whoever draws it,
// and no further from the exact picture than one that finds all of its light itself.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <set>

#include "../../sky/tests/frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"

namespace palladion::render::kept::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::test::constant;
using P = schema::PropertyId;
using sky::test::FramesAsk;
using sky::test::FramesMade;
using sky::test::make_frames;

/// Under a sun, a panel, a sky and a fill, a floor and a wall; from frame 6 on the camera goes along, a box slides from 12 to 52
/// before both lamps, and another turns. 72 frames, the last 16 at rest.
struct Film : eval::test::Package {
  std::uint32_t block(std::array<double, 3> at, std::array<double, 3> half, std::array<double, 3> color) {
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
    return n;
  }
  std::shared_ptr<const scene::OpenedScene> open(bool lamps = true, bool sky = true) {
    const auto eye = camera();
    base(eye, P::Translation, constant({-1, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    if (lamps) {
      base(light(), P::Illuminance, constant({1.5}));
      const auto panel = light(0, S::LightKind::Rectangle);
      auto& of = *pkg->composition->nodes[panel]->kind.AsLight();
      of.width = of.height = .6;
      base(panel, P::Translation, constant({1.5, .5, 6})), base(panel, P::Power, constant({120}));
    }
    if (sky) {
      const auto round = light(0, S::LightKind::Sky);
      base(round, P::LightColor, constant({.4, .6, 1})), base(round, P::HorizonColor, constant({.7, .8, 1})), base(round, P::GroundColor, constant({.3, .3, .3}));
      base(round, P::Illuminance, constant({1}));
    }
    base(light(0, S::LightKind::Fill), P::Illuminance, constant({.3}));
    block({0, 0, -.5}, {8, 6, .5}, {.7, .7, .7});
    block({0, 2.2, 1}, {6, .2, 1}, {.5, .6, .7});
    block({2.2, -.8, .5}, {.3, .3, .5}, {.3, .5, .8});
    const auto slides = block({-2, .4, .7}, {.5, .5, .7}, {.8, .4, .2}), turns = block({.4, -1.3, .6}, {.8, .1, .3}, {.4, .7, .3});
    const auto pan = frames(50), slide = frames(40), turn = frames(44), end = frames(72);
    t().root = par({end, seq({frames(6), pan}), seq({frames(12), slide}), seq({frames(12), turn})});
    tween(eye, P::Translation, pan, constant({-1, 0, 9}), constant({1.2, .3, 8.5}));
    tween(slides, P::Translation, slide, constant({-2, .4, .7}), constant({1.6, .7, .7}));
    tween(turns, P::Rotation, turn, constant({0, 0, 0, 1}), constant({0, 0, std::sin(.8), std::cos(.8)}));
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};
constexpr std::int64_t kFrames = 72;
std::string pipes() {  // PLD_PIPES: a folder in which its pipelines are kept from one run to the next
  const char* folder = std::getenv("PLD_PIPES");
  return folder ? folder : "";
}
std::vector<std::int64_t> run_of(std::int64_t first, std::int64_t end) {
  std::vector<std::int64_t> out;
  for (; first < end; ++first) out.push_back(first);
  return out;
}

TEST(LightFromKeys, TheSameBytesWhoeverDraws) {
  auto workers = std::make_shared<source::SceneWorkers>(Film().open());
  ASSERT_TRUE(workers->scene);
  std::vector<ir::Hash> want;
  bool film = false;
  const auto draw = [&](gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t window, FramesMade& out) {
    options.rays = true, options.pipelineCache = pipes();
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{.width = 640, .height = 360, .steps = film ? 8u : 1u, .workers = threads, .window = window, .film = film};
    ask.keys = true;
    out = make_frames(*dev, workers, frames, ask);
    ASSERT_EQ(out.failure, "");
    EXPECT_TRUE(tk::noErrors(*dev));
  };
  const auto same = [&](const char* how, const std::vector<std::int64_t>& frames, const FramesMade& made) {
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how;
    std::printf("[kept] %-28s %zu frames, %u keys lit, %u views read, %u sky views\n", how, frames.size(), made.light_keys, made.read, made.key_lights);
  };
  const gpu::DeviceOptions plain = tk::options();
  gpu::DeviceOptions poisoned = plain;
  poisoned.poison = true, poisoned.poisonPattern = 0x7f7fffffu;
  const auto all = run_of(0, kFrames);
  std::vector<std::int64_t> back(all.rbegin(), all.rend());
  FramesMade made;
  for (const bool blurred : {false, true}) {
    film = blurred;
    ASSERT_NO_FATAL_FAILURE(draw(plain, all, 0, 0, made));
    if (IsSkipped()) return;
    want = made.bytes;
    same(film ? "blurred, in order" : "in order", all, made);
    EXPECT_GE(made.read, 40u) << "its light isn't read from keys";
    EXPECT_GE(std::set<ir::Hash>(want.begin(), want.end()).size(), 48u) << "nothing moves";
    ASSERT_NO_FATAL_FAILURE(draw(plain, back, 1, 1, made));
    same("backwards, one thread", back, made);
    ASSERT_NO_FATAL_FAILURE(draw(poisoned, run_of(17, 43), 0, 0, made));
    same("a shard, poisoned", run_of(17, 43), made);
    for (const std::int64_t f : {9, 16, 29, 50}) {
      ASSERT_NO_FATAL_FAILURE(draw(plain, {f}, 0, 0, made));
      same("alone", {f}, made);
    }
  }
}

struct Of {
  const char* name;
  bool lamps, sky, film;
};
class CloseToOwnLight : public testing::TestWithParam<Of> {};
TEST_P(CloseToOwnLight, APictureWithLightFromKeys) {
  const char* size = std::getenv("PLD_KEPT_SIZE");  // of a slow device
  const std::uint32_t wide = size ? std::uint32_t(std::atoi(size)) : 640, high = wide * 9 / 16;
  const Of of = GetParam();
  auto workers = std::make_shared<source::SceneWorkers>(Film().open(of.lamps, of.sky));
  ASSERT_TRUE(workers->scene);
  gpu::DeviceOptions options = tk::options();
  options.rays = true, options.pipelineCache = pipes();
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  std::vector<std::vector<std::uint8_t>> pictures[2];
  const std::vector<std::int64_t> some{9, 14, 19, 22, 27, 30, 35, 41, 46, 53, 60};
  for (const bool keys : {false, true}) {
    auto& to = pictures[keys];
    to.resize(some.size());
    FramesAsk ask{.width = wide, .height = high, .steps = of.film ? 8u : 1u, .film = of.film};
    ask.keys = keys, ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> b) { to[at].assign(b.begin(), b.end()); };
    const FramesMade made = make_frames(*dev, workers, some, ask);
    ASSERT_EQ(made.failure, "");
    std::printf("[kept] %s: %.1f s, %u keys lit, %u views read, %u sky views\n", keys ? "from keys" : "its own", made.seconds, made.light_keys, made.read, made.key_lights);
    if (keys) EXPECT_GE(made.read, some.size() - 2);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
  for (std::size_t k = 0; k < some.size(); ++k) {
    const auto &a = pictures[0][k], &b = pictures[1][k];
    ASSERT_EQ(a.size(), b.size());
    std::size_t off = 0, far = 0;
    double sum = 0;
    for (std::size_t i = 0; i < a.size(); i += 4) {
      int d = 0;
      for (std::size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(a[i + c]) - int(b[i + c])));
      off += d > 3, far += d > 12, sum += d;
    }
    std::printf("[kept] %s, %s, frame %lld: %.3f codes apart, %zu pixels by over 3, %zu by over 12\n", of.name, of.film ? "blurred" : "sharp", (long long)some[k], sum / (wide * high), off, far);
    EXPECT_LT(sum / (wide * high), .4) << some[k];
    EXPECT_LT(far, wide * high / 1000) << some[k];
    if (const char* to = std::getenv("PLD_KEPT_PICTURES"))
      for (int which = 0; which < 2; ++which) {
        std::ofstream f(std::string(to) + "/" + of.name + (of.film ? "-blurred-" : "-sharp-") + std::to_string(some[k]) + (which ? "-keys" : "") + ".ppm", std::ios::binary);
        f << "P6\n" << wide << " " << high << "\n255\n";
        for (std::size_t i = 0; i < a.size(); i += 4) f.write(reinterpret_cast<const char*>(&pictures[which][k][i]), 3);
      }
  }
}
INSTANTIATE_TEST_SUITE_P(LightFromKeys, CloseToOwnLight,
                         testing::Values(Of{"lamps", true, false, false}, Of{"sky", false, true, false}, Of{"both", true, true, false}, Of{"lamps", true, false, true}, Of{"both", true, true, true}),
                         [](const auto& of) { return std::string(of.param.name) + (of.param.film ? "_blurred" : "_sharp"); });

}  // namespace
}  // namespace palladion::render::kept::test
