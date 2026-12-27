// A trial, for its times alone: a frame of solid drawings, some of which change shape, from their pieces at each step of the
// shutter to the finished picture. Three ways in one program: each step at its middle; points with times of their own where
// a border moves (moving.h); and more moments in the tiles that need them, which is the first way with more steps.
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"
#ifndef WAYS
#define WAYS 0    // whether pieces have ways
#endif
#ifndef MOVING
#define MOVING 0  // the kernel of the tiles in which something moves
#endif

struct Push {
  int* pieces;     // STRIDE words each: start and end in the middle of the step in 2^-10 px, then their ways
  uint* of;        // a piece's instance
  uint* inst;      // INST words each
  uint* rows;      // a path-tile row's first path tile and how many
  uint* head;      // HEAD words of the frame, then by step: its first instance, how many, its level, none
  uint* level;     // by tile: the level that draws it
  uint* pt;        // by path tile: pieces, cursor, winding, first
  int* segs;
  uint* sums;      // of blocks of path tiles; after them, how many tiles hold too much
  uint* tiles;     // by step and tile: what it is
  uint* lists;     // two of {groups x, y, z, none, tiles...}
  uint2* pixels;
  uint* picture;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
#define HEAD 16u
#define gWidth g.head[0]
#define gHeight g.head[1]
#define gPieces g.head[2]
#define gTiles g.head[3]
#define gRows g.head[4]
#define gSteps g.head[5]
#define gMixings g.head[6]
#define gRoom g.head[7]

#if WAYS
#define STRIDE 8u
#else
#define STRIDE 4u
#endif
#define INST 12u   // tx0, ty0, bw, bh, first path tile, flags, step, colour (2^-24)
#define G 1024.0f
#if WAYS && !MOVING && defined(DRAWS)
#define STILL
#endif
static const uint kFlat = 1u<<30, kStill = 2u<<30, kMoving = 3u<<30, kWhat = 3u<<30;
uint tilesX() { return (gWidth+15u)/16u; }
uint tilesY() { return (gHeight+15u)/16u; }

struct Piece {
  int4 m;   // about an origin
#if WAYS && !defined(STILL)
  int4 w;
#endif
};
Piece pieceAt(int* p, int2 origin) {
  Piece s;
  s.m = int4(p[0],p[1],p[2],p[3])-origin.xyxy;
#if WAYS && !defined(STILL)
  s.w = int4(p[4],p[5],p[6],p[7]);
#endif
  return s;
}
// What of a piece's sweep lies in the band y0..y1: x from r.x to r.y, and nothing where that is empty.
struct Sweep {
  float4 m;
  float2 d, h;
  float slope, wide;
};
Sweep sweepOf(Piece p, bool still) {
  Sweep s;
  s.m = float4(p.m);
  s.d = s.m.zw-s.m.xy;
  s.slope = s.d.y != 0.0f ? s.d.x/s.d.y : 0.0f;
#if WAYS && !defined(STILL)
  const float4 w = still ? float4(0.0f) : float4(p.w);
#else
  const float4 w = float4(0.0f);
#endif
  s.h = 0.5f*max(abs(w.xy),abs(w.zw))+(still ? 1.0f : 16.0f);
  const float a = s.d.x*w.y-s.d.y*w.x, b = s.d.x*w.w-s.d.y*w.z;
  s.wide = s.d.y != 0.0f ? 0.5f*max(abs(a),abs(b))/abs(s.d.y)+(still ? 1.0f : 16.0f*(1.0f+abs(s.slope))) : 1e9f;
  return s;
}
float2 within(Sweep s, float y0, float y1) {
  const float lo = min(s.m.y,s.m.w), hi = max(s.m.y,s.m.w), a = clamp(y0-s.h.y,lo,hi), b = clamp(y1+s.h.y,lo,hi);
  if (hi < y0-s.h.y || lo > y1+s.h.y) return float2(1.0f,0.0f);
  float2 r;
  if (s.d.y == 0.0f) r = float2(min(s.m.x,s.m.z),max(s.m.x,s.m.z));
  else {
    const float xa = s.m.x+(a-s.m.y)*s.slope, xb = s.m.x+(b-s.m.y)*s.slope;
    r = float2(min(xa,xb),max(xa,xb));
  }
  r += float2(-s.h.x,s.h.x);
  if (s.d.y != 0.0f) {
    const float xa = s.m.x+(y0-s.m.y)*s.slope, xb = s.m.x+(y1-s.m.y)*s.slope;
    r = float2(max(r.x,min(xa,xb)-s.wide),min(r.y,max(xa,xb)+s.wide));
  }
  return r;
}

// ------------------------------------------------------------------ the bins
[shader("compute")] [numthreads(64,1,1)]
void clearTiles(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x;
  for (uint k=0u; k<16u; ++k) if (16u*i+k < gTiles) for (uint j=0u; j<4u; ++j) g.pt[4u*(16u*i+k)+j] = 0u;
  if (i == 0u) for (uint l=0u; l<2u; ++l) {
    uint* list = g.lists+l*(4u+gRoom);
    list[0] = 0u;
    list[1] = list[2] = 1u;
    g.sums[(gTiles+255u)/256u+1u] = 0u;
  }
}
void bin(uint i, bool place) {
  uint* box = g.inst+INST*g.of[i];
  const int tx0 = int(box[0]), ty0 = int(box[1]), bw = int(box[2]), bh = int(box[3]);
  const uint base = box[4], level = g.head[HEAD+4u*box[6]+2u];
  int* from = g.pieces+STRIDE*i;
  const Piece p = pieceAt(from,int2(0));
  const Sweep s = sweepOf(p,WAYS == 0);
  const float T = 16.0f*G;
  const int r0 = max(int(floor((min(s.m.y,s.m.w)-s.h.y)/T)),ty0), r1 = min(int(floor((max(s.m.y,s.m.w)+s.h.y)/T)),ty0+bh-1);
  for (int r=r0; r<=r1; ++r) {
    const float2 x = within(s,float(r)*T,float(r+1)*T);
    if (x.x > x.y) continue;
    const int c0 = max(int(floor(x.x/T)),tx0), c1 = min(int(floor(x.y/T)),tx0+bw-1);
    for (int c=c0; c<=c1; ++c) {
      if (g.level[uint(r)*tilesX()+uint(c)] != level) continue;
      uint* pt = g.pt+4u*(base+uint((r-ty0)*bw+c-tx0));
      if (!place) {
        InterlockedAdd(pt[0],1u);
        continue;
      }
      uint at;
      InterlockedAdd(pt[1],1u,at);
      int* to = g.segs+STRIDE*(pt[3]+at);
      for (uint k=0u; k<STRIDE; ++k) to[k] = from[k];
    }
  }
  if (place || p.m.y == p.m.w) return;
  // The winding at the tiles' corners, in the middle of the step.
  const bool down = p.m.y < p.m.w;
  const int4 q = down ? p.m : p.m.zwxy;
  for (int r=max((q.y+16383)>>14,ty0); r<=min((q.w-1)>>14,ty0+bh-1); ++r) {
    const int64_t n = int64_t(q.x)*int64_t(q.w-q.y)+int64_t((r<<14)-q.y)*int64_t(q.z-q.x), d = int64_t(q.w-q.y)*16384;
    int t = int(floor(float(n)/float(d)));
    if (int64_t(t)*d > n) --t;
    else if (int64_t(t+1)*d <= n) ++t;
    t = max(t+1,tx0);
    if (t < tx0+bw) InterlockedAdd(g.pt[4u*(base+uint((r-ty0)*bw+t-tx0))+2u],down ? 1u : ~0u);
  }
}
[shader("compute")] [numthreads(64,1,1)]
void countPieces(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x;
  if (i < gPieces) bin(i,false);
}
[shader("compute")] [numthreads(64,1,1)]
void placePieces(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x;
  if (i < gPieces) bin(i,true);
}
// A lane a row of a drawing's tiles: the windings add up along it.
[shader("compute")] [numthreads(64,1,1)]
void sumRows(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x;
  if (i >= gRows) return;
  const uint first = g.rows[2u*i], n = g.rows[2u*i+1u];
  uint w = 0u;
  for (uint c=0u; c<n; ++c) {
    w += g.pt[4u*(first+c)+2u];
    g.pt[4u*(first+c)+2u] = w;
  }
}
groupshared uint sSum[256];
[shader("compute")] [numthreads(256,1,1)]
void sumBlocks(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint block = 64u*group.y+group.x, i = 256u*block+lid;
  if (lid == 0u) sSum[0] = 0u;
  GroupMemoryBarrierWithGroupSync();
  if (i < gTiles) InterlockedAdd(sSum[0],g.pt[4u*i]);
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u) g.sums[block] = sSum[0];
}
void prefix(uint lid) {  // sSum becomes the sums before each
  for (uint step=1u; step<256u; step<<=1u) {
    GroupMemoryBarrierWithGroupSync();
    if ((lid&step) != 0u) sSum[lid] += sSum[(lid&~(2u*step-1u))+step-1u];
  }
  GroupMemoryBarrierWithGroupSync();
}
[shader("compute")] [numthreads(256,1,1)]
void scanBlocks(uint lid : SV_GroupIndex) {
  const uint blocks = (gTiles+255u)/256u;
  uint carry = 0u;
  for (uint c=0u; c<blocks; c+=256u) {
    const uint v = c+lid < blocks ? g.sums[c+lid] : 0u;
    sSum[lid] = v;
    prefix(lid);
    if (c+lid < blocks) g.sums[c+lid] = carry+sSum[lid]-v;
    carry += sSum[255];
    GroupMemoryBarrierWithGroupSync();
  }
}
[shader("compute")] [numthreads(256,1,1)]
void scanTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint block = 64u*group.y+group.x, i = 256u*block+lid, v = i < gTiles ? g.pt[4u*i] : 0u;
  sSum[lid] = v;
  prefix(lid);
  if (i < gTiles) g.pt[4u*i+3u] = g.sums[block]+sSum[lid]-v;
}
// What a tile of a step is, and the lists of those that have an edge.
[shader("compute")] [numthreads(64,1,1)]
void sortTiles(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x, n = tilesX()*tilesY(), v = i/n, tile = i%n;
  if (v >= gSteps) return;
  uint* step = g.head+HEAD+4u*v;
  if (g.level[tile] != step[2]) return;
  const int x = int(tile%tilesX()), y = int(tile/tilesX());
  uint what = kFlat|0xffffffu;
  bool edged = false, moving = false;
  for (uint j=step[1]; j-- > 0u; ) {
    uint* box = g.inst+INST*(step[0]+j);
    const int c = x-int(box[0]), r = y-int(box[1]);
    if (uint(c) >= box[2] || uint(r) >= box[3]) continue;
    uint* pt = g.pt+4u*(box[4]+uint(r)*box[2]+uint(c));
    if (pt[0] != 0u) {
      edged = true;
      moving = moving || (box[5]&2u) != 0u;
    } else if ((box[5]&1u) != 0u ? (pt[2]&1u) != 0u : pt[2] != 0u) {
      what = kFlat|(step[0]+j);
      break;
    }
  }
  if (edged) {
    uint* list = g.lists+(moving ? 4u+gRoom : 0u);
    uint at;
    InterlockedAdd(list[0],1u,at);
    list[4u+at] = i;
    what = (moving ? kMoving : kStill)|(moving ? gRoom+at : at);
  }
  g.tiles[i] = what;
}

