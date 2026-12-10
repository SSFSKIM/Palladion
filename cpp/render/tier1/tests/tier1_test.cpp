// Tier 1's CPU arithmetic (no device): the node pool's cap (internal.h, most_nodes). The shaders index a
// node's words with 32 bits (tier1_abuf.slang, idx * 8; tile_mtl.mm, n * 5), so a pool of more than
// 2^32 words hands two node indices one storage; Metal's maxBufferLength (20 GB on an M1 Max) allows
// more, Vulkan's maxStorageBufferRange does not. K6.e.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <bit>
#include <cstdio>
#include <string>

#include "../src/internal.h"

namespace t1 = palladion::render::tier1::detail;

namespace {

struct Pool {
  const char* name;
  std::uint64_t node_bytes;
  bool tile;
};
constexpr Pool kPools[] = {{"abuf_px_cs", t1::kNodeBytes, false}, {"tile", t1::kTileNodeBytes, true}};
constexpr std::uint64_t kWordBytes = 4, kBoundary = t1::kMostNodeWords * kWordBytes;  // 2^34 bytes

// What any pool from most_nodes must hold to: within the binding, every word index below 2^32, and
// for tile a whole number of nodes per stripe.
void expect_addressable(const Pool& p, std::uint64_t limit) {
  const std::uint64_t n = t1::most_nodes(limit, p.node_bytes, p.tile);
  const std::string what = std::string(p.name) + ", a binding of " + std::to_string(limit) + " bytes";
  EXPECT_LE(n * p.node_bytes, limit) << what;
  EXPECT_LE(n * (p.node_bytes / kWordBytes), t1::kMostNodeWords) << what << ": " << n << " nodes, a word index past 2^32";
  if (p.tile) EXPECT_EQ(n % t1::kTileStripes, 0u) << what;
}

}  // namespace

TEST(Tier1NodePool, ThePoolStaysWithinTheBindingAndTwoToThe32WordsAtUnderAndOverTheBoundary) {
  static_assert(t1::kNodeBytes % kWordBytes == 0 && t1::kTileNodeBytes % kWordBytes == 0);
  for (const Pool& p : kPools) {
    const std::uint64_t words = p.node_bytes / kWordBytes;
    const std::uint64_t at = t1::most_nodes(kBoundary, p.node_bytes, p.tile);
    // At the boundary the binding's nodes are the most whose words 32 bits address.
    std::uint64_t want = t1::kMostNodeWords / words;
    if (p.tile) want = want / t1::kTileStripes * t1::kTileStripes;
    EXPECT_EQ(at, want) << p.name;
    // Just under it: what the binding holds.
    std::uint64_t under = (kBoundary - 1) / p.node_bytes;
    if (p.tile) under = under / t1::kTileStripes * t1::kTileStripes;
    EXPECT_EQ(t1::most_nodes(kBoundary - 1, p.node_bytes, p.tile), under) << p.name;
    // Over it, by one more node (abuf_px_cs) or one more per stripe (tile), and far over it (Metal's
    // 20 GB, any larger binding): no more than at it.
    const std::uint64_t step = p.tile ? t1::kTileStripes * p.node_bytes : p.node_bytes;
    for (std::uint64_t limit : {kBoundary + step, std::uint64_t(20100448256), std::uint64_t(1) << 40})
      EXPECT_EQ(t1::most_nodes(limit, p.node_bytes, p.tile), at) << p.name << ", a binding of " << limit << " bytes";
    for (std::uint64_t limit : {kBoundary - step, kBoundary - 1, kBoundary, kBoundary + 1, kBoundary + step, std::uint64_t(20100448256),
                                std::uint64_t(1) << 40})
      expect_addressable(p, limit);
  }
}

TEST(Tier1NodePool, ABindingBelowOneNodeHoldsNone) {
  EXPECT_EQ(t1::most_nodes(t1::kNodeBytes - 1, t1::kNodeBytes, false), 0u);
  EXPECT_EQ(t1::most_nodes(t1::kNodeBytes, t1::kNodeBytes, false), 1u);
  EXPECT_EQ(t1::most_nodes(t1::kTileStripes * t1::kTileNodeBytes - 1, t1::kTileNodeBytes, true), 0u);
  EXPECT_EQ(t1::most_nodes(t1::kTileStripes * t1::kTileNodeBytes, t1::kTileNodeBytes, true), t1::kTileStripes);
}

