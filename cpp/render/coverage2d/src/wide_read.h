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

#ifndef __cplusplus
// Read all three channels in a single set of aligned transactions. A plane
// needs no angular reconstruction; keep that path free of the loop.
float3 wideRead(uint* p, float2 pixel, float3 n) {
    const float4 map = asfloat(((uint4*)p)[0]);
    const uint4 dims = ((uint4*)p)[1];
    const float2 q = clamp((pixel - map.xy) * map.zw, float2(0.f), float2(dims.xy - 1u));
    const uint2 ij = min(uint2(q), dims.xy - 2u);
    const float2 t = q - float2(ij);
    const uint stride = dims.z / 4u, row = stride * dims.x;
    float4* at = (float4*)(p + 8) + (ij.y*dims.x + ij.x)*stride;
    const float3 a = at[0].xyz, b = at[stride].xyz, c = at[row].xyz, d = at[row+stride].xyz;
    const float3 lo = a + (b-a)*t.x, hi = c + (d-c)*t.x;
    float3 sum = lo + (hi-lo)*t.y;
    [branch] if (stride > 1u) {
        [loop] for (uint k = 1u; k < stride; ++k) {
            const float3 a1 = at[k].xyz, b1 = at[stride+k].xyz, c1 = at[row+k].xyz, d1 = at[row+stride+k].xyz;
            const float3 l = a1 + (b1-a1)*t.x, h = c1 + (d1-c1)*t.x;
            const float w = k==1u ? n.x : k==2u ? n.y : k==3u ? n.z : k==4u ? n.x*n.x : k==5u ? n.y*n.y :
                            k==6u ? n.z*n.z : k==7u ? n.x*n.y : k==8u ? n.y*n.z : n.x*n.z;
            sum += (l + (h-l)*t.y)*w;
        }
    }
    return max(sum,float3(0.f));
}
#endif
