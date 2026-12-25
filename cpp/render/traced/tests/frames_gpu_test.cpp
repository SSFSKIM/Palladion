// A small film with all of its light, through the frame loop: a frame is the same bytes however its sum is cut, whatever comes
// between and wherever it was stopped; and white things in even light can't be told from it.
#include <algorithm>
#include <set>
#include <thread>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "scene_build.h"

namespace palladion::render::traced::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::test::constant;
using P = schema::PropertyId;
using U = std::uint32_t;

struct Film : eval::test::Package {
  U block(std::array<double, 3> at, std::array<double, 3> half, std::array<double, 3> color, double opacity = 1) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const std::vector<U> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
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
  std::shared_ptr<const scene::OpenedScene> done() {
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
  /// A sun, a sky and a fill, which all the light stands for; a floor, a wall, something seen through, something that slides.
  std::shared_ptr<const scene::OpenedScene> room() {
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
    const auto slide = frames(12);
    t().root = par({slide});
    tween(mover, P::Translation, slide, constant({-1, .4, .7}), constant({.6, .2, .7}));
    return done();
  }
  /// Rough white things under light that is the same from every side; `many`: which light each other.
  std::shared_ptr<const scene::OpenedScene> even(bool many) {
    const auto eye = camera();
    base(eye, P::Translation, constant({0, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    const auto sky = light(0, S::LightKind::Sky);
    for (const P p : {P::LightColor, P::HorizonColor, P::GroundColor}) base(sky, p, constant({.2, .3, .4}));
    base(sky, P::Illuminance, constant({1}));
    std::vector<U> things{block({0, 0, -.5}, {12, 9, .5}, {1, 1, 1})};
    if (many)
      for (int k = 0; k < 6; ++k) things.push_back(block({-3.5 + 1.4 * k, .4 * (k % 3) - .4, .5 + .1 * k}, {.45, .6, .5 + .1 * k}, {1, 1, 1}));
    for (const U n : things) base(n, P::Roughness, constant({1}));
    t().root = par({frames(2)});
    return done();
  }
};

struct Pixels {
  std::vector<std::uint8_t> bytes;
  void keep(FramesAsk& ask) {
    ask.deliver = [this](U, std::span<const std::uint8_t> b) { bytes.assign(b.begin(), b.end()); };
  }
};

TEST(TracedFrames, TheSameBytesHoweverASumIsMade) {
  const auto scene = Film().room();
  ASSERT_TRUE(scene);
  const auto workers = std::make_shared<source::SceneWorkers>(scene);
  const std::vector<std::int64_t> two{3, 9};
  FramesAsk ask;
  ask.samples = 256, ask.steps = 2;
  const auto parts = parts_of(ask.width, ask.height, ask.samples);
  const U each = parts.back();
  ASSERT_GE(parts.size(), 4u);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  std::vector<ir::Hash> want;
  FramesMade made;
  {
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    {
      Frames engine(*dev, workers);
      FramesAsk whole = ask;
      whole.in_parts = false;
      made = engine.draw(1, two, whole);
      ASSERT_EQ(made.failure, "");
      EXPECT_EQ(engine.sums(1), 2 * each);
      want = made.bytes;
      EXPECT_NE(want[0], want[1]);
    }
    {
      Frames engine(*dev, workers);
      made = engine.draw(1, two, ask);
      ASSERT_EQ(made.failure, "");
      EXPECT_EQ(made.bytes, want) << "in parts";
      EXPECT_EQ(engine.sums(1), 2 * each) << "a part did not go on from the one before";
      made = engine.draw(2, two, ask);
      EXPECT_EQ(made.bytes, want) << "again";
      EXPECT_EQ(engine.sums(2), 0u);
      FramesAsk more = ask;
      more.samples = 2 * ask.samples;
      made = engine.draw(3, {two[0]}, more);
      EXPECT_EQ(made.failure, "");
      EXPECT_EQ(engine.sums(3), each) << "a picture of more samples did not go on from the one of fewer";
    }
    // Something else asked for while a sum is on its way.
    {
      FramesAsk plain = ask;
      plain.samples = 0, plain.cls = loop::Class::Edit;
      const auto alone = make_frames(*dev, workers, {5}, plain);
      ASSERT_EQ(alone.failure, "");
      Frames engine(*dev, workers);
      std::atomic<bool> under{false};
      engine.on_sums = [&](loop::JobId, U) { under = true; };
      FramesMade edit;
      engine.begin(1, two, ask, made);
      while (!under) std::this_thread::yield();
      engine.begin(2, {5}, plain, edit), engine.end(2, edit);
      const U at = engine.sums(1);
      engine.end(1, made);
      EXPECT_EQ(edit.bytes, alone.bytes) << "drawn beside a sum";
      EXPECT_EQ(made.bytes, want) << "with something drawn in between";
      EXPECT_LT(at, 2 * each) << "the edit waited for the whole of both frames";
    }
    // Stopped, and asked for again.
    {
      Frames engine(*dev, workers);
      engine.on_sums = [&](loop::JobId job, U at) {
        if (job == 1 && at == 2) engine.engine().cancel(1);
      };
      engine.begin(1, {two[0]}, ask, made), engine.end(1, made);
      EXPECT_NE(made.failure, "");
      const U before = engine.sums(1);
      EXPECT_GE(before, parts[1]);
      EXPECT_LT(before, each);
      made = engine.draw(2, {two[0]}, ask);
      EXPECT_EQ(made.bytes[0], want[0]) << "stopped and asked for again";
      EXPECT_LE(engine.sums(2), each - parts[1]) << "it did not go on from where it was";
    }
    EXPECT_TRUE(tk::noErrors(*dev));
  }
  // With room for two sums and little else: older ones go, and a stopped one still goes on from the last.
  {
    gpu::DeviceOptions small = options;
    small.budgets.derived = std::uint64_t(ask.width) * ask.height * 144 * 11 / 4;
    ASSERT_EQ(at_once(ask.width, ask.height, small.budgets.derived), 1u);
    PLD_GPU_OPEN(dev, small);
    Frames engine(*dev, workers);
    engine.on_sums = [&](loop::JobId job, U at) {
      if (job == 1 && at == 2) engine.engine().cancel(1);
    };
    engine.begin(1, {two[0]}, ask, made), engine.end(1, made);
    EXPECT_NE(made.failure, "");
    made = engine.draw(2, two, ask);
    EXPECT_EQ(made.bytes, want) << "with room for two sums";
    EXPECT_LE(engine.sums(2), 2 * each - parts[1]) << "it did not go on from where it was";
    EXPECT_TRUE(tk::noErrors(*dev));
  }
  // Whatever the memory held before.
  {
    gpu::DeviceOptions poisoned = options;
    poisoned.poison = true, poisoned.poisonPattern = 0x7f7fffffu;
    PLD_GPU_OPEN(dev, poisoned);
    EXPECT_EQ(make_frames(*dev, workers, two, ask).bytes, want) << "poisoned";
    EXPECT_TRUE(tk::noErrors(*dev));
  }
}

// A white thing gives back all that comes to it, what it doesn't mirror it scatters, and that is the same from every side however
// often it goes from one to another: the light of the sky.
TEST(TracedFrames, WhiteThingsInEvenLightAreNotSeen) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  std::array<double, 3> flat{};
  for (const bool many : {false, true}) {
    const auto scene = Film().even(many);
    ASSERT_TRUE(scene);
    FramesAsk ask;
    ask.width = 160, ask.height = 90, ask.samples = 1024;
    Pixels seen;
    seen.keep(ask);
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
    ASSERT_EQ(made.failure, "");
    ASSERT_EQ(seen.bytes.size(), std::size_t(ask.width) * ask.height * 4);
    std::array<double, 3> sum{};
    std::array<int, 3> least{255, 255, 255}, most{};
    for (std::size_t at = 0; at < seen.bytes.size(); at += 4)
      for (int c = 0; c < 3; ++c) {
        const int v = seen.bytes[at + c];
        sum[c] += v, least[c] = std::min(least[c], v), most[c] = std::max(most[c], v);
      }
    const double pixels = ask.width * ask.height;
    std::printf("[traced] %s: %.2f (%d-%d), %.2f (%d-%d), %.2f (%d-%d)\n", many ? "seven" : "one", sum[0] / pixels, least[0], most[0], sum[1] / pixels, least[1], most[1],
                sum[2] / pixels, least[2], most[2]);
    for (int c = 0; c < 3; ++c) {
      const double mean = sum[c] / pixels;
      if (many) EXPECT_NEAR(mean, flat[c], .5) << "channel " << c;
      else flat[c] = mean;
      EXPECT_LE(most[c] - least[c], many ? 12 : 6) << "channel " << c;
    }
  }
  EXPECT_LT(flat[0], flat[1]);
  EXPECT_LT(flat[1], flat[2]);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::traced::test