// ------------------------------------------------------------------ the tiles that have an edge
#define EDGED 16u
#define ENTRIES 32u
#define SEGS 64u
groupshared uint sCut, sEntries, sEdgedN, sFront, sBack, sBad;
groupshared uint sEntry[ENTRIES];     // from the front: instance | edged ordinal << 24 (31: none)
groupshared uint sFirst[EDGED+1u];    // pieces before
groupshared uint sWhere[EDGED];
groupshared int sK[EDGED];
groupshared Piece sSeg[SEGS];
groupshared uint sSpan[16u*SEGS];     // by row: the pixels it meets in the middle, c0 | (c1+1) << 8, and those it sweeps << 16, << 24
groupshared int sWind[EDGED*256u/4u]; // bytes
groupshared int sCorner[EDGED*16u];
groupshared uint sList[256];

uint sums4(uint v) { return v*0x01010101u+0x80808080u; }
int digit(uint biased, uint c) { return int((biased>>(8u*c))&255u)-128; }
uint3 colourOf(uint instance) { return instance == 0xffffffu ? uint3(g.head[8],g.head[9],g.head[10]) : uint3(g.inst[INST*instance+7u],g.inst[INST*instance+8u],g.inst[INST*instance+9u]); }
float decoded(float c) { return c <= 0.04045f ? c/12.92f : pow((c+0.055f)/1.055f,2.4f); }
float encoded(float l) { return l <= 0.0031308f ? 12.92f*l : 1.055f*pow(l,1.0f/2.4f)-0.055f; }
uint2 packed(float3 c, bool light) { return uint2(f32tof16(c.x)|(f32tof16(c.y)<<16),f32tof16(c.z)|(light ? 0x40000000u : 0u)); }

