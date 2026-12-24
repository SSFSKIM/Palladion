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

// An image without alpha is opaque RGBA: dropping a redundant alpha never moves PSNR.
TEST(Compare, RgbIsOpaqueRgba) {
  ImageU8 rgb = solid(4, 4, 3, 0), rgba = solid(4, 4, 4, 0);
  for (size_t p = 0; p < 16; ++p) rgba.v[p * 4 + 3] = 255;
  ImageU8 cand_rgb = rgb, cand_rgba = rgba;
  cand_rgb.v[0] = 2;
  cand_rgba.v[0] = 2;
  CodeDiff a = diff_codes(rgba, cand_rgba), b = diff_codes(rgba, cand_rgb), c = diff_codes(rgb, cand_rgb);
  EXPECT_EQ(a.channels, 4);
  EXPECT_EQ(*a.psnr_db, *b.psnr_db);
  EXPECT_EQ(*a.psnr_db, *c.psnr_db);
  rgba.v[3] = 254;  // a translucent pixel is a difference from an opaque one
  EXPECT_EQ(diff_codes(rgb, rgba).max_abs_code, 1);
  EXPECT_THROW(diff_codes(solid(4, 4, 3, 0), solid(5, 4, 3, 0)), std::runtime_error);
}

TEST(Compare, NonFiniteSamplesAreRefused) {
  ImageF32 f{2, 1, 4, std::vector<float>(8, 0.f)};
  f.v[5] = std::nanf("");
  EXPECT_THROW(to_codes(f), std::runtime_error);
  ImageF32 ref{2, 1, 1, {0.f, 0.f}}, cand{2, 1, 1, {0.f, std::nanf("")}};
  EXPECT_THROW(coverage_error(ref, cand), std::runtime_error);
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
  cov.at(5, 5)[0] = std::nanf("");  // a hole in the mask must not hide the pixel
  EXPECT_THROW(bleed(ref, cand, cov, 1), std::runtime_error);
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
  EntityDiff none{10000, 0};
  v = {};
  apply_image_profile("xbackend-3d", diff_codes(a, b), {}, none, v);
  EXPECT_FALSE(v.pass());
  ImageU8 c = a;
  c.at(4, 4)[1] = 109;
  v = {};
  apply_image_profile("xbackend-3d", diff_codes(a, c), {}, none, v);
  EXPECT_FALSE(v.pass());
  v = {};  // the entity rule is part of the row: no entity measure, no verdict
  EXPECT_THROW(apply_image_profile("xbackend-3d", diff_codes(a, a), {}, {}, v), std::runtime_error);
  EXPECT_THROW(apply_image_profile("xbackend-3d", diff_codes(a, a), {}, EntityDiff{99, 0}, v), std::runtime_error);
  v = {};
  ImageU8 big = solid(1000, 1000, 4, 9);
  apply_image_profile("xbackend-3d", diff_codes(big, big), {}, EntityDiff{1000000, 11}, v);
  EXPECT_FALSE(v.pass());
  v = {};
  EXPECT_FALSE(apply_image_profile("no-such-profile", diff_codes(a, a), {}, {}, v));
  EXPECT_THROW(apply_image_profile("f-abut-white", diff_codes(a, a), {}, {}, v), std::runtime_error);
  Bleed wide;
  wide.erode = 2;  // the registered erosion is one pixel
  EXPECT_THROW(apply_image_profile("f-abut-white", diff_codes(a, a), wide, {}, v), std::runtime_error);
}

