#include "palladion/reference/ocio_check.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace palladion::reference;

namespace {
const char* kCg = "ocio://cg-config-latest";
uint64_t fnv1a(const void* p, size_t n) {
  uint64_t h = 0xcbf29ce484222325ull;
  for (size_t i = 0; i < n; ++i) h = (h ^ static_cast<const uint8_t*>(p)[i]) * 0x100000001b3ull;
  return h;
}
}  // namespace

// The registered set never changes under its name.
TEST(OcioPatches, RegisteredSetIsFixed) {
  auto p = ocio::patches();
  EXPECT_EQ(p.size() % ocio::kPatchWidth, 0u);
  ImageF32 img = ocio::patch_image();
  EXPECT_EQ(img.width, ocio::kPatchWidth);
  EXPECT_EQ(size_t(img.width) * size_t(img.height), p.size());
  size_t real = 0;
  for (auto& q : p) real += q.group != "pad";
  EXPECT_EQ(real, 1436u);
  EXPECT_EQ(fnv1a(img.v.data(), img.v.size() * 4), 4944112492105343584ull);  // pinned when the set was registered
}

// The plumbing against an independent computation: the un-tone-mapped sRGB view of the
// built-in CG config is the sRGB encoding of the clamped linear value.
TEST(OcioCheck, UntonemappedSrgbIsTheSrgbEncoding) {
  ocio::Expected e = ocio::expected_codes({kCg, "Linear Rec.709 (sRGB)", "sRGB - Display", "Un-tone-mapped"});
  EXPECT_TRUE(e.non_finite.empty());
  auto p = ocio::patches();
  int worst = 0;
  size_t exact = 0;
  for (size_t i = 0; i < p.size(); ++i)
    for (int c = 0; c < 3; ++c) {
      double v = std::clamp(double(p[i].rgb[c]), 0.0, 1.0);
      double enc = v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
      int want = int(std::floor(enc * 255 + 0.5)), got = e.codes.v[i * 3 + size_t(c)];
      worst = std::max(worst, std::abs(want - got));
      exact += want == got;
    }
  EXPECT_LE(worst, 1);
  EXPECT_GT(double(exact) / double(p.size() * 3), 0.99);
}

TEST(OcioCheck, ComparisonBitesAtTwoCodes) {
  ocio::Expected e = ocio::expected_codes({kCg, "Linear Rec.709 (sRGB)", "sRGB - Display", "ACES 2.0 - SDR 100 nits (Rec.709)"});
  ocio::Comparison same = ocio::compare(e, e.codes);
  EXPECT_EQ(same.max_abs_code, 0);
  EXPECT_EQ(same.patches_compared + e.non_finite.size(), ocio::patches().size());
  ImageU8 c = e.codes;
  size_t mid = 1 + 14 * 8;  // the grey ramp's 0.18
  c.v[mid * 3] = uint8_t(c.v[mid * 3] + 1);
  EXPECT_EQ(ocio::compare(e, c).max_abs_code, 1);
  c.v[mid * 3] = uint8_t(c.v[mid * 3] + 1);
  ocio::Comparison r = ocio::compare(e, c);
  EXPECT_EQ(r.max_abs_code, 2);
  EXPECT_EQ(r.worst_patch, int(mid));
  // Tone mapping is in effect: mid grey is not its sRGB encoding (code 118).
  EXPECT_NE(int(e.codes.v[mid * 3]), 118);
}
