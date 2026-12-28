// A piece of an outline that moves, and what of it lies where (bin_layout.h, "Sweeps"). For the passes that bin the pieces, find the
// pixels' times and work out their covers at one.
#pragma once
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"

struct Swept {
  int4 m, w, b;  // start and end in the middle, their ways from begin to end, and their bends
  bool moves() { return any((w|b) != 0); }
};
Swept piece_at(uint* p, int2 origin) {
  const uint4 m = *(uint4*)p, w = *(uint4*)(p+4), b = *(uint4*)(p+8);
  Swept s;
  s.m = int4(m)-origin.xyxy;
  s.w = int4(w);
  s.b = int4(b);
  return s;
}

// Where it goes, 2^-10 px: about its line in the middle, x and y each, and across.
struct Sweep {
  float4 m;
  float2 d, h;
  float slope, wide;
};
Sweep sweep_of(Swept p) {
  Sweep s;
  s.m = float4(p.m);
  s.d = s.m.zw-s.m.xy;
  s.slope = s.d.y != 0.0f ? s.d.x/s.d.y : 0.0f;
  const float4 w = float4(p.w), b = float4(p.b);
  const float slack = 16.0f;  // of the arithmetic here, and more
  s.h = max(0.5f*abs(w.xy)+0.25f*abs(b.xy),0.5f*abs(w.zw)+0.25f*abs(b.zw))+slack;
  const float at_start = 0.5f*abs(s.d.x*w.y-s.d.y*w.x)+0.25f*abs(s.d.x*b.y-s.d.y*b.x), at_end = 0.5f*abs(s.d.x*w.w-s.d.y*w.z)+0.25f*abs(s.d.x*b.w-s.d.y*b.z);
  s.wide = s.d.y != 0.0f ? max(at_start,at_end)/abs(s.d.y)+slack*(1.0f+abs(s.slope)) : 1e9f;
  return s;
}
// What of a sweep can lie in the band y0..y1: x from r.x to r.y, and nothing where that is empty.
float2 within(Sweep s, float y0, float y1) {
  const float lo = min(s.m.y,s.m.w), hi = max(s.m.y,s.m.w), a = clamp(y0-s.h.y,lo,hi), b = clamp(y1+s.h.y,lo,hi);
  if (hi < y0-s.h.y || lo > y1+s.h.y) return float2(1.0f,0.0f);
  float2 r;
  if (s.d.y == 0.0f) r = float2(min(s.m.x,s.m.z),max(s.m.x,s.m.z));
  else {
    const float xa = s.m.x+(a-s.m.y)*s.slope, xb = s.m.x+(b-s.m.y)*s.slope;
    r = clamp(float2(min(xa,xb),max(xa,xb)),min(s.m.x,s.m.z),max(s.m.x,s.m.z));
  }
  r += float2(-s.h.x,s.h.x);
  if (s.d.y != 0.0f) {
    const float xa = s.m.x+(y0-s.m.y)*s.slope, xb = s.m.x+(y1-s.m.y)*s.slope;
    r = float2(max(r.x,min(xa,xb)-s.wide),min(r.y,max(xa,xb)+s.wide));
  }
  return r;
}

// By how much the winding right of a line that goes through p is another than left of it, where that is at the origin: the edge rule.
int crosses_corner(int4 p) {
  const bool a = p.y <= 0, b = p.w <= 0;
  const int64_t f = -int64_t(p.x)*int64_t(p.w-p.y)+int64_t(p.y)*int64_t(p.z-p.x);
  return a == b ? 0 : (a ? (f > 0 ? 1 : 0) : (f < 0 ? -1 : 0));
}
