// The form's layout (D16): the regions in their order, each step by step, none overlapping and none apart.
#include <gtest/gtest.h>

#include "palladion/render/exprnodes/layout.h"

namespace palladion::render::exprnodes {
namespace {

TEST(ExprLayout, EveryRegionBeginsWhereTheOneBeforeItEndsAndHoldsItsRecords) {
  for (std::uint32_t u : {2u, 3u, 17u, 64u, 65u, 2048u})
    for (std::uint32_t v : {2u, 5u, 48u, 300u})
      for (std::uint32_t steps : {1u, 2u, 8u})
        for (bool d : {false, true}) {
          SCOPED_TRACE(std::to_string(u) + "x" + std::to_string(v) + " steps " + std::to_string(steps) +
                       (d ? " derivatives" : ""));
          const StreamsLayout l = streams_layout(u, v, steps, d);
          std::uint64_t at = 0;
          const auto region = [&](std::uint64_t (StreamsLayout::*offset)(std::uint32_t) const, std::uint64_t bytes) {
            for (std::uint32_t s = 0; s < steps; ++s, at += bytes) EXPECT_EQ((l.*offset)(s), at) << "step " << s;
          };
          region(&StreamsLayout::draw_offset, std::uint64_t(u) * v * 24);
          if (d) region(&StreamsLayout::derivative_offset, std::uint64_t(u) * v * 24);
          region(&StreamsLayout::flags_offset, std::uint64_t(u) * v * 4);
          region(&StreamsLayout::index_offset, std::uint64_t(u - 1) * (v - 1) * 24);
          region(&StreamsLayout::seam_offset, (u + v + 63) / 64 * 4);
          EXPECT_EQ(l.bytes(), at);
        }
}

// Production's form has no derivative stream: A for every step, then F, I and S, each for every step.
TEST(ExprLayout, ProductionRegionsAreAThenFThenIThenS) {
  const StreamsLayout l = streams_layout(10, 7, 3);
  EXPECT_FALSE(l.derivatives);
  EXPECT_EQ(l.draw_offset(0), 0u);
  EXPECT_EQ(l.flags_offset(0), 3u * 70 * 24);
  EXPECT_EQ(l.index_offset(0), l.flags_offset(0) + 3u * 70 * 4);
  EXPECT_EQ(l.seam_offset(0), l.index_offset(0) + 3u * 54 * 24);
  EXPECT_EQ(l.bytes(), l.seam_offset(0) + 3u * 1 * 4);
}

// A surface cut by the picture has two numbers more for each sample, right behind its step's draw stream.
TEST(ExprLayout, PatchesHaveTheSharesOfAStepBehindItsDrawStream) {
  const StreamsLayout l = patches_layout(5, 3, 2);
  EXPECT_EQ(l.count, 5u * 289 + 3 * 17);
  EXPECT_EQ(l.cells, 5u * 256);
  std::uint64_t at = 0;
  for (std::uint32_t s = 0; s < 2; ++s) {
    EXPECT_EQ(l.draw_offset(s), at);
    at += l.count * 24ull;
    EXPECT_EQ(l.shares_offset(s), at);
    at += l.count * 8ull;
    EXPECT_EQ(l.shares_words() * 4ull, l.shares_offset(s) - l.draw_offset(s));
  }
  for (std::uint32_t s = 0; s < 2; ++s) {
    EXPECT_EQ(l.flags_offset(s), at);
    at += l.count * 4ull;
  }
  for (std::uint32_t s = 0; s < 2; ++s) {
    EXPECT_EQ(l.index_offset(s), at);
    at += l.cells * 24ull;
  }
  EXPECT_EQ(l.bytes(), at);
  EXPECT_EQ(streams_layout(17, 85, 2).shares_words(), 0u);
}

}  // namespace
}  // namespace palladion::render::exprnodes
