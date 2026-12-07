// Flicks and the frame grid (root I3, K1.c): exact conversions between integer
// Flicks and frames at a rational frame rate.
#include <gtest/gtest.h>

#include <cstdint>
#include <limits>

#include "palladion/eval/time.h"

namespace palladion::eval {
namespace {

TEST(FrameGrid, StandardRatesHaveWholeFlicksPerFrame) {
  // Flicks exist so that every standard video rate has a whole number of them per frame.
  for (auto [num, den] : {std::pair<std::int64_t, std::int64_t>{24000, 1001}, {24, 1}, {25, 1}, {30000, 1001},
                          {30, 1}, {48, 1}, {50, 1}, {60000, 1001}, {60, 1}, {90, 1}, {100, 1}, {120, 1},
                          {144, 1}, {240, 1}}) {
    const FrameGrid g{num, den};
    ASSERT_TRUE(g.whole_flicks_per_frame()) << num << "/" << den;
    const std::int64_t f = kFlicksPerSecond * den / num;
    EXPECT_EQ(g.frame_start(1), f);
    EXPECT_EQ(g.frame_start(1000), 1000 * f);
    EXPECT_EQ(g.frame_start(-3), -3 * f);
    EXPECT_EQ(g.frame_at(1000 * f), 1000);
    EXPECT_EQ(g.frame_at(1000 * f - 1), 999);
    EXPECT_EQ(g.frame_at(1000 * f + f - 1), 1000);
  }
  EXPECT_EQ(FrameGrid(24000, 1001).frame_start(1), 29'429'400);
}

TEST(FrameGrid, AFrameIsInRangeWhenItsSpanFitsInFlicks) {
  const FrameGrid g(60, 1);
  const std::int64_t per = kFlicksPerSecond / 60;
  const std::int64_t m = std::numeric_limits<std::int64_t>::max() / per;  // the last frame start that fits
  EXPECT_TRUE(g.frame_in_range(0));
  EXPECT_TRUE(g.frame_in_range(-1));
  EXPECT_TRUE(g.frame_in_range(m - 1));  // ends at m * per, which fits
  EXPECT_FALSE(g.frame_in_range(m));     // ends past INT64_MAX
  EXPECT_FALSE(g.frame_in_range(std::numeric_limits<std::int64_t>::max()));
  EXPECT_FALSE(g.frame_in_range(std::numeric_limits<std::int64_t>::min()));
}

TEST(FrameGrid, Rounding) {
  const FrameGrid g{60, 1};  // 11,760,000 Flicks per frame
  const std::int64_t f = 11'760'000;
  EXPECT_EQ(g.frames_ceil(f / 2), 1);
  EXPECT_EQ(g.frames_floor(f / 2), 0);
  EXPECT_EQ(g.frames_ceil(2 * f), 2);
  EXPECT_EQ(g.frames_floor(2 * f), 2);
  EXPECT_EQ(g.frames_ceil(-f / 2), 0);
  EXPECT_EQ(g.frames_floor(-f / 2), -1);
  EXPECT_EQ(g.nearest_frame(f / 2 - 1), 0);
  EXPECT_EQ(g.nearest_frame(f / 2), 1);  // a tie goes to the later frame
  EXPECT_EQ(g.nearest_frame(-f / 2), 0);
  EXPECT_EQ(g.nearest_frame(-f / 2 - 1), -1);
  EXPECT_TRUE(g.on_grid(3 * f));
  EXPECT_FALSE(g.on_grid(3 * f + 1));
  // The extremes of int64 convert without overflow.
  constexpr std::int64_t lo = std::numeric_limits<std::int64_t>::min(), hi = std::numeric_limits<std::int64_t>::max();
  EXPECT_EQ(g.frames_floor(hi), hi / f);
  EXPECT_EQ(g.frames_ceil(lo), lo / f);
}

TEST(FrameGrid, ARateWithAFractionalFrameKeepsFramesConsistent) {
  // 7 fps: 100,800,000 Flicks a frame, whole; 7/3 fps: 302,400,000, whole; 705,600,001/1
  // fps is not, and frame_at stays the inverse of frame_start there.
  const FrameGrid g{705'600'001, 1000};
  ASSERT_FALSE(g.whole_flicks_per_frame());
  for (std::int64_t frame = -50; frame <= 50; ++frame) {
    const std::int64_t t = g.frame_start(frame);
    EXPECT_EQ(g.frame_at(t), frame);
    EXPECT_EQ(g.frame_at(g.frame_start(frame + 1) - 1), frame);
  }
}

TEST(FrameGrid, Seconds) {
  EXPECT_EQ(FrameGrid::seconds(kFlicksPerSecond), 1.0);
  EXPECT_EQ(FrameGrid::seconds(kFlicksPerSecond / 2), 0.5);
}

}  // namespace
}  // namespace palladion::eval
