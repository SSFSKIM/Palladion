// What the kernels that take a tile's segments by (segment, pixel) share: a segment's part of a pixel's area.
#pragma once
#include "coverage2d_pair.slang"

static const float kInvGrid = 1.0f/float(G2_GRID);

float area_right(float xa, float xb, float j) {
  float u0 = (j+1.0f)-xa, u1 = (j+1.0f)-xb, du = u1-u0;
  if (abs(du) < 1e-6f) {
    float u = 0.5f*(u0+u1);
    return u <= 0.0f ? 0.0f : (u >= 1.0f ? 1.0f : u);
  }
  float F1 = u1 <= 0.0f ? 0.0f : (u1 >= 1.0f ? u1-0.5f : (0.5f*u1)*u1);
  float F0 = u0 <= 0.0f ? 0.0f : (u0 >= 1.0f ? u0-0.5f : (0.5f*u0)*u0);
  return divideNormal(F1-F0,du);  // of 0 or no less than 2^-72, and du >= 1e-6
}
uint cov_of(int a, uint rule) {
  a = abs(a);
  if (rule != 0u) {
    a &= 131071;
    return uint(a > 65536 ? 131072-a : a);
  }
  return uint(min(a,65536));
}

// floor(n / d) for d > 0 where it lies in the tile's columns; elsewhere a
// value on the same side of them.
int floorIn(int64_t n, int64_t d) { return floorNear(n,d,18.0f); }

// l's term of the pixel's winding integral, 2^-16 of a pixel (oracle.cpp's
// analytic branch: the same float operations in the same order).
int area(Line l, int2 corner) {
  int a = 0;
  if (l.p.x < corner.x && l.p.y > corner.y) a -= clamp(corner.y+kG-l.p.y,0,kG)*G2_AREA_UNIT;
  if (l.p.z < corner.x && l.p.w > corner.y) a += clamp(corner.y+kG-l.p.w,0,kG)*G2_AREA_UNIT;
  if (l.dir == 0) return a;
  const int ya = max(l.yt,corner.y), yb = min(l.yt+l.dy,corner.y+kG);
  if (ya >= yb) return a;
  const int64_t x = int64_t(l.xt-corner.x)*int64_t(l.dy);
  const int64_t na = x+int64_t(ya-l.yt)*int64_t(l.dx), nb = x+int64_t(yb-l.yt)*int64_t(l.dx);
  if (max(na,nb) <= 0) return a+l.dir*(yb-ya)*G2_AREA_UNIT;
  if (min(na,nb) >= int64_t(kG)*int64_t(l.dy)) return a;
  const float slope = divideNormal(float(l.dx),float(l.dy));  // of whole numbers below 2^25
  float xa, xb;
  if (ya-l.yt <= l.yt+l.dy-yb) {
    const float x0 = float(l.xt-corner.x);
    xa = x0+float(ya-l.yt)*slope;
    xb = x0+float(yb-l.yt)*slope;
  } else {
    const float x1 = float(l.xt+l.dx-corner.x);
    xa = x1-float(l.yt+l.dy-ya)*slope;
    xb = x1-float(l.yt+l.dy-yb)*slope;
  }
  const float h = float(yb-ya)*kInvGrid;
  // Not a literal 0: Slang would fold (1-a)-(1-b) to b-a, another float.
  const float v = h*area_right(xa*kInvGrid,xb*kInvGrid,asfloat(g.zero));
  return a+l.dir*int(floor(v*65536.0f+0.5f));
}

// The 3D pattern's four positions, of a mask.
uint pointsOf(uint2 m) {
  return ((m.x>>8)&1u)|(((m.x>>24)&1u)<<1)|(((m.y>>8)&1u)<<2)|(((m.y>>24)&1u)<<3);
}
