// The CPU encode against literal codes and bytes. The NV12 bytes were computed outside the engine, from BT.709's
// constants with every operation rounded to binary32; none is a copy of this code's output.
#include "palladion/render/coverage2d/encode.h"

#include <gtest/gtest.h>

#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace palladion::render::coverage2d {
namespace {

using Bytes = std::vector<uint8_t>;
using Code3 = std::array<int, 3>;

// The rule itself, in binary64, for a value in [0, 1].
int formula(float linear) {
  const double x = linear;
  const double e = x <= 0.0031308 ? 12.92 * x : 1.055 * std::pow(x, 1.0 / 2.4) - 0.055;
  return int(std::floor(e * 255.0 + 0.5));
}

// A linear value in the middle of a code's interval, by the inverse transfer function.
float linear_of(int code) {
  const double e = code / 255.0;
  return float(e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4));
}

// A picture whose texels encode to `codes`. Its fourth values are NaN, which no output may read.
Picture picture(uint32_t width, uint32_t height, const std::vector<Code3>& codes) {
  Picture p{width, height, {}};
  for (const Code3& c : codes)
    p.pixels.push_back(
        {linear_of(c[0]), linear_of(c[1]), linear_of(c[2]), std::numeric_limits<float>::quiet_NaN()});
  return p;
}

const std::vector<Code3> kNine = {{255, 0, 0},     {0, 255, 0},   {0, 0, 255},    {255, 255, 255}, {0, 0, 0},
                                  {128, 128, 128}, {10, 200, 90}, {250, 30, 180}, {64, 96, 160}};

TEST(Coverage2dEncode, SrgbCodeOutsideTheUnitInterval) {
  constexpr float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
  EXPECT_EQ(srgb_code(nan), 0);
  EXPECT_EQ(srgb_code(-nan), 0);
  EXPECT_EQ(srgb_code(-inf), 0);
  EXPECT_EQ(srgb_code(-1.0f), 0);
  EXPECT_EQ(srgb_code(-0.0f), 0);
  EXPECT_EQ(srgb_code(0.0f), 0);
  EXPECT_EQ(srgb_code(std::numeric_limits<float>::denorm_min()), 0);
  EXPECT_EQ(srgb_code(1.0f), 255);
  EXPECT_EQ(srgb_code(1.5f), 255);
  EXPECT_EQ(srgb_code(inf), 255);
}

// The smallest binary32 of a code, and the one just below it: the first and last codes, both sides of the transfer
// function's change of segment (10 and 11), and some between.
TEST(Coverage2dEncode, SrgbThresholdSides) {
  struct Case {
    uint32_t bits;
    int code;
  };
  for (const Case c : {Case{0x391f22b4u, 1}, Case{0x39eeb40eu, 2}, Case{0x3b3cf936u, 10}, Case{0x3b50f2d1u, 11},
                       Case{0x3d4ec8d2u, 64}, Case{0x3e5b2d9au, 128}, Case{0x3efff37eu, 188},
                       Case{0x3f7c9671u, 254}, Case{0x3f7edc0eu, 255}}) {
    EXPECT_EQ(srgb_code(std::bit_cast<float>(c.bits)), c.code);
    EXPECT_EQ(srgb_code(std::bit_cast<float>(c.bits - 1)), c.code - 1);
  }
}

// Every threshold is where the binary64 rule changes code.
TEST(Coverage2dEncode, EveryThresholdIsTheRules) {
  for (int k = 1; k <= 255; ++k) {
    uint32_t lo = 0, hi = std::bit_cast<uint32_t>(1.0f);
    while (lo < hi) {
      const uint32_t mid = (lo + hi) / 2;
      if (srgb_code(std::bit_cast<float>(mid)) >= k)
        hi = mid;
      else
        lo = mid + 1;
    }
    ASSERT_GT(lo, 0u) << k;
    EXPECT_EQ(formula(std::bit_cast<float>(lo)), k);
    EXPECT_EQ(formula(std::bit_cast<float>(lo - 1)), k - 1);
    EXPECT_EQ(srgb_code(std::bit_cast<float>(lo)), k);
  }
}

