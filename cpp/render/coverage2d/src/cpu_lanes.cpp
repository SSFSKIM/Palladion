#include "cpu_lanes.h"
#include "palladion/render/coverage2d/record.h"
#include "palladion/render/tier0/pattern.h"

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
#endif

#if defined(__aarch64__)
// Sixteen lanes at once: their tests narrowed to bytes, and three pairwise adds of the bytes' bit weights in place of a
// horizontal add for each vector.
void sides_neon(int32_t dy, int32_t dx, const int32_t* nF, int n, int ka, int kb, uint64_t* out) {
  const auto& samples = pattern();
  const int32x4_t vy = vdupq_n_s32(dy), vx = vdupq_n_s32(dx);
  const int q0 = ka >> 4, q1 = kb >> 4;
  int32x4_t G[kLanes / 4];
  for (int i = 4 * q0; i < 4 * q1 + 4; ++i)
    G[i] = vmlsq_s32(vmulq_s32(vld1q_s32(samples.x + 4 * i), vy), vld1q_s32(samples.y + 4 * i), vx);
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

const Lanes& lanes(bool plain) {
  static const Lanes loops{sides_plain};
  if (plain) return loops;
#if defined(__x86_64__)
  static const Lanes avx2{sides_avx2};
  if (__builtin_cpu_supports("avx2")) return avx2;
#elif defined(__aarch64__)
  static const Lanes neon{sides_neon};
  return neon;
#endif
  return loops;
}

}  // namespace palladion::render::coverage2d::cpu
