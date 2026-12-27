// The layer of engine.shutter's views on a GPU: what each pixel keeps of its transparent surfaces and cards, against the
// same composed in double from the draws' matrices.
#include <random>
#include <set>

#include "glass_frames.h"
#include "palladion/gpu/testkit.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;

// Sheets all over the views and past their edges, some of them opaque; heaps, one for each class of lists; and sheets that
// cut through one another, so that a pixel's samples see them in different orders.
Shot shot(bool linear, bool cards) {
  std::mt19937 random(7);
  const auto to = [&](float lo, float hi) { return lo + (hi - lo) * float(random() >> 8) / float(1u << 24); };
  Shot s;
  for (int i = 0; i < 40; ++i)
    s.sheets.push_back({to(-9, 9), to(-5, 5), to(-3, 3), to(.2f, 2.4f), to(.2f, 2.f), to(-.9f, .9f),
                        {to(0, 4), to(0, 4), to(0, 4), to(.1f, .9f)}, linear && i % 3 == 0, i % 7 == 2});
  for (const auto& [x, y, deep] : {std::tuple{-6.f, -2.6f, 20}, {-2.f, 2.8f, 90}, {2.f, -2.8f, 300}})
    for (int i = 0; i < deep; ++i)  // each in a layer of its own of the heap, drawn in another order than they lie
      s.sheets.push_back({x + to(-.05f, .05f), y + to(-.05f, .05f), -2 + 7.f / float(deep) * (float(i * 37 % deep) + to(.4f, .6f)), .8f, .6f, .15f,
                          {to(0, 1), to(0, 1), to(0, 1), to(0, 6.f / float(deep))}, linear && i % 5 == 1});
  for (int i = 0; i < 800; ++i)  // in front of everything opaque, or fewer would be stored, and on the camera's axis
    s.sheets.push_back({.12f + to(-.02f, .02f), -.05f, 4 + 4.f / 800 * (float(i * 37 % 800) + to(.4f, .6f)), .3f, .25f, 0,
                        {to(0, 1), to(0, 1), to(0, 1), to(0, .008f)}, linear && i % 5 == 1});
  for (int i = 0; i < 12; ++i)
    s.sheets.push_back({to(-.1f, .1f), to(-.1f, .1f), to(-.1f, .1f), 1.3f, .9f, -1.4f + .24f * float(i), {to(0, 1), to(0, 1), to(0, 1), .3f}});
  if (linear)
    for (auto& sheet : s.sheets)
      if (sheet.display) for (int k = 0; k < 3; ++k) sheet.colour[k] /= 4;
  if (cards)
    for (const auto& [x, y, z, turn] : {std::tuple{-8.6f, 1.2f, 2.f, .5f}, {3.f, .2f, 3.f, -.7f}, {0.f, -4.4f, -1.f, 0.f}, {8.8f, -3.9f, 1.f, .2f}})
      s.cards.push_back({x, y, z, 1.6f, .8f, turn, {.8f, .3f, .55f, .6f}, true});
  return s;
}

