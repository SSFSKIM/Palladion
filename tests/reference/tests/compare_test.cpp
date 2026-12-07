#include "palladion/reference/compare.h"

#include <gtest/gtest.h>
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <random>

using namespace palladion::reference;

namespace {
ImageU8 solid(int w, int h, int c, uint8_t v) { return {w, h, c, std::vector<uint8_t>(size_t(w) * size_t(h) * size_t(c), v)}; }
std::string tmp(const std::string& name) { return (std::filesystem::temp_directory_path() / ("pld_ref_" + name)).string(); }
}  // namespace

TEST(Compare, CodeDifferences) {
  ImageU8 a = solid(10, 10, 4, 100), b = a;
  CodeDiff same = diff_codes(a, b);
  EXPECT_FALSE(same.psnr_db.has_value());
  EXPECT_EQ(same.max_abs_code, 0);
  b.at(3, 4)[1] = 103;  // one sample 3 codes off
  b.at(5, 5)[0] = 99;   // one sample 1 code off
  CodeDiff d = diff_codes(a, b);
  EXPECT_EQ(d.max_abs_code, 3);
  EXPECT_EQ(d.worst_x, 3);
  EXPECT_EQ(d.worst_y, 4);
  EXPECT_DOUBLE_EQ(d.mse, 10.0 / 400.0);
  EXPECT_NEAR(*d.psnr_db, 10 * std::log10(255.0 * 255.0 / (10.0 / 400.0)), 1e-12);
  EXPECT_EQ(d.over(0), 2u);
  EXPECT_EQ(d.over(1), 1u);
  EXPECT_EQ(d.over(3), 0u);
}

TEST(Compare, RgbAgainstOpaqueRgba) {
  ImageU8 rgb = solid(4, 4, 3, 50), rgba = solid(4, 4, 4, 50);
  for (size_t p = 0; p < 16; ++p) rgba.v[p * 4 + 3] = 255;
  EXPECT_EQ(diff_codes(rgb, rgba).channels, 3);
  rgba.v[3] = 254;
  EXPECT_THROW(diff_codes(rgb, rgba), std::runtime_error);
  EXPECT_THROW(diff_codes(solid(4, 4, 3, 0), solid(5, 4, 3, 0)), std::runtime_error);
}

TEST(Compare, BleedOnTheErodedInterior) {
  int W = 12, H = 12;
  ImageF32 cov{W, H, 1, std::vector<float>(size_t(W * H), 0.f)};
  for (int y = 2; y < 10; ++y)
    for (int x = 2; x < 10; ++x) cov.at(x, y)[0] = 1.f;
  ImageU8 ref = solid(W, H, 4, 255), cand = ref;
  cand.at(2, 5)[0] = 200;  // on the interior's border: removed by erosion
  Bleed b = bleed(ref, cand, cov, 1);
  EXPECT_EQ(b.interior_pixels, 36u);
  EXPECT_EQ(b.interior_pixels_uneroded, 64u);
  EXPECT_TRUE(b.zero_bleed());
  EXPECT_EQ(b.bleed_code_uneroded[0], 55);
  cand.at(5, 5)[2] = 254;  // inside: one code of bleed in blue
  b = bleed(ref, cand, cov, 1);
  EXPECT_FALSE(b.zero_bleed());
  EXPECT_EQ(b.bleed_code[2], 1);
  EXPECT_EQ(b.bleed_code[0], 0);
}

TEST(Compare, CoverageError) {
  ImageF32 ref{4, 1, 1, {0.f, 0.25f, 1.f, 0.5f}}, cand{4, 1, 4, std::vector<float>(16, 0.f)};
  cand.v[1 * 4] = 0.35f;  // edge pixel off by 0.1
  cand.v[2 * 4] = 1.f;
  cand.v[3 * 4] = 0.5f;
  CoverageError c = coverage_error(ref, cand);
  EXPECT_EQ(c.edge_pixels, 2u);
  EXPECT_NEAR(c.max, 0.1, 1e-6);
  EXPECT_EQ(c.worst_x, 1);
  EXPECT_NEAR(c.rms_edge, std::sqrt(0.01 / 2), 1e-6);
  Verdict v;
  ASSERT_TRUE(apply_coverage_profile("f-coverage", c, v));
  EXPECT_FALSE(v.pass());  // RMS 0.0707 > 0.025
}

