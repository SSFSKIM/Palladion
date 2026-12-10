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
#include <random>
#include <cstdlib>
#include <bit>
#include <cstdio>
#include <string>

#include "../src/internal.h"
#include "../src/slug.h"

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
  {  // the last review's: a 10 x 10 orthographic frame whose plane is exactly 0 at the anchor pixel (9, 5),
     // xn = 9 / 10 not a binary fraction (rounding it before the terms cancelled left 2^-115)
    const std::array<float, 16> m = {1, 0, 5.0f / 1024, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 0, 1.0f / 2048, 1};
    const t1::CardPlane q = t1::card_depth_plane(m.data(), 10, 10);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(q[10]), 9u | (5u << 16));
    EXPECT_EQ(t1::card_centre_depth(q, 9, 5), 0.0f);
  }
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
    for (float v : q) EXPECT_TRUE(std::isfinite(v)) << turn;
    for (uint32_t py = 0; py < H; py += 7)
      for (uint32_t px = 0; px < W; px += 7) EXPECT_TRUE(std::isfinite(t1::card_centre_depth(q, int(px), int(py)))) << turn;
  }
}

// Random cards (K6.g, after two reviews each found a case outside the chosen ones): planes drawn from
// what a card can be -- perspective and orthographic cameras, near planes from 1 mm to 10 m and far
// planes up to 10^7 times further, cards of any tilt (a fifth of them within 10^-9..10^-1 of edge-on:
// their plane passes that close to the eye, relative to its distance), origins on and off the frame
// (the anchor clamps), scales from 1 mm to 1 km, frames from 1 to 16384 pixels a side -- and pixels
// at random where the plane is in front of the camera with a depth in [0, 1]. Each centre depth and
// each of the four sample depths is held against the plane evaluated in double-double arithmetic
// from the card's float matrix, within
//   ulp(z) / 2 + 2^(2 - 4k) (|A dx| + |B dy| + |z0|)        (a sample's: + 2^-21 (|A| + |B|) 3/8 + ulp)
// -- correct rounding, but for the slopes' 4 k bits (k = card_piece_bits; 44 bits to 8191 pixels a
// side) against the terms the depth is summed from; and a fused evaluation must give the same bits.
// Planes with a slope past the 2^64 clamp are counted, not held (their depths saturate). The seeded
// sweep is the test; PLD_CARD_DEPTH_SWEEP=N (pairs) with PLD_CARD_DEPTH_SEED=S runs a larger one and
// prints the worst case's inputs.
namespace {
struct DD {  // double-double: hi + lo, about 106 bits
  double hi = 0, lo = 0;
};
DD two_sum(double a, double b) {
  const double s = a + b, bv = s - a;
  return {s, (a - (s - bv)) + (b - bv)};
}
DD dd(double a) { return {a, 0}; }
DD add(DD a, DD b) {
  DD s = two_sum(a.hi, b.hi);
  s.lo += a.lo + b.lo;
  return two_sum(s.hi, s.lo);
}
DD neg(DD a) { return {-a.hi, -a.lo}; }
DD mul(DD a, DD b) {
  const double p = a.hi * b.hi, e = std::fma(a.hi, b.hi, -p) + (a.hi * b.lo + a.lo * b.hi);
  return two_sum(p, e);
}
DD div(DD a, DD b) {
  const double q1 = a.hi / b.hi;
  const DD r = add(a, neg(mul(b, dd(q1))));
  const double q2 = r.hi / b.hi;
  const DD r2 = add(r, neg(mul(b, dd(q2))));
  return add(two_sum(q1, q2), dd(r2.hi / b.hi));
}
double ulp_of(double z) {  // of the float nearest z
  const float f = float(std::abs(z));
  return double(std::nextafter(f, INFINITY) - f);
}
struct CardCase {
  std::array<float, 16> m;
  uint32_t W, H;
};
// The plane's normal from the float matrix, exactly enough: n_i = (-1)^(i+3) det of the 3 x 3 minor
// of columns c0, c1, c3 without row i, every product of three floats split by fma.
std::array<DD, 4> normal_dd(const std::array<float, 16>& m) {
  double c[3][4];
  for (int i = 0; i < 4; ++i) c[0][i] = m[i], c[1][i] = m[4 + i], c[2][i] = m[12 + i];
  std::array<DD, 4> n;
  for (int i = 0; i < 4; ++i) {
    int r[3], k = 0;
    for (int j = 0; j < 4; ++j)
      if (j != i) r[k++] = j;
    auto p3 = [&](double a, double b, double d) { return mul(dd(a * b), dd(d)); };  // a b exact (48 bits)
    DD det = add(add(p3(c[0][r[0]], c[1][r[1]], c[2][r[2]]), neg(p3(c[0][r[0]], c[1][r[2]], c[2][r[1]]))),
                 add(add(neg(p3(c[1][r[0]], c[0][r[1]], c[2][r[2]])), p3(c[1][r[0]], c[0][r[2]], c[2][r[1]])),
                     add(p3(c[2][r[0]], c[0][r[1]], c[1][r[2]]), neg(p3(c[2][r[0]], c[0][r[2]], c[1][r[1]])))));
    n[size_t(i)] = i % 2 == 0 ? neg(det) : det;
  }
  return n;
}
// The plane's depth at framebuffer (X, Y), and whether the point there is in front of the camera.
struct Exact {
  DD z;
  bool front;
};
Exact exact_dd(const std::array<float, 16>& m, const std::array<DD, 4>& n, double X, double Y, uint32_t W, uint32_t H) {
  // X, Y are pixel centres or sample positions: multiples of 1/8, so 8 X and 8 Y are integers and the
  // plane is summed over the common denominator 8 W H before one division.
  const double xi = 16 * X - 8.0 * W, yi = 8.0 * H - 16 * Y;  // 8 W xn, 8 H yn
  const DD z = neg(div(add(add(mul(n[0], dd(xi * H)), mul(n[1], dd(yi * W))), mul(n[3], dd(8.0 * W * H))), mul(n[2], dd(8.0 * W * H))));
  const DD xn = div(dd(xi), dd(8.0 * W)), yn = div(dd(yi), dd(8.0 * H));
  // w at that point: w is affine on the plane too; its sign from the float solve is enough here.
  const double xnd = xn.hi, ynd = yn.hi;
  double r[2][3];
  for (int row = 0; row < 2; ++row)
    for (int col = 0; col < 3; ++col) {
      const int base = col == 2 ? 12 : col * 4;
      r[row][col] = double(m[size_t(base + row)]) - (row == 0 ? xnd : ynd) * double(m[size_t(base + 3)]);
    }
  const double det = r[0][0] * r[1][1] - r[0][1] * r[1][0];
  const double x = (-r[0][2] * r[1][1] + r[0][1] * r[1][2]) / det, y = (-r[0][0] * r[1][2] + r[0][2] * r[1][0]) / det;
  const double w = double(m[3]) * x + double(m[7]) * y + double(m[15]);
  return {z, w > 0};
}
CardCase random_card(std::mt19937_64& rng) {
  std::uniform_real_distribution<double> u(0, 1);
  auto logu = [&](double lo, double hi) { return lo * std::pow(hi / lo, u(rng)); };
  CardCase c;
  c.W = uint32_t(std::clamp(logu(1, 16385), 1.0, 16384.0)), c.H = uint32_t(std::clamp(logu(1, 16385), 1.0, 16384.0));
  const double aspect = double(c.W) / c.H, nearp = logu(1e-3, 10), farp = nearp * logu(10, 1e7);
  M proj;
  const bool persp = u(rng) < 0.8;
  if (persp) {
    proj = perspective(0.05 + 2.95 * u(rng), aspect, nearp, farp);
  } else {
    const double h = logu(1e-2, 1e4);
    proj = {2 / (h * aspect), 0, 0, 0, 0, 2 / h, 0, 0, 0, 0, 1 / (farp - nearp), 0, 0, 0, farp / (farp - nearp), 1};
  }
  // A frame (e0, e1, e2) at random; the origin at a random distance in front, anywhere across the view
  // and beyond it; a fifth of the cards moved along e2 to pass within a small fraction of the
  // distance of the eye (near edge-on under perspective; under orthographic, e2 turned near the
  // image plane instead).
  auto unit = [&]() {
    std::normal_distribution<double> g;
    double v[3] = {g(rng), g(rng), g(rng)}, l = std::hypot(v[0], v[1], v[2]);
    return std::array<double, 3>{v[0] / l, v[1] / l, v[2] / l};
  };
  auto cross = [](std::array<double, 3> a, std::array<double, 3> b) {
    return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
  };
  auto norm = [](std::array<double, 3> a) {
    const double l = std::hypot(a[0], a[1], a[2]);
    return std::array<double, 3>{a[0] / l, a[1] / l, a[2] / l};
  };
  const double dist = logu(nearp, farp);
  const double spread = logu(1e-3, 4);  // across the view: tan of the angle off axis
  std::array<double, 3> o = {spread * (2 * u(rng) - 1) * dist, spread * (2 * u(rng) - 1) * dist, -dist};
  std::array<double, 3> e2 = unit();
  const bool edge = u(rng) < 0.2;
  if (edge) {
    const double eps = logu(1e-9, 1e-1);
    if (persp) {  // the plane through o with normal e2 passes eps |o| from the eye
      const double d = e2[0] * o[0] + e2[1] * o[1] + e2[2] * o[2], l = std::hypot(o[0], o[1], o[2]);
      for (int i = 0; i < 3; ++i) o[size_t(i)] -= (d - eps * l) * e2[size_t(i)];
    } else {  // e2 within eps of the image plane
      e2 = norm({e2[0], e2[1], eps * (u(rng) < 0.5 ? -1 : 1) * std::hypot(e2[0], e2[1])});
    }
  }
  const std::array<double, 3> e0 = norm(cross(e2, unit())), e1 = cross(e2, e0);
  const double sc = logu(1e-3, 1e3);
  const M plane = {sc * e0[0], sc * e0[1], sc * e0[2], 0, sc * e1[0], sc * e1[1], sc * e1[2], 0, e2[0], e2[1], e2[2], 0, o[0], o[1], o[2], 1};
  c.m = floats(mul(proj, plane));
  return c;
}
struct Sweep {
  uint64_t pairs = 0, planes = 0, clamped = 0, beyond = 0, fused_differ = 0;
  double worst_c = 0, worst_s = 0;  // the largest error over its bound
  double worst_ulps = 0;            // the largest centre error in ulps of the depth
  std::string worst_inputs, worst_ulps_inputs;
};
Sweep sweep(uint64_t seed, uint64_t want_pairs) {
  std::mt19937_64 rng(seed);
  std::uniform_real_distribution<double> u(0, 1);
  Sweep r;
  while (r.pairs < want_pairs) {
    const CardCase c = random_card(rng);
    const t1::CardPlane q = t1::card_depth_plane(c.m.data(), c.W, c.H);
    ++r.planes;
    // The plane's slopes as computed, before truncation: from the pieces is close enough for the bound.
    const double A = double(q[0]) + q[1] + q[2] + q[3], B = double(q[4]) + q[5] + q[6] + q[7];
    if (std::abs(A) >= 0x1p63 || std::abs(B) >= 0x1p63 || std::abs(q[8]) >= 0x1p63f) {
      ++r.clamped;
      continue;
    }
    const std::array<DD, 4> n = normal_dd(c.m);
    if (n[2].hi == 0) continue;
    const int k = int(t1::card_piece_bits(c.W, c.H));
    const std::uint32_t xy = std::bit_cast<std::uint32_t>(q[10]);
    const std::array<float, 2> sl = t1::card_sample_slopes(q);
    for (int tries = 0, got_px = 0; tries < 256 && got_px < 16; ++tries) {
      const int px = int(u(rng) * c.W), py = int(u(rng) * c.H);
      const Exact e = exact_dd(c.m, n, px + 0.5, py + 0.5, c.W, c.H);
      if (!e.front || e.z.hi < 0 || e.z.hi > 1) continue;
      ++got_px, ++r.pairs;
      const double dx = px - int(xy & 0xFFFFu), dy = py - int(xy >> 16);
      const double terms = std::abs(A * dx) + std::abs(B * dy) + std::abs(double(q[8]));
      const double slack = std::ldexp(terms, 2 - 4 * k);
      const float z = t1::card_centre_depth(q, px, py);
      const double err = std::abs(add(dd(z), neg(e.z)).hi);
      const double bound_c = 0.5 * ulp_of(e.z.hi) * (1 + 1e-6) + slack;
      if (err / ulp_of(e.z.hi) > r.worst_ulps) {
        r.worst_ulps = err / ulp_of(e.z.hi);
        char b[320];
        std::snprintf(b, sizeof b, "most ulps: plane %llu, %ux%u (k %d), pixel (%d, %d) from the anchor by (%g, %g), z %.9g exact %.17g, A %.9g B %.9g, "
                      "terms / z %.3g", (unsigned long long)r.planes, c.W, c.H, k, px, py, dx, dy, double(z), e.z.hi, A, B, terms / e.z.hi);
        r.worst_ulps_inputs = b;
      }
      auto record = [&](double ratio, double& worst, const char* what) {
        if (ratio > 1) ++r.beyond;
        if (ratio > worst) {
          worst = ratio;
          char b[512];
          std::snprintf(b, sizeof b, "%s: seed %llu plane %llu, %ux%u, pixel (%d, %d), z %.9g exact %.17g, A %.9g B %.9g, err/bound %.3g; m =",
                        what, (unsigned long long)seed, (unsigned long long)r.planes, c.W, c.H, px, py, double(z), e.z.hi, A, B, ratio);
          r.worst_inputs = b;
          for (float v : c.m) r.worst_inputs += " " + std::to_string(double(v));
        }
      };
      record(err / bound_c, r.worst_c, "centre");
      // fused: every product into the sum it feeds
      {
        const float fdx = float(dx), fdy = float(dy);
        float s = q[8], ee = q[9];
        for (int j = 0; j < 8; ++j) {
          const float piece = q[size_t(j / 2 + (j % 2) * 4)], d = j % 2 ? fdy : fdx;
          const float nn = std::fma(piece, d, s), bv = nn - s, er = (s - (nn - bv)) + std::fma(piece, d, -bv);
          s = nn;
          ee = ee + er;
        }
        r.fused_differ += (s + ee) != z;
      }
      for (int si = 0; si < 4; ++si) {
        static constexpr float kOx[4] = {-0.125f, 0.375f, -0.375f, 0.125f}, kOy[4] = {-0.375f, -0.125f, 0.125f, 0.375f};
        const float sz = std::clamp((z + sl[0] * kOx[si]) + sl[1] * kOy[si], 0.0f, 1.0f);
        const float fz = std::clamp(std::fma(sl[1], kOy[si], std::fma(sl[0], kOx[si], z)), 0.0f, 1.0f);
        r.fused_differ += sz != fz;
        const Exact es = exact_dd(c.m, n, px + 0.5 + kOx[si], py + 0.5 + kOy[si], c.W, c.H);
        const double ez = std::clamp(es.z.hi + es.z.lo, 0.0, 1.0);
        const double errs = std::abs(double(sz) - ez);
        const double bound_s = bound_c + std::ldexp((std::abs(A) + std::abs(B)) * 0.375, -21) + 2 * ulp_of(ez);
        record(errs / bound_s, r.worst_s, "sample");
      }
    }
  }
  return r;
}
}  // namespace