struct Drawer {
  gpu::Device& d;
  Meshes meshes;
  ir::Hash sheet;
  TestStore store;
  std::vector<std::uint8_t> words;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  std::shared_ptr<const FrameData> data;
  U attempts = 0;
  explicit Drawer(gpu::Device& device) : d(device), sheet(add_sheet(meshes)), store(device), reg(glass_registry(*registry(false), words)) {
    std::string why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  void operator()(const Shot& s, Extent& x, A dispatch_ns = 0, A nodes = 0) {
    words.clear();
    ASSERT_NO_FATAL_FAILURE(draw_glass(d, reg, pl, describe(sheet, s, x), meshes, store, dispatch_ns, nodes, x, data, attempts));
    ASSERT_EQ(words.size(), x.bytes());
  }
};

TEST(ShutterGlassGpu, KeepsWhatTheGlassAddsAndHidesAndItsNearestSurface) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev);
  for (auto [linear, cards, x, ns] : {std::tuple{false, false, Extent{}, A(0)}, {true, true, Extent{}, A(0)}, {true, true, Extent{250, 141}, A(300'000)},
                                      {false, false, Extent{130, 74}, A(0)}}) {
    SCOPED_TRACE(::testing::Message() << x.width << "x" << x.height << " linear " << linear);
    const Shot s = shot(linear, cards);
    ASSERT_NO_FATAL_FAILURE(draw(s, x, ns, 3000));
    EXPECT_GT(draw.attempts, 1u) << "no pool overflowed";
    const auto words = draw.words;
    ASSERT_NO_FATAL_FAILURE(draw(s, x, ns));
    EXPECT_EQ(words, draw.words);
    ASSERT_GE(x.margin, 16u);
    std::array<U, 6> lists{};  // pixels by the most layers of their samples: none, and a class each
    U checked = 0, wrong = 0, outside = 0, close = 0;
    std::set<U> nearest;
    for (U view = 0; view < kGlassViews; ++view) {
      const Oracle oracle(x, s, draw.data->view3d, glass_step_of(view));
      for (U py = 0; py < x.down(); ++py)
        for (U px = 0; px < x.across(); ++px) {
          const auto want = oracle(px, py);
          if (!want) continue;
          const GlassPixel got = at(x, words, view, px, py);
          ++checked;
          const U layers = (want->layers + 3) / 4;
          ++lists[layers == 0 ? 0 : layers <= 8 ? 1 : layers <= 32 ? 2 : layers <= 128 ? 3 : layers <= 512 ? 4 : 5];
          outside += want->draw && (px < x.margin || py < x.margin || px >= x.margin + x.width || py >= x.margin + x.height);
          if (want->draw) nearest.insert(want->draw);
          // Of a colour is kept its root, in nine bits (fragments.slang).
          double off = 0;
          const auto share = [](double got, double want) { return std::abs(got - want) / (2e-3 + 4e-3 * std::abs(want)); };
          for (int k = 0; k < 4; ++k) off = std::max({off, share(got.light[k], want->light[k]), linear ? share(got.display[k], want->display[k]) : 0.});
          close += want->close;
          const bool same = off < 1 && (want->close || got.draw() == want->draw) &&
                            std::abs(got.near - want->near) < 1e-5 + (want->close ? 3 : .5) * half_step(want->near);
          if (same) continue;
          if (++wrong <= 5)
            ADD_FAILURE() << "view " << view << " at " << px << "," << py << ": light " << got.light[0] << " " << got.light[1] << " " << got.light[2] << " "
                          << got.light[3] << " for " << want->light[0] << " " << want->light[1] << " " << want->light[2] << " " << want->light[3] << ", display "
                          << got.display[0] << " " << got.display[3] << " for " << want->display[0] << " " << want->display[3] << ", draw " << got.draw() << " at "
                          << got.near << " for " << want->draw << " at " << want->near << ", " << layers << " layers";
        }
    }
    std::printf("[glass] %u of %u pixels checked, margin %u; by layers", checked, kGlassViews * x.across() * x.down(), x.margin);
    for (U n : lists) std::printf(" %u", n);
    std::printf("; %u in the margin; %zu draws nearest, %u too close to tell; %u wrong; %u attempts\n", outside, nearest.size(), close, wrong, draw.attempts);
    EXPECT_EQ(wrong, 0u);
    EXPECT_GT(checked, kGlassViews * x.across() * x.down() / 2);
    EXPECT_LT(close, checked / 50);
    for (std::size_t k = 0; k < lists.size() && x.width > 200; ++k) EXPECT_GT(lists[k], 100u) << "class " << k;
    EXPECT_GT(outside, 100u);
    EXPECT_GT(nearest.size(), 20u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Films, the surfaces that hardly show, are blended without a list, each view's and a stored view's alike. Against a frame
// that must name its entities, and so has every film in its list, no value is off by more than the order of two films among
// each other can make; and the films are there.
TEST(FilmsGpu, BlendedTheyLookAsInTheirLists) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev);
  std::mt19937 random(11);
  const auto to = [&](float lo, float hi) { return lo + (hi - lo) * float(random() >> 8) / float(1u << 24); };
  Shot s;
  s.sheets.push_back({-3, 0, -3, 5, 5, 0, {.2f, .3f, .1f, 1}, false, true});
  for (int i = 0; i < 6; ++i) s.sheets.push_back({to(-7, 7), to(-4, 4), to(-2, 1), 1, .8f, to(-.8f, .8f), {to(0, 1), to(0, 1), to(0, 1), 1}, false, true});
  for (int i = 0; i < 5; ++i) s.sheets.push_back({to(-7, 7), to(-4, 4), to(-2, 3), 1.2f, 1, to(-.8f, .8f), {to(0, 1), to(0, 1), to(0, 1), to(.2f, .7f)}});
  Shot bare = s;
  for (int i = 0; i < 60; ++i) s.sheets.push_back({to(-7, 7), to(-4, 4), to(-4, 3), to(1, 4), to(1, 4), to(-.8f, .8f), {to(0, 12), to(0, 12), to(0, 12), to(.004f, .0155f)}});
  constexpr U width = 256, height = 144;
  const auto picture = [&](const Shot& shot, bool ids, bool shutter) {
    std::vector<std::uint8_t> out;
    Ask ask{.width = width, .height = height, .steps = kGlassSteps, .ids = ids, .two_views = shutter};
    if (shutter) ask.shutter = kGlassCheck;
    const auto desc = describe(draw.sheet, shot, Extent{width, height}, 1e-4f);
    for (std::size_t known = 1, tries = 0; tries < 8 && known != 0; ++tries) {
      const std::size_t before = ask.pools.size();
      Frame f;
      [&] { ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, draw.reg, draw.pl, desc, draw.meshes, draw.store, ask, f)); }();
      if (::testing::Test::HasFatalFailure()) return out;
      EXPECT_EQ(f.ran().contains(kGlassCheck), shutter);
      [&] { ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, out, nullptr, &ask.pools)); }();
      known = ask.pools.size() - before;
    }
    return out;
  };
  const auto listed = picture(s, true, false), without = picture(bare, true, false);
  ASSERT_GE(listed.size(), A(width) * height * 4);
  for (const bool shutter : {false, true}) {
    const auto blended = picture(s, false, shutter);
    ASSERT_GE(blended.size(), A(width) * height * 4);
    std::size_t differ = 0, off = 0, shown = 0;
    int most = 0;
    for (std::size_t i = 0; i < A(width) * height * 4; ++i) {
      const int by = std::abs(int(blended[i]) - listed[i]);
      differ += by > 0, off += by > 2, most = std::max(most, by), shown += std::abs(int(blended[i]) - without[i]) > 8;
    }
    std::printf("[films] %s: %zu values of %u differ, %zu by more than 2, %d at most; %zu show the films\n", shutter ? "two views" : "stored views", differ,
                width * height * 4, off, most, shown);
    EXPECT_GT(differ, 100u) << "nothing was blended";
    EXPECT_LE(off, shutter ? 40u : 0u);  // the lookup's own differences at edges
    EXPECT_GT(shown, 20'000u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An opaque surface and a transparent one in one place: the later draw is in front, which the fill reads from the
// raster's alpha.
TEST(ShutterGlassGpu, OfTwoSurfacesInOnePlaceTheLaterDrawIsInFront) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  // The two depths are equal bit for bit: one that the raster stored, one that a fragment works out from its slopes.
  if (gpu::testkit::executor() == "lavapipe") GTEST_SKIP() << "the CPU driver rounds a stored depth in its own way";
  Drawer draw(*dev);
  for (const bool display : {false, true}) {
    const Shot::Sheet glass{-2, 0, 0, 1.5f, 2, 0, {.5f, .5f, .5f, .5f}}, wall{-2, 0, 0, 1.5f, 2, 0, {1, 1, 1, 1}, display, true};
    auto right = glass, behind = wall;
    right.x = behind.x = 2;
    const Shot s{{wall, glass, right, behind}, {}};
    Extent x{128, 72};
    ASSERT_NO_FATAL_FAILURE(draw(s, x));
    const Oracle oracle(x, s, draw.data->view3d, glass_step_of(0));
    U front = 0, hidden = 0, wrong = 0;
    for (U py = 0; py < x.down(); ++py)
      for (U px = 0; px < x.across(); ++px) {
        const auto want = oracle(px, py);
        if (!want) continue;
        const GlassPixel got = at(x, draw.words, 0, px, py);
        wrong += got.draw() != want->draw || std::abs(got.light[3] - want->light[3]) > 1e-3;
        front += want->draw == 2;
        hidden += !want->draw && px > x.across() / 2;
      }
    EXPECT_EQ(wrong, 0u);
    EXPECT_GT(front, 300u);
    EXPECT_GT(hidden, 300u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
