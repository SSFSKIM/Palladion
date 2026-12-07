// The mirror's fragment decisions on the probes of fragment_probes.h (the GPU's equality with it
// is gpu_resolve_test): one equality rule for colours (-0 is +0), exact-colour reuse after a
// translucent blend, and a merge on every overflow.
#include <gtest/gtest.h>

#include "fragment_probes.h"

using namespace tier0_test;

TEST(Fragments, BlackAsMinusZeroIsTheSameColourAsBlack) {
  StripBuffer neg, pos;
  Overlay on = render(zero_probe(16, 8, -0.f).list, Mode::Hybrid64, 8, 4, &neg);
  Overlay op = render(zero_probe(16, 8, 0.f).list, Mode::Hybrid64, 8, 4, &pos);
  EXPECT_TRUE(neg.same_content(pos));
  for (const Paint& p : neg.paints)
    for (float v : p.color) EXPECT_FALSE(std::signbit(v));
  EXPECT_EQ(on.overflows, 0u);  // one fragment for both blacks
  EXPECT_EQ(on.rgba, op.rgba);
}

TEST(Fragments, AnOpaquePaintEqualToABlendedFragmentJoinsIt) {
  Overlay o = render(reuse_probe(16, 8, 7).list, Mode::Hybrid64, 8);
  EXPECT_EQ(o.overflows, 0u);
}

TEST(Fragments, EveryPixelOfTheTieProbeMerges) {
  Overlay o = render(tie_probe(16, 8, 7).list, Mode::Hybrid64, 8);
  EXPECT_GE(o.overflows, 16u * 8u);
}