TEST(Tier1CardDepth, RandomCardsAreWithinTheBound) {
  uint64_t pairs = 1000000, seed = 20261210;
  if (const char* v = std::getenv("PLD_CARD_DEPTH_SWEEP")) pairs = std::strtoull(v, nullptr, 10);
  if (const char* v = std::getenv("PLD_CARD_DEPTH_SEED")) seed = std::strtoull(v, nullptr, 10);
  const Sweep r = sweep(seed, pairs);
  std::printf("[ card depth ] random: seed %llu, %llu pairs on %llu planes (%llu past the slope clamp, not held); worst centre %.3g of its "
              "bound (%.3g ulps of the depth at worst), worst sample %.3g of its bound; beyond the bound %llu; fused differs %llu\n[ card depth ] %s\n[ card depth ] %s\n",
              (unsigned long long)seed, (unsigned long long)r.pairs, (unsigned long long)r.planes, (unsigned long long)r.clamped, r.worst_c,
              r.worst_ulps, r.worst_s, (unsigned long long)r.beyond, (unsigned long long)r.fused_differ, r.worst_inputs.c_str(), r.worst_ulps_inputs.c_str());
  EXPECT_EQ(r.beyond, 0u);
  EXPECT_EQ(r.fused_differ, 0u);
}

// K6.h: a glyph's pixel map (internal.h, card_glyph_map) takes a pixel's centre to the path point that
// projects there, as hi + lo, by the shader's arithmetic (card_glyph_point): tilted cards under
// perspective and cards facing the camera, at 640 x 360 and 4K, glyph maps scaled, turned and placed far
// from the card's origin, over pixels across the whole frame. The point is held within 1e-9 of a pixel
// (against the projection in long double; before K6.h's precision arm a float32 point erred by up to
// about 1e-3 pixels at 4K, growing with the distance from the anchor), the derivatives within 1e-6 of a
// pixel's extent against the projection's Jacobian inverted (measured 1.6e-10 px and 1.7e-7 of the extent; without the
// rows' renormalisation the derivative erred by 7e-4 near the horizon at 4K, where w's gathered error
// was 7e-4 of its high part). An edge-on card has no map.
TEST(Tier1CardGlyphMap, TheMapTakesAPixelBackToThePathPointThatProjectsThere) {
  struct Case {
    double ax, ay, tx, ty, tz;
    bool ortho;
    uint32_t W, H;
    std::array<float, 6> xf;
  };
  const Case cases[] = {{0.3, 0.2, 0.1, -0.2, -4, false, 640, 360, {0.05f, 0, 0, 0.05f, -0.9f, 0.3f}},
                        {1.2, -0.4, 0.5, 0.3, -6, false, 640, 360, {0.031f, 0.012f, -0.012f, 0.031f, 0.7f, -0.2f}},
                        {1.45, 0.7, -1.5, 0.8, -9, false, 3840, 2160, {0.02f, 0, 0, 0.02f, 1.3f, 0.4f}},
                        {0.0, 0.0, 0.0, 0.0, -3, false, 3840, 2160, {0.01f, 0, 0, 0.01f, -1.6f, -0.9f}},
                        {0.0, 0.0, -0.9, -0.5, -3, true, 3840, 2160, {1.0f / 1024, 0, 0, 1.0f / 1024, 1.75f, 0.875f}},
                        // The x row's zero line on a column of pixel centres (path x = 0 near X = 323.5, a
                        // column sampled below), where cardRow's sum cancels. (Its sum does not fall below its
                        // gathered error there, |s| < |e|: the float nearest each of 4096 translations about this
                        // one gave none at the sampled centres; issue #2 has why that case is harmless.)
                        {0.0, 0.0, 0.0, 0.0, -3, false, 640, 360,
                         {1.0f / 64, 0, 0, 1.0f / 64, float(3.5 / 320 * 3 * (640.0 / 360) * std::tan(0.4)), 0.2f}}};
  auto make_map = [](const Case& c, std::array<float, 16>& m) {
    const double aspect = double(c.W) / c.H;
    M proj = perspective(0.8, aspect, 0.1, 100);
    if (c.ortho) proj = {1.0 / aspect, 0, 0, 0, 0, 1, 0, 0, 0, 0, -0.01, 0, 0, 0, 0.5, 1};
    m = floats(mul(proj, plane_matrix(c.ax, c.ay, c.tx, c.ty, c.tz)));
    return t1::card_glyph_map(m.data(), c.xf.data(), c.W, c.H);
  };
  long double worst_point = 0, worst_d = 0;
  char where[256] = "";
  for (const Case& c : cases) {
    size_t compared = 0, on_zero_line = 0;
    std::array<float, 16> m;
    const t1::CardGlyphMap g = make_map(c, m);
    // The path point that projects to (X, Y), in long double from the float matrices.
    auto pixel_of = [&](long double px, long double py, long double& X, long double& Y) {
      const long double x = c.xf[0] * px + c.xf[2] * py + c.xf[4], y = c.xf[1] * px + c.xf[3] * py + c.xf[5];
      const long double cx = (long double)m[0] * x + (long double)m[4] * y + m[12], cy = (long double)m[1] * x + (long double)m[5] * y + m[13];
      const long double cw = (long double)m[3] * x + (long double)m[7] * y + m[15];
      X = (cx / cw * 0.5L + 0.5L) * c.W;
      Y = (0.5L - cy / cw * 0.5L) * c.H;
      return cw > 0;
    };
    for (uint32_t py = 0; py < c.H; py += c.H / 23)
      for (uint32_t px = 0; px < c.W; px += c.W / 37) {
        const t1::CardGlyphPoint q = t1::card_glyph_point(g, int(px), int(py));
        if (!q.ok) continue;
        long double P[2] = {(long double)q.hi[0] + q.lo[0], (long double)q.hi[1] + q.lo[1]};
        // Newton from the shader's point to the exact one: the residual is its error.
        long double X, Y;
        ASSERT_TRUE(pixel_of(P[0], P[1], X, Y));
        // The Jacobian of the pixel in the path point, analytically: X = (cx / cw / 2 + 1/2) W with cx and
        // cw linear in the path point (a step in path units is far too nonlinear near the horizon).
        auto jac = [&](long double& a, long double& b, long double& cc, long double& dd) {
          const long double x = c.xf[0] * P[0] + c.xf[2] * P[1] + c.xf[4], y = c.xf[1] * P[0] + c.xf[3] * P[1] + c.xf[5];
          const long double cx = (long double)m[0] * x + (long double)m[4] * y + m[12], cy = (long double)m[1] * x + (long double)m[5] * y + m[13];
          const long double cw = (long double)m[3] * x + (long double)m[7] * y + m[15];
          long double d[2][3];  // d(cx, cy, cw) / d(path x, path y)
          for (int k = 0; k < 2; ++k) {
            const long double dx = c.xf[size_t(2 * k)], dy = c.xf[size_t(2 * k + 1)];
            d[k][0] = (long double)m[0] * dx + (long double)m[4] * dy;
            d[k][1] = (long double)m[1] * dx + (long double)m[5] * dy;
            d[k][2] = (long double)m[3] * dx + (long double)m[7] * dy;
          }
          a = 0.5L * c.W * (d[0][0] * cw - cx * d[0][2]) / (cw * cw);
          b = 0.5L * c.W * (d[1][0] * cw - cx * d[1][2]) / (cw * cw);
          cc = -0.5L * c.H * (d[0][1] * cw - cy * d[0][2]) / (cw * cw);
          dd = -0.5L * c.H * (d[1][1] * cw - cy * d[1][2]) / (cw * cw);
        };
        long double a, b, cc, dd;
        jac(a, b, cc, dd);
        const long double det = a * dd - b * cc;
        const long double rx = px + 0.5L - X, ry = py + 0.5L - Y;
        // The residual in pixels, and the derivative (the inverse Jacobian) against the shader's.
        worst_point = std::max(worst_point, std::hypot(rx, ry));
        const long double inv[4] = {dd / det, -cc / det, -b / det, a / det};  // d(x, y)/dX, then d(x, y)/dY
        const long double ext = std::max(std::abs(inv[0]) + std::abs(inv[2]), std::abs(inv[1]) + std::abs(inv[3]));
        ++compared;
        if (std::abs(P[0]) < 1e-4L * (std::abs(inv[0]) + std::abs(inv[2]))) ++on_zero_line;
        EXPECT_TRUE(std::isfinite(std::hypot(rx, ry))) << "case " << int(&c - cases) << " pixel " << px << ", " << py;
        for (int k = 0; k < 4; ++k) {
          const long double err = std::abs(inv[k] - q.d[size_t(k)]) / ext;
          EXPECT_TRUE(std::isfinite(err)) << "case " << int(&c - cases) << " pixel " << px << ", " << py << " d" << k;
          if (err > worst_d) {
            worst_d = err;
            std::snprintf(where, sizeof where, "case %d pixel (%u, %u) d%d: shader %.9g, exact %.9Lg (extent %.3Lg)", int(&c - cases), px, py, k,
                          double(q.d[size_t(k)]), inv[k], ext);
          }
        }
      }
    // Every case is in front of the camera over most of the frame: a map that marks the pixels behind it
    // (or none visible) compares nothing and fails here.
    EXPECT_GE(compared, 300u) << "case " << int(&c - cases);
    if (&c == &cases[5]) EXPECT_GE(on_zero_line, 20u) << "pixel centres within 1e-4 pixels of the x row's zero line";
    std::printf("[ card map ] case %d: %zu pixels compared, %zu on the x row's zero line\n", int(&c - cases), compared, on_zero_line);
  }
  std::printf("[ card map ] largest point error %.3Lg pixels, largest derivative error %.3Lg of a pixel's extent (%s)\n", worst_point, worst_d,
              where);
  EXPECT_TRUE(worst_point <= 1e-9L);  // written so that a NaN fails
  EXPECT_TRUE(worst_d <= 1e-6L);
  // Edge-on: the plane holds the eye (its y axis along the view's z, through (0, 0, -4)).
  const M edge_plane = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, -4, 1};
  const std::array<float, 16> edge = floats(mul(perspective(0.8, 16.0 / 9, 0.1, 100), edge_plane));
  const float id[6] = {1, 0, 0, 1, 0, 0};
  const t1::CardGlyphMap z = t1::card_glyph_map(edge.data(), id, 640, 360);
  for (const auto& row : z)
    for (int k = 0; k < 10; ++k) EXPECT_EQ(row[size_t(k)], 0.0f);
}

