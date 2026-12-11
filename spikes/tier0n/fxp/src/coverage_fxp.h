// Coverage primitives of the strip builder (strips.cpp): sample comparisons, bit-sliced winding
// counters, exact analytic area, and the test that says when analytic area is exact for a draw.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/pattern.h"

namespace tier0n::fxp::detail {
namespace curve = palladion::curve;
using palladion::render::tier0::kSamples;

struct Samples {
  int n = 0;
  float sx[kSamples], sy[kSamples];  // sorted by y
  // First sample index k with sy[k] >= v, for v in [0, 1].
  int first_at_or_above(float v) const {
    if (n == kSamples) {  // sample k lies in row k: k is floor(v n) or the next
      int k = std::min(n, std::max(0, int(v * float(n))));
      if (k < n && sy[k] < v) ++k;
      return k;
    }
    int k = 0;
    while (k < n && sy[k] < v) ++k;
    return k;
  }
};

// bits |= (t[k] < j) << k for the 64 samples (NEON, AVX2 or scalar: the same bits).
uint64_t lt_bits(const float* t, float j);

// FXP: bits |= (a[k] > t) << k for the 64 samples (the exact side test on the grid).
inline uint64_t gt_bits(const int64_t* a, int64_t t) {
  uint64_t b = 0;
  for (int k = 0; k < 64; ++k) b |= uint64_t(a[k] > t) << k;
  return b;
}

// Bits k0..k1-1 of a 64-bit mask.
inline uint64_t range_mask(int k0, int k1) {
  if (k0 >= k1) return 0;
  uint64_t hi = k1 >= 64 ? ~0ull : (1ull << k1) - 1;
  return hi & ~((1ull << k0) - 1);
}

// Bit-sliced signed winding counters, one bit per sample: P planes, two's complement mod 2^P.
// A winding of magnitude below 2^(P-1) is exact; the builder picks P = 4 when an item has fewer
// than 16 edges in a pixel row, which bounds the winding there by 15, and P = 32 otherwise.
template <int P>
struct Winding {
  uint64_t p[P] = {};
  void add(uint64_t m, int dir) {
    if (!m) return;
    if (dir > 0)
      for (int k = 0; k < P && m; ++k) { uint64_t t = p[k] & m; p[k] ^= m; m = t; }
    else
      for (int k = 0; k < P && m; ++k) { uint64_t t = ~p[k] & m; p[k] ^= m; m = t; }
  }
  uint64_t cover(int rule) const {  // rule 1: even-odd
    if (rule) return p[0];
    uint64_t c = 0;
    for (int k = 0; k < P; ++k) c |= p[k];
    return c;
  }
};

// Exact area of pixel column [j, j+1] to the right of a line piece from x = xa to x = xb over
// unit height: the integral of clamp(j + 1 - x, 0, 1).
inline float area_right(float xa, float xb, float j) {
  auto F = [](float u) { return u <= 0 ? 0.f : (u >= 1 ? u - 0.5f : 0.5f * u * u); };
  float u0 = j + 1 - xa, u1 = j + 1 - xb, du = u1 - u0;
  if (std::fabs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0 ? 0.f : (u >= 1 ? 1.f : u);
  }
  return (F(u1) - F(u0)) / du;
}

// Analytic coverage applies the fill rule to the integral of the winding number over a pixel,
// which equals the integral of the rule only where the winding takes two adjacent values there.
// For one draw and the pixel [px, px+1] x [py, py+1], `seg` lists (unsorted, n <= kMaxShortcut)
// the draw's segments that reach it; every other segment of the draw misses the open pixel.
// True when they are one run of consecutive segments of one contour, every vertex inside the
// run lies in the closed pixel, adjacent segments do not fold back onto each other, and no two
// others touch: then the run meets the pixel in one simple arc (or is a simple closed contour
// inside it), and the winding on either side of it differs by one. False otherwise; the
// builder then takes masks for the tile. `contours` holds each contour's first segment.
inline constexpr int kMaxShortcut = 8;
bool single_arc(const std::vector<curve::Segment>& segs, const std::vector<uint32_t>& contours, uint32_t* seg, int n,
                float px, float py);

}  // namespace tier0n::fxp::detail
