#include "coverage_fxp.h"

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__x86_64__)
#include <immintrin.h>
#endif

namespace tier0n::fxp::detail {
namespace curve = palladion::curve;
using palladion::render::tier0::kSamples;

namespace {

[[maybe_unused]] uint64_t lt_bits_scalar(const float* t, float j) {
  uint64_t b = 0;
  for (int k = 0; k < 64; ++k) b |= uint64_t(t[k] < j) << k;
  return b;
}

#if defined(__x86_64__)
__attribute__((target("avx2"))) uint64_t lt_bits_avx2(const float* t, float j) {
  __m256 vj = _mm256_set1_ps(j);
  uint64_t b = 0;
  for (int g = 0; g < 8; ++g) {
    __m256 c = _mm256_cmp_ps(_mm256_loadu_ps(t + 8 * g), vj, _CMP_LT_OQ);
    b |= uint64_t(uint32_t(_mm256_movemask_ps(c))) << (8 * g);
  }
  return b;
}
const bool kAvx2 = (__builtin_cpu_init(), __builtin_cpu_supports("avx2"));
#endif

// Orientation of c against the line a -> b, in double: float inputs, so each difference is exact
// and each product is exact; the sign is the same on every host.
double orient(double ax, double ay, double bx, double by, double cx, double cy) {
  return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}
bool in_box(const curve::Segment& s, double x, double y) {
  return std::min<double>(s.x0, s.x1) <= x && x <= std::max<double>(s.x0, s.x1) && std::min<double>(s.y0, s.y1) <= y &&
         y <= std::max<double>(s.y0, s.y1);
}
// Whether two segments share any point.
bool touch(const curve::Segment& a, const curve::Segment& b) {
  double o1 = orient(a.x0, a.y0, a.x1, a.y1, b.x0, b.y0), o2 = orient(a.x0, a.y0, a.x1, a.y1, b.x1, b.y1);
  double o3 = orient(b.x0, b.y0, b.x1, b.y1, a.x0, a.y0), o4 = orient(b.x0, b.y0, b.x1, b.y1, a.x1, a.y1);
  if (((o1 > 0 && o2 < 0) || (o1 < 0 && o2 > 0)) && ((o3 > 0 && o4 < 0) || (o3 < 0 && o4 > 0))) return true;
  return (o1 == 0 && in_box(a, b.x0, b.y0)) || (o2 == 0 && in_box(a, b.x1, b.y1)) || (o3 == 0 && in_box(b, a.x0, a.y0)) ||
         (o4 == 0 && in_box(b, a.x1, a.y1));
}

}  // namespace

#if defined(__aarch64__)
uint64_t lt_bits(const float* t, float j) {
  float32x4_t vj = vdupq_n_f32(j);
  static const uint8_t kw[16] = {1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128};
  uint8x16_t weights = vld1q_u8(kw);
  uint64_t b = 0;
  for (int g = 0; g < 4; ++g) {
    const float* q = t + 16 * g;
    uint32x4_t c0 = vcltq_f32(vld1q_f32(q), vj), c1 = vcltq_f32(vld1q_f32(q + 4), vj);
    uint32x4_t c2 = vcltq_f32(vld1q_f32(q + 8), vj), c3 = vcltq_f32(vld1q_f32(q + 12), vj);
    uint16x8_t h0 = vcombine_u16(vmovn_u32(c0), vmovn_u32(c1));
    uint16x8_t h1 = vcombine_u16(vmovn_u32(c2), vmovn_u32(c3));
    uint8x16_t m = vandq_u8(vcombine_u8(vmovn_u16(h0), vmovn_u16(h1)), weights);
    uint64_t lo = vaddv_u8(vget_low_u8(m)), hi = vaddv_u8(vget_high_u8(m));
    b |= (lo | (hi << 8)) << (16 * g);
  }
  return b;
}
#elif defined(__x86_64__)
uint64_t lt_bits(const float* t, float j) { return kAvx2 ? lt_bits_avx2(t, j) : lt_bits_scalar(t, j); }
#else
uint64_t lt_bits(const float* t, float j) { return lt_bits_scalar(t, j); }
#endif

[[maybe_unused]] static uint64_t gt_bits_scalar(const int64_t* a, int64_t t) {
  uint64_t b = 0;
  for (int k = 0; k < 64; ++k) b |= uint64_t(a[k] > t) << k;
  return b;
}
#if defined(__x86_64__)
__attribute__((target("avx2"))) static uint64_t gt_bits_avx2(const int64_t* a, int64_t t) {
  const __m256i vt = _mm256_set1_epi64x(t);
  uint64_t b = 0;
  for (int g = 0; g < 16; ++g) {
    __m256i c = _mm256_cmpgt_epi64(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(a + 4 * g)), vt);
    b |= uint64_t(uint32_t(_mm256_movemask_pd(_mm256_castsi256_pd(c)))) << (4 * g);
  }
  return b;
}
uint64_t gt_bits(const int64_t* a, int64_t t) { return kAvx2 ? gt_bits_avx2(a, t) : gt_bits_scalar(a, t); }
#elif defined(__aarch64__)
uint64_t gt_bits(const int64_t* a, int64_t t) {
  const int64x2_t vt = vdupq_n_s64(t);
  uint64_t b = 0;
  for (int g = 0; g < 32; ++g) {
    uint64x2_t c = vcgtq_s64(vld1q_s64(a + 2 * g), vt);
    b |= ((vgetq_lane_u64(c, 0) & 1) | ((vgetq_lane_u64(c, 1) & 2))) << (2 * g);
  }
  return b;
}
#else
uint64_t gt_bits(const int64_t* a, int64_t t) { return gt_bits_scalar(a, t); }
#endif