// K6.h: the card data of a path (slug.h): every curve monotone in y, the outline's area kept by the cut
// at each extremum (the signed area of a quadratic, the integral of x y' over t, by Simpson's rule, exact
// for its cubic integrand), and every curve that is not a horizontal line listed in each band whose
// heights it meets. A circle of four cubics and an S of quadratics whose y turns inside each.
TEST(Tier1CardData, EveryCurveIsMonotoneInYAndTheAreaAndBandsHold) {
  std::vector<std::uint8_t> verbs;
  std::vector<double> pts;
  const double k = 0.5522847498;
  auto pt = [&](double x, double y) { pts.push_back(x), pts.push_back(y); };
  verbs = {0, 3, 3, 3, 3, 4};
  pt(1, 0);
  pt(1, k), pt(k, 1), pt(0, 1);
  pt(-k, 1), pt(-1, k), pt(-1, 0);
  pt(-1, -k), pt(-k, -1), pt(0, -1);
  pt(k, -1), pt(1, -k), pt(1, 0);
  // The S: quadratics whose control points overshoot in y.
  verbs.insert(verbs.end(), {0, 2, 2, 1, 2, 2, 4});
  pt(3, 0);
  pt(4, -0.7), pt(5, 0.3);
  pt(6, 1.6), pt(5, 2.2);
  pt(4.6, 2.4);
  pt(5.4, 1.0), pt(4.2, 0.6);
  pt(3.1, 0.2), pt(3, 0);
  auto area = [](double x1, double y1, double x2, double y2, double x3, double y3) {
    auto f = [&](double t) {
      const double u = 1 - t;
      const double x = u * u * x1 + 2 * u * t * x2 + t * t * x3, dy = 2 * u * (y2 - y1) + 2 * t * (y3 - y2);
      return x * dy;
    };
    return (f(0) + 4 * f(0.5) + f(1)) / 6;
  };
  // The area before the cut: the same outline, its cubics cut as build_slug cuts them, is not at hand,
  // so the reference is the outline's own: the circle's four cubics and the S's quadratics and line,
  // by the cubic's x y' (degree 5) on 64 Simpson panels.
  double want = 0;
  {
    size_t at = 0;
    double cx = 0, cy = 0;
    for (std::uint8_t v : verbs) {
      if (v == 0) cx = pts[at], cy = pts[at + 1], at += 2;
      else if (v == 1) want += area(cx, cy, (cx + pts[at]) / 2, (cy + pts[at + 1]) / 2, pts[at], pts[at + 1]), cx = pts[at], cy = pts[at + 1], at += 2;
      else if (v == 2) want += area(cx, cy, pts[at], pts[at + 1], pts[at + 2], pts[at + 3]), cx = pts[at + 2], cy = pts[at + 3], at += 4;
      else if (v == 3) {
        const double p[4][2] = {{cx, cy}, {pts[at], pts[at + 1]}, {pts[at + 2], pts[at + 3]}, {pts[at + 4], pts[at + 5]}};
        auto g = [&](double t) {
          const double u = 1 - t;
          const double x = u * u * u * p[0][0] + 3 * u * u * t * p[1][0] + 3 * u * t * t * p[2][0] + t * t * t * p[3][0];
          const double dy = 3 * u * u * (p[1][1] - p[0][1]) + 6 * u * t * (p[2][1] - p[1][1]) + 3 * t * t * (p[3][1] - p[2][1]);
          return x * dy;
        };
        double s = 0;
        const int n = 64;
        for (int i = 0; i < n; ++i) s += (g(double(i) / n) + 4 * g((i + 0.5) / n) + g(double(i + 1) / n)) / 6 / n;
        want += s;
        cx = p[3][0], cy = p[3][1], at += 6;
      }
    }
  }
  const t1::SlugShape s = t1::build_slug(verbs, pts, 1e-6);
  ASSERT_FALSE(s.empty());
  double got = 0;
  for (uint32_t i = 0; i < s.curve_count(); ++i) {
    const float* c = &s.curves[size_t(i) * 8];
    EXPECT_TRUE((c[1] <= c[3] && c[3] <= c[5]) || (c[1] >= c[3] && c[3] >= c[5])) << "curve " << i << ": y " << c[1] << ", " << c[3] << ", " << c[5];
    got += area(c[0], c[1], c[2], c[3], c[4], c[5]);
  }
  EXPECT_NEAR(got, want, 1e-5) << "the outline's signed area";
  // Bands: band j spans [y0 + j h, y0 + (j + 1) h]; index = y scale + offset agrees with it.
  ASSERT_GE(s.bands, 1u);
  for (uint32_t j = 0; j < s.bands; ++j) {
    const double lo = s.band[2] + double(j) * s.band[3], hi = lo + s.band[3];
    EXPECT_EQ(int(std::floor((lo + hi) / 2 * s.band[0] + s.band[1])), int(j));
    const uint32_t count = s.words[size_t(j) * 2], offset = s.words[size_t(j) * 2 + 1];
    std::vector<uint32_t> list(s.words.begin() + offset, s.words.begin() + offset + count);
    for (uint32_t i = 0; i < s.curve_count(); ++i) {
      const float* c = &s.curves[size_t(i) * 8];
      const double y0 = std::min(c[1], c[5]), y1 = std::max(c[1], c[5]);
      if (c[1] == c[3] && c[3] == c[5]) continue;
      if (y1 > lo && y0 < hi) EXPECT_NE(std::find(list.begin(), list.end(), i), list.end()) << "curve " << i << " in band " << j;
    }
    for (size_t q = 1; q < list.size(); ++q) {
      const float* a = &s.curves[size_t(list[q - 1]) * 8];
      const float* b = &s.curves[size_t(list[q]) * 8];
      EXPECT_GE(std::max({a[0], a[2], a[4]}), std::max({b[0], b[2], b[4]})) << "band " << j << " by descending largest x";
    }
  }
}