TEST(Coverage2dEncode, Rgba8Bytes) {
  Picture p{3, 1, {}};
  p.pixels = {{0.0f, 1.0f, 0.5f, 0.0f},
              {std::bit_cast<float>(0x3e5b2d99u), std::bit_cast<float>(0x3e5b2d9au), 2.0f, 0.25f},
              {-1.0f, std::numeric_limits<float>::quiet_NaN(), std::bit_cast<float>(0x391f22b4u), 7.0f}};
  EXPECT_EQ(encode_rgba8(p), (Bytes{0, 255, 188, 255, 127, 128, 255, 255, 0, 0, 1, 255}));
}

// 1x1 becomes one block: six bytes and a zero tail in the packed form, none in the planes.
TEST(Coverage2dEncode, Nv12OfOnePixel) {
  const Picture p = picture(1, 1, {{200, 50, 25}});
  EXPECT_EQ(encode_nv12_packed(p), (Bytes{85, 85, 85, 85, 102, 195, 0, 0}));
  const Nv12Planes planes = encode_nv12_planes(p);
  EXPECT_EQ(planes.width, 2u);
  EXPECT_EQ(planes.height, 2u);
  EXPECT_EQ(planes.luma, (Bytes{85, 85, 85, 85}));
  EXPECT_EQ(planes.chroma, (Bytes{102, 195}));
}

TEST(Coverage2dEncode, Nv12RepeatsTheLastColumnAndRow) {
  // Both extents odd.
  const Bytes luma = {63, 173, 32, 32, 235, 16, 126, 126, 146, 91, 97, 97, 146, 91, 97, 97};
  const Bytes chroma = {100, 131, 184, 123, 135, 134, 159, 111};
  Bytes packed = luma;
  packed.insert(packed.end(), chroma.begin(), chroma.end());
  const Picture nine = picture(3, 3, kNine);
  EXPECT_EQ(encode_nv12_packed(nine), packed);
  const Nv12Planes planes = encode_nv12_planes(nine);
  EXPECT_EQ(planes.width, 4u);
  EXPECT_EQ(planes.height, 4u);
  EXPECT_EQ(planes.luma, luma);
  EXPECT_EQ(planes.chroma, chroma);

  // One row, then one column.
  EXPECT_EQ(encode_nv12_packed(picture(5, 1, {kNine.begin(), kNine.begin() + 5})),
            (Bytes{63, 173, 32, 235, 16, 16, 63, 173, 32, 235, 16, 16, 72, 133, 184, 123, 128, 128, 0, 0}));
  EXPECT_EQ(encode_nv12_packed(picture(1, 3, {kNine.begin(), kNine.begin() + 3})),
            (Bytes{63, 63, 173, 173, 32, 32, 32, 32, 72, 133, 240, 118}));
}

// Two blocks where the order of the binary32 sum decides a chroma code: Cr in the first, Cb in the second.
TEST(Coverage2dEncode, ChromaSumOrderIsTheDestinations) {
  const Picture p = picture(4, 2, {{60, 198, 165}, {119, 118, 218}, {190, 160, 45}, {48, 252, 202},  //
                                   {170, 74, 219}, {158, 121, 213}, {219, 195, 244}, {131, 249, 126}});
  const Bytes luma = {159, 124, 152, 192, 106, 132, 191, 201};
  Bytes packed = luma;
  packed.insert(packed.end(), {161, 124, 108, 101});
  EXPECT_EQ(encode_nv12_packed(p), packed);
  const Nv12Planes planes = encode_nv12_planes(p);
  EXPECT_EQ(planes.luma, luma);
  EXPECT_EQ(planes.chroma, (Bytes{161, 125, 109, 101}));
}

TEST(Coverage2dEncode, PictureSize) {
  EXPECT_TRUE(encode_rgba8({}).empty());
  EXPECT_TRUE(encode_nv12_packed({}).empty());
  EXPECT_TRUE(encode_nv12_planes({}).luma.empty());
  const Picture shorter{2, 2, {}};
  EXPECT_THROW(encode_rgba8(shorter), std::invalid_argument);
  EXPECT_THROW(encode_nv12_packed(shorter), std::invalid_argument);
  EXPECT_THROW(encode_nv12_planes(shorter), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::coverage2d
