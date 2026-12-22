// A contact sheet's captions: the text, and that the strip and nothing else is drawn on.
#include "caption.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

namespace jobs = palladion::daemon::jobs;

TEST(Caption, NamesTheCellTheFrameAndTheTime) {
  EXPECT_EQ(jobs::caption_text(12, 1432, 1432 / 30.0), "#12  f1432  0:47.7");
  EXPECT_EQ(jobs::caption_text(1, 0, 0), "#1  f0  0:00.0");
  EXPECT_EQ(jobs::caption_text(110, 14399, 14399 / 30.0), "#110  f14399  7:59.9");
}

TEST(Caption, StaysInItsStrip) {
  const std::uint32_t w = 200, h = 60, x0 = 20, y0 = 30, width = 60;
  std::vector<std::uint8_t> sheet(std::size_t(w) * h * 3, 48);
  jobs::draw_caption("#110  f14399  7:59.9", sheet, w, x0, y0, width);  // longer than the strip
  std::size_t lit = 0;
  for (std::uint32_t y = 0; y < h; ++y)
    for (std::uint32_t x = 0; x < w; ++x) {
      if (sheet[(std::size_t(y) * w + x) * 3] == 48) continue;
      ++lit;
      EXPECT_TRUE(x >= x0 && x < x0 + width && y >= y0 && y < y0 + jobs::caption_height()) << x << "," << y;
    }
  EXPECT_GT(lit, 50u);
}