// K6.h: the snap (tier1_card.slang's kCardCoverageSnap, 2^-14) is wider than what cardCoverage's
// rounding can leave where the exact coverage is 0 or 1. There every curve near the pixel lies left of its
// footprint P (adding nothing) or right of it, adding P's area below its end heights, f(y3) - f(y1), each
// end by one vector expression (footArea), so a height shared by two joined curves, or a band's edge,
// gives the same bits at both; the shader adds the ends to a compensated sum (cardTwoSum). In exact
// arithmetic they cancel to 0, or to the full area. The compensated sum's error (Ogita, Rump and Oishi's
// Sum2: at most u |sum| + gamma(m - 1)^2 sum |p_i| for m terms, u = 2^-24, here each |p_i| <= the area)
// is at most about m^3 u^2 of the area, below a quarter of the snap for m <= 1600 terms, 800 curves a
// strip. Here, in float32 as the shader computes: random closed contours right of P (heights in and
// beyond the strip, clamped to it) of up to 800 curves, on footprints from square to 1:3000 thin, sum
// to under a quarter of the snap; with a contour around P added, to within a quarter of it of P's area
// in the strip. The
// plain sum of the curves' differences is printed beside it.
namespace {
float foot_area(float y, float m, float wmax, float k, float total) {  // tier1_card.slang's footArea, one lane
  const float s = std::clamp(y + 0.5f, 0.0f, 1.0f), h = std::min(s, 1.0f - s), r = 0.5f - m;
  const float base = h <= r ? k * h * h : wmax * (r * 0.5f + (h - r));
  return s <= 0.5f ? base : total - base;
}
void two_sum(float& s, float& e, float t) {  // tier1_depth.slang's cardTwoSum
  const volatile float n = s + t;
  const volatile float bv = n - s;
  const float err = (s - (n - bv)) + (t - bv);
  s = n;
  e = e + err;
}
}  // namespace