bool single_arc(const std::vector<curve::Segment>& segs, const std::vector<uint32_t>& contours, uint32_t* seg, int n,
                float px, float py) {
  std::sort(seg, seg + n);
  // The contour of the first segment, [cs, ce): every other must lie in it.
  auto c = std::upper_bound(contours.begin(), contours.end(), seg[0]) - 1;
  uint32_t cs = *c, ce = c + 1 < contours.end() ? *(c + 1) : uint32_t(segs.size());
  if (seg[n - 1] >= ce) return false;
  const bool whole = uint32_t(n) == ce - cs;
  auto next = [&](uint32_t i) { return i + 1 == ce ? cs : i + 1; };
  // One run: the cyclic order breaks once (never, when the run is the whole contour).
  int first = 0, breaks = 0;
  for (int k = 0; k < n; ++k)
    if (seg[(k + 1) % n] != next(seg[k])) {
      ++breaks;
      first = (k + 1) % n;
    }
  if (breaks != (whole ? 0 : 1)) return false;
  uint32_t run[kMaxShortcut];
  for (int k = 0; k < n; ++k) run[k] = seg[(first + k) % n];
  const int joints = whole ? n : n - 1;  // vertex k ends run[k] and starts run[k + 1]
  for (int k = 0; k < joints; ++k) {
    const curve::Segment &a = segs[run[k]], &b = segs[run[(k + 1) % n]];
    if (!(a.x1 >= px && a.x1 <= px + 1 && a.y1 >= py && a.y1 <= py + 1)) return false;
    double ux = double(a.x1) - a.x0, uy = double(a.y1) - a.y0, vx = double(b.x1) - b.x0, vy = double(b.y1) - b.y0;
    if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) return false;  // folds back along itself
  }
  for (int k = 0; k < n; ++k)
    for (int l = k + 2; l < n; ++l) {
      if (whole && k == 0 && l == n - 1) continue;  // adjacent across the contour's close
      if (touch(segs[run[k]], segs[run[l]])) return false;
    }
  return true;
}

}  // namespace tier0n::fxp::detail
