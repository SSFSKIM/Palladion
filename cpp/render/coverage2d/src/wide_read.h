// A differential receiver stores a colour for a plane; for a sheet of figures it stores
// the constant, linear and quadratic moments of a clamped cosine. Writing all six entries
// of the symmetric tensor avoids a reconstruction at the limb.
#pragma once
#ifdef __cplusplus
#define WIDE_INLINE inline
#define WIDE_BITS(a) std::bit_cast<float>(a)
#else
#define WIDE_INLINE
#define WIDE_BITS(a) asfloat(a)
#endif

#ifdef __cplusplus
using uint = uint32_t;
#define WIDE_PTR const uint*
#else
#define WIDE_PTR uint*
#endif
WIDE_INLINE float wideAt(WIDE_PTR p, float x, float y, float3 n, uint ch) {
  const float u = min(max((x - WIDE_BITS(p[0])) * WIDE_BITS(p[2]), 0.f), float(p[4] - 1));
  const float v = min(max((y - WIDE_BITS(p[1])) * WIDE_BITS(p[3]), 0.f), float(p[5] - 1));
  const uint i = min(uint(u), p[4] - 2), j = min(uint(v), p[5] - 2);
  const uint stride = p[6], row = stride * p[4];
  const uint at = 8 + (j*p[4] + i)*stride + ch;
  const float tx = u-float(i), ty = v-float(j);
  float sum = 0.f;
  for (uint k = 0; k < stride; k += 4) {
    float a = WIDE_BITS(p[at+k]), b = WIDE_BITS(p[at+k+stride]);
    float c = WIDE_BITS(p[at+k+row]), d = WIDE_BITS(p[at+k+row+stride]);
    const float lo = a + (b-a)*tx, hi = c + (d-c)*tx;
    float f = lo + (hi-lo)*ty;
    if (k == 4) f *= n.x;
    if (k == 8) f *= n.y;
    if (k == 12) f *= n.z;
    if (k == 16) f *= n.x*n.x;
    if (k == 20) f *= n.y*n.y;
    if (k == 24) f *= n.z*n.z;
    if (k == 28) f *= n.x*n.y;
    if (k == 32) f *= n.y*n.z;
    if (k == 36) f *= n.x*n.z;
    sum += f;
  }
  return max(sum,0.f);
}
#undef WIDE_INLINE
#undef WIDE_BITS
#undef WIDE_PTR