// K6.g: a card's depth (internal.h, card_depth_plane and card_centre_depth, the shader's arithmetic).
namespace {
using M = std::array<double, 16>;  // columns
M mul(const M& a, const M& b) {
  M r{};
  for (int c = 0; c < 4; ++c)
    for (int i = 0; i < 4; ++i)
      for (int k = 0; k < 4; ++k) r[c * 4 + i] += a[k * 4 + i] * b[c * 4 + k];
  return r;
}
// Plane-local -> view: turned ax about X, then ay about Y, then moved.
M plane_matrix(double ax, double ay, double tx, double ty, double tz) {
  const double cx = std::cos(ax), sx = std::sin(ax), cy = std::cos(ay), sy = std::sin(ay);
  return {cy, 0, -sy, 0, sy * sx, cx, cy * sx, 0, sy * cx, -sx, cy * cx, 0, tx, ty, tz, 1};
}
// Reversed-Z projections (depth 1 at near, 0 at far), as tier1.cpp makes them.
M perspective(double fov, double aspect, double n, double f) {
  const double t = 1 / std::tan(fov / 2);
  return {t / aspect, 0, 0, 0, 0, t, 0, 0, 0, 0, n / (f - n), -1, 0, 0, f * n / (f - n), 0};
}
std::array<float, 16> floats(const M& m) {
  std::array<float, 16> r;
  for (int i = 0; i < 16; ++i) r[i] = float(m[i]);
  return r;
}
// The exact depth of the plane of float matrix m at framebuffer (X, Y): the card point that projects
// there, solved in long double, and its z / w. Null when that point is behind the camera or outside
// the card's quad, |x| <= 1, |y| <= 0.6.
std::optional<long double> exact_depth(const std::array<float, 16>& m, double X, double Y, double W, double H) {
  const long double xn = 2 * X / W - 1, yn = 1 - 2 * Y / H;
  long double r[2][3];  // rows: (cx - xn cw), (cy - yn cw) as a x + b y + c
  for (int row = 0; row < 2; ++row) {
    const long double t = row == 0 ? xn : yn;
    for (int col = 0; col < 3; ++col) {
      const int base = col == 2 ? 12 : col * 4;
      r[row][col] = (long double)m[base + row] - t * (long double)m[base + 3];
    }
  }
  const long double det = r[0][0] * r[1][1] - r[0][1] * r[1][0];
  const long double x = (-r[0][2] * r[1][1] + r[0][1] * r[1][2]) / det, y = (-r[0][0] * r[1][2] + r[0][2] * r[1][0]) / det;
  const long double w = m[3] * x + m[7] * y + m[15], z = m[2] * x + m[6] * y + m[14];
  if (w <= 0 || std::abs(x) > 1 || std::abs(y) > 0.6L) return std::nullopt;
  return z / w;
}
// Ulps of float v between it and x.
double ulps(float v, long double x) { return double(std::abs((long double)v - x) / (long double)(std::nextafter(v, INFINITY) - v)); }
}  // namespace