TEST(Tier1CardCoverage, ARightOfThePixelSumsToZeroOrTheFullAreaWithinAQuarterOfTheSnap) {
  constexpr float kSnap = 1.0f / 16384.0f;
  std::mt19937_64 rng(20261210);
  std::uniform_real_distribution<float> U(0.0f, 1.0f);
  double worst_zero = 0, worst_full = 0, worst_plain = 0;
  for (const int n : {8, 64, 256, 800}) {
    for (int trial = 0; trial < 400; ++trial) {
      // A footprint: a, b its sides normalized as cardCoverage normalizes them (extent 1 on both axes).
      const float aspect = trial % 4 == 0 ? 3000.0f : trial % 4 == 1 ? 300.0f : 1.0f + 3 * U(rng);
      const float ay = (U(rng) - 0.5f) / aspect, by = 1.0f - std::abs(ay);
      const float ax = 1.0f - std::abs(U(rng) - 0.5f) / aspect, bx = (U(rng) - 0.5f) / aspect;
      const float det = ax * by - ay * bx, adet = std::abs(det);
      const float m = std::abs(std::abs(ay) - std::abs(by)) * 0.5f, wmax = adet / (0.5f + m), r = 0.5f - m;
      const float kk = r > 0 ? wmax / (2 * r) : 0;
      // A strip [lo, hi] (a band's part of P, or all of it) and closed contours of n curves in all.
      const float lo = trial % 3 == 0 ? -0.5f : -0.5f + 0.5f * U(rng), hi = trial % 3 == 0 ? 0.5f : lo + (0.5f - lo) * U(rng);
      std::vector<float> f;  // the ends' areas, in the order the curves are walked: f(y3), f(y1) a curve
      int left = n;
      while (left > 0) {
        const int len = std::min(left, 2 + int(U(rng) * 40));
        std::vector<float> ys(static_cast<size_t>(len), 0.0f);
        for (float& y : ys) y = (U(rng) - 0.5f) * 3.0f;
        for (int i = 0; i < len; ++i) {
          const float y1 = ys[size_t(i)], y3 = ys[size_t((i + 1) % len)];
          f.push_back(foot_area(std::clamp(y3, lo, hi), m, wmax, kk, adet));
          f.push_back(foot_area(std::clamp(y1, lo, hi), m, wmax, kk, adet));
        }
        left -= len;
      }
      // The walk visits curves in a band's order (by their largest x), not along the contour.
      std::vector<size_t> order(f.size() / 2);
      for (size_t i = 0; i < order.size(); ++i) order[i] = i;
      std::shuffle(order.begin(), order.end(), rng);
      float s = 0, e = 0, plain = 0;
      for (size_t i : order) {
        two_sum(s, e, f[2 * i]);
        two_sum(s, e, -f[2 * i + 1]);
        plain += f[2 * i] - f[2 * i + 1];
      }
      worst_zero = std::max(worst_zero, double(std::abs(s + e)) / adet);
      worst_plain = std::max(worst_plain, double(std::abs(plain)) / adet);
      // A contour around P: one curve right of P from below the strip to above it, one left of it back.
      const float up = foot_area(hi, m, wmax, kk, adet) - foot_area(lo, m, wmax, kk, adet);
      const float fu = foot_area(std::clamp(2.0f, lo, hi), m, wmax, kk, adet), fd = foot_area(std::clamp(-2.0f, lo, hi), m, wmax, kk, adet);
      float s2 = 0, e2 = 0;
      for (size_t k = 0; k < order.size(); ++k) {
        if (k == order.size() / 2) two_sum(s2, e2, fu), two_sum(s2, e2, -fd);
        two_sum(s2, e2, f[2 * order[k]]);
        two_sum(s2, e2, -f[2 * order[k] + 1]);
      }
      worst_full = std::max(worst_full, std::abs(double(s2 + e2) - double(up)) / adet);
    }
  }
  std::printf("[ card coverage ] right of P, up to 800 curves: |compensated sum| %.3g of the area where it is 0, %.3g off where it "
              "is full; the plain sum of differences %.3g (snap %.3g)\n",
              worst_zero, worst_full, worst_plain, double(kSnap));
  EXPECT_LE(worst_zero, kSnap / 4);
  EXPECT_LE(worst_full, kSnap / 4);
}
