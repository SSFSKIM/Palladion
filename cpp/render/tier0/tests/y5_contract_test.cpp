// What Y5 states (gpu_resolve.h) that a consumer relies on and that holds without a device: the one
// rounding rule from float to half, and the order of the 3D sample positions in b_s and the
// entity index, here on the CPU mirror (the GPU's equality with it is gpu_resolve_test).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier0/resolve.h"
#include "scene.h"

using namespace tier0_test;

TEST(Y5, HalvesRoundToNearestTiesToEvenWithSubnormals) {
  EXPECT_EQ(to_half(0.f), 0x0000);
  EXPECT_EQ(to_half(1.f), 0x3C00);
  EXPECT_EQ(to_half(0.5f), 0x3800);
  EXPECT_EQ(to_half(1.f / 3.f), 0x3555);                          // 0.33325..., nearest
  EXPECT_EQ(to_half(1.f + 0x1p-11f), 0x3C00);                     // halfway: to the even 1.0
  EXPECT_EQ(to_half(1.f + 3 * 0x1p-11f), 0x3C02);                 // halfway: to the even 1 + 2^-9
  EXPECT_EQ(to_half(1.f + 0x1p-11f + 0x1p-20f), 0x3C01);          // above halfway: up
  EXPECT_EQ(to_half(0x1p-24f), 0x0001);                           // the smallest subnormal
  EXPECT_EQ(to_half(0x1p-25f), 0x0000);                           // halfway to it: to the even 0
  EXPECT_EQ(to_half(3 * 0x1p-25f), 0x0002);                       // halfway: to the even 2^-23
  EXPECT_EQ(to_half(0.99999994f), 0x3C00);                        // the largest float below 1
  for (uint32_t h = 0; h < 0x7C00; ++h) EXPECT_EQ(to_half(from_half(uint16_t(h))), h) << h;  // exact round trip
}

TEST(Y5, BsFollowsTheDeviceSampleOrderAndTheEntityIsSamplePositionZeros) {
  // Pixel (2, 1) gets a quarter square over its top left, which holds only sample 0 at (0.375,
  // 0.125); pixel (5, 1) one over its top right, which holds only sample 1 at (0.875, 0.375);
  // pixel (2, 3) its bottom left (sample 2, (0.125, 0.625)); pixel (5, 3) its bottom right
  // (sample 3, (0.625, 0.875)).
  Scene s(8, 5);
  s.add(polygon({{2, 1}, {2.5f, 1}, {2.5f, 1.5f}, {2, 1.5f}}), {1, 1, 1, 0.5f});
  s.add(polygon({{5.5f, 1}, {6, 1}, {6, 1.5f}, {5.5f, 1.5f}}), {1, 1, 1, 0.5f});
  s.add(polygon({{2, 3.5f}, {2.5f, 3.5f}, {2.5f, 4}, {2, 4}}), {1, 1, 1, 0.5f});
  s.add(polygon({{5.5f, 3.5f}, {6, 3.5f}, {6, 4}, {5.5f, 4}}), {1, 1, 1, 0.5f});
  for (Mode m : {Mode::Hybrid64, Mode::Analytic, Mode::Mask64}) {
    Overlay o = render(s.list, m, 8);
    auto bs = [&](int x, int y, int i) { return o.alpha_at[4 * (size_t(y) * 8 + size_t(x)) + size_t(i)]; };
    const int px[4][2] = {{2, 1}, {5, 1}, {2, 3}, {5, 3}};
    for (int k = 0; k < 4; ++k)
      for (int i = 0; i < 4; ++i) EXPECT_EQ(bs(px[k][0], px[k][1], i), i == k ? 0.5f : 0.f) << mode_name(m) << " draw " << k << " b_" << i;
    EXPECT_EQ(o.entity[1 * 8 + 2], 1u) << mode_name(m);  // sample 0 covered
    for (int k = 1; k < 4; ++k) EXPECT_EQ(o.entity[size_t(px[k][1]) * 8 + size_t(px[k][0])], 0u) << mode_name(m);
  }
}

TEST(Y5, TheMirrorComparisonFailsAValueOutsideY5sRangeBeforeQuantising) {
  Overlay m;
  m.width = 1;
  m.height = 1;
  m.rgba = {0.25f, 0.5f, 0.75f, 1.f};
  m.alpha_at = {1.f, 1.f, 0.f, 0.5f};
  m.entity = {3};
  const uint16_t good[8] = {to_half(0.25f), to_half(0.5f), to_half(0.75f), to_half(1.f), to_half(1.f), to_half(1.f), 0, to_half(0.5f)};
  auto rec = [](const uint16_t* h) {
    std::array<uint32_t, 4> r{};
    for (int k = 0; k < 4; ++k) r[size_t(k)] = uint32_t(h[2 * k]) | uint32_t(h[2 * k + 1]) << 16;
    return r;
  };
  const uint32_t ent = 3;
  EXPECT_TRUE(compare_with_mirror(m, rec(good).data(), &ent).within_fd15());
  // NaN, +inf, -inf, above 1 and below 0, in a colour channel and in a b_s channel.
  for (uint16_t bad : {uint16_t(0x7E00), uint16_t(0x7C00), uint16_t(0xFC00), uint16_t(0x3E00), uint16_t(0xB800)})
    for (int k : {0, 3, 5}) {
      uint16_t h[8];
      std::copy(good, good + 8, h);
      h[k] = bad;
      MirrorDiff d = compare_with_mirror(m, rec(h).data(), &ent);
      EXPECT_EQ(d.invalid, 1u) << std::hex << bad << " at " << k;
      EXPECT_FALSE(d.within_fd15()) << std::hex << bad << " at " << k;
    }
  Overlay nan = m;  // and on the mirror's side
  nan.rgba[1] = std::nanf("");
  EXPECT_EQ(compare_with_mirror(nan, rec(good).data(), &ent).invalid, 1u);
}