struct Winding {  // of 64 places, bit by bit, modulo 64
  uint2 plane[6];
  [mutating] void start() { [ForceUnroll] for (uint b=0u; b<6u; ++b) plane[b] = uint2(0u); }
  [mutating] void add(uint2 carry, uint2 flip) {  // one more, or one less where flip is set
    [ForceUnroll] for (uint b=0u; b<6u; ++b) {
      const uint2 c = (plane[b]^flip)&carry;
      plane[b] ^= carry;
      carry = c;
    }
  }
  uint2 covered(int base, uint rule) {
    if (rule != 0u) return plane[0]^((base&1) != 0 ? ~0u : 0u);
    uint2 m = uint2(0u);
    [ForceUnroll] for (uint b=0u; b<6u; ++b) m |= plane[b]^(((-base)>>b&1) != 0 ? ~0u : 0u);
    return m;
  }
};
bool crossesCorner(int4 m, out int by) {  // the oracle's edge rule at the origin
  const bool a = m.y <= 0, b = m.w <= 0;
  const int64_t f = -int64_t(m.x)*int64_t(m.w-m.y)+int64_t(m.y)*int64_t(m.z-m.x);
  by = a == b ? 0 : (a ? (f > 0 ? 1 : 0) : (f < 0 ? -1 : 0));
  return by != 0;
}
// A still piece's part of the winding at the places, against that at the corner (coverage2d_pair.slang).
uint64_t rowsAbove(int v) {
  if (v <= 0) return 0ull;
  if (v >= 1024) return ~0ull;
  const uint n = (uint(v+7)>>4)+(((uint(v-1)&0xF8u)==0x80u) ? 1u : 0u);
  return n >= 64u ? ~0ull : (1ull<<n)-1ull;
}
int addStill(inout Winding w, int4 m) {
  const bool up = m.y > m.w;
  const int xt = up ? m.z : m.x, yt = up ? m.w : m.y, dx = up ? m.x-m.z : m.z-m.x, dy = abs(m.w-m.y);
  const int64_t e = -int64_t(xt)*int64_t(dy)+int64_t(yt)*int64_t(dx);
  const int n = -int(clamp((e+7)>>3,int64_t(-(1<<30)),int64_t(1<<30)));
  uint2 right = uint2(0u);
  [ForceUnroll] for (uint k=0u; k<64u; ++k) {
    const uint s = uint(n+kG2SampleY[k]*dx-kG2SampleX[k]*dy)>>31;
    if (k < 32u) right.x |= s<<k;
    else right.y |= s<<(k-32u);
  }
  uint64_t c = (uint64_t(right.x)|(uint64_t(right.y)<<32))&rowsAbove(yt+dy)&~rowsAbove(yt);
  w.add(uint2(uint(c),uint(c>>32)),up ? ~0u : 0u);
  if (m.x < 0 && m.y > 0) { const uint64_t q = ~rowsAbove(m.y); w.add(uint2(uint(q),uint(q>>32)),~0u); }
  if (m.z < 0 && m.w > 0) { const uint64_t q = ~rowsAbove(m.w); w.add(uint2(uint(q),uint(q>>32)),0u); }
  int by;
  crossesCorner(m,by);
  return -by;
}
// Its part of the pixel's area, of 65536.
float area_right(float xa, float xb) {
  const float u0 = 1.0f-xa, u1 = 1.0f-xb, du = u1-u0;
  if (abs(du) < 1e-6f) return saturate(0.5f*(u0+u1));
  const float F1 = u1 <= 0.0f ? 0.0f : (u1 >= 1.0f ? u1-0.5f : (0.5f*u1)*u1), F0 = u0 <= 0.0f ? 0.0f : (u0 >= 1.0f ? u0-0.5f : (0.5f*u0)*u0);
  return (F1-F0)/du;
}
float areaOf(int4 m) {
  float a = 0.0f;
  if (m.x < 0 && m.y > 0) a -= float(clamp(1024-m.y,0,1024));
  if (m.z < 0 && m.w > 0) a += float(clamp(1024-m.w,0,1024));
  const bool up = m.y > m.w;
  const float4 q = float4(up ? m.zwxy : m.xyzw);
  const float ya = max(q.y,0.0f), yb = min(q.w,1024.0f);
  if (ya < yb) {
    const float s = (q.z-q.x)/(q.w-q.y);
    a += (up ? -1.0f : 1.0f)*(yb-ya)*area_right((q.x+(ya-q.y)*s)/G,(q.x+(yb-q.y)*s)/G);
  }
  return a/G;
}
#if MOVING
// The places of each eighth of the step (kPointRank).
static const uint2 kGroup[8] = {
  uint2(0x04800003u,0x00240300u), uint2(0x40100880u,0x30000050u), uint2(0x0a004020u,0x02014002u), uint2(0x00052010u,0x40100820u),
  uint2(0x21000044u,0x00c20008u), uint2(0x004a0400u,0x0400a080u), uint2(0x10001300u,0x80080401u), uint2(0x80208008u,0x09001004u)
};
float w_of(uint k) { return float(2*kPointRank[k]-63)/128.0f; }
// How far a piece goes across itself at the middle of a pixel, in 2^-10 px.
bool fast(Piece p, int2 corner) {
  const float4 m = float4(p.m-corner.xyxy), w = float4(p.w);
  const float2 d = m.zw-m.xy;
  const float square = dot(d,d);
  if (square == 0.0f) return max(dot(w.xy,w.xy),dot(w.zw,w.zw)) > 0.25f*G*G;
  const float s = saturate(dot(float2(512.0f)-m.xy,d)/square), a = d.x*w.y-d.y*w.x, b = d.x*w.w-d.y*w.z, c = a+s*(b-a);
  return c*c > 0.25f*G*G*square;
}
// An end that passes the ray left of the pixel (moving.cpp's `passes`): added with `flip`, or taken off.
void addEnd(inout Winding of, float2 p, float2 w, uint flip) {
  if (p.x-0.5f*abs(w.x) >= 0.0f || p.y-0.5f*abs(w.y) > G || p.y+0.5f*abs(w.y) <= 0.0f) return;
  uint2 low = uint2(0u), in = uint2(0u);
  [ForceUnroll] for (uint k=0u; k<64u; ++k) {
    const float ax = p.x+w_of(k)*w.x, ay = p.y+w_of(k)*w.y;
    const uint a = ay <= 0.0f ? 1u : 0u, b = (ax < 0.0f && ay > 0.0f && ay <= float(8*kG2SampleY[k])) ? 1u : 0u;
    if (k < 32u) { low.x |= a<<k; in.x |= b<<k; }
    else { low.y |= a<<(k-32u); in.y |= b<<(k-32u); }
  }
  of.add(in,flip);
  if (w.y > 0.0f ? p.x*w.y < p.y*w.x : p.x*w.y > p.y*w.x) {
    if (p.y <= 0.0f) of.add(~low,~flip);  // it was above and isn't
    else of.add(low,flip);
  }
}
int addMoving(inout Winding of, int4 mid, int4 way) {
  const float4 m = float4(mid), w = float4(way);
  // f at time t and place (x, y): c0 + c1 t + c2 t t + x (a0 + a1 t) - y (b0 + b1 t)
  const float2 d = m.zw-m.xy, e = w.zw-w.xy;
  const float c0 = m.y*d.x-m.x*d.y, c1 = m.y*e.x+w.y*d.x-m.x*e.y-w.x*d.y, c2 = w.y*e.x-w.x*e.y;
  uint2 a = uint2(0u), b = uint2(0u), f = uint2(0u);
  [ForceUnroll] for (uint k=0u; k<64u; ++k) {
    const float t = w_of(k), x = float(8*kG2SampleX[k]), y = float(8*kG2SampleY[k]);
    const uint ka = asuint(y-(m.y+t*w.y))>>31, kb = asuint(y-(m.w+t*w.w))>>31;  // the end is below the place
    const uint kf = asuint(c0+t*c1+(t*t)*c2+x*d.y+(x*t)*e.y-y*d.x-(y*t)*e.x)>>31;
    if (k < 32u) { a.x |= ka<<k; b.x |= kb<<k; f.x |= kf<<k; }
    else { a.y |= ka<<(k-32u); b.y |= kb<<(k-32u); f.y |= kf<<(k-32u); }
  }
  of.add(~a&b&~f,uint2(0u));
  of.add(a&~b&f,uint2(~0u));
  addEnd(of,m.xy,w.xy,~0u);
  addEnd(of,m.zw,w.zw,0u);
  int by;
  crossesCorner(mid,by);
  return -by;
}
#endif