// xbackend-3d's isolated pixels (K6.i): a pixel beyond 8 codes is excepted when no in-image
// neighbour is beyond 8 too, in any channel.
TEST(Compare, IsolatedPixelsBeyond8) {
  constexpr int N = 100;  // one pixel of 10,000 beyond 1 code is within the 1e-4 clause
  ImageU8 a = solid(N, N, 4, 255);
  for (int y = 0; y < N; ++y)
    for (int x = 0; x < N; ++x)
      for (int k = 0; k < 3; ++k) a.at(x, y)[k] = x < 50 ? 200 : 0;
  auto set = [](ImageU8& m, int x, int y, uint8_t v) {
    for (int k = 0; k < 3; ++k) m.at(x, y)[k] = v;
  };
  const EntityDiff none{N * N, 0};
  auto pass = [&](const ImageU8& r, const ImageU8& c) {
    const std::vector<IsolatedPixel> p = pixels_beyond(r, c);
    Verdict v;
    apply_image_profile("xbackend-3d", diff_codes(r, c), {}, none, v, &p);
    return v.pass();
  };
  // An isolated pixel beyond 8 passes, whatever the size of its difference, either way round.
  for (uint8_t v : {50, 0, 255}) {
    ImageU8 b = a;
    set(b, 50, 50, v);
    EXPECT_TRUE(pass(a, b)) << int(v);
    EXPECT_TRUE(pass(b, a)) << int(v);
  }
  ImageU8 b = a;
  set(b, 20, 50, 0);  // a crack in the flat interior: isolated, so excepted (the trade compare.h states)
  EXPECT_TRUE(pass(a, b));
  const std::vector<IsolatedPixel> p = pixels_beyond(a, b);
  ASSERT_EQ(p.size(), 1u);
  EXPECT_TRUE(p[0].isolated);
  EXPECT_EQ(p[0].x, 20);
  EXPECT_EQ(p[0].code, 200);
  EXPECT_EQ(p[0].ref[0], 200);
  EXPECT_EQ(p[0].cand[0], 0);
  {  // without the measure, none beyond 8 means none
    Verdict v;
    apply_image_profile("xbackend-3d", diff_codes(a, b), {}, none, v);
    EXPECT_FALSE(v.pass());
  }
  // Two adjacent pixels: neither is isolated. (Two pixels beyond 1 code are also over 1e-4 here, so
  // the isolation itself is read from the measure.)
  ImageU8 two = b;
  set(two, 21, 50, 0);
  for (const IsolatedPixel& q : pixels_beyond(a, two)) EXPECT_FALSE(q.isolated);
  // Beside a neighbour at exactly 8 codes it is isolated; at 9 it is not; any channel counts.
  ImageU8 off8 = b, off9 = b;
  off8.at(21, 50)[2] = 208;
  off9.at(21, 50)[2] = 209;
  EXPECT_TRUE(pixels_beyond(a, off8).at(0).isolated);
  EXPECT_FALSE(pixels_beyond(a, off9).at(0).isolated);
  // Edge and corner pixels use the neighbours they have (five and three).
  for (auto [x, y] : {std::pair{50, 0}, std::pair{0, 50}, std::pair{99, 99}, std::pair{0, 0}}) {
    ImageU8 e = a;
    set(e, x, y, 100);
    const std::vector<IsolatedPixel> q = pixels_beyond(a, e);
    ASSERT_EQ(q.size(), 1u);
    EXPECT_TRUE(q[0].isolated) << x << "," << y;
    EXPECT_TRUE(pass(a, e)) << x << "," << y;
    ImageU8 f = e;  // and its one in-image neighbour beyond 8 codes breaks it
    const int nx = x == 99 ? 98 : x + 1;
    set(f, nx, y, uint8_t(a.at(nx, y)[0] ^ 0x40));
    EXPECT_FALSE(pixels_beyond(a, f).at(0).isolated) << x << "," << y;
  }
  // The 1e-4 clause still caps how many pixels may differ: many isolated pixels fail the frame.
  ImageU8 many = a;
  for (int y = 1; y < N; y += 3)
    for (int x = 1; x < N; x += 3) set(many, x, y, 128);
  {
    const std::vector<IsolatedPixel> q = pixels_beyond(a, many);
    EXPECT_TRUE(std::all_of(q.begin(), q.end(), [](const IsolatedPixel& r) { return r.isolated; }));
    EXPECT_FALSE(pass(a, many));
  }
  {  // a measure of other images is refused
    Verdict v;
    EXPECT_THROW(apply_image_profile("xbackend-3d", diff_codes(a, a), {}, none, v, &p), std::runtime_error);
  }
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
  DecodeCompare same = decode_compare(src, src, true);
  EXPECT_TRUE(same.bit_exact);
  EXPECT_TRUE(same.all_nearest_own);
  Verdict v;
  apply_decode_profile("lossless", same, v);
  EXPECT_TRUE(v.pass());
  auto noisy = src;  // +-1 noise: about 48 dB, nearest its own source
  for (auto& f : noisy)
    for (auto& s : f.y) s = uint8_t(std::clamp(int(s) + int(rng() % 3) - 1, 0, 255));
  DecodeCompare d = decode_compare(src, noisy, true);
  EXPECT_FALSE(d.bit_exact);
  EXPECT_TRUE(d.all_nearest_own);
  EXPECT_GT(*d.min_plane_psnr_db, 35.0);
  v = {};
  apply_decode_profile("decode", d, v);
  EXPECT_TRUE(v.pass());
  auto stale = src;  // frame 3 shows frame 2 again: a stale hand-off
  stale[3] = src[2];
  d = decode_compare(src, stale, true);
  EXPECT_FALSE(d.all_nearest_own);
  EXPECT_EQ(d.frames[3].nearest_source[0], 2u);
  v = {};
  apply_decode_profile("decode", d, v);
  EXPECT_FALSE(v.pass());
  // A truncated search cannot certify "nearer than any other frame's".
  v = {};
  EXPECT_THROW(apply_decode_profile("decode", decode_compare(src, stale, true, 1), v), std::runtime_error);
  EXPECT_THROW(apply_decode_profile("decode", decode_compare(src, stale, false), v), std::runtime_error);
  stale.pop_back();  // and a dropped frame
  DecodeCompare dropped = decode_compare(src, stale, false);
  dropped.timestamps_equal = true;
  v = {};
  apply_decode_profile("decode-scene", dropped, v);
  EXPECT_FALSE(v.pass());
  v = {};  // no timestamps, no scene verdict
  EXPECT_THROW(apply_decode_profile("decode-scene", decode_compare(src, src, false), v), std::runtime_error);
  // an empty side is a count failure, not a crash; frames without samples are refused
  v = {};
  apply_decode_profile("decode", decode_compare({}, src, true), v);
  EXPECT_FALSE(v.pass());
  v = {};
  apply_decode_profile("lossless", decode_compare(src, {}, false), v);
  EXPECT_FALSE(v.pass());
  EXPECT_THROW(decode_compare({YuvFrame{}}, {YuvFrame{}}, true), std::runtime_error);
  v = {};  // two empty streams are not a lossless encode
  apply_decode_profile("lossless", decode_compare({}, {}, false), v);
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
  EXPECT_TRUE(decode_compare(A, B, false).bit_exact);
  EXPECT_TRUE(decode_compare(src, A, false).bit_exact);
}

