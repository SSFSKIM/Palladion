// The mirror's fragment decisions on the probes of fragment_probes.h (the GPU's equality with it
// is gpu_resolve_test): one equality rule for colours (-0 is +0), exact-colour reuse after a
// translucent blend, and a merge on every overflow.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>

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

TEST(Fragments, FixedPointProductsAreExactlyRoundedWithoutA64BitInteger) {
  Rng rng{99};
  for (int i = 0; i < 200000; ++i) {
    uint32_t a = uint32_t(rng.next() * (kFixedOne + 1)), b = uint32_t(rng.next() * (kFixedOne + 1));
    if (i < 4) a = i & 1 ? kFixedOne : 0, b = i & 2 ? kFixedOne : 0;
    ASSERT_EQ(mul_fixed(a, b), uint32_t((uint64_t(a) * b + (1u << 23)) >> 24)) << a << " * " << b;
  }
}

TEST(Fragments, ATranslucentStackMatchesClosedFormSourceOverInComplexAndSimpleTiles) {
  auto code = [](double v) { return int(std::floor(v * 255 + 0.5)); };
  for (auto [a, n] : {std::pair{0x1p-16f, 1024}, std::pair{0x1p-20f, 8192}, std::pair{0.001f, 2000}, std::pair{1.f / 255.f, 300}}) {
    StripBuffer sb;
    Overlay o = render(translucent_stack(a, n).list, Mode::Hybrid64, 8, 4, &sb);
    ASSERT_EQ((sb.tiles[size_t(kTileWords) * 0 + 3] & 1u), 1u) << "pixel (3, 3)'s 4 x 4 tile is complex";
    const double want = 1 - std::pow(1 - double(a), n);
    for (auto [x, y] : {std::pair{3, 3}, std::pair{16, 12}})
      for (int k = 0; k < 4; ++k) {
        float got = o.rgba[4 * (size_t(y) * 32 + size_t(x)) + size_t(k)];
        EXPECT_LE(std::abs(code(got) - code(want)), 1) << "a " << a << " n " << n << " pixel " << x << "," << y << " got " << got << " want " << want;
        EXPECT_NEAR(got, want, 1e-4) << "a " << a << " n " << n << " pixel " << x << "," << y;
      }
    EXPECT_LE(std::abs(code(o.rgba[4 * (3 * 32 + 3) + 3]) - code(o.rgba[4 * (12 * 32 + 16) + 3])), 1);
  }
}
