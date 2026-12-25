#include "cpu_lanes.h"
#include "palladion/render/coverage2d/record.h"
#include "palladion/render/tier0/pattern.h"

#include <cstring>

#if defined(__x86_64__)
#include <immintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace palladion::render::coverage2d::cpu {
namespace {

struct Samples {
  alignas(64) int32_t x[kLanes], y[kLanes];
  Samples() {
    const auto& p = tier0::standard_pattern();
    for (int i = 0; i < kLanes; ++i) {
      x[i] = int32_t(p.x[i] * kGrid);
      y[i] = int32_t(p.y[i] * kGrid);
    }
  }
};
const Samples& pattern() {
  static const Samples s;
  return s;
}

inline bool cover(int32_t w, int rule) { return rule ? (w & 1) != 0 : w != 0; }

void add_range_plain(int32_t* acc, int ka, int kb, int32_t v) {
  for (int k = ka; k <= kb; ++k) acc[k] += v;
}
uint64_t mask_plain(const int32_t* acc, const LaneEdge* e, int n, int rule) {
  const auto& samples = pattern();
  alignas(64) int32_t w[kLanes];
  std::memcpy(w, acc, sizeof w);
  for (int i = 0; i < n; ++i) {
    const LaneEdge& x = e[i];
    if (x.all) {
      for (int k = x.ka; k <= x.kb; ++k) w[k] += x.dir;
    } else {
      for (int k = x.ka; k <= x.kb; ++k)
        if (samples.x[k] * x.dy - samples.y[k] * x.dx > x.nF) w[k] += x.dir;
    }
  }
  uint64_t M = 0;
  for (int k = 0; k < kLanes; ++k) M |= uint64_t(cover(w[k], rule)) << k;
  return M;
}

void sides_plain(int32_t dy, int32_t dx, const int32_t* nF, int n, int ka, int kb, uint64_t* out) {
  const auto& samples = pattern();
  for (int j = 0; j < n; ++j) {
    out[j] = 0;
    for (int k = ka; k <= kb; ++k) out[j] |= uint64_t(samples.x[k] * dy - samples.y[k] * dx > nF[j]) << k;
  }
}

#if defined(__x86_64__)
__attribute__((target("avx2"))) void sides_avx2(int32_t dy, int32_t dx, const int32_t* nF, int n, int ka, int kb, uint64_t* out) {
  const auto& samples = pattern();
  const __m256i vy = _mm256_set1_epi32(dy), vx = _mm256_set1_epi32(dx);
  for (int j = 0; j < n; ++j) out[j] = 0;
  for (int i = ka >> 3; i <= (kb >> 3); ++i) {
    const __m256i G = _mm256_sub_epi32(
        _mm256_mullo_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(samples.x + 8 * i)), vy),
        _mm256_mullo_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(samples.y + 8 * i)), vx));
    for (int j = 0; j < n; ++j)
      out[j] |= uint64_t(uint32_t(_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpgt_epi32(G, _mm256_set1_epi32(nF[j])))))) << (8 * i);
  }
}
__attribute__((target("avx2"))) inline __m256i lane_idx(int i) {
  return _mm256_setr_epi32(8 * i, 8 * i + 1, 8 * i + 2, 8 * i + 3, 8 * i + 4, 8 * i + 5, 8 * i + 6, 8 * i + 7);
}
__attribute__((target("avx2"))) void add_range_avx2(int32_t* acc, int ka, int kb, int32_t v) {
  const __m256i lo = _mm256_set1_epi32(ka - 1), hi = _mm256_set1_epi32(kb + 1), vv = _mm256_set1_epi32(v);
  for (int i = ka >> 3; i <= (kb >> 3); ++i) {
    const __m256i idx = lane_idx(i);
    const __m256i m = _mm256_and_si256(_mm256_cmpgt_epi32(idx, lo), _mm256_cmpgt_epi32(hi, idx));
    __m256i* p = reinterpret_cast<__m256i*>(acc + 8 * i);
    _mm256_store_si256(p, _mm256_add_epi32(_mm256_load_si256(p), _mm256_and_si256(m, vv)));
  }
}
__attribute__((target("avx2"))) uint64_t mask_avx2(const int32_t* acc, const LaneEdge* e, int n, int rule) {
  const auto& samples = pattern();
  __m256i w[kLanes / 8];
  for (int i = 0; i < kLanes / 8; ++i) w[i] = _mm256_load_si256(reinterpret_cast<const __m256i*>(acc + 8 * i));
  for (int j = 0; j < n; ++j) {
    const LaneEdge& x = e[j];
    const __m256i lo = _mm256_set1_epi32(x.ka - 1), hi = _mm256_set1_epi32(x.kb + 1), dir = _mm256_set1_epi32(x.dir);
    const int i0 = x.ka >> 3, i1 = x.kb >> 3;
    if (x.all) {
      for (int i = i0; i <= i1; ++i) {
        const __m256i idx = lane_idx(i);
        const __m256i m = _mm256_and_si256(_mm256_cmpgt_epi32(idx, lo), _mm256_cmpgt_epi32(hi, idx));
        w[i] = _mm256_add_epi32(w[i], _mm256_and_si256(m, dir));
      }
    } else {
      const __m256i dy = _mm256_set1_epi32(x.dy), dx = _mm256_set1_epi32(x.dx), nF = _mm256_set1_epi32(x.nF);
      for (int i = i0; i <= i1; ++i) {
        const __m256i idx = lane_idx(i);
        const __m256i G = _mm256_sub_epi32(
            _mm256_mullo_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(samples.x + 8 * i)), dy),
            _mm256_mullo_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(samples.y + 8 * i)), dx));
        const __m256i m = _mm256_and_si256(_mm256_cmpgt_epi32(G, nF),
                                           _mm256_and_si256(_mm256_cmpgt_epi32(idx, lo), _mm256_cmpgt_epi32(hi, idx)));
        w[i] = _mm256_add_epi32(w[i], _mm256_and_si256(m, dir));
      }
    }
  }
  uint64_t M = 0;
  const __m256i zero = _mm256_setzero_si256(), one = _mm256_set1_epi32(1);
  for (int i = 0; i < kLanes / 8; ++i) {
    const __m256i t = rule ? _mm256_and_si256(w[i], one) : w[i];
    const unsigned z = unsigned(_mm256_movemask_ps(_mm256_castsi256_ps(_mm256_cmpeq_epi32(t, zero))));
    M |= uint64_t(~z & 0xffu) << (8 * i);
  }
  return M;
}
#endif