[shader("compute")] [numthreads(256,1,1)]
void drawTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  uint* list = g.lists+(MOVING != 0 ? 4u+gRoom : 0u);
  const uint i = list[4u+group.x], n = tilesX()*tilesY(), v = i/n, tile = i%n;
  uint* step = g.head+HEAD+4u*v;
  const int2 at = int2(int(tile%tilesX()),int(tile/tilesX())), origin = at*(16*1024);
  uint2* out = g.pixels+256u*(MOVING != 0 ? gRoom+group.x : group.x);
  if (lid == 0u) {
    uint edged = 0u, entries = 0u, total = 0u;
    sCut = 0xffffffu;
    sBad = 0u;
    for (uint j=step[1]; j-- > 0u; ) {
      uint* box = g.inst+INST*(step[0]+j);
      const int c = at.x-int(box[0]), r = at.y-int(box[1]);
      if (uint(c) >= box[2] || uint(r) >= box[3]) continue;
      uint* pt = g.pt+4u*(box[4]+uint(r)*box[2]+uint(c));
      if (pt[0] == 0u) {
        if ((box[5]&1u) != 0u ? (pt[2]&1u) == 0u : pt[2] == 0u) continue;
        sCut = step[0]+j;
        break;
      }
      if (edged == EDGED || total+pt[0] > SEGS) { sBad = 1u; break; }
      sEntry[edged] = (step[0]+j)|((box[5]&1u)<<31);
      sFirst[edged] = total;
      sWhere[edged] = pt[3];
      sK[edged] = int(pt[2]);
      total += pt[0];
      ++edged;
    }
    sFirst[edged] = total;
    sEdgedN = edged;
    sFront = sBack = 0u;
  }
  GroupMemoryBarrierWithGroupSync();
  if (sBad != 0u) {
    if (lid == 0u) InterlockedAdd(g.sums[(gTiles+255u)/256u+1u],1u);
    out[lid] = uint2(0u);
    return;
  }
  const uint edged = sEdgedN, total = sFirst[edged];
  if (lid < total) {
    uint q = 0u;
    while (sFirst[q+1u] <= lid) ++q;
    sSeg[lid] = pieceAt(g.segs+STRIDE*(sWhere[q]+lid-sFirst[q]),origin);
  }
  for (uint k=lid; k<64u*edged; k+=256u) sWind[k] = 0;
  if (lid < 16u*edged) sCorner[lid] = 0;
  GroupMemoryBarrierWithGroupSync();
  // A lane a piece and a row of pixels.
  for (uint k=lid; k<16u*total; k+=256u) {
    const uint j = k>>4, r = k&15u;
    uint q = 0u;
    while (sFirst[q+1u] <= j) ++q;
    const Piece p = sSeg[j];
    const float y = float(r)*G;
    const Sweep still = sweepOf(p,true);
    float2 x = within(still,y,y+G);
    uint span = 0u;
    if (x.x <= x.y) {
      const int c0 = max(int(floor(x.x/G)),0), c1 = min(int(floor(x.y/G)),15);
      if (c0 <= c1) span = uint(c0)|(uint(c1+1)<<8);
    }
#if MOVING
    x = within(sweepOf(p,false),y,y+G);
    if (x.x <= x.y) {
      const int c0 = max(int(floor(x.x/G)),0), c1 = min(int(floor(x.y/G)),15);
      if (c0 <= c1) span |= (uint(c0)<<16)|(uint(c1+1)<<24);
    }
#endif
    sSpan[k] = span;
    const int4 m = p.m;
    const int top = int(r)<<10;
    if (m.x < 0 && m.y > 0 && (m.y+1023)>>10 == int(r)) InterlockedAdd(sCorner[16u*q+r],-1);
    if (m.z < 0 && m.w > 0 && (m.w+1023)>>10 == int(r)) InterlockedAdd(sCorner[16u*q+r],1);
    const bool down = m.y < m.w;
    const int4 e = down ? m : m.zwxy;
    if (e.y <= top && top < e.w) {
      const int64_t num = int64_t(e.x)*int64_t(e.w-e.y)+int64_t(top-e.y)*int64_t(e.z-e.x), den = int64_t(e.w-e.y)*1024;
      int t = int(clamp(floor(float(num)/float(den)),-18.0f,18.0f));
      if (int64_t(t)*den > num) --t;
      else if (int64_t(t+1)*den <= num) ++t;
      const int c = clamp(t+1,0,16);
      if (c < 16) InterlockedAdd(sWind[64u*q+4u*r+uint(c>>2)],(down ? 1 : -1)<<(8*(c&3)));
      if (r == 0u && c == 0) InterlockedAdd(sK[q],down ? -1 : 1);
    }
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid < 16u*edged) {
    const uint q = lid>>4, r = lid&15u;
    int sum = sK[q];
    for (uint k=0u; k<=r; ++k) sum += sCorner[16u*q+k];
    for (uint k=0u; k<4u; ++k) {
      const uint b = sums4(uint(sWind[64u*q+4u*r+k]));
      sWind[64u*q+4u*r+k] = int(b+uint(sum)*0x01010101u);
      sum += digit(b,3u);
    }
  }
  GroupMemoryBarrierWithGroupSync();
  // A lane a pixel, from the front: those that no edge meets are done. What a drawing covers all the time hides what is behind.
  {
    const uint r = lid>>4, c = lid&15u;
    const int2 corner = int2(int(c),int(r))<<10;
    bool met = false, timed = false, found = false;
    uint front = sCut;
    for (uint q=0u; q<edged && !timed; ++q) {
      bool touched = false, swept = false;
      for (uint j=sFirst[q]; j<sFirst[q+1u]; ++j) {
        const uint span = sSpan[16u*j+r];
        touched = touched || (c >= (span&255u) && c < ((span>>8)&255u));
#if MOVING
        if (c >= ((span>>16)&255u) && c < (span>>24)) {
          swept = true;
          timed = timed || fast(sSeg[j],corner);
        }
#endif
      }
      met = met || (touched && !found);
      if (touched) continue;
      const int w = digit(uint(sWind[64u*q+4u*r+(c>>2)]),c&3u);
      if ((sEntry[q]>>31) != 0u ? (w&1) != 0 : w != 0) {
        if (!found) front = sEntry[q]&0xffffffu;
        found = true;
        if (!swept) break;
      }
    }
    if (timed || met) {
      uint slot;
      if (timed) { InterlockedAdd(sFront,1u,slot); sList[slot] = lid; }
      else { InterlockedAdd(sBack,1u,slot); sList[255u-slot] = lid; }
    } else out[lid] = packed(float3(colourOf(front))/16777216.0f,false);
  }
  GroupMemoryBarrierWithGroupSync();
