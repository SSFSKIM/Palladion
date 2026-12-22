// What one segment adds to the winding at a pixel's 64 samples, for P6's kernels.
#pragma once
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"

static const int kG = G2_GRID;

// A directed segment about an origin of the caller's: the oracle's edge.
struct Line {
  int4 p;  // start, end
  int xt, yt, dx, dy, dir;
};
Line line_of(int4 p) {
  Line l;
  l.p = p;
  const bool up = p.y > p.w;
  l.xt = up ? p.z : p.x;
  l.yt = up ? p.w : p.y;
  l.dx = up ? p.x-p.z : p.z-p.x;
  l.dy = abs(p.w-p.y);
  l.dir = p.y == p.w ? 0 : (up ? -1 : 1);
  return l;
}
// Samples whose row lies above v, in grid units from the pixel's top: row k
// is at 16 k + 8, but at 16 k for the four positions of the 3D pattern.
uint64_t rowsAbove(int v) {
  if (v <= 0) return 0ull;
  if (v >= kG) return ~0ull;
  const uint n = (uint(v+7)>>4) + (((uint(v-1)&0xF8u)==0x80u) ? 1u : 0u);
  return n >= 64u ? ~0ull : (1ull<<n)-1ull;
}

// What segment l adds to the winding in the pixel at `corner`, against the
// winding at that corner. With t(sample) = the crossing, less one below a
// start left of the pixel, plus one below an end left of it, t takes the
// values {0,1} or {-1,0}, never both signs: a downward segment gives -1 only
// after a start on the left, which cancels its crossing; an upward one gives
// +1 only once its end is on the left; a horizontal one has no crossing. So
// t's parity is its magnitude. Subtracting the corner's own share, which has
// t's sign, complements the mask and turns the sign.
struct Pair {
  uint2 mask;
  bool negative;
  int corner;
};
Pair pair(Line l, int2 corner) {
  const int y = l.yt-corner.y;
  const int64_t e = int64_t(corner.x-l.xt)*int64_t(l.dy) + int64_t(y)*int64_t(l.dx);
  // sign(e + 8 q) = sign(ceil(e/8) + q); |q| < 2^30 by admission, so the
  // clamp cannot turn a sign.
  const int e0 = int(clamp((e+7)>>3,int64_t(-(1<<30)),int64_t(1<<30)));
  uint2 right = uint2(0u);
  int n = -e0;
  [ForceUnroll] for (uint k=0u; k<64u; ++k) {
    // sample k at 8 (kG2SampleX[k], kG2SampleY[k])
    const uint s = uint(n + kG2SampleY[k]*l.dx - kG2SampleX[k]*l.dy)>>31;
    if (k < 32u) right.x |= s<<k;
    else right.y |= s<<(k-32u);
  }
  uint64_t m = 0ull;
  Pair r;
  r.corner = 0;
  if (l.dir != 0) {
    m = (uint64_t(right.x)|(uint64_t(right.y)<<32)) & rowsAbove(y+l.dy) & ~rowsAbove(y);
    if (y <= 0 && y+l.dy > 0 && e > 0) r.corner = l.dir;
  }
  const bool start = l.p.x < corner.x && l.p.y > corner.y, end = l.p.z < corner.x && l.p.w > corner.y;
  if (start) m ^= ~rowsAbove(l.p.y-corner.y);
  if (end) m ^= ~rowsAbove(l.p.w-corner.y);
  r.negative = l.dir > 0 ? start : !end;
  if (r.corner != 0) {
    m = ~m;
    r.negative = !r.negative;
  }
  r.mask = uint2(uint(m),uint(m>>32));
  return r;
}
