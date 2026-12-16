// Private test-only trial. The CPU checks every channel even on trace;
// only a kernel-running executor can compare the four raw GPU words.
#include <gtest/gtest.h>

#include "runner.h"
#include "palladion/gpu/testkit.h"

namespace palladion::pq {
namespace {
namespace tk = gpu::testkit;

struct Sequence {
  ThreadPool pool{1};
  StripBuilder builder{pool};
  Frame base;
  StripBuffer pinned;
  Overlay pixels;
  Runner* runner = nullptr;
  unsigned limit = 16384;
  size_t clears = 0, overrides = 0;
  size_t compared = 0;
  std::vector<uint32_t> baseline;
  bool different_colour = false, different_points = false;

  // A CPU oracle is independent of which GPU executor the test uses.
  // Separately, the GPU oracle builds dense and copies each record with
  // neither an override nor a directory lookup and no shared product.
  void step(const Frame& frame, Route expected, bool ids = false) {
    SCOPED_TRACE(int(expected));
    auto p = pinned.tiles.empty() ? std::nullopt : decide(base, pinned, frame, limit, ids);
    ASSERT_EQ(p ? p->route : Route::Fresh, expected);
    if (ids) return;  // explicit refusal: call the regular picking path
    StripBuffer strip;
    Overlay patch;
    std::optional<Rank> rank;
    if (!p) {
      base = frame;
      pinned = fresh(builder, frame.list);
      resolve(pinned, pool, pixels);
    } else if (!p->dirty.empty()) {
      ++overrides;
      rank.emplace(pinned.tiles.size()/kTileWords, p->dirty);
      strip = override_tiles(builder, *p, pinned, frame.list);
      resolve(strip, pool, patch);
      for (size_t i = 0; i < p->dirty.size(); ++i) {
        auto tile = p->dirty[i];
        if (!strip.tiles[i*kTileWords+1] && pinned.tiles[tile*kTileWords+1]) ++clears;
      }
    }
    auto all = fresh(builder, frame.list);
    Overlay oracle;
    resolve(all, pool, oracle);
    for (int y = 0; y < all.height; ++y) for (int x = 0; x < all.width; ++x) {
      size_t i = size_t(y)*all.width+x;
      int k = rank ? rank->find((y/4)*all.tiles_x+x/64) : -1;
      const auto& from = k < 0 ? pixels : patch;
      size_t j = k < 0 ? i : (4*k+y%4)*64+x%64;
      if (std::memcmp(&from.rgba.at(4*j), &oracle.rgba.at(4*i), 16) ||
          std::memcmp(&from.alpha_at.at(4*j), &oracle.alpha_at.at(4*i), 16) ||
          from.entity.at(j) != oracle.entity.at(i))
        FAIL() << "stale CPU tile at " << x << "," << y;
    }
    if (!runner) return;
    auto got = runner->run(p ? nullptr : &pinned, rank ? &strip : nullptr, rank ? &*rank : nullptr);
    ASSERT_EQ(got.published, !p);
    ASSERT_EQ(got.read_base, bool(p));
    ASSERT_EQ(got.dense_work, size_t(!p));
    ASSERT_EQ(got.strip_work, size_t(bool(rank)));
    ASSERT_EQ(got.gathers, size_t(bool(rank)));
    auto want = runner->run(&all, nullptr, nullptr, true);
    ASSERT_EQ(want.dense_work, 1u);
    ASSERT_FALSE(want.read_base || want.published || want.gathers);
    if (kernels) {
      ASSERT_EQ(want.y5.size(), size_t(all.width)*all.height*4);
      ASSERT_EQ(got.y5.size(), want.y5.size());
      if (!p) baseline = want.y5;
      ASSERT_EQ(baseline.size(), want.y5.size());
      for (size_t i = 0; i < want.y5.size(); ++i) {
        if (baseline[i] == want.y5[i]) continue;
        if (i % 4 < 2) different_colour = true;
        else different_points = true;
      }
      compared += want.y5.size();
      auto mismatch = std::mismatch(got.y5.begin(), got.y5.end(), want.y5.begin(), want.y5.end());
      if (mismatch.first != got.y5.end()) {
        size_t word = mismatch.first - got.y5.begin();
        FAIL() << "Y5 pixel " << word/4 << " word " << word%4 << " got " << *mismatch.first
               << " expected " << *mismatch.second;
      }
    }
  }
  bool kernels = false;
};

void exercise(gpu::Device* dev) {
  // Ragged extent. The two translucent shapes share a complex 4x4
  // region. Motion straddles two directory blocks and leaves a clear.
  curve::Path mark, other, far, fixed;
  mark.move_to({60,15}).line_to({80,15}).line_to({73,30}).close()
      .move_to({65,17}).line_to({70,17}).line_to({70,21}).close();
  other.move_to({51,17}).cubic_to({91,20},{54,13},{108,15}).line_to({60,25}).close();
  far.move_to({387,40}).line_to({452,41}).line_to({400,51}).close();
  fixed.move_to({142,2}).line_to({153,7}).line_to({138,9}).close();
  Frame a{{451, 49, {
    {&fixed, {}, {.5f,0,.1f,.8f}, FillRule::NonZero, 10},
    {&other, {}, {.15f,.1f,.2f,.4f}, FillRule::NonZero, 11},
    {&far, {}, {0,1,0,1}, FillRule::NonZero, 12},
    {&mark, {}, {.4f,.4f,0,.5f}, FillRule::EvenOdd, 13}
  }}, {}};
  Sequence s;
  std::optional<Runner> runner;
  if (dev) {
    runner.emplace(*dev);
    s.runner = &*runner;
    s.kernels = tk::runsKernels(*dev);
    s.limit = dev->facts().limits.maxTextureExtent;
    // Interrupt a cold build before recording. Retry from the same
    // immutable source must produce again, not read a pending result.
    auto dense = fresh(s.builder, a.list);
    runner->run(&dense, nullptr, nullptr, false, true);
    auto retried = runner->run(nullptr, nullptr, nullptr);
    ASSERT_TRUE(retried.published && !retried.read_base);
    runner->evict();
    auto evicted = runner->run(nullptr, nullptr, nullptr);
    ASSERT_TRUE(evicted.published && !evicted.read_base);
  }
  ASSERT_NO_FATAL_FAILURE(s.step(a, Route::Fresh));
  auto color = a;
  color.list.draws.back().color = {.2f,.2f,0,.25f};
  ASSERT_NO_FATAL_FAILURE(s.step(color, Route::Repaint));
  auto b = a;
  b.list.draws.back().transform = Affine::translate(160.125f, 8.5f);
  ASSERT_NO_FATAL_FAILURE(s.step(b, Route::Local));
  auto c = a;
  c.list.draws.back().transform = Affine::translate(-.125f, 3.999f);
  ASSERT_NO_FATAL_FAILURE(s.step(c, Route::Local));
  auto edge = a;
  edge.list.draws.back().transform = Affine::translate(385.5f, -.25f);
  ASSERT_NO_FATAL_FAILURE(s.step(edge, Route::Local));  // bit 31, cropped right edge
  edge.list.draws.back().transform.f = 32.375f;
  ASSERT_NO_FATAL_FAILURE(s.step(edge, Route::Local));  // last pixel row and overlap with far
  ASSERT_NO_FATAL_FAILURE(s.step(b, Route::Local));
  ASSERT_NO_FATAL_FAILURE(s.step(a, Route::Same));
  auto off = a;
  off.list.draws.back().transform.e = 500;
  ASSERT_NO_FATAL_FAILURE(s.step(off, Route::Local));
  ASSERT_GT(s.clears, 0u);
  ASSERT_EQ(s.overrides, 7u);
  EXPECT_FALSE(decide(a, s.pinned, b, 3));
  ASSERT_NO_FATAL_FAILURE(s.step(a, Route::Fresh, true));
  auto zero = a;
  zero.list.draws.back().color = {};
  ASSERT_NO_FATAL_FAILURE(s.step(zero, Route::Fresh));
  ASSERT_NO_FATAL_FAILURE(s.step(a, Route::Fresh));
  auto pan = a;
  pan.camera = Affine::translate(.125f, 1);
  for (auto& draw : pan.list.draws) draw.transform = pan.camera * draw.transform;
  ASSERT_NO_FATAL_FAILURE(s.step(pan, Route::Fresh));
  if (s.kernels) {
    EXPECT_TRUE(s.different_colour && s.different_points) << "vacuous Y5 oracle";
    std::printf("checked %zu raw Y5 words, %zu patches, %zu clears\n", s.compared, s.overrides, s.clears);
  }
}

TEST(PqOverlay, Cpu) { exercise(nullptr); }

TEST(PqOverlay, Device) {
  PLD_GPU_OPEN(dev, tk::options());
  if (tk::runsKernels(*dev)) ASSERT_TRUE(dev->validationState().api);
  exercise(dev.get());
  EXPECT_TRUE(tk::noErrors(*dev));
}
} // namespace
} // namespace palladion::pq