#if MOVING
  for (uint k=lid; k<sFront; k+=256u) {
    const uint pixel = sList[k], r = pixel>>4, c = pixel&15u;
    const int2 corner = int2(int(c),int(r))<<10;
    uint2 left = uint2(~0u);
    uint3 sum[8];
    [ForceUnroll] for (uint m=0u; m<8u; ++m) sum[m] = uint3(0u);
    for (uint q=0u; q<=edged && any(left != uint2(0u)); ++q) {
      uint2 mask = uint2(~0u);
      if (q < edged) {
        Winding w;
        w.start();
        int base = digit(uint(sWind[64u*q+4u*r+(c>>2)]),c&3u);
        for (uint j=sFirst[q]; j<sFirst[q+1u]; ++j) {
          const uint span = sSpan[16u*j+r];
          if (c >= ((span>>16)&255u) && c < (span>>24)) base += addMoving(w,sSeg[j].m-corner.xyxy,sSeg[j].w);
        }
        mask = w.covered(base,sEntry[q]>>31);
      }
      mask &= left;
      left &= ~mask;
      if (any(mask != uint2(0u))) {
        const uint3 colour = colourOf(q < edged ? sEntry[q]&0xffffffu : sCut);
        [ForceUnroll] for (uint m=0u; m<8u; ++m) sum[m] += colour*(countbits(mask.x&kGroup[m].x)+countbits(mask.y&kGroup[m].y));
      }
    }
    float3 light = float3(0.0f);
    const uint per = 8u/gMixings;
    for (uint m=0u; m<8u; m+=per) {
      uint3 s = sum[m];
      for (uint j=1u; j<per; ++j) s += sum[m+j];
      const float3 e = float3(s)/(16777216.0f*8.0f*float(per));
      light += float3(decoded(e.x),decoded(e.y),decoded(e.z));
    }
    out[pixel] = packed(light/float(gMixings),true);
  }