// CIEDE2000 against Sharma, Wu and Dalal's published test pairs.
TEST(Compare, Ciede2000SharmaPairs) {
  struct P {
    Lab a, b;
    double de;
  };
  const P pairs[] = {
      {{50.0000, 2.6772, -79.7751}, {50.0000, 0.0000, -82.7485}, 2.0425},
      {{50.0000, 3.1571, -77.2803}, {50.0000, 0.0000, -82.7485}, 2.8615},
      {{50.0000, 2.8361, -74.0200}, {50.0000, 0.0000, -82.7485}, 3.4412},
      {{50.0000, 0.0000, 0.0000}, {50.0000, -1.0000, 2.0000}, 2.3669},
      {{50.0000, 2.4900, -0.0010}, {50.0000, -2.4900, 0.0009}, 7.1792},
      {{50.0000, 2.5000, 0.0000}, {73.0000, 25.0000, -18.0000}, 27.1492},
      {{60.2574, -34.0099, 36.2677}, {60.4626, -34.1751, 39.4387}, 1.2644},
      {{2.0776, 0.0795, -1.1350}, {0.9033, -0.0636, -0.5514}, 0.9082},
  };
  for (const auto& p : pairs) {
    EXPECT_NEAR(ciede2000(p.a, p.b), p.de, 5e-5);
    EXPECT_NEAR(ciede2000(p.b, p.a), p.de, 5e-5);
  }
  Lab w = srgb8_to_lab(255, 255, 255), k = srgb8_to_lab(0, 0, 0);
  EXPECT_NEAR(w.L, 100, 1e-3);
  EXPECT_NEAR(w.a, 0, 1e-3);
  EXPECT_NEAR(w.b, 0, 1e-3);
  EXPECT_NEAR(k.L, 0, 1e-9);
  DeltaE de = delta_e2000(solid(3, 3, 3, 128), solid(3, 3, 3, 128));
  EXPECT_EQ(de.max, 0.0);
}

TEST(Compare, EntityBuffers) {
  ImageU32 a{100, 100, 1, std::vector<uint32_t>(10000, 7)}, b = a;
  b.v[42] = 8;
  EntityDiff e = entity_diff(a, b);
  EXPECT_EQ(e.differing, 1u);
  EXPECT_DOUBLE_EQ(e.fraction(), 1e-4);
}

TEST(Compare, Profiles) {
  ImageU8 a = solid(100, 100, 4, 100), b = a;
  b.at(1, 1)[0] = 101;
  Verdict v;
  apply_image_profile("within-1", diff_codes(a, b), {}, {}, v);
  EXPECT_TRUE(v.pass());
  b.at(2, 2)[0] = 102;
  v = {};
  apply_image_profile("within-1", diff_codes(a, b), {}, {}, v);
  EXPECT_FALSE(v.pass());
  // xbackend-3d: 1 pixel of 10,000 beyond 1 code is 0.01%: allowed; 2 are not; 9 codes never.
  v = {};
  apply_image_profile("xbackend-3d", diff_codes(a, b), {}, EntityDiff{10000, 0}, v);
  EXPECT_TRUE(v.pass());
  b.at(3, 3)[0] = 102;
  v = {};
  apply_image_profile("xbackend-3d", diff_codes(a, b), {}, {}, v);
  EXPECT_FALSE(v.pass());
  ImageU8 c = a;
  c.at(4, 4)[1] = 109;
  v = {};
  apply_image_profile("xbackend-3d", diff_codes(a, c), {}, {}, v);
  EXPECT_FALSE(v.pass());
  v = {};
  apply_image_profile("xbackend-3d", diff_codes(a, a), {}, EntityDiff{1000000, 11}, v);
  EXPECT_FALSE(v.pass());
  v = {};
  EXPECT_FALSE(apply_image_profile("no-such-profile", diff_codes(a, a), {}, {}, v));
  EXPECT_THROW(apply_image_profile("f-abut-white", diff_codes(a, a), {}, {}, v), std::runtime_error);
}