// The depth the shader computes at a pixel of the card is the plane's there, to within a few ulps:
// tilted cards under perspective at 640 x 360 and at 4K, steep ones far in a corner of the 4K frame
// included, at every pixel the card covers (its quad of 2 x 1.2 m); and a steep card of an orthographic
// 4096 x 4096 frame whose x and y slopes nearly cancel (about 4.05 and -4 a pixel), at every pixel of
// its band in [0, 1] up to 3000 pixels from the anchor (the review's case: slopes held to 22 bits
// missed it by 1.6e-3). The figures are printed: the largest error in ulps of the depth and absolute.
TEST(Tier1CardDepth, TheCardDepthIsThePlanesAtEveryPixelOfTheCard) {
  struct Case {
    const char* name;
    uint32_t W, H;
    double ax, ay, tx, ty, tz;
  };
  const Case cases[] = {{"640x360, the example's tilt", 640, 360, -1.4, 0.6, 0.4, 0.3, -6},
                        {"4K, facing", 3840, 2160, 0, 0, 0, 0, -5},
                        {"4K, steep, far corner", 3840, 2160, -1.45, 0.3, 3.6, 2.0, -6},
                        {"4K, steep the other way, far corner", 3840, 2160, 1.35, -1.2, -3.5, -1.9, -5.5}};
  auto report = [](const char* name, size_t pixels, double worst, double worst_abs) {
    std::printf("[ card depth ] %s: %zu pixels, worst %.2f ulps, %.3g absolute\n", name, pixels, worst, worst_abs);
    EXPECT_GT(pixels, 100u) << name;
    EXPECT_LE(worst, 4.0) << name;
  };
  for (const Case& c : cases) {
    const M proj = perspective(0.9, double(c.W) / c.H, 0.1, 100);
    const std::array<float, 16> m = floats(mul(proj, plane_matrix(c.ax, c.ay, c.tx, c.ty, c.tz)));
    const t1::CardPlane q = t1::card_depth_plane(m.data(), c.W, c.H);
    double worst = 0, worst_abs = 0;
    size_t pixels = 0;
    for (uint32_t py = 0; py < c.H; ++py)
      for (uint32_t px = 0; px < c.W; ++px) {
        const std::optional<long double> z = exact_depth(m, px + 0.5, py + 0.5, c.W, c.H);
        if (!z) continue;
        ++pixels;
        const float got = t1::card_centre_depth(q, int(px), int(py));
        worst = std::max(worst, ulps(got, *z));
        worst_abs = std::max(worst_abs, double(std::abs((long double)got - *z)));
      }
    report(c.name, pixels, worst, worst_abs);
  }
  // Orthographic planes z = alpha xn + beta yn + c over a 4096 x 4096 frame, at every pixel within
  // 3000 pixels of the anchor where z is in [0, 1].
  auto ortho = [&](const char* name, float alpha, float beta, float c) {
    const uint32_t W = 4096, H = 4096;
    const std::array<float, 16> m = {1, 0, alpha, 0, 0, 1, beta, 0, 0, 0, 0, 0, 0, 0, c, 1};
    const t1::CardPlane q = t1::card_depth_plane(m.data(), W, H);
    const std::uint32_t xy = std::bit_cast<std::uint32_t>(q[10]);
    double worst = 0, worst_abs = 0;
    size_t pixels = 0;
    for (uint32_t py = 0; py < H; ++py)
      for (uint32_t px = 0; px < W; ++px) {
        const long double xn = 2 * (px + 0.5L) / W - 1, yn = 1 - 2 * (py + 0.5L) / H;
        const long double z = (long double)alpha * xn + (long double)beta * yn + (long double)c;
        if (z < 0 || z > 1 || std::abs(int(px) - int(xy & 0xFFFFu)) > 3000 || std::abs(int(py) - int(xy >> 16)) > 3000) continue;
        ++pixels;
        const float got = t1::card_centre_depth(q, int(px), int(py));
        worst = std::max(worst, ulps(got, z));
        worst_abs = std::max(worst_abs, double(std::abs((long double)got - z)));
      }
    report(name, pixels, worst, worst_abs);
  };
  // The first review's case: slopes of about 4.049 and -4 a pixel (dz/dX = 2 alpha / W, dz/dY = -2 beta
  // / H), x against y; slopes held to 22 bits missed it by 1.6e-3.
  ortho("4096x4096 orthographic, x and y cancelling", float(4.04900217 * 4096 / 2), float(4.0 * 4096 / 2), 0.5f);
  // The second's: slopes -2^-11 and 2^-27 a pixel, the slope against the anchor's 0.5 (a sum of the
  // products before the anchor rounded 2^-27 to 0).
  ortho("4096x4096 orthographic, slope cancelling the anchor", -1.0f, -std::ldexp(1.0f, -16), 0.5f);
  {  // that case's pixel exactly: the anchor (0, 0) at depth 0.5, 1024 pixels across and 1 down
    t1::CardPlane q{};
    q[0] = -std::ldexp(1.0f, -11), q[4] = std::ldexp(1.0f, -27), q[8] = 0.5f;
    q[10] = std::bit_cast<float>(0u);
    EXPECT_EQ(t1::card_centre_depth(q, 1024, 1), std::ldexp(1.0f, -27));
  }
}
// The arithmetic does not depend on contraction: each product is exact, so evaluating every
// product-and-sum as one fused multiply-add gives the same bits, at every pixel of a 4K frame.
TEST(Tier1CardDepth, FusedAndUnfusedEvaluationsAgreeBitForBit) {
  const uint32_t W = 3840, H = 2160;
  const std::array<float, 16> m = floats(mul(perspective(0.9, double(W) / H, 0.1, 100), plane_matrix(-1.2, 0.5, 1.0, 0.5, -6)));
  const t1::CardPlane q = t1::card_depth_plane(m.data(), W, H);
  const std::uint32_t xy = std::bit_cast<std::uint32_t>(q[10]);
  const std::array<float, 2> sl = t1::card_sample_slopes(q);
  size_t differ = 0;
  for (uint32_t py = 0; py < H; py += 3)
    for (uint32_t px = 0; px < W; px += 3) {
      const float dx = float(int(px) - int(xy & 0xFFFFu)), dy = float(int(py) - int(xy >> 16));
      // The products fused into the sums they feed: n = fma(piece, d, s).
      float s = q[8], e = q[9];
      for (int k = 0; k < 8; ++k) {
        const float piece = q[size_t(k / 2 + (k % 2) * 4)], d = k % 2 ? dy : dx;
        const float n = std::fma(piece, d, s), bv = n - s, err = (s - (n - bv)) + (std::fma(piece, d, -bv));
        s = n;
        e = e + err;
      }
      const float fused = s + e;
      differ += fused != t1::card_centre_depth(q, int(px), int(py));
      // A sample's offsets: the slopes by odd eighths.
      for (const float o : {-0.375f, -0.125f, 0.125f, 0.375f})
        for (const float v : sl) {
          const float z = t1::card_centre_depth(q, int(px), int(py));
          differ += std::fma(v, o, z) != z + v * o;
        }
    }
  EXPECT_EQ(differ, 0u);
  // A slope of 1 + 2^-23 a pixel (the review's: pieces of it summed would need 24 bits, and by 3/8 a
  // product that rounds): the sample slopes are contiguous 22-bit truncations, so the products stay exact.
  const std::array<float, 16> m2 = {1, 0, float(2048 * (1 + std::ldexp(1.0, -23))), 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0.5f, 1};
  const t1::CardPlane q2 = t1::card_depth_plane(m2.data(), 4096, 4096);
  for (const float v : t1::card_sample_slopes(q2))
    for (const float o : {-0.375f, -0.125f, 0.125f, 0.375f})
      for (const float z : {0.5f, 0.1f, 0.9999999f, 1e-6f}) EXPECT_EQ(std::fma(v, o, z), z + v * o) << v << " " << o << " " << z;
}

// An exactly edge-on card has finite planes, zero slopes; a card turning through edge-on keeps
// finite depths at every pixel on the frames either side of it.
TEST(Tier1CardDepth, ACardThroughEdgeOnKeepsFiniteDepths) {
  const uint32_t W = 640, H = 360;
  const M proj = perspective(0.9, double(W) / H, 0.1, 100);
  for (double turn : {-1e-3, -1e-6, 0.0, 1e-6, 1e-3}) {
    const double ay = std::numbers::pi / 2 + turn;
    std::array<float, 16> m = floats(mul(proj, plane_matrix(0, ay, 0, 0, -6)));
    if (turn == 0.0) {  // exactly edge-on: the plane's x axis along the view, in floats too
      m[0] = 0, m[1] = 0;
    }
    const t1::CardPlane q = t1::card_depth_plane(m.data(), W, H);
    for (int i = 0; i < 3; ++i) EXPECT_TRUE(std::isfinite(q[i])) << turn;
    for (uint32_t py = 0; py < H; py += 7)
      for (uint32_t px = 0; px < W; px += 7) EXPECT_TRUE(std::isfinite(t1::card_centre_depth(q, int(px), int(py)))) << turn;
  }
}
