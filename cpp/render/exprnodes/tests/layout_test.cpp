// The form's layout header (D16) states today's Prepass output buffer: every region's offset and the total equal
// Outputs' (prepass.h) for the same grid, steps and derivative choice.
#include <gtest/gtest.h>

#include "palladion/render/expr/prepass.h"
#include "palladion/render/exprnodes/layout.h"

namespace palladion::render::exprnodes {
namespace {

expr::Outputs today(std::uint32_t u, std::uint32_t v, std::uint32_t steps, bool derivatives) {
  expr::Outputs o;
  o.steps = steps;
  o.count = u * v;
  o.cells = (u - 1) * (v - 1);
  o.seam_words = (u + v + 63) / 64;  // prepass.cpp's check: one word per workgroup of the decision, for a grid surface
  o.derivatives = derivatives;
  return o;
}

TEST(ExprLayout, EqualsTodaysOutputsRegionByRegion) {
  for (std::uint32_t u : {2u, 3u, 17u, 64u, 65u, 2048u})
    for (std::uint32_t v : {2u, 5u, 48u, 300u})
      for (std::uint32_t steps : {1u, 2u, 8u})
        for (bool d : {false, true}) {
          SCOPED_TRACE(std::to_string(u) + "x" + std::to_string(v) + " steps " + std::to_string(steps) +
                       (d ? " derivatives" : ""));
          const StreamsLayout l = streams_layout(u, v, steps, d);
          const expr::Outputs o = today(u, v, steps, d);
          EXPECT_EQ(l.count, o.count);
          EXPECT_EQ(l.cells, o.cells);
          EXPECT_EQ(l.seam_words, o.seam_words);
          for (std::uint32_t s = 0; s <= steps; ++s) {
            EXPECT_EQ(l.draw_offset(s), o.draw_offset(s));
            if (d) EXPECT_EQ(l.derivative_offset(s), o.derivative_offset(s));
            EXPECT_EQ(l.flags_offset(s), o.flags_offset(s));
            EXPECT_EQ(l.index_offset(s), o.index_offset(s));
            EXPECT_EQ(l.seam_offset(s), o.seam_offset(s));
          }
          EXPECT_EQ(l.bytes(), o.bytes());
          EXPECT_EQ(l.draw_bytes() + (d ? l.draw_bytes() : 0) + l.flags_bytes() + l.index_bytes() + l.seam_bytes(),
                    l.bytes());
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

}  // namespace
}  // namespace palladion::render::exprnodes
