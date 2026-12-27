// A small film in which light goes through panes of glass, one behind another, on its way to the floor: each frame is the
// same bytes whoever draws it, however many at once, and in whatever order its structures were made.
#include <set>

#include "../../sky/tests/frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"

namespace palladion::render::shadows::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::test::constant;
using P = schema::PropertyId;

struct Film : eval::test::Package {
  std::uint32_t block(std::array<double, 3> at, std::array<double, 3> half, double opacity = 1) {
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
    base(n, P::BaseColor, constant({.6, .6, .6}));
    if (opacity < 1) base(n, P::Opacity, constant({opacity}));
    return n;
  }
  std::shared_ptr<const scene::OpenedScene> open() {
    const auto eye = camera();
    base(eye, P::Translation, constant({-1, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    base(light(), P::Illuminance, constant({4}));
    block({0, 0, -.5}, {8, 6, .5});
    const auto end = frames(24);
    // Panes that let by a third, a seventh and the like: products of them round one way or another by their order.
    std::vector<std::uint32_t> panes;
    for (int k = 0; k < 14; ++k) panes.push_back(block({-1.5 + .2 * k, .1 * (k % 3), .4 + .15 * k}, {1.3 - .05 * k, .9, .01}, .12 + .053 * k));
    const auto goes = frames(24);
    t().root = par({end, goes});
    for (std::size_t k = 0; k < panes.size(); k += 2)
      tween(panes[k], P::Translation, goes, constant({-1.5 + .2 * double(k), 0, .4 + .15 * double(k)}), constant({1.2 - .2 * double(k), .3, .5 + .15 * double(k)}));
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

// A pane alone under a sun.
struct Pane : Film {
  std::shared_ptr<const scene::OpenedScene> open(double opacity, double lux, bool shadows) {
    base(camera(), P::Translation, constant({0, 0, 9}));
    const auto sun = light();
    pkg->composition->nodes[sun]->kind.AsLight()->casts_shadows = shadows;
    base(sun, P::Illuminance, constant({lux}));
    block({0, 0, 0}, {2, 2, .02}, opacity);
    t().root = frames(1);
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    return built ? scene::OpenedScene::open(built->file, d) : nullptr;
  }
};
// Light that a pane's near side has taken doesn't come to its far one: it shows as one does that takes no light away, under
// a sun as much fainter.
TEST(ShadowFrames, APanesFarSideGetsWhatItsNearOneLetsBy) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  const auto shown = [&](double opacity, double lux, bool shadows) {
    std::array<int, 3> middle{};
    const auto scene = Pane().open(opacity, lux, shadows);
    EXPECT_TRUE(scene);
    if (!scene) return middle;
    sky::test::FramesAsk ask{320, 180, 1};
    ask.deliver = [&](std::uint32_t, std::span<const std::uint8_t> rgba) {
      for (int c = 0; c < 3; ++c) middle[std::size_t(c)] = rgba[std::size_t(4 * (90 * 320 + 160) + c)];
    };
    EXPECT_EQ(sky::test::make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask).failure, "");
    return middle;
  };
  for (const double a : {.2, .35, .6}) {
    const auto got = shown(a, 4, true), want = shown(a, 4 * (1 + (1 - a) * (1 - a)) / (2 - a), false), all = shown(a, 4, false);
    std::printf("[shadows] a pane of %.2f: %d, for %d; were all of the light to come to both sides, %d\n", a, got[1], want[1], all[1]);
    for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(got[c], want[c], 1);
    EXPECT_GT(all[1], want[1] + 2);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ShadowFrames, TheSameBytesBehindGlassWhoeverDraws) {
  const auto scene = Film().open();
  ASSERT_TRUE(scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  std::vector<std::int64_t> all;
  for (std::int64_t f = 0; f < 24; ++f) all.push_back(f);
  std::vector<ir::Hash> want;
  const auto draw = [&](const char* how, gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, std::uint32_t threads, std::uint32_t window, std::uint32_t steps, bool film) {
    std::fprintf(stderr, "[shadows] %s, %u steps%s\n", how, steps, film ? ", looked up in two views" : "");
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    const auto made = sky::test::make_frames(*dev, workers, frames, {640, 360, steps, sky::group_of(sky::kQualities[0]), threads, window, film, {}});
    ASSERT_EQ(made.failure, "") << how;
    EXPECT_TRUE(tk::noErrors(*dev));
    if (want.empty()) want = made.bytes;
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how << ", " << steps << (film ? " steps looked up in two views" : " steps");
  };
  for (const auto& [steps, film] : {std::pair{1u, false}, {8u, false}, {8u, true}}) {
    want.clear();
    const gpu::DeviceOptions plain = tk::options();
    ASSERT_NO_FATAL_FAILURE(draw("in order", plain, all, 0, 0, steps, film));
    if (IsSkipped()) return;
    EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.end()).size(), all.size());
    ASSERT_NO_FATAL_FAILURE(draw("one at a time", plain, all, 1, 1, steps, film));
    ASSERT_NO_FATAL_FAILURE(draw("backwards", plain, {all.rbegin(), all.rend()}, 0, 0, steps, film));
    ASSERT_NO_FATAL_FAILURE(draw("a range", plain, {all.begin() + 7, all.begin() + 15}, 0, 0, steps, film));
    ASSERT_NO_FATAL_FAILURE(draw("alone", plain, {11}, 0, 0, steps, film));
    gpu::DeviceOptions other = plain;
    other.budgets.derived = 64 << 10;  // no structure is kept, nor made smaller for the next frame
    ASSERT_NO_FATAL_FAILURE(draw("nothing kept", other, all, 0, 0, steps, film));
    other = plain, other.poison = true, other.poisonPattern = 0x7f7fffffu;
    ASSERT_NO_FATAL_FAILURE(draw("poisoned", other, all, 0, 0, steps, film));
  }
}

}  // namespace
}  // namespace palladion::render::shadows::test
