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
// The spare lane at the top left of a square names its nested grid, if any.
struct WideSquare { uint at,row; float x,y; };
WIDE_INLINE WideSquare wideSquare(WIDE_PTR p, float x, float y) {
  const uint w=p[4], h=p[5], stride=p[6];
  const float u=min(max((x-WIDE_BITS(p[0]))*WIDE_BITS(p[2]),0.f),float(w-1));
  const float v=min(max((y-WIDE_BITS(p[1]))*WIDE_BITS(p[3]),0.f),float(h-1));
  const uint i=min(uint(u),w-2), j=min(uint(v),h-2);
  WideSquare q;
  q.at=8+(j*w+i)*stride; q.row=w*stride;
  q.x=u-float(i); q.y=v-float(j);
  const uint tag=uint(WIDE_BITS(p[q.at+3]));
  if (tag!=0u) {
    const uint size=1u<<(tag&7u);
    q.x*=float(size); q.y*=float(size);
    const uint ix=min(uint(q.x),size-1), iy=min(uint(q.y),size-1);
    q.row=(size+1)*stride;
    q.at=8+((tag>>3)+ix)*stride+iy*q.row;
    q.x-=float(ix); q.y-=float(iy);
  }
  return q;
}
WIDE_INLINE float wideAt(WIDE_PTR p, float x, float y, float3 n, uint ch) {
  const WideSquare q=wideSquare(p,x,y);
  const uint at=q.at+ch, stride=p[6], row=q.row;
  const float tx=q.x, ty=q.y;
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
    const WideSquare q=wideSquare(p,pixel.x,pixel.y);
    const uint stride=p[6]/4u, row=q.row/4u;
    const float2 t=float2(q.x,q.y);
    float4* at=(float4*)(p+q.at);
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
