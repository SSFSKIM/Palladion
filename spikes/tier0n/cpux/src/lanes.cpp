#include "lanes.h"

#include <cstring>

#if defined(__x86_64__)
#include <immintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace tier0n::CPUX_NS {
namespace {

alignas(64) int32_t g_sx[64], g_sy[64];

inline bool cover(int32_t w, int rule) { return rule ? (w & 1) != 0 : w != 0; }

void add_range_plain(int32_t* acc, int ka, int kb, int32_t v) {
  for (int k = ka; k <= kb; ++k) acc[k] += v;
}
uint64_t mask_plain(const int32_t* acc, const LaneEdge* e, int n, int rule) {
  alignas(64) int32_t w[64];
  std::memcpy(w, acc, sizeof w);
  for (int i = 0; i < n; ++i) {
    const LaneEdge& x = e[i];
    if (x.all) {
      for (int k = x.ka; k <= x.kb; ++k) w[k] += x.dir;
    } else {
      for (int k = x.ka; k <= x.kb; ++k)
        if (g_sx[k] * x.dy - g_sy[k] * x.dx > x.nF) w[k] += x.dir;
    }
  }
  uint64_t M = 0;
  for (int k = 0; k < 64; ++k) M |= uint64_t(cover(w[k], rule)) << k;
  return M;
}

#if defined(__x86_64__)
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
  __m256i w[8];
  for (int i = 0; i < 8; ++i) w[i] = _mm256_load_si256(reinterpret_cast<const __m256i*>(acc + 8 * i));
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
            _mm256_mullo_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(g_sx + 8 * i)), dy),
            _mm256_mullo_epi32(_mm256_load_si256(reinterpret_cast<const __m256i*>(g_sy + 8 * i)), dx));
        const __m256i m = _mm256_and_si256(_mm256_cmpgt_epi32(G, nF),
                                           _mm256_and_si256(_mm256_cmpgt_epi32(idx, lo), _mm256_cmpgt_epi32(hi, idx)));
        w[i] = _mm256_add_epi32(w[i], _mm256_and_si256(m, dir));
      }
    }
  }
  uint64_t M = 0;
  const __m256i zero = _mm256_setzero_si256(), one = _mm256_set1_epi32(1);
  for (int i = 0; i < 8; ++i) {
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
uint64_t mask_neon(const int32_t* acc, const LaneEdge* e, int n, int rule) {
  int32x4_t w[16];
  for (int i = 0; i < 16; ++i) w[i] = vld1q_s32(acc + 4 * i);
  for (int j = 0; j < n; ++j) {
    const LaneEdge& x = e[j];
    const int32x4_t lo = vdupq_n_s32(x.ka), hi = vdupq_n_s32(x.kb), dir = vdupq_n_s32(x.dir);
    const int i0 = x.ka >> 2, i1 = x.kb >> 2;
    if (x.all) {
      for (int i = i0; i <= i1; ++i) {
        const int32x4_t idx = lane4(i);
        const uint32x4_t m = vandq_u32(vcgeq_s32(idx, lo), vcleq_s32(idx, hi));
        w[i] = vaddq_s32(w[i], vandq_s32(vreinterpretq_s32_u32(m), dir));
      }
    } else {
      const int32x4_t dy = vdupq_n_s32(x.dy), dx = vdupq_n_s32(x.dx), nF = vdupq_n_s32(x.nF);
      for (int i = i0; i <= i1; ++i) {
        const int32x4_t idx = lane4(i);
        const int32x4_t G = vsubq_s32(vmulq_s32(vld1q_s32(g_sx + 4 * i), dy), vmulq_s32(vld1q_s32(g_sy + 4 * i), dx));
        const uint32x4_t m = vandq_u32(vcgtq_s32(G, nF), vandq_u32(vcgeq_s32(idx, lo), vcleq_s32(idx, hi)));
        w[i] = vaddq_s32(w[i], vandq_s32(vreinterpretq_s32_u32(m), dir));
      }
    }
  }
  uint64_t M = 0;
  const int32x4_t one = vdupq_n_s32(1);
  const uint32x4_t bitv = {1, 2, 4, 8};
  for (int i = 0; i < 16; ++i) {
    const int32x4_t t = rule ? vandq_s32(w[i], one) : w[i];
    const uint32x4_t nz = vtstq_s32(t, t);
    M |= uint64_t(vaddvq_u32(vandq_u32(nz, bitv))) << (4 * i);
  }
  return M;
}
#endif
}  // namespace

const Lanes& lanes(const int32_t* sx, const int32_t* sy) {
  std::memcpy(g_sx, sx, sizeof g_sx);
  std::memcpy(g_sy, sy, sizeof g_sy);
  static const Lanes plain{add_range_plain, mask_plain};
#if defined(__x86_64__)
  static const Lanes avx2{add_range_avx2, mask_avx2};
  if (__builtin_cpu_supports("avx2")) return avx2;
#elif defined(__aarch64__)
  static const Lanes neon{add_range_neon, mask_neon};
  return neon;
#endif
  return plain;
}

}  // namespace tier0n::CPUX_NS
