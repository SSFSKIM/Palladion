// glass_step.h on a GPU: what each pixel of two views keeps of their glass, against the same composed in double from the
// draws' matrices.
#include <random>

#include "glass_frames.h"
#include "palladion/gpu/testkit.h"

namespace palladion::render::view3d::glass_test {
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

TEST(GlassStepGpu, KeepsWhatTheGlassAddsAndHidesAndItsNearestSurface) {
  PLD_GPU_OPEN(dev, tk::options());
  std::printf("[glass] device %s\n", tk::validationTag(*dev).c_str());
  const Sheets sheets;
  TestStore store(*dev);
  for (const auto& [linear, cards, x, ns] : {std::tuple{false, false, Extent{}, A(0)}, {true, true, Extent{}, A(0)},
                                             {true, true, Extent{250, 141, 16, 0}, A(300'000)}, {false, false, Extent{130, 74, 0, 0}, A(0)}}) {
    SCOPED_TRACE(::testing::Message() << x.width << "x" << x.height << " margin " << x.margin << " linear " << linear);
    const auto reg = registry(x);
    const Shot s = shot(linear, cards);
    Prepared p;
    ASSERT_NO_FATAL_FAILURE(prepare_shot(*dev, *reg, describe(sheets, s, x), sheets, store, x, p, ns));
    std::vector<std::uint8_t> words, whole;
    U attempts = 0;
    ASSERT_NO_FATAL_FAILURE(draw(*dev, nullptr, x, reg, p, sheets, 3000, words, attempts));
    EXPECT_GT(attempts, 1u) << "no pool overflowed";
    ASSERT_NO_FATAL_FAILURE(draw(*dev, nullptr, x, reg, p, sheets, 0, whole, attempts));
    EXPECT_EQ(words, whole);
    ASSERT_EQ(words.size(), x.bytes());
    std::array<U, 6> lists{};  // pixels by the most layers of their samples: none, and a class each
    U checked = 0, wrong = 0, outside = 0;
    std::set<U> nearest;
    for (U view = 0; view < kViews; ++view) {
      const Oracle oracle(x, s, p.data->view3d, view);
      for (U py = 0; py < x.down(); ++py)
        for (U px = 0; px < x.across(); ++px) {
          const auto want = oracle(px, py);
          if (!want) continue;
          const Pixel got = at(x, words, view, px, py);
          ++checked;
          const U layers = (want->layers + 3) / 4;
          ++lists[layers == 0 ? 0 : layers <= 8 ? 1 : layers <= 32 ? 2 : layers <= 128 ? 3 : layers <= 512 ? 4 : 5];
          outside += want->draw && (px < x.margin || py < x.margin || px >= x.margin + x.width || py >= x.margin + x.height);
          if (want->draw) nearest.insert(want->draw);
          double off = 0;
          for (int k = 0; k < 4; ++k) off = std::max({off, std::abs(got.light[k] - want->light[k]), linear ? std::abs(got.display[k] - want->display[k]) : 0.});
          const bool same = off < 4e-3 && got.draw == want->draw && std::abs(got.near - want->near) < 1e-5;
          if (same) continue;
          if (++wrong <= 5)
            ADD_FAILURE() << "view " << view << " at " << px << "," << py << ": light " << got.light[0] << " " << got.light[1] << " " << got.light[2] << " "
                          << got.light[3] << " for " << want->light[0] << " " << want->light[1] << " " << want->light[2] << " " << want->light[3] << ", display "
                          << got.display[0] << " " << got.display[3] << " for " << want->display[0] << " " << want->display[3] << ", draw " << got.draw << " at "
                          << got.near << " for " << want->draw << " at " << want->near << ", " << layers << " layers";
        }
    }
    std::printf("[glass] %u of %u pixels checked; by layers", checked, kViews * x.across() * x.down());
    for (U n : lists) std::printf(" %u", n);
    std::printf("; %u in the margin; %zu draws nearest; %u wrong\n", outside, nearest.size(), wrong);
    EXPECT_EQ(wrong, 0u);
    EXPECT_GT(checked, kViews * x.across() * x.down() / 2);
    for (std::size_t k = 0; k < lists.size() && x.width > 200; ++k) EXPECT_GT(lists[k], 100u) << "class " << k;
    if (x.margin) EXPECT_GT(outside, 100u);
    EXPECT_GT(nearest.size(), 20u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An opaque surface and a translucent one in one place: the later draw is in front, which the fill reads from the
// raster's alpha.
TEST(GlassStepGpu, OfTwoSurfacesInOnePlaceTheLaterDrawIsInFront) {
  PLD_GPU_OPEN(dev, tk::options());
  const Sheets sheets;
  TestStore store(*dev);
  const Extent x{128, 72, 16, 0};
  const auto reg = registry(x);
  for (const bool display : {false, true}) {
    const Shot::Sheet glass{-2, 0, 0, 1.5f, 2, 0, {.5f, .5f, .5f, .5f}}, wall{-2, 0, 0, 1.5f, 2, 0, {1, 1, 1, 1}, display, true};
    auto right = glass, behind = wall;
    right.x = behind.x = 2;
    const Shot s{{wall, glass, right, behind}, {}};
    Prepared p;
    ASSERT_NO_FATAL_FAILURE(prepare_shot(*dev, *reg, describe(sheets, s, x), sheets, store, x, p));
    std::vector<std::uint8_t> words;
    U attempts = 0;
    ASSERT_NO_FATAL_FAILURE(draw(*dev, nullptr, x, reg, p, sheets, 0, words, attempts));
    const Oracle oracle(x, s, p.data->view3d, 0);
    U front = 0, hidden = 0, wrong = 0;
    for (U py = 0; py < x.down(); ++py)
      for (U px = 0; px < x.across(); ++px) {
        const auto want = oracle(px, py);
        if (!want) continue;
        const Pixel got = at(x, words, 0, px, py);
        wrong += got.draw != want->draw || std::abs(got.light[3] - want->light[3]) > 1e-3;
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
}  // namespace palladion::render::view3d::glass_test
