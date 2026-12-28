// What the passes share that take the coverage of a path in a tile (coverage2d_cover.slang, coverage2d_pixels.slang).
#pragma once
#include "coverage2d_groups_common.slang"
#include "coverage2d_area.slang"

#define LISTED 8u  // segments of a pixel that have an area of their own (oracle.cpp's kMaxShortcut)
#define KEPT 24u   // segments of a draw that need no lists

int4 segment(uint base, uint j, int2 origin) {
  const uint b = at(R_SEGT,G2_SEG_WORDS,base+j,0u);
  return int4(int(gWork[b]),int(gWork[b+1u]),int(gWork[b+2u]),int(gWork[b+3u])) - origin.xyxy;
}

// Is a pixel's list one open chain, linked end to start inside the closed pixel, without a fold back, weakly monotone in x
// or in y? coverage2d_tile.slang's `arc`, of segments at hand.
bool chained<let N : uint>(int4 s[LISTED], uint n, uint directions, int2 corner) {
  if ((directions&3u) == 3u && (directions&12u) == 12u) return false;
  uint start[N], end[N], sign[N];
  [ForceUnroll] for (uint i=0u; i<N; ++i) {
    start[i] = 0xfffffffeu;
    end[i] = 0xffffffffu;
    sign[i] = 0u;
    if (i >= n) continue;
    const int4 p = s[i]-corner.xyxy;
    if (all(p.xy >= 0) && all(p.xy <= kG)) start[i] = uint(p.x)|(uint(p.y)<<16);
    if (all(p.zw >= 0) && all(p.zw <= kG)) end[i] = uint(p.z)|(uint(p.w)<<16);
    sign[i] = (p.z > p.x ? 1u : 0u)|(p.z < p.x ? 2u : 0u)|(p.w > p.y ? 4u : 0u)|(p.w < p.y ? 8u : 0u);
  }
  bool ok = true;
  uint next = 0u, used = 0u;
  [ForceUnroll] for (uint i=0u; i<N; ++i) {
    uint to = 15u;
    [ForceUnroll] for (uint j=0u; j<N; ++j)
      if (i != j && end[i] == start[j]) {
        const uint a = sign[i], b = sign[j], both = a|b;
        if (to != 15u || ((used>>j)&1u) != 0u) ok = false;
        if (((both&3u) == 0u && (both&12u) == 12u) || ((both&12u) == 0u && (both&3u) == 3u)) ok = false;
        to = j;
        used |= 1u<<j;
      }
    next |= to<<(4u*i);
  }
  const uint heads = ~used & ((1u<<n)-1u);
  if (!ok || countbits(heads) != 1u) return false;
  const uint first = firstbitlow(heads);
  uint last = first, length = 1u;
  [ForceUnroll] for (uint i=0u; i<N-1u; ++i) {
    const uint to = (next>>(4u*last))&15u;
    if (to != 15u) {
      last = to;
      ++length;
    }
  }
  if (length != n) return false;
  int2 a = int2(0), b = int2(0);
  [ForceUnroll] for (uint i=0u; i<N; ++i) {
    if (i == first) a = s[i].xy;
    if (i == last) b = s[i].zw;
  }
  return any(a != b);
}
bool chain(int4 s[LISTED], uint n, uint directions, int2 corner) {  // most pixels have two or three
  if (n <= 2u) return chained<2u>(s,n,directions,corner);
  if (n <= 4u) return chained<4u>(s,n,directions,corner);
  return chained<LISTED>(s,n,directions,corner);
}

// A pixel's coverage from at most KEPT segments, one by one.
struct Meeting {
  uint2 plane[7];  // the samples' windings, bit by bit
  int4 s[LISTED];
  int sum;
  uint n, directions;
  // So few segments cannot bring a winding this large to zero: a smaller one of its parity has the same samples and area.
  static int less(int w) { return abs(w) > 32 ? (w < 0 ? -1 : 1)*(32+(abs(w)&1)) : w; }
  [mutating] void start(int w) {  // the winding at the pixel's corner
    [ForceUnroll] for (uint b=0u; b<7u; ++b) plane[b] = uint2(((w>>b)&1) != 0 ? ~0u : 0u);
    [ForceUnroll] for (uint i=0u; i<LISTED; ++i) s[i] = int4(0);
    sum = w*65536;
    n = directions = 0u;
  }
  [mutating] void add(int4 p, int2 corner) {
    [ForceUnroll] for (uint k=0u; k<LISTED; ++k) if (k == n) s[k] = p;
    ++n;
    const Line l = line_of(p);
    const Pair one = pairAny(l,corner);
    const uint flip = one.negative ? ~0u : 0u;
    uint2 carry = one.mask;
    [ForceUnroll] for (uint b=0u; b<7u; ++b) {
      const uint2 c = (plane[b]^flip)&carry;
      plane[b] ^= carry;
      carry = c;
    }
    sum += area(l,corner)-65536*one.corner;
    directions |= (p.z > p.x ? 1u : 0u)|(p.z < p.x ? 2u : 0u)|(p.w > p.y ? 4u : 0u)|(p.w < p.y ? 8u : 0u);
  }
  Sampled done(uint rule, int2 corner) {
    Sampled r;
    r.mask = plane[0];
    if (rule == 0u) [ForceUnroll] for (uint b=1u; b<7u; ++b) r.mask |= plane[b];
    const bool one = n == 1u || (n <= LISTED && chain(s,n,directions,corner));
    r.area = (one ? cov_of(sum,rule) : bitsOf(r.mask)*1024u)|(pointsOf(r.mask)<<17);
    return r;
  }
};
void put_pixel(uint at_, Sampled v) {
  const uint to = cover_at(V_PIXELS)+3u*at_;
  g.cover[to] = v.area;
  g.cover[to+1u] = v.mask.x;
  g.cover[to+2u] = v.mask.y;
}