// P010: ten bits at the top of each 16-bit sample, chroma interleaved by samples. Four codes off count as one of 8 bits.
TEST(Compare, TenBitPlanes) {
  const int W = 4, H = 2;
  std::vector<uint16_t> codes = {64, 1023, 512, 500, 100, 200, 300, 400, 512, 700, 40, 960};  // 8 luma, then Cb Cr Cb Cr
  const auto frames = [&](const char* name) {
    std::vector<uint8_t> bytes;
    for (uint16_t c : codes) bytes.insert(bytes.end(), {uint8_t((c << 6) & 255), uint8_t(c >> 2)});
    write_raw(tmp(name), bytes.data(), bytes.size());
    return read_yuv_frames(tmp(name), W, H, YuvLayout::P010);
  };
  const auto a = frames("a.p010");
  codes[1] -= 4;  // luma
  codes[11] += 8;  // the last Cr
  const auto b = frames("b.p010");
  ASSERT_EQ(a.size(), 1u);
  EXPECT_TRUE(decode_compare(a, a, false).bit_exact);
  const DecodeCompare d = decode_compare(a, b, false);
  EXPECT_DOUBLE_EQ(d.frames[0].own_mse[0], 1.0 / 8);
  EXPECT_EQ(d.frames[0].own_mse[1], 0.0);
  EXPECT_DOUBLE_EQ(d.frames[0].own_mse[2], 4.0 / 2);
  EXPECT_THROW(decode_compare(a, b, false, 0, 0, true), std::runtime_error);
}

// Identity is per plane: a stale chroma plane is caught though luma is right.
TEST(Compare, StaleChromaPlaneIsCaught) {
  const int W = 16, H = 8;
  std::vector<YuvFrame> src(2);
  for (int k = 0; k < 2; ++k) {
    src[size_t(k)].y.assign(W * H, uint8_t(40 + 100 * k));
    src[size_t(k)].u.assign(W * H / 4, uint8_t(80 + k));
    src[size_t(k)].v.assign(W * H / 4, 128);
  }
  auto dec = src;
  dec[0].u = src[1].u;
  DecodeCompare d = decode_compare(src, dec, true);
  EXPECT_FALSE(d.all_nearest_own);
  EXPECT_EQ(d.frames[0].nearest_source[1], 1u);
  Verdict v;
  apply_decode_profile("decode", d, v);
  EXPECT_FALSE(v.pass());
}

TEST(Compare, OptionalQualityDistinguishesDriftFromSourceMotion) {
  const YuvFrame frame{{16, 32, 44, 128}, {128}, {129}};
  std::vector<YuvFrame> src(3, frame);
  src[2].y[0] = 20;
  auto dec = src;
  dec[0].y[1] = 34;
  dec[1].y[1] = dec[2].y[1] = 30;
  for (auto& f : dec) f.v[0] = 128;
  auto legacy = decode_compare(src, dec, false);
  EXPECT_TRUE(legacy.quality.empty());
  auto d = decode_compare(src, dec, false, 0, 2, true);
  ASSERT_EQ(d.quality.size(), 3u);
  EXPECT_EQ(d.min_plane_psnr_db, legacy.min_plane_psnr_db);
  EXPECT_EQ(d.frames[0].plane_psnr_db, d.frames[1].plane_psnr_db);
  EXPECT_EQ(d.quality[0].peak_code, (std::array<int, 3>{2, 0, 1}));
  EXPECT_EQ(d.quality[0].peak_sample[0], 1u);
  EXPECT_FALSE(d.quality[0].source_held.has_value());
  EXPECT_FALSE(d.quality[0].residual_delta_rms[0].has_value());
  EXPECT_EQ(d.quality[1].source_held, true);
  EXPECT_EQ(d.quality[1].residual_delta_rms[0], 2.0);  // same PSNR, opposite signed errors
  EXPECT_EQ(d.quality[1].residual_delta_rms[2], 0.0);  // constant bias
  EXPECT_EQ(d.quality[2].source_held, false);
  EXPECT_EQ(d.quality[2].residual_delta_rms[0], 0.0);  // motion exactly matches the source
  // A chroma-only change breaks the hold. Maximal opposite residuals need more than eight bits.
  src[0].u[0] = 255;
  src[1].u[0] = 0;
  dec[0].u[0] = 0;
  dec[1].u[0] = 255;
  dec.pop_back();
  d = decode_compare(src, dec, true, 0, 1, true);
  ASSERT_EQ(d.quality.size(), 2u);
  EXPECT_FALSE(d.bit_exact);
  EXPECT_EQ(d.quality[1].source_held, false);
  EXPECT_EQ(d.quality[1].residual_delta_rms[1], 510.0);
}

TEST(Compare, Timestamps) {
  std::string a = tmp("ts_a.txt"), b = tmp("ts_b.txt");
  std::string ta = "0 1/60\n1 1/60\n2 1/60\n", tb = "0/1\n1001 1/60060\n2002 1/60060\n";
  write_raw(a, ta.data(), ta.size());
  write_raw(b, tb.data(), tb.size());
  EXPECT_EQ(read_timestamps(a), read_timestamps(b));
  std::string tc = "0 1/60\n1 1/60\n3 1/60\n";
  write_raw(b, tc.data(), tc.size());
  EXPECT_NE(read_timestamps(a), read_timestamps(b));
  for (std::string bad : {"zero\n", "1 0/1\n", "4611686018427387904 4/1\n", "99999999999999999999/1\n", "1/0\n"}) {
    write_raw(b, bad.data(), bad.size());
    EXPECT_THROW(read_timestamps(b), std::runtime_error) << bad;
  }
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
  // colour-key transparency would make an RGB file translucent: refused, not ignored
  std::vector<uint8_t> keyed(f.begin(), f.end() - 12);
  f = std::move(keyed);
  chunk("tRNS", {0, 0, 0, 0, 0, 0});
  chunk("IEND", {});
  write_raw(tmp("trns.png"), f.data(), f.size());
  EXPECT_THROW(read_png(tmp("trns.png")), std::runtime_error);
}