#if defined(__aarch64__)
inline int32x4_t lane4(int i) {
  const int32_t b = 4 * i;
  const int32x4_t base = {0, 1, 2, 3};
  return vaddq_s32(base, vdupq_n_s32(b));
}
void add_range_neon(int32_t* acc, int ka, int kb, int32_t v) {
  const int32x4_t lo = vdupq_n_s32(ka), hi = vdupq_n_s32(kb), vv = vdupq_n_s32(v);
  for (int i = ka >> 2; i <= (kb >> 2); ++i) {
    const int32x4_t idx = lane4(i);
    const uint32x4_t m = vandq_u32(vcgeq_s32(idx, lo), vcleq_s32(idx, hi));
    int32_t* p = acc + 4 * i;
    vst1q_s32(p, vaddq_s32(vld1q_s32(p), vandq_s32(vreinterpretq_s32_u32(m), vv)));
  }
}
// The same integers with fewer instructions: an edge's lane range masks only its first and last vectors (those
// between lie wholly inside it); G_k by one multiply and one multiply-subtract (exact: |G_k| < 2^31); the 64-bit mask
// by narrowing the 16 lane tests to 64 bytes and three pairwise adds of their bit weights, in place of a horizontal
// add per vector.
uint64_t mask_neon(const int32_t* acc, const LaneEdge* e, int n, int rule) {
  const auto& samples = pattern();
  int32x4_t w[kLanes / 4];
  for (int i = 0; i < kLanes / 4; ++i) w[i] = vld1q_s32(acc + 4 * i);
  for (int j = 0; j < n; ++j) {
    const LaneEdge& x = e[j];  // 0 <= ka <= kb <= 63 (the caller drops empty ranges)
    const int i0 = x.ka >> 2, i1 = x.kb >> 2;
    const int32x4_t dir = vdupq_n_s32(x.dir);
    uint32x4_t mlo = vcgeq_s32(lane4(i0), vdupq_n_s32(x.ka));
    const uint32x4_t mhi = vcleq_s32(lane4(i1), vdupq_n_s32(x.kb));
    if (i0 == i1) mlo = vandq_u32(mlo, mhi);
    if (x.all) {
      w[i0] = vaddq_s32(w[i0], vandq_s32(vreinterpretq_s32_u32(mlo), dir));
      if (i1 > i0) {
        for (int i = i0 + 1; i < i1; ++i) w[i] = vaddq_s32(w[i], dir);
        w[i1] = vaddq_s32(w[i1], vandq_s32(vreinterpretq_s32_u32(mhi), dir));
      }
    } else {
      const int32x4_t dy = vdupq_n_s32(x.dy), dx = vdupq_n_s32(x.dx), nF = vdupq_n_s32(x.nF);
      for (int i = i0; i <= i1; ++i) {
        const int32x4_t G = vmlsq_s32(vmulq_s32(vld1q_s32(samples.x + 4 * i), dy), vld1q_s32(samples.y + 4 * i), dx);
        uint32x4_t m = vcgtq_s32(G, nF);
        if (i == i0) m = vandq_u32(m, mlo);
        else if (i == i1) m = vandq_u32(m, mhi);
        w[i] = vaddq_s32(w[i], vandq_s32(vreinterpretq_s32_u32(m), dir));
      }
    }
  }
  const int32x4_t one = vdupq_n_s32(1);
  constexpr int kG = kLanes / 16;
  uint8x16_t b[kG];
  for (int q = 0; q < kG; ++q) {
    uint32x4_t nz[4];
    for (int k = 0; k < 4; ++k) nz[k] = rule ? vtstq_s32(w[4 * q + k], one) : vtstq_s32(w[4 * q + k], w[4 * q + k]);
    const uint16x8_t h0 = vmovn_high_u32(vmovn_u32(nz[0]), nz[1]), h1 = vmovn_high_u32(vmovn_u32(nz[2]), nz[3]);
    b[q] = vmovn_high_u16(vmovn_u16(h0), h1);  // lanes 16q .. 16q + 15, 0xff where covered
  }
  const uint8x16_t bitw = {1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128};
  for (int q = 0; q < kG; ++q) b[q] = vandq_u8(b[q], bitw);

  uint8x16_t s = vpaddq_u8(vpaddq_u8(b[0], b[1]), vpaddq_u8(b[2], b[3]));  // byte 4q + r: lanes 16q + 4r .. + 3
  s = vpaddq_u8(s, s);                                                        // byte j: lanes 8j .. 8j + 7
  return vgetq_lane_u64(vreinterpretq_u64_u8(s), 0);
}
void sides_neon(int32_t dy, int32_t dx, const int32_t* nF, int n, int ka, int kb, uint64_t* out) {
  const auto& samples = pattern();
  const int32x4_t vy = vdupq_n_s32(dy), vx = vdupq_n_s32(dx);
  const int q0 = ka >> 4, q1 = kb >> 4;  // sixteen lanes at once
  int32x4_t G[kLanes / 4];
  for (int i = 4 * q0; i < 4 * q1 + 4; ++i) G[i] = vmlsq_s32(vmulq_s32(vld1q_s32(samples.x + 4 * i), vy), vld1q_s32(samples.y + 4 * i), vx);
  const uint8x16_t bitw = {1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128};
  uint8x16_t b[kLanes / 16] = {vdupq_n_u8(0), vdupq_n_u8(0), vdupq_n_u8(0), vdupq_n_u8(0)};
  for (int j = 0; j < n; ++j) {
    const int32x4_t nf = vdupq_n_s32(nF[j]);
    for (int q = q0; q <= q1; ++q) {
      const uint16x8_t h0 = vuzp1q_u16(vreinterpretq_u16_u32(vcgtq_s32(G[4 * q], nf)), vreinterpretq_u16_u32(vcgtq_s32(G[4 * q + 1], nf)));
      const uint16x8_t h1 = vuzp1q_u16(vreinterpretq_u16_u32(vcgtq_s32(G[4 * q + 2], nf)), vreinterpretq_u16_u32(vcgtq_s32(G[4 * q + 3], nf)));
      b[q] = vandq_u8(vuzp1q_u8(vreinterpretq_u8_u16(h0), vreinterpretq_u8_u16(h1)), bitw);
    }
    uint8x16_t s = vpaddq_u8(vpaddq_u8(b[0], b[1]), vpaddq_u8(b[2], b[3]));
    s = vpaddq_u8(s, s);
    out[j] = vgetq_lane_u64(vreinterpretq_u64_u8(s), 0);
  }
}
#endif
}  // namespace

const Lanes& lanes() {
  static const Lanes plain{add_range_plain, mask_plain, sides_plain};
#if defined(__x86_64__)
  static const Lanes avx2{add_range_avx2, mask_avx2, sides_avx2};
  if (__builtin_cpu_supports("avx2")) return avx2;
#elif defined(__aarch64__)
  static const Lanes neon{add_range_neon, mask_neon, sides_neon};
  return neon;
#endif
  return plain;
}

}  // namespace palladion::render::coverage2d::cpu