TEST(Compare, DecodeAndCompare) {
  const int W = 16, H = 8;
  std::mt19937 rng(9);
  std::vector<YuvFrame> src(5);
  for (auto& f : src) {
    f.y.resize(W * H);
    f.u.resize(W * H / 4);
    f.v.resize(W * H / 4);
    for (auto* p : {&f.y, &f.u, &f.v})
      for (auto& s : *p) s = uint8_t(rng());
  }
  DecodeCompare same = decode_compare(src, src);
  EXPECT_TRUE(same.bit_exact);
  EXPECT_TRUE(same.all_nearest_own);
  Verdict v;
  apply_decode_profile("lossless", same, v);
  EXPECT_TRUE(v.pass());
  auto noisy = src;  // +-1 noise: about 48 dB, nearest its own source
  for (auto& f : noisy)
    for (auto& s : f.y) s = uint8_t(std::clamp(int(s) + int(rng() % 3) - 1, 0, 255));
  DecodeCompare d = decode_compare(src, noisy);
  EXPECT_FALSE(d.bit_exact);
  EXPECT_TRUE(d.all_nearest_own);
  EXPECT_GT(*d.min_plane_psnr_db, 35.0);
  v = {};
  apply_decode_profile("decode", d, v);
  EXPECT_TRUE(v.pass());
  auto stale = src;  // frame 3 shows frame 2 again: a stale hand-off
  stale[3] = src[2];
  d = decode_compare(src, stale);
  EXPECT_FALSE(d.all_nearest_own);
  EXPECT_EQ(d.frames[3].nearest_source, 2u);
  v = {};
  apply_decode_profile("decode", d, v);
  EXPECT_FALSE(v.pass());
  stale.pop_back();  // and a dropped frame
  v = {};
  apply_decode_profile("decode-scene", decode_compare(src, stale), v);
  EXPECT_FALSE(v.pass());
  // NV12 and planar files of the same frames read to the same planes
  std::vector<uint8_t> nv12, i420;
  for (auto& f : src) {
    nv12.insert(nv12.end(), f.y.begin(), f.y.end());
    i420.insert(i420.end(), f.y.begin(), f.y.end());
    for (size_t i = 0; i < f.u.size(); ++i) nv12.insert(nv12.end(), {f.u[i], f.v[i]});
    i420.insert(i420.end(), f.u.begin(), f.u.end());
    i420.insert(i420.end(), f.v.begin(), f.v.end());
  }
  write_raw(tmp("a.nv12"), nv12.data(), nv12.size());
  write_raw(tmp("a.yuv"), i420.data(), i420.size());
  auto A = read_yuv_frames(tmp("a.nv12"), W, H, YuvLayout::NV12), B = read_yuv_frames(tmp("a.yuv"), W, H, YuvLayout::YUV420P);
  ASSERT_EQ(A.size(), 5u);
  EXPECT_TRUE(decode_compare(A, B).bit_exact);
  EXPECT_TRUE(decode_compare(src, A).bit_exact);
}

// PNG: what write_png writes reads back, and every row filter decodes (other writers use them).
TEST(Image, PngRoundTripAndFilters) {
  ImageU8 img{7, 5, 4, {}};
  std::mt19937 rng(1);
  for (int i = 0; i < 7 * 5 * 4; ++i) img.v.push_back(uint8_t(rng()));
  write_png(tmp("rt.png"), img);
  ImageU8 back = read_png(tmp("rt.png"));
  EXPECT_EQ(back.channels, 4);
  EXPECT_EQ(back.v, img.v);

  ImageU8 rgb{6, 5, 3, {}};
  for (int i = 0; i < 6 * 5 * 3; ++i) rgb.v.push_back(uint8_t(rng()));
  size_t stride = 18;
  std::vector<uint8_t> raw;
  auto pa = [](int a, int b, int c) {
    int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
  };
  for (int y = 0; y < 5; ++y) {
    int filter = y;  // rows use filters 0..4
    raw.push_back(uint8_t(filter));
    for (size_t x = 0; x < stride; ++x) {
      int cur = rgb.v[size_t(y) * stride + x], a = x >= 3 ? rgb.v[size_t(y) * stride + x - 3] : 0;
      int b = y ? rgb.v[size_t(y - 1) * stride + x] : 0, c = (y && x >= 3) ? rgb.v[size_t(y - 1) * stride + x - 3] : 0;
      int p = filter == 0 ? 0 : filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : pa(a, b, c);
      raw.push_back(uint8_t(cur - p));
    }
  }
  uLongf zl = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zl);
  ASSERT_EQ(compress2(z.data(), &zl, raw.data(), uLong(raw.size()), 9), Z_OK);
  z.resize(zl);
  std::vector<uint8_t> f = {137, 80, 78, 71, 13, 10, 26, 10};
  auto be = [&](uint32_t v) { f.insert(f.end(), {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)}); };
  auto chunk = [&](const char* t, const std::vector<uint8_t>& d) {
    be(uint32_t(d.size()));
    size_t s = f.size();
    f.insert(f.end(), t, t + 4);
    f.insert(f.end(), d.begin(), d.end());
    be(uint32_t(crc32(0, &f[s], uInt(d.size() + 4))));
  };
  chunk("IHDR", {0, 0, 0, 6, 0, 0, 0, 5, 8, 2, 0, 0, 0});
  chunk("IDAT", z);
  chunk("IEND", {});
  write_raw(tmp("filters.png"), f.data(), f.size());
  ImageU8 dec = read_png(tmp("filters.png"));
  EXPECT_EQ(dec.channels, 3);
  EXPECT_EQ(dec.v, rgb.v);
}
