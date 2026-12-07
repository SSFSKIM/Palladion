// The fixed point of a complex tile's fragments (resolve.h): colour channels in units of 2^-24,
// integer arithmetic in uint32 only, so the GPU kernel (tier0_resolve_common.slang, the same functions)
// takes the same fragment decisions and computes the same fragment colours bit for bit, and fine
// enough that a stack of translucent draws keeps its alpha (1024 draws at 2^-16 lose under 1e-4).
#pragma once
#include <cmath>
#include <cstdint>

namespace palladion::render::tier0 {

inline constexpr uint32_t kFixedBits = 24, kFixedOne = 1u << kFixedBits;

// v in [0, 1] to fixed point, rounded to nearest (halves up); computed once per paint, on the CPU.
inline uint32_t to_fixed(float v) { return uint32_t(std::floor(double(v) * double(kFixedOne) + 0.5)); }

// a * b / kFixedOne rounded half up, for a, b <= kFixedOne, from 12-bit halves: no partial
// exceeds 2^26, so no 64-bit integer is needed.
inline uint32_t mul_fixed(uint32_t a, uint32_t b) {
  const uint32_t ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
  const uint32_t low = al * bl + (1u << 23), mid = ah * bl + al * bh;
  return ah * bh + ((mid + (low >> 12)) >> 12);
}

// Premultiplied source-over: c + (1 - c.a) * dst. Valid premultiplied input stays within
// [0, kFixedOne] in every channel.
inline void blend_fixed(uint32_t* out, const uint32_t* dst, const uint32_t* c) {
  const uint32_t k = kFixedOne - c[3];
  for (int i = 0; i < 4; ++i) out[i] = c[i] + mul_fixed(k, dst[i]);
}

// The sample-weighted mean (a * na + b * nb) / (na + nb), rounded half up; na + nb <= 64.
inline void mean_fixed(uint32_t* a, uint32_t na, const uint32_t* b, uint32_t nb) {
  const uint32_t n = na + nb;
  for (int i = 0; i < 4; ++i) a[i] = (a[i] * na + b[i] * nb + n / 2) / n;
}

// The merge's distance: squared differences at 2^-14, at most 2^30.
inline uint32_t distance_fixed(const uint32_t* a, const uint32_t* b) {
  uint32_t d = 0;
  for (int i = 0; i < 4; ++i) {
    uint32_t e = ((a[i] > b[i] ? a[i] - b[i] : b[i] - a[i])) >> 10;
    d += e * e;
  }
  return d;
}

}  // namespace palladion::render::tier0
