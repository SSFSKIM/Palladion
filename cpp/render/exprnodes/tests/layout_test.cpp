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
          for (std::uint32_t s = 0; s < steps; ++s) EXPECT_EQ(l.index_offset(s), at) << "one for every step";
          at += std::uint64_t(u - 1) * (v - 1) * 24;
          region(&StreamsLayout::seam_offset, (u + v + 63) / 64 * 4);
          EXPECT_EQ(l.bytes(), at);
        }
}

// Production's form has no derivative stream: A for every step, then F, I and S, each for every step but the triangles, which are there once.
TEST(ExprLayout, ProductionRegionsAreAThenFThenIThenS) {
  const StreamsLayout l = streams_layout(10, 7, 3);
  EXPECT_FALSE(l.derivatives);
  EXPECT_EQ(l.draw_offset(0), 0u);
  EXPECT_EQ(l.flags_offset(0), 3u * 70 * 24);
  EXPECT_EQ(l.index_offset(0), l.flags_offset(0) + 3u * 70 * 4);
  EXPECT_EQ(l.seam_offset(0), l.index_offset(0) + 54u * 24);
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

// A folded surface has A and F again for each side, each over all steps, so that a corner of a side has one number at every step.
TEST(ExprLayout, TheSidesOfAFoldLieBehindTheSurfacesOwnCorners) {
  for (const auto [folds, sides] : {std::pair{0u, 0u}, {1u, 2u}, {2u, 2u}, {3u, 4u}}) {
    SCOPED_TRACE("folds " + std::to_string(folds));
    const StreamsLayout l = streams_layout(10, 7, 3, false, folds), plain = streams_layout(10, 7, 3);
    EXPECT_EQ(l.sides(), sides);
    for (std::uint32_t step = 0; step < 3; ++step)
      for (std::uint32_t side = 0; side <= sides; ++side) {
        EXPECT_EQ(l.draw_offset(step) + 24ull * side * l.side_corners(), l.draw_offset(side * 3 + step));
        EXPECT_EQ(l.flags_offset(step) + 4ull * side * l.side_corners(), l.flags_offset(side * 3 + step));
      }
    EXPECT_EQ(l.reach(), sides * 3 * 70 + 70);
    EXPECT_LE(l.draw_offset(2) + 24ull * l.reach(), l.draw_bytes());
    EXPECT_EQ(l.flags_offset(0), (1 + sides) * 3ull * 70 * 24);
    EXPECT_EQ(l.index_offset(0), (1 + sides) * 3ull * 70 * 28);
    EXPECT_EQ(l.index_offset(2), l.index_offset(0) + (folds ? 2ull * 54 * 24 : 0));  // each step has its own folds
    EXPECT_EQ(l.bytes(), plain.bytes() + sides * 3ull * 70 * 28 + (folds ? 2ull * 54 * 24 : 0));
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes
