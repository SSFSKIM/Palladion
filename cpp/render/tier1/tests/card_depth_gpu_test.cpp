// CardDepthGpu (K6.g): the production card depth (shaders/tier1/tier1_depth.slang, cardPlaneDepth, and
// a sample's depth, sampleDepthAt) on the device, bit for bit the CPU's (internal.h, card_centre_depth)
// at every pixel of a 512 x 512 block of 4K and 640 x 360 frames, for tilted cards under perspective.
// The CPU evaluates the expression in the order the shader writes it, without contraction; the products
// are exact, so a contraction on the device changes nothing, and what this catches is a device or
// compiler that reorders the sums (fast math) or rounds an addition otherwise: a card's layers would
// then no longer be guaranteed the same bits whatever stage computes them. Labelled gpu: the gate's
// gpu-smoke runs it on the mini and the L4.
//
// CardMapGpu (K6.h): a glyph's pixel map (shaders/tier1/tier1_card_map.slang) on the device against the
// CPU's mirror (internal.h, card_glyph_point) over a block of pixels: the three rows' hi + lo (exact
// products and TwoSums) bit for bit, and the path point and its derivatives, which divide, bit for bit
// on Metal and within bounds derived from Vulkan's stated precision there (below).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "../src/internal.h"
#include "palladion/rhi/rhi.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_tier1_shaders.h"

namespace rhi = palladion::rhi;
namespace t1 = palladion::render::tier1::detail;
namespace t1s = palladion::render::tier1::shaders;

namespace {

constexpr uint32_t kBlock = 512;  // tier1_card_depth_check.slang

using M = std::array<double, 16>;  // columns
M mul(const M& a, const M& b) {
  M r{};
  for (int c = 0; c < 4; ++c)
    for (int i = 0; i < 4; ++i)
      for (int k = 0; k < 4; ++k) r[c * 4 + i] += a[k * 4 + i] * b[c * 4 + k];
  return r;
}
M plane_matrix(double ax, double ay, double tx, double ty, double tz) {
  const double cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay);
  return {cy, 0, -sy, 0, sy * sx, cx, cy * sx, 0, sy * cx, -sx, cy * cx, 0, tx, ty, tz, 1};
}
M perspective(double fov, double aspect, double n, double f) {
  const double t = 1 / std::tan(fov / 2);
  return {t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, n / (f - n), -1, 0, 0, f * n / (f - n), 0};
}

// msaa.slang's standard 4x positions; tier1_depth.slang's sampleDepthAt, in its order.
constexpr float kSx[4] = {0.375f, 0.875f, 0.125f, 0.625f}, kSy[4] = {0.125f, 0.375f, 0.625f, 0.875f};
float sample_depth(float centre, float a, float b, int s) {
  const float z = centre + a * (kSx[s] - 0.5f) + b * (kSy[s] - 0.5f);
  return std::clamp(z, 0.0f, 1.0f);
}

TEST(CardDepthGpu, TheDeviceComputesTheCardDepthBitForBitAsTheCpu) {
#if defined(__APPLE__)
  const rhi::Backend backend = rhi::Backend::Metal;
#else
  const rhi::Backend backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceOptions o;
  o.validation = true;
  std::unique_ptr<rhi::Device> dev = rhi::createDevice(backend, o);
  if (!dev) {
    const char* v = std::getenv("PALLADION_REQUIRE_GPU");
    if (v && std::string(v) == "1") FAIL() << "no " << rhi::backendName(backend) << " device, and PALLADION_REQUIRE_GPU=1";
    GTEST_SKIP() << "no " << rhi::backendName(backend) << " device";
  }
  rhi::Device& d = *dev;
  rhi::ShaderModule* m = rhi::createShaderModule(d, t1s::tier1_card_depth_check());
  rhi::BindGroupLayout* layout = rhi::createBindGroupLayout(d, t1s::tier1_card_depth_check(), 0);
  ASSERT_TRUE(m && layout);
  rhi::BindGroupLayout* layouts[] = {layout};
  rhi::ComputePipelineDesc pd;
  pd.compute = {m, "csCardDepth"};
  pd.bindGroupLayouts = layouts;
  pd.label = "test.card_depth";
  rhi::ComputePipeline* pipe = d.createComputePipeline(pd);
  ASSERT_TRUE(pipe);
  const uint64_t out_bytes = uint64_t(kBlock) * kBlock * 5 * 4;
  rhi::Buffer* out = d.createBuffer({out_bytes, rhi::kBufStorage | rhi::kBufCopySrc, "test.card_depth.out"});
  rhi::Buffer* args = d.createBuffer({80, rhi::kBufStorage | rhi::kBufCopyDst, "test.card_depth.args"});
  rhi::Buffer* rb = d.createBuffer({out_bytes, rhi::kBufReadback | rhi::kBufCopyDst, "test.card_depth.read"});
  ASSERT_TRUE(out && args && rb);
  const rhi::BindGroupEntry entries[] = {{0, out}, {1, args}};
  rhi::BindGroup* group = d.createBindGroup({layout, std::span(entries, 2), "test.card_depth"});
  ASSERT_TRUE(group);

  struct Case {
    const char* name;
    uint32_t W, H;
    double ax, ay, tx, ty, tz;
  };
  const Case cases[] = {{"640x360, the example's tilt", 640, 360, -1.4, 0.6, 0.4, 0.3, -6},
                        {"4K, steep, far corner", 3840, 2160, -1.45, 0.3, 3.6, 2.0, -6},
                        {"4K, steep the other way, far corner", 3840, 2160, 1.35, -1.2, -3.5, -1.9, -5.5},
                        {"4K, slight tilt", 3840, 2160, -0.2, 0.15, 0.1, -0.2, -4}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    const M mvp = mul(perspective(0.9, double(c.W) / c.H, 0.1, 100), plane_matrix(c.ax, c.ay, c.tx, c.ty, c.tz));
    float mf[16];
    for (int i = 0; i < 16; ++i) mf[i] = float(mvp[i]);
    const t1::CardPlane q = t1::card_depth_plane(mf, c.W, c.H);
    const std::array<float, 2> sl = t1::card_sample_slopes(q);
    const uint32_t xy = std::bit_cast<uint32_t>(q[10]);
    const uint32_t bw = std::min(kBlock, c.W), bh = std::min(kBlock, c.H);
    const uint32_t x0 = uint32_t(std::clamp<int>(int(xy & 0xFFFFu) - int(bw / 2), 0, int(c.W - bw)));
    const uint32_t y0 = uint32_t(std::clamp<int>(int(xy >> 16) - int(bh / 2), 0, int(c.H - bh)));
    uint32_t a[20] = {};
    std::memcpy(a, q.data(), sizeof q);
    a[16] = c.W, a[17] = c.H, a[18] = x0, a[19] = y0;
    d.writeBuffer(args, 0, a, sizeof a);
    rhi::CommandEncoder* e = d.beginCommands();
    rhi::BindGroup* groups[] = {group};
    rhi::ComputePass* p = e->beginComputePass({groups, "test.card_depth"});
    p->setPipeline(pipe);
    p->setBindGroup(0, group);
    p->dispatch(bw / 8, bh / 8, 1);
    p->end();
    e->copyBufferToBuffer(out, 0, rb, 0, out_bytes);
    d.wait(d.submit(e));
    const uint32_t* got = static_cast<const uint32_t*>(d.mapRead(rb));
    ASSERT_TRUE(got);
    size_t compared = 0, differ = 0, shown = 0;
    for (uint32_t y = 0; y < bh; ++y)
      for (uint32_t x = 0; x < bw; ++x) {
        const int px = int(x0 + x), py = int(y0 + y);
        const float z = t1::card_centre_depth(q, px, py);
        uint32_t want[5] = {std::bit_cast<uint32_t>(z)};
        for (int s = 0; s < 4; ++s) want[1 + s] = std::bit_cast<uint32_t>(sample_depth(z, sl[0], sl[1], s));
        for (int k = 0; k < 5; ++k) {
          const uint32_t g = got[(size_t(y) * kBlock + x) * 5 + size_t(k)];
          ++compared;
          if (g != want[k]) {
            ++differ;
            if (shown++ < 5)
              ADD_FAILURE() << "pixel " << px << "," << py << (k ? " sample " + std::to_string(k - 1) : std::string(" centre")) << ": device "
                            << std::hex << g << ", CPU " << want[k] << std::dec;
          }
        }
      }
    EXPECT_EQ(compared, size_t(bw) * bh * 5);
    EXPECT_EQ(differ, 0u) << "of " << compared << " depths";
  }
  d.destroy(group);
  d.destroy(rb);
  d.destroy(args);
  d.destroy(out);
  d.destroy(pipe);
  d.destroy(layout);
  d.destroy(m);
  EXPECT_EQ(d.errorCount(), 0u);
}


// CardMapGpu: per backend, as a named difference.
//
// Rows (hi, lo) and ok: bit for bit on both backends (exact products, TwoSums, every operation precise).
//
// Metal: the point's hi and lo and the four derivatives bit for bit too: the division and the fma give
// the CPU's correctly rounded results, as measured on the M2 Pro (not taken from the Metal
// specification).
//
// Vulkan: the specification's precision table (Vulkan Environment for SPIR-V, "Precision of Core SPIR-V
// Instructions") states OpFAdd, OpFSub and OpFMul "Correctly rounded." and OpFDiv(x, y) "2.5 ULP for
// |y| = 0 or |y| in the range [2^-126, 2^126]"; GLSL.std.450 fma is "Inherited from OpFMul followed by
// OpFAdd." (so an implementation may round its product). The bounds below assume, beyond that table,
// round to nearest, a fused fma, and no subnormal intermediate: the remainders and q2 are about 2^-47
// |P| |wh|, so they stay normal where |P| |wh| >= 2^-78 (a device may flush a subnormal one, which can
// exceed the bound by orders); pixels below that are counted apart and not held. So the point is compared
// as a value, its gap (hi_g - hi_c) + (lo_g - lo_c) against the bound, not word by word: a quotient q1
// 2.5 ULP off may legally move a near-tie hi by one ulp with lo compensating. Each returned pair is first
// held finite and normalised (|lo| <= ulp(hi) / 2), so a malformed pair cannot cancel in the gap.
// The point's derivation, with u = 2^-24, ulp(x) <= 2u|x|, |P| the point, cardDiv's steps (x = xh + xl
// and w = wh + wl renormalised, |xl| <= u|xh|, |wl| <= u|wh|), every term in units of 2^-47 |P|:
//   device: |q1 - xh/wh| <= 2.5 ulp, so |r1|/wh <= 5u|P| (rounded at most once: 2.5); |r2|/wh <= 6u|P|
//   (its rounding 3); |r3|/wh <= 7u|P| (3.5); q2 = r3/wh off by 2.5 ulp(q2) <= 2.5 * 2u * 7u|P| (17.5);
//   wl left out of q2's divisor, 7u|P| u (3.5); total 30.
//   CPU (q1 correctly rounded): r1 exact, |r2|/wh <= 2u|P| (1), |r3|/wh <= 3u|P| (1.5), q2's 0.5 ulp (1.5),
//   wl left out (1.5); total 5.5.
//   The gap is within 35.5 x 2^-47 |P| (35.501 with the higher-order terms); the bound is 36 x 2^-47 |P|,
//   about 2^-41.8 of |P|. An unfused fma leaves r1 with the product's rounding, about 2^-24 |P| in lo,
//   some five orders above it, so this assertion fails on any device whose fma rounds its product.
// The derivatives, d = cardSlope(a, P, aw) * (1 / wh), T = |a| + |P| |aw| (a and aw the axis's
// coefficients of the row and of w, the four pieces summed): the tail sums a.z + a.w and aw.z + aw.w and
// w's leading pair sum take the same inputs on both sides and give the same bits. The operations whose
// inputs differ (hi and lo differ): f0 = fma(-hi, aw.x, a.x), within T, rounded once (u T); f1 and f2,
// within 2^-10 T, and the low-word multiply lw = lo (aw.x + aw.y), within 2^-23 T, and (f1 + f2) - lw,
// within 2^-9 T, their roundings within 2^-9 u T together; f0 + r, within T (1.01 u T); so 2.02 u T a side
// and 4.04 u T for both. The reciprocal 1 / wh, 2.5 ULP on the device and 0.5 on the CPU, 6u relative;
// the product's rounding on each side, 2u; the point's gap through aw, 36 x 2^-47 T. So |d_g - d_c| <=
// (4.04 + 6 + 2 + 2^-18) u T / |wh| < 13 u T / |wh|, the bound. Every comparison is written so that a NaN
// fails it, and the rows are held finite at every pixel of the block, whether in front of the camera or
// not.
TEST(CardMapGpu, TheDeviceComputesTheGlyphMapBitForBitAsTheCpu) {
#if defined(__APPLE__)
  const rhi::Backend backend = rhi::Backend::Metal;
#else
  const rhi::Backend backend = rhi::Backend::Vulkan;
#endif
  rhi::DeviceOptions o;
  o.validation = true;
  std::unique_ptr<rhi::Device> dev = rhi::createDevice(backend, o);
  if (!dev) {
    const char* v = std::getenv("PALLADION_REQUIRE_GPU");
    if (v && std::string(v) == "1") FAIL() << "no " << rhi::backendName(backend) << " device, and PALLADION_REQUIRE_GPU=1";
    GTEST_SKIP() << "no " << rhi::backendName(backend) << " device";
  }
  constexpr uint32_t kWords = 15;  // tier1_card_map_check.slang
  const double kPointBound = 36 * std::ldexp(1.0, -47), kSlopeBound = 13 * std::ldexp(1.0, -24);  // derived above
  rhi::Device& d = *dev;
  rhi::ShaderModule* m = rhi::createShaderModule(d, t1s::tier1_card_map_check());
  rhi::BindGroupLayout* layout = rhi::createBindGroupLayout(d, t1s::tier1_card_map_check(), 0);
  ASSERT_TRUE(m && layout);
  rhi::BindGroupLayout* layouts[] = {layout};
  rhi::ComputePipelineDesc pd;
  pd.compute = {m, "csCardMap"};
  pd.bindGroupLayouts = layouts;
  pd.label = "test.card_map";
  rhi::ComputePipeline* pipe = d.createComputePipeline(pd);
  ASSERT_TRUE(pipe);
  const uint64_t out_bytes = uint64_t(kBlock) * kBlock * kWords * 4;
  rhi::Buffer* out = d.createBuffer({out_bytes, rhi::kBufStorage | rhi::kBufCopySrc, "test.card_map.out"});
  rhi::Buffer* args = d.createBuffer({13 * 16, rhi::kBufStorage | rhi::kBufCopyDst, "test.card_map.args"});
  rhi::Buffer* rb = d.createBuffer({out_bytes, rhi::kBufReadback | rhi::kBufCopyDst, "test.card_map.read"});
  ASSERT_TRUE(out && args && rb);
  const rhi::BindGroupEntry entries[] = {{0, out}, {1, args}};
  rhi::BindGroup* group = d.createBindGroup({layout, std::span(entries, 2), "test.card_map"});
  ASSERT_TRUE(group);

  struct Case {
    const char* name;
    uint32_t W, H;
    double ax, ay, tx, ty, tz;
    std::array<float, 6> xf;
  };
  const Case cases[] = {{"640x360, the example's tilt", 640, 360, -1.4, 0.6, 0.4, 0.3, -6, {0.05f, 0, 0, 0.05f, -0.9f, 0.3f}},
                        {"4K, steep, far corner", 3840, 2160, -1.45, 0.3, 3.6, 2.0, -6, {0.02f, 0.004f, -0.004f, 0.02f, 1.3f, 0.4f}},
                        {"4K, steep the other way, far corner", 3840, 2160, 1.35, -1.2, -3.5, -1.9, -5.5, {0.031f, 0.012f, -0.012f, 0.031f, 0.7f, -0.2f}},
                        {"4K, facing, glyph far from the origin", 3840, 2160, 0, 0, 0, 0, -3, {1.0f / 1024, 0, 0, 1.0f / 1024, 1.75f, 0.875f}}};
  for (const Case& c : cases) {
    SCOPED_TRACE(c.name);
    const M mvp = mul(perspective(0.9, double(c.W) / c.H, 0.1, 100), plane_matrix(c.ax, c.ay, c.tx, c.ty, c.tz));
    float mf[16];
    for (int i = 0; i < 16; ++i) mf[i] = float(mvp[i]);
    const t1::CardGlyphMap g = t1::card_glyph_map(mf, c.xf.data(), c.W, c.H);
    const uint32_t xy = std::bit_cast<uint32_t>(g[0][10]);
    const uint32_t bw = std::min(kBlock, c.W), bh = std::min(kBlock, c.H);
    // The block farthest from the anchor (the offsets largest) of those whose pixels are mostly in front
    // of the camera: the frame's corners, then the block about the anchor.
    auto in_front = [&](uint32_t bx, uint32_t by) {
      size_t n = 0;
      for (uint32_t y = 0; y < bh; y += 8)
        for (uint32_t x = 0; x < bw; x += 8) n += t1::card_glyph_point(g, int(bx + x), int(by + y)).ok;
      return n * 64 * 2 >= size_t(bw) * bh;
    };
    uint32_t x0 = uint32_t(std::clamp<int>(int(xy & 0xFFFFu) - int(bw / 2), 0, int(c.W - bw)));
    uint32_t y0 = uint32_t(std::clamp<int>(int(xy >> 16) - int(bh / 2), 0, int(c.H - bh)));
    double far = -1;
    for (uint32_t bx : {0u, c.W - bw})
      for (uint32_t by : {0u, c.H - bh}) {
        const double dist = std::hypot(double(bx + bw / 2) - double(xy & 0xFFFFu), double(by + bh / 2) - double(xy >> 16));
        if (dist > far && in_front(bx, by)) far = dist, x0 = bx, y0 = by;
      }
    uint32_t a[52] = {};
    std::memcpy(a, g.data(), sizeof g);
    a[50] = x0, a[51] = y0;
    d.writeBuffer(args, 0, a, sizeof a);
    rhi::CommandEncoder* e = d.beginCommands();
    rhi::BindGroup* groups[] = {group};
    rhi::ComputePass* p = e->beginComputePass({groups, "test.card_map"});
    p->setPipeline(pipe);
    p->setBindGroup(0, group);
    p->dispatch(bw / 8, bh / 8, 1);
    p->end();
    e->copyBufferToBuffer(out, 0, rb, 0, out_bytes);
    d.wait(d.submit(e));
    const uint32_t* got = static_cast<const uint32_t*>(d.mapRead(rb));
    ASSERT_TRUE(got);
    size_t rows_differ = 0, point_differ = 0, d_differ = 0, ok_count = 0, shown = 0, ok_differ = 0, point_beyond = 0, d_beyond = 0;
    size_t rows_nonfinite = 0, pair_malformed = 0, below_normal = 0;
    double worst_point = 0, worst_d = 0;  // the largest gap over its bound
    for (uint32_t y = 0; y < bh; ++y)
      for (uint32_t x = 0; x < bw; ++x) {
        const int px = int(x0 + x), py = int(y0 + y);
        const uint32_t* w = got + (size_t(y) * kBlock + x) * kWords;
        const t1::CardGlyphRows r = t1::card_glyph_rows(g, px, py);
        for (int k = 0; k < 6; ++k) {
          float v;
          std::memcpy(&v, w + k, 4);
          rows_nonfinite += !std::isfinite(v);
        }
        for (int k = 0; k < 6; ++k)
          if (w[k] != std::bit_cast<uint32_t>(r[size_t(k / 2)][size_t(k % 2)])) {
            ++rows_differ;
            if (shown++ < 5)
              ADD_FAILURE() << "pixel " << px << "," << py << " row word " << k << ": device " << std::hex << w[k] << ", CPU "
                            << std::bit_cast<uint32_t>(r[size_t(k / 2)][size_t(k % 2)]) << std::dec;
          }
        const t1::CardGlyphPoint q = t1::card_glyph_point(g, px, py);
        if (w[14] != (q.ok ? 1u : 0u)) {
          ++ok_differ;
          continue;
        }
        if (!q.ok) continue;
        ++ok_count;
        const float want[8] = {q.hi[0], q.hi[1], q.lo[0], q.lo[1], q.d[0], q.d[1], q.d[2], q.d[3]};
        bool pd_ = false, dd_ = false;
        for (int k = 0; k < 8; ++k)
          if (w[6 + k] != std::bit_cast<uint32_t>(want[k])) (k < 4 ? pd_ : dd_) = true;
        point_differ += pd_;
        d_differ += dd_;
        float f[8];
        std::memcpy(f, w + 6, sizeof f);
        bool malformed = false;
        for (int k = 0; k < 8; ++k) malformed |= !std::isfinite(f[k]);
        for (int a = 0; a < 2; ++a) malformed |= !(std::abs(double(f[2 + a])) <= std::ldexp(std::abs(double(f[a])), -24));
        if (malformed) {
          ++pair_malformed;
          continue;
        }
        const double iw = 1.0 / std::abs(double(r[2][0]));
        if (std::abs(double(q.hi[0]) + q.lo[0]) * std::abs(double(r[2][0])) < std::ldexp(1.0, -78) ||
            std::abs(double(q.hi[1]) + q.lo[1]) * std::abs(double(r[2][0])) < std::ldexp(1.0, -78)) {
          ++below_normal;
          continue;
        }
        for (int a = 0; a < 2; ++a) {
          const double gap = std::abs((double(f[a]) - double(q.hi[size_t(a)])) + (double(f[2 + a]) - double(q.lo[size_t(a)])));
          const double P = std::abs(double(q.hi[size_t(a)]) + double(q.lo[size_t(a)]));
          const double ratio = gap / (kPointBound * P);
          if (!(gap <= kPointBound * P)) ++point_beyond;
          if (gap > 0) worst_point = std::max(worst_point, ratio);
        }
        for (int k = 0; k < 4; ++k) {
          const int row = k % 2, at = k < 2 ? 0 : 4;  // d/dX of x, y, then d/dY of x, y
          double A = 0, Aw = 0;
          for (int j = 0; j < 4; ++j) A += g[size_t(row)][size_t(at + j)], Aw += g[2][size_t(at + j)];
          const double T = std::abs(A) + std::abs(double(q.hi[size_t(row)]) + double(q.lo[size_t(row)])) * std::abs(Aw);
          const double bound = kSlopeBound * T * iw, gap = std::abs(double(f[4 + k]) - double(q.d[size_t(k)]));
          if (!(gap <= bound)) ++d_beyond;
          if (gap > 0) worst_d = std::max(worst_d, gap / bound);
        }
      }
    std::printf("[ card map gpu ] %s: block at (%u, %u), %zu pixels in front of the camera; rows differ at %zu, ok at %zu; the point's "
                "words differ at %zu, beyond the bound at %zu (largest gap %.3g of the bound); derivatives' words at %zu, beyond at %zu "
                "(largest %.3g of the bound)\n",
                c.name, x0, y0, ok_count, rows_differ, ok_differ, point_differ, point_beyond, worst_point, d_differ, d_beyond, worst_d);
    std::printf("[ card map gpu ]   rows not finite %zu, returned pairs not finite or not normalised %zu, pixels below the bound's normal range %zu\n",
                rows_nonfinite, pair_malformed, below_normal);
    EXPECT_GE(ok_count, size_t(bw) * bh / 2);
    EXPECT_EQ(rows_nonfinite, 0u);
    EXPECT_EQ(pair_malformed, 0u);
    EXPECT_EQ(rows_differ, 0u);
    EXPECT_EQ(ok_differ, 0u);
    if (backend == rhi::Backend::Metal) {
      EXPECT_EQ(point_differ, 0u);
      EXPECT_EQ(d_differ, 0u);
    }
    EXPECT_EQ(point_beyond, 0u);
    EXPECT_EQ(d_beyond, 0u);
  }
  d.destroy(group);
  d.destroy(rb);
  d.destroy(args);
  d.destroy(out);
  d.destroy(pipe);
  d.destroy(layout);
  d.destroy(m);
  EXPECT_EQ(d.errorCount(), 0u);
}

}  // namespace