#endif
  for (uint k=lid; k<sBack; k+=256u) {
    const uint pixel = sList[255u-k], r = pixel>>4, c = pixel&15u;
    const int2 corner = int2(int(c),int(r))<<10;
    uint touching = 0u;
    for (uint q=0u; q<edged; ++q) {
      bool touched = false;
      for (uint j=sFirst[q]; j<sFirst[q+1u]; ++j) {
        const uint span = sSpan[16u*j+r];
        touched = touched || (c >= (span&255u) && c < ((span>>8)&255u));
      }
      touching += touched ? 1u : 0u;
      const int w = digit(uint(sWind[64u*q+4u*r+(c>>2)]),c&3u);
      if (!touched && ((sEntry[q]>>31) != 0u ? (w&1) != 0 : w != 0)) break;
    }
    uint2 left = uint2(~0u);
    uint3 sum = uint3(0u);
    float3 one = float3(0.0f);
    float rest = 1.0f;
    for (uint q=0u; q<=edged && any(left != uint2(0u)); ++q) {
      uint2 mask = uint2(~0u);
      float area = 1.0f;
      if (q < edged) {
        Winding w;
        w.start();
        int base = digit(uint(sWind[64u*q+4u*r+(c>>2)]),c&3u);
        float a = float(base);
        for (uint j=sFirst[q]; j<sFirst[q+1u]; ++j) {
          const uint span = sSpan[16u*j+r];
          if (c < (span&255u) || c >= ((span>>8)&255u)) continue;
          const int4 m = sSeg[j].m-corner.xyxy;
          const int by = addStill(w,m);
          base += by;
          if (touching < 2u) a += areaOf(m)+float(by);
        }
        mask = w.covered(base,sEntry[q]>>31);
        area = (sEntry[q]>>31) != 0u && abs(a) > 1.0f ? max(2.0f-abs(a),0.0f) : min(abs(a),1.0f);
      }
      const uint3 colour = colourOf(q < edged ? sEntry[q]&0xffffffu : sCut);
      one += rest*area*float3(colour);
      rest *= 1.0f-area;
      mask &= left;
      if (touching >= 2u) left &= ~mask;
      sum += colour*(countbits(mask.x)+countbits(mask.y));
    }
    out[pixel] = packed(touching >= 2u ? float3(sum)/(16777216.0f*64.0f) : one/16777216.0f,false);
  }
}

