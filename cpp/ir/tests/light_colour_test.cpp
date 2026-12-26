#include "palladion/ir/light_colour.h"

#include <gtest/gtest.h>

namespace palladion::ir {
namespace {

using D3 = std::array<double, 3>;

/// Where a set of primaries, given by their chromaticities, puts each channel: its CIE XYZ.
std::array<D3, 3> xyz_of(const std::array<std::array<double, 2>, 3>& xy) {
  constexpr double x = .3127, y = .3290;  // D65
  const D3 white{x / y, 1, (1 - x - y) / y};
  std::array<D3, 3> m;
  for (std::size_t k = 0; k < 3; ++k) m[k] = {xy[k][0] / xy[k][1], 1, (1 - xy[k][0] - xy[k][1]) / xy[k][1]};
  const auto det = [](const D3& a, const D3& b, const D3& c) {
    return a[0] * (b[1] * c[2] - b[2] * c[1]) - b[0] * (a[1] * c[2] - a[2] * c[1]) + c[0] * (a[1] * b[2] - a[2] * b[1]);
  };
  const double all = det(m[0], m[1], m[2]);
  const D3 share{det(white, m[1], m[2]) / all, det(m[0], white, m[2]) / all, det(m[0], m[1], white) / all};
  for (std::size_t k = 0; k < 3; ++k)
    for (double& v : m[k]) v *= share[k];
  return m;
}
D3 seen(const std::array<D3, 3>& m, const D3& c) {
  D3 o{};
  for (std::size_t k = 0; k < 3; ++k)
    for (std::size_t i = 0; i < 3; ++i) o[i] += m[k][i] * c[k];
  return o;
}

const D3 kColours[] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {.05, .42, .40}, {1, .72, .4}, {-.1, .4, 60}};

TEST(LightColour, IsTheSameLightByOtherPrimaries) {
  const auto srgb = xyz_of({{{.64, .33}, {.30, .60}, {.15, .06}}}), rec2020 = xyz_of({{{.708, .292}, {.170, .797}, {.131, .046}}});
  for (const D3& c : kColours) {
    const D3 light = to_light(c), want = seen(srgb, c), have = seen(rec2020, light), back = from_light(light);
    for (std::size_t k = 0; k < 3; ++k) {
      EXPECT_NEAR(have[k], want[k], 1e-9);
      EXPECT_NEAR(back[k], c[k], 1e-12);
    }
    EXPECT_NEAR(light_luminance(light), want[1], 2e-3);
  }
}

TEST(LightColour, AGreyIsTheSameBits) {
  for (const float v : {0.f, 1e-6f, .1f, .8f, 1.f, 3.7f, 65504.f}) {
    const std::array<float, 3> grey{v, v, v};
    EXPECT_EQ(to_light(grey), grey);
    EXPECT_EQ(from_light(grey), grey);
  }
}

TEST(LightColour, NoColourOfSrgbHasAChannelBelowNone) {
  for (int k = 0; k < 8; ++k)
    for (const double v : to_light(D3{double(k & 1), double(k >> 1 & 1), double(k >> 2 & 1)})) {
      EXPECT_GE(v, 0);
      EXPECT_LE(v, 1);
    }
}

/// A teal wall under a warm lamp (#1f6f78, #ffd3a3) by the matrices of the primaries' ledger (products.py): some of the red
/// comes back that a product in sRGB takes away.
TEST(LightColour, ALampOnAPaintIsAProductOfLights) {
  const D3 lamp{1.000000000, 0.651405637, 0.366252596}, paint{0.013702083, 0.158960835, 0.187820772};
  const D3 a = to_light(lamp), b = to_light(paint), seen = from_light(D3{a[0] * b[0], a[1] * b[1], a[2] * b[2]});
  const D3 want{0.034084213, 0.105677850, 0.070822120};
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(seen[k], want[k], 1e-6);
  EXPECT_GT(seen[0], 1.2 * lamp[0] * paint[0]);
}

TEST(LightColour, WhatFollowsAColourStays) {
  float v[4] = {1, 0, 0, .25f};
  turn_to_light(v);
  EXPECT_FLOAT_EQ(v[0], .627403896f);
  EXPECT_FLOAT_EQ(v[1], .069097289f);
  EXPECT_FLOAT_EQ(v[2], .016391439f);
  EXPECT_EQ(v[3], .25f);
}

}  // namespace
}  // namespace palladion::ir
