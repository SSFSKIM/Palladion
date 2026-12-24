// A contact sheet's cells against the definition of the box filter, pixel by pixel.
#include "box_filter.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

namespace palladion::daemon::jobs {
namespace {

using Bytes = std::vector<std::uint8_t>;

// The mean of every source pixel of the cell pixel, one at a time.
void by_definition(const Bytes& rgba, std::uint32_t w, std::uint32_t h, std::uint32_t cw, std::uint32_t ch, Bytes& sheet,
                   std::uint32_t sheet_w, std::uint32_t x0, std::uint32_t y0) {
  for (std::uint32_t y = 0; y < ch; ++y) {
    const std::uint32_t sy0 = std::uint32_t(std::uint64_t(y) * h / ch);
    const std::uint32_t sy1 = std::max(sy0 + 1, std::uint32_t(std::uint64_t(y + 1) * h / ch));
    for (std::uint32_t x = 0; x < cw; ++x) {
      const std::uint32_t sx0 = std::uint32_t(std::uint64_t(x) * w / cw);
      const std::uint32_t sx1 = std::max(sx0 + 1, std::uint32_t(std::uint64_t(x + 1) * w / cw));
      std::uint32_t acc[3] = {0, 0, 0}, n = 0;
      for (std::uint32_t sy = sy0; sy < sy1; ++sy)
        for (std::uint32_t sx = sx0; sx < sx1; ++sx, ++n)
          for (int c = 0; c < 3; ++c) acc[c] += rgba[(std::size_t(sy) * w + sx) * 4 + c];
      for (int c = 0; c < 3; ++c)
        sheet[(std::size_t(y0 + y) * sheet_w + x0 + x) * 3 + c] = std::uint8_t((acc[c] + n / 2) / n);
    }
  }
}

struct Size {
  std::uint32_t w, h, cw, ch;
};

void expect_same(const Size& s, const Bytes& rgba) {
  const std::uint32_t x0 = 5, y0 = 3, sheet_w = s.cw + 9, sheet_h = s.ch + 7;
  Bytes want(std::size_t(sheet_w) * sheet_h * 3, 48), got = want;
  by_definition(rgba, s.w, s.h, s.cw, s.ch, want, sheet_w, x0, y0);
  box_filter(rgba, s.w, s.h, s.cw, s.ch, got, sheet_w, x0, y0);
  // The whole sheet: nothing outside the cell is written.
  EXPECT_TRUE(got == want) << s.w << "x" << s.h << " to " << s.cw << "x" << s.ch;
  std::ranges::fill(got, 48);
  box_filter(rgba, s.w, s.h, s.cw, s.ch, got, sheet_w, x0, y0, s.ch / 3);
  box_filter(rgba, s.w, s.h, s.cw, s.ch, got, sheet_w, x0, y0, 0, s.ch / 3);
  EXPECT_TRUE(got == want) << s.w << "x" << s.h << " to " << s.cw << "x" << s.ch << ", in two parts";
}

TEST(BoxFilter, MatchesItsDefinition) {
  std::vector<Size> sizes = {
      {1920, 1080, 480, 270}, {960, 540, 480, 270},  {1280, 720, 480, 270}, {1080, 1920, 320, 569}, {1920, 1080, 477, 268},
      {64, 36, 480, 270},     {1, 1, 8, 8},          {7, 5, 7, 5},          {3, 2, 8, 1},
      {16, 257, 8, 1},        {16, 258, 8, 1},       {9, 1031, 8, 2},       // the sums' 16 bits end at 257 rows
      {1100, 1000, 1, 1},                                                   // more than 2^20 pixels in one
  };
  std::mt19937 rng(7);
  const auto up_to = [&](std::uint32_t most) { return 1 + std::uint32_t(rng() % most); };
  for (int i = 0; i < 60; ++i) sizes.push_back({up_to(200), up_to(200), up_to(90), up_to(90)});
  for (const Size& s : sizes) {
    Bytes rgba(std::size_t(s.w) * s.h * 4);
    for (auto& v : rgba) v = std::uint8_t(rng());
    expect_same(s, rgba);
    std::fill(rgba.begin(), rgba.end(), std::uint8_t(255));  // the largest sums
    expect_same(s, rgba);
  }
}

// Means on either side of a half, where a rounded reciprocal would first go wrong.
TEST(BoxFilter, RoundsHalvesUp) {
  for (const Size s : {Size{4, 4, 1, 1}, Size{3, 3, 1, 1}, Size{40, 27, 1, 1}, Size{1024, 1024, 1, 1}}) {
    const std::size_t n = std::size_t(s.w) * s.h;
    for (const std::uint32_t level : {0u, 1u, 127u, 254u})
      for (const std::size_t ones : {n / 2 - 1, n / 2, n / 2 + 1, n - 1}) {
        Bytes rgba(n * 4, std::uint8_t(level));
        for (std::size_t i = 0; i < ones * 4; ++i) rgba[i] = std::uint8_t(level + 1);
        expect_same(s, rgba);
      }
  }
}

}  // namespace
}  // namespace palladion::daemon::jobs