// ------------------------------------------------------------------ the steps' mean
[shader("compute")] [numthreads(16,16,1)]
void foldSteps(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint tile = group.y*tilesX()+group.x, level = g.level[tile], many = 8u<<level, first = 8u*((1u<<level)-1u);
  float3 sum = float3(0.0f);
  uint before = 0xffffffffu;
  float3 light = float3(0.0f);
  for (uint k=0u; k<many; ++k) {
    const uint what = g.tiles[(first+k)*tilesX()*tilesY()+tile];
    if ((what&kWhat) == kFlat) {
      if (what != before) {
        const float3 c = float3(colourOf(what&0xffffffu))/16777216.0f;
        light = float3(decoded(c.x),decoded(c.y),decoded(c.z));
        before = what;
      }
    } else {
      const uint2 p = g.pixels[256u*(what&~kWhat)+lid];
      const float3 c = float3(f16tof32(p.x&0xffffu),f16tof32(p.x>>16),f16tof32(p.y&0xffffu));
      light = (p.y&0x40000000u) != 0u ? c : float3(decoded(c.x),decoded(c.y),decoded(c.z));
      before = 0xffffffffu;
    }
    sum += light;
  }
  sum /= float(many);
  if (id.x < gWidth && id.y < gHeight) {
    const float3 e = float3(encoded(sum.x),encoded(sum.y),encoded(sum.z));
    g.picture[2u*(id.y*gWidth+id.x)] = uint(e.x*65535.0f+0.5f)|(uint(e.y*65535.0f+0.5f)<<16);
    g.picture[2u*(id.y*gWidth+id.x)+1u] = uint(e.z*65535.0f+0.5f);
  }
}
