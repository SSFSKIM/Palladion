// A trial, for its times alone: a frame of solid drawings, some of which move or change shape, from their pieces at each moment
// of the shutter to the finished picture, with more moments in the tiles that need them. A tile's moments are added up as light.
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"
#ifndef WAYS
#define WAYS 0    // whether pieces have ways
#endif

struct Push {
  int* pieces;     // STRIDE words each: start and end in the middle of the step in 2^-10 px, then their ways
  uint* of;        // a piece's instance
  uint* inst;      // INST words each
  uint* rows;      // a path-tile row's first path tile and how many
  uint* head;      // HEAD words of the frame, then by step: its first instance, how many, its level, none
  uint* level;     // by tile: the level that draws it; then by step and tile where its instances end, and before the first a 0; then those, the topmost first
  uint* pt;        // by path tile: pieces, cursor, winding, first
  int* segs;
  uint* sums;      // of blocks of path tiles; after them, how many tiles hold too much
  uint* tiles;     // by step and tile: what it is
  uint* lists;     // groups x, y, z, how many, tiles...
  uint* light;     // by pixel three sums in 2^-24 of a moment's light, 8 << level of them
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
#define gCodes asfloat(g.head[6])  // what one moment more or less may change a pixel by, in codes of 255; 0: whatever it is
#define gRoom g.head[7]
#define gParts g.head[12]  // TIMES: in how many steps the shutter is

// TIMES: a tile is drawn once a step, from the pieces that sweep it, and each of its pixels is averaged over the step by itself: at the
// times between which nothing in it changes but evenly, or, if they are many, at even times no more than half a pixel's way apart.
#ifndef TIMES
#define TIMES 0
#endif
#if TIMES
#define STRIDE 12u  // the middle, the way from the step's begin to its end, and the bend: at t from -1/2 to 1/2 a point is m + t w + t t b
#elif WAYS
#define STRIDE 8u
#else
#define STRIDE 4u
#endif
#define INST 12u   // tx0, ty0, bw, bh, first path tile, flags, step, colour (2^-24)
#define G 1024.0f
static const uint kFlat = 1u<<30, kEdged = 2u<<30, kWhat = 3u<<30;
uint2 instancesOf(uint i) { uint* ends = g.level+tilesX()*tilesY(); return uint2(ends[i],ends[i+1u]); }  // places in what follows
uint instanceAt(uint k) { return g.level[tilesX()*tilesY()*(1u+gSteps)+1u+k]; }
uint tilesX() { return (gWidth+15u)/16u; }
uint tilesY() { return (gHeight+15u)/16u; }

struct Piece {
  int4 m;   // about an origin
#if WAYS
  int4 w;
#endif
#if TIMES
  int4 b;
#endif
};
Piece pieceAt(int* p, int2 origin) {
  Piece s;
  s.m = int4(p[0],p[1],p[2],p[3])-origin.xyxy;
#if WAYS
  s.w = int4(p[4],p[5],p[6],p[7]);
#endif
#if TIMES
  s.b = int4(p[8],p[9],p[10],p[11]);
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
#if WAYS
  const float4 w = still ? float4(0.0f) : float4(p.w);
#else
  const float4 w = float4(0.0f);
#endif
#if TIMES
  const float4 u = still ? float4(0.0f) : float4(p.b);
#else
  const float4 u = float4(0.0f);
#endif
  s.h = max(0.5f*abs(w.xy)+0.25f*abs(u.xy),0.5f*abs(w.zw)+0.25f*abs(u.zw))+(still ? 1.0f : 16.0f);
  const float a = 0.5f*abs(s.d.x*w.y-s.d.y*w.x)+0.25f*abs(s.d.x*u.y-s.d.y*u.x), b = 0.5f*abs(s.d.x*w.w-s.d.y*w.z)+0.25f*abs(s.d.x*u.w-s.d.y*u.z);
  s.wide = s.d.y != 0.0f ? max(a,b)/abs(s.d.y)+(still ? 1.0f : 16.0f*(1.0f+abs(s.slope))) : 1e9f;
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

#if WAYS
// How many moments a tile needs: by tile, the most any border goes across itself in a step, as the power of two that leaves half a pixel.
float acrossAt(float4 m, float4 w, float2 at) {
  const float2 d = m.zw-m.xy;
  const float square = dot(d,d);
  if (square == 0.0f) return sqrt(max(dot(w.xy,w.xy),dot(w.zw,w.zw)));
  const float s = saturate(dot(at-m.xy,d)/square), a = d.x*w.y-d.y*w.x, b = d.x*w.w-d.y*w.z;
  return abs(a+s*(b-a))/sqrt(square);
}
float encodedAt(float l) { return l <= 0.0031308f ? 12.92f*l : 1.055f*pow(l,1.0f/2.4f)-0.055f; }
float decodedAt(float c) { return c <= 0.04045f ? c/12.92f : pow((c+0.055f)/1.055f,2.4f); }
// The most moments by what one of them can change: where a border passes, a pixel's light goes from one side's to the other's.
uint levelByColour(uint* box) {
  if (gCodes <= 0.0f) return 4u;
  uint l = 0u;
  for (; l<4u; ++l) {
    float most = 0.0f;
    for (uint k=0u; k<3u; ++k) {
      const float a = decodedAt(float(box[7u+k])/16777216.0f), b = decodedAt(float(g.head[8u+k])/16777216.0f), low = min(a,b);
      most = max(most,encodedAt(low+abs(a-b)/float(8u<<l))-encodedAt(low));
    }
    if (most*255.0f <= gCodes) break;
  }
  return l;
}
[shader("compute")] [numthreads(64,1,1)]
void reachTiles(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x;
  if (i >= gPieces) return;
  uint* box = g.inst+INST*g.of[i];
  const int tx0 = int(box[0]), ty0 = int(box[1]), bw = int(box[2]), bh = int(box[3]);
  const Piece p = pieceAt(g.pieces+STRIDE*i,int2(0));
  const float4 w = float4(p.w);
  // No tile can need more than the faster end goes, so what goes less than half a pixel ends here.
  const float most = max(dot(w.xy,w.xy),dot(w.zw,w.zw));
  if (most <= 0.25f*G*G) return;
  const uint cap = levelByColour(box);
  if (cap == 0u) return;
  const Sweep s = sweepOf(p,false);
  const float T = 16.0f*G;
  const int r0 = max(int(floor((min(s.m.y,s.m.w)-s.h.y)/T)),ty0), r1 = min(int(floor((max(s.m.y,s.m.w)+s.h.y)/T)),ty0+bh-1);
  for (int r=r0; r<=r1; ++r) {
    const float2 x = within(s,float(r)*T,float(r+1)*T);
    if (x.x > x.y) continue;
    const int c0 = max(int(floor(x.x/T)),tx0), c1 = min(int(floor(x.y/T)),tx0+bw-1);
    for (int c=c0; c<=c1; ++c) {
      const float2 at = float2(float(c),float(r))*T;
      const float far = max(max(max(acrossAt(s.m,w,at),acrossAt(s.m,w,at+float2(T,0.0f))),max(acrossAt(s.m,w,at+float2(0.0f,T)),acrossAt(s.m,w,at+T))),acrossAt(s.m,w,at+0.5f*T));
      const uint l = min(cap,far > 4.0f*G ? 4u : far > 2.0f*G ? 3u : far > G ? 2u : far > 0.5f*G ? 1u : 0u);
      if (l != 0u) InterlockedMax(g.tiles[uint(r)*tilesX()+uint(c)],l);
    }
  }
}
#endif

// ------------------------------------------------------------------ the bins
[shader("compute")] [numthreads(64,1,1)]
void clearTiles(uint3 id : SV_DispatchThreadID) {
  const uint i = 64u*64u*id.y+id.x;
  for (uint k=0u; k<16u; ++k) if (16u*i+k < gTiles) for (uint j=0u; j<4u; ++j) g.pt[4u*(16u*i+k)+j] = 0u;
  if (i == 0u) {
    g.lists[0] = 256u;
    g.lists[1] = g.lists[3] = 0u;
    g.lists[2] = 1u;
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
  bool edged = false;
  const uint2 those = instancesOf(i);
  for (uint k=those.x; k<those.y; ++k) {
    const uint of = instanceAt(k);
    uint* box = g.inst+INST*of;
    const int c = x-int(box[0]), r = y-int(box[1]);
    uint* pt = g.pt+4u*(box[4]+uint(r)*box[2]+uint(c));
    if (pt[0] != 0u) {
      edged = true;
    } else if ((box[5]&1u) != 0u ? (pt[2]&1u) != 0u : pt[2] != 0u) {
      what = kFlat|of;
      break;
    }
  }
  if (edged) {
    uint n;
    InterlockedAdd(g.lists[3],1u,n);
    InterlockedMax(g.lists[1],n/256u+1u);
    if (n < gRoom) g.lists[4u+n] = i;
    else if (n == gRoom) InterlockedAdd(g.sums[(gTiles+255u)/256u+1u],1u);
    what = kEdged;
  }
  g.tiles[i] = what;
}

// ------------------------------------------------------------------ the tiles that have an edge
#define EDGED 16u
#define ENTRIES 32u
#define SEGS 64u
groupshared uint sCut, sEdgedN, sBack, sBad;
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
uint3 lightOf(float3 c) { return uint3(float3(decoded(c.x),decoded(c.y),decoded(c.z))*16777216.0f+0.5f); }
void add(uint pixel, uint3 light) {
  InterlockedAdd(g.light[3u*pixel],light.x);
  InterlockedAdd(g.light[3u*pixel+1u],light.y);
  InterlockedAdd(g.light[3u*pixel+2u],light.z);
}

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

#if TIMES
#define EVENTS 14u
uint2 below(uint n) { return uint2(n >= 32u ? ~0u : (1u<<n)-1u,n >= 64u ? ~0u : n <= 32u ? 0u : (1u<<(n-32u))-1u); }
uint2 between(uint from, uint to) { return below(to)&~below(from); }
uint lowest(uint2 v) { return v.x != 0u ? firstbitlow(v.x) : 32u+firstbitlow(v.y); }
uint2 rest(uint2 v) { return v.x != 0u ? uint2(v.x&(v.x-1u),v.y) : uint2(0u,v.y&(v.y-1u)); }
// The pixel's middle from the line of a piece about its corner, px.
float apart(float4 p) {
  const float2 d = p.zw-p.xy, a = float2(0.5f)-p.xy;
  return (a.x*d.y-a.y*d.x)/max(length(d),1e-6f);
}
// Two pieces that share an end have it at the same place at every time, so in whole 2^-10 px.
float4 atTime(Piece p, float t, int2 corner) {
  const int s = int(round(t*4096.0f)), u = (s*s)>>12;
  return float4(p.m-corner.xyxy+((p.w*s)>>12)+((p.b*u)>>12))/G;
}
// Whether an end has passed the ray left of the pixel's corner since the middle of the step, and to which side: then what goes on from it,
// which may be no piece of this pixel's, turns the winding there.
float passed(float2 p, float2 m) {
  if ((p.y <= 0.0f) == (m.y <= 0.0f)) return 0.0f;
  return m.x-m.y*(p.x-m.x)/(p.y-m.y) < 0.0f ? (p.y <= 0.0f ? 1.0f : -1.0f) : 0.0f;
}
float endOf(float2 p, float2 m) { return (p.x < 0.0f && p.y > 0.0f ? saturate(1.0f-p.y) : 0.0f)+passed(p,m); }
float areaAt(float4 p, float4 m) {
  float a = endOf(p.zw,m.zw)-endOf(p.xy,m.xy);
  const bool up = p.y > p.w;
  const float4 q = up ? p.zwxy : p;
  const float ya = max(q.y,0.0f), yb = min(q.w,1.0f);
  if (ya < yb) {
    const float s = (q.z-q.x)/(q.w-q.y);
    a += (up ? -1.0f : 1.0f)*(yb-ya)*area_right(q.x+(ya-q.y)*s,q.x+(yb-q.y)*s);
  }
  return a;
}
// What each pixel asks for, and then the tile's lanes share: its pieces, its light at how many times (0 to 9 bits), its drawings (from 16)
// and, where they aren't even, the times between which it changes evenly, in 2^-12 of the step from its begin, and from bit 13 how many
// looks what lies before each takes: one where no edge lies in the pixel, two where one does, three where they meet.
groupshared uint2 sNear[256];
groupshared uint sAsks[256], sLight[768];
groupshared uint sWhen[256u*(EVENTS/2u)];
#define ASKS_EVEN 0x8000u
uint whenOf(uint pixel, uint k) { return sWhen[pixel*(EVENTS/2u)+(k>>1)]>>(16u*(k&1u))&0xffffu; }
uint looksFor(int edges) { return edges <= 0 ? 1u : edges == 1 ? 2u : 3u; }
struct Pixel {
  uint2 near;      // the pieces that sweep it
  uint edged, at;   // its drawings down to one that hides the rest, and its place in the tile
  int base(uint q) { return digit(uint(sWind[64u*q+(at>>2)]),at&3u); }  // the winding at the corner in the middle, less what those pieces have in it
  // Its light at a time of the step, as it is drawn at a moment (`crossed`: an edge lies in it).
  float3 light(float t, int2 corner, out bool crossed) {
    float3 sum = float3(0.0f);
    float left = 1.0f;
    uint touching = 0u;
    bool open = true;
    [loop] for (uint q=0u; q<edged && open; ++q) {
      float a = float(base(q));
      for (uint2 of = near&between(sFirst[q],sFirst[q+1u]); any(of != uint2(0u)); of = rest(of)) {
        const Piece s = sSeg[lowest(of)];
        a += areaAt(atTime(s,t,corner),float4(s.m-corner.xyxy)/G);
      }
      a = abs(a);
      if ((sEntry[q]>>31) != 0u) { a = a-2.0f*floor(0.5f*a); a = min(a,2.0f-a); }
      a = min(a,1.0f);
      if (a > 0.0005f && a < 0.9995f) ++touching;
      if (a <= 0.0005f) continue;
      sum += left*a*float3(colourOf(sEntry[q]&0xffffffu));
      left *= 1.0f-a;
      open = left > 0.0005f;
    }
    if (open) sum += left*float3(colourOf(sCut));
    crossed = touching != 0u;
    if (touching >= 2u) sum = byPlaces(t,corner);
    sum /= 16777216.0f;
    return float3(decoded(sum.x),decoded(sum.y),decoded(sum.z));
  }
  // Where two drawings' edges cross it: by the 64 places.
  float3 byPlaces(float t, int2 corner) {
    uint2 left = uint2(~0u);
    uint3 sum = uint3(0u);
    [loop] for (uint q=0u; q<=edged && any(left != uint2(0u)); ++q) {
      uint2 mask = uint2(~0u);
      if (q < edged) {
        Winding w;
        w.start();
        int n = base(q);
        for (uint2 of = near&between(sFirst[q],sFirst[q+1u]); any(of != uint2(0u)); of = rest(of)) {
          const Piece s = sSeg[lowest(of)];
          const float4 p = atTime(s,t,corner), m = float4(s.m-corner.xyxy)/G;
          n += int(passed(p.zw,m.zw)-passed(p.xy,m.xy));
          addStill(w,int4(round(p*G)));
        }
        mask = w.covered(n,sEntry[q]>>31);
      }
      mask &= left;
      left &= ~mask;
      sum += colourOf(q < edged ? sEntry[q]&0xffffffu : sCut)*(countbits(mask.x)+countbits(mask.y));
    }
    return float3(sum)/64.0f;
  }
};
#endif

[shader("compute")] [numthreads(256,1,1)]
void drawTiles(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint place = 256u*group.y+group.x;
  if (place >= min(g.lists[3],gRoom)) return;
  const uint i = g.lists[4u+place], n = tilesX()*tilesY(), v = i/n, tile = i%n;
  uint* step = g.head+HEAD+4u*v;
  const int2 at = int2(int(tile%tilesX()),int(tile/tilesX())), origin = at*(16*1024);
  const uint2 here = uint2(at)*16u+uint2(lid&15u,lid>>4);
  const bool shown = here.x < gWidth && here.y < gHeight;
  const uint mine = here.y*gWidth+here.x;
  if (lid == 0u) {
    uint edged = 0u, entries = 0u, total = 0u;
    sCut = 0xffffffu;
    sBad = 0u;
    const uint2 those = instancesOf(i);
    for (uint k=those.x; k<those.y; ++k) {
      const uint of = instanceAt(k);
      uint* box = g.inst+INST*of;
      const int c = at.x-int(box[0]), r = at.y-int(box[1]);
      uint* pt = g.pt+4u*(box[4]+uint(r)*box[2]+uint(c));
      if (pt[0] == 0u) {
        if ((box[5]&1u) != 0u ? (pt[2]&1u) == 0u : pt[2] == 0u) continue;
        sCut = of;
        break;
      }
      if (edged == EDGED || total+pt[0] > SEGS) { sBad = 1u; break; }
      sEntry[edged] = of|((box[5]&1u)<<31);
      sFirst[edged] = total;
      sWhere[edged] = pt[3];
      sK[edged] = int(pt[2]);
      total += pt[0];
      ++edged;
    }
    sFirst[edged] = total;
    sEdgedN = edged;
    sBack = 0u;
  }
  GroupMemoryBarrierWithGroupSync();
  if (sBad != 0u) {
    if (lid == 0u) InterlockedAdd(g.sums[(gTiles+255u)/256u+1u],1u);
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
#if TIMES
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
#if TIMES
  const uint r = lid>>4, c = lid&15u;
  const int2 corner = int2(int(c),int(r))<<10;
  uint2 near = uint2(0u);
  uint hides = edged;
  if (shown) for (uint j=0u; j<total; ++j) {
    const uint span = sSpan[16u*j+r];
    if (c >= ((span>>16)&255u) && c < (span>>24)) near[j>>5] |= 1u<<(j&31u);
  }
  float most = 0.0f;
  int when[EVENTS];
  [ForceUnroll] for (uint k=0u; k<EVENTS; ++k) when[k] = 0;
  uint many = 0u;
  int inside = 0;  // how many edges lie in the pixel at the step's begin
  for (uint q=0u; q<edged; ++q) {
    uint2 of = near&between(sFirst[q],sFirst[q+1u]);
    if (all(of == uint2(0u))) {
      const int base = digit(uint(sWind[64u*q+(lid>>2)]),lid&3u);
      if ((sEntry[q]>>31) != 0u ? (base&1) != 0 : base != 0) {  // what it hides doesn't count
        hides = q+1u;
        break;
      }
      continue;
    }
    int less = 0;
    for (; any(of != uint2(0u)); of = rest(of)) {
      const uint j = lowest(of);
      int by;
      crossesCorner(sSeg[j].m-corner.xyxy,by);
      less += by;
      // How far the pixel's middle is from the line, at the step's begin, its middle and its end.
      const float4 m = float4(sSeg[j].m-corner.xyxy)/G, w = float4(sSeg[j].w)/G, b = float4(sSeg[j].b)/G;
      const float2 d = m.zw-m.xy;
      const float size = length(d);
      if (size == 0.0f) continue;
      const float d0 = apart(m), dn = apart(m-0.5f*w+0.25f*b), dp = apart(m+0.5f*w+0.25f*b), d1 = dp-dn, d2 = 2.0f*(dp+dn)-4.0f*d0;
      most = max(most,abs(dp-d0)+abs(d0-dn));
      const float half = 0.5f*(abs(d.x)+abs(d.y))/size;
      if (abs(dn) < half+0.004f) ++inside;  // one that is just coming in may have no time of its own: one too many costs a look, one too few an edge
      // Where its line comes into the pixel or leaves it: `when` has the time and, in its last eight bits, 128 more than how many edges come.
      [ForceUnroll] for (uint root=0u; root<4u; ++root) {
        const float side = (root&1u) != 0u ? 1.0f : -1.0f, to = side*half-d0, under = d1*d1+4.0f*d2*to;
        if (under < 0.0f) continue;
        const float both = d1+(d1 < 0.0f ? -sqrt(under) : sqrt(under));
        if (root >= 2u && abs(d2) < 1e-3f) continue;
        const float time = root < 2u ? 2.0f*to/both : -both/(2.0f*d2);
        if (!(abs(time) < 0.5f)) continue;
        const int at = int(round(time*4096.0f)), comes = side*(d1+2.0f*d2*time) > 0.0f ? -1 : 1;
        if (many < EVENTS) {
          uint k = many;
          for (; k>0u && (when[k-1u]>>8) > at; --k) when[k] = when[k-1u];
          if (k > 0u && (when[k-1u]>>8) >= at-2) {  // one with the last: those after it go back
            when[k-1u] += comes;
            for (; k<many; ++k) when[k] = when[k+1u < EVENTS ? k+1u : k];
            continue;
          }
          when[k] = (at<<8)|(128+comes);
        }
        ++many;
      }
    }
    if (less != 0) InterlockedAdd(sWind[64u*q+(lid>>2)],-less*(1<<(8u*(lid&3u))));
  }
  // Even times lie .55 px of its way apart at most, and an edge that is slower than that gets two or three.
  const uint even = most <= 0.125f ? 1u : min(uint(ceil(1.0f+1.8f*most)),512u/gParts);
  bool evenly = even == 1u || many >= EVENTS;
  if (!evenly) [ForceUnroll] for (uint k=0u; k<EVENTS/2u; ++k) sWhen[lid*(EVENTS/2u)+k] = 0u;
  uint asks = even;
  if (!evenly) {
    uint looks = 0u, before = 0u;
    for (uint k=0u; k<many; ++k) {
      const uint n = looksFor(inside), packed = uint((when[k]>>8)+2048)|(n<<13);
      looks += n;
      if ((k&1u) == 0u) before = packed;
      if ((k&1u) != 0u || k+1u == many) sWhen[lid*(EVENTS/2u)+(k>>1)] = (k&1u) != 0u ? before|(packed<<16) : packed;
      inside += (when[k]&255)-128;
    }
    looks += looksFor(inside);
    evenly = looks > even;
    if (!evenly) asks = looks;
  }
  if (!shown) asks = 0u;
  sNear[lid] = near;
  sAsks[lid] = asks|(evenly ? ASKS_EVEN : 0u)|(hides<<16);
  [ForceUnroll] for (uint k=0u; k<3u; ++k) sLight[3u*lid+k] = 0u;
  sSum[lid] = asks;
  prefix(lid);
  const uint all_ = sSum[255];
  [loop] for (uint i_=lid; i_<all_; i_+=256u) {
    uint pixel = 0u;
    [ForceUnroll] for (uint step=128u; step!=0u; step>>=1u) if (sSum[pixel+step-1u] <= i_) pixel += step;
    const uint ask = sAsks[pixel], n = ask&0x7fffu, k = i_-(sSum[pixel]-n);
    float time = (float(k)+0.5f)/float(n)-0.5f, share = 1.0f/float(n);
    if ((ask&ASKS_EVEN) == 0u) {
      uint from = 0u, to = 4096u, looks = n, seen = 0u;
      for (uint e=0u; e<EVENTS; ++e) {
        const uint v = whenOf(pixel,e), these = v>>13;
        if (these == 0u) { looks = n-seen; break; }
        if (k < seen+these) { to = v&0x1fffu; looks = these; break; }
        seen += these;
        from = v&0x1fffu;
        looks = n-seen;
      }
      const uint which = k-seen;
      const float long_ = float(to-from)/4096.0f, x = looks == 1u ? 0.5f : looks == 2u ? (which == 0u ? 0.2113249f : 0.7886751f) : which == 0u ? 0.1127017f : which == 1u ? 0.5f : 0.8872983f;
      time = float(from)/4096.0f-0.5f+x*long_;
      share = long_*(looks == 1u ? 1.0f : looks == 2u ? 0.5f : which == 1u ? 4.0f/9.0f : 5.0f/18.0f);
    }
    Pixel p;
    p.near = sNear[pixel];
    p.edged = ask>>16;
    p.at = pixel;
    bool crossed;
    const uint3 light = uint3(p.light(time,int2(int(pixel&15u),int(pixel>>4))<<10,crossed)*(share*16777216.0f)+0.5f);
    InterlockedAdd(sLight[3u*pixel],light.x);
    InterlockedAdd(sLight[3u*pixel+1u],light.y);
    InterlockedAdd(sLight[3u*pixel+2u],light.z);
  }
  GroupMemoryBarrierWithGroupSync();
  if (shown) add(mine,uint3(sLight[3u*lid],sLight[3u*lid+1u],sLight[3u*lid+2u]));
}
#else
  // A lane a pixel, from the front: those that no edge meets are done. What a drawing covers all the time hides what is behind.
  {
    const uint r = lid>>4, c = lid&15u;
    const int2 corner = int2(int(c),int(r))<<10;
    bool met = false, found = false;
    uint front = sCut;
    for (uint q=0u; q<edged; ++q) {
      bool touched = false;
      for (uint j=sFirst[q]; j<sFirst[q+1u]; ++j) {
        const uint span = sSpan[16u*j+r];
        touched = touched || (c >= (span&255u) && c < ((span>>8)&255u));
      }
      met = met || (touched && !found);
      if (touched) continue;
      const int w = digit(uint(sWind[64u*q+4u*r+(c>>2)]),c&3u);
      if ((sEntry[q]>>31) != 0u ? (w&1) != 0 : w != 0) {
        if (!found) front = sEntry[q]&0xffffffu;
        found = true;
        break;
      }
    }
    if (met) {
      uint slot;
      InterlockedAdd(sBack,1u,slot);
      sList[255u-slot] = lid;
    } else if (shown) add(mine,lightOf(float3(colourOf(front))/16777216.0f));
  }
  GroupMemoryBarrierWithGroupSync();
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
    const uint2 to = uint2(at)*16u+uint2(c,r);
    if (to.x < gWidth && to.y < gHeight) add(to.y*gWidth+to.x,lightOf(touching >= 2u ? float3(sum)/(16777216.0f*64.0f) : one/16777216.0f));
  }
}
#endif

// ------------------------------------------------------------------ the steps' mean
groupshared uint3 sFlat;  // of the moments at which the tile is one colour
[shader("compute")] [numthreads(16,16,1)]
void foldSteps(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint tile = group.y*tilesX()+group.x, level = g.level[tile], many = TIMES != 0 ? gParts : 8u<<level, first = 8u*((1u<<level)-1u);
  if (lid == 0u) sFlat = uint3(0u);
  GroupMemoryBarrierWithGroupSync();
  for (uint k=lid; k<many; k+=256u) {
    const uint what = g.tiles[(first+k)*tilesX()*tilesY()+tile];
    if ((what&kWhat) != kFlat) continue;
    const uint3 c = lightOf(float3(colourOf(what&0xffffffu))/16777216.0f);
    InterlockedAdd(sFlat.x,c.x);
    InterlockedAdd(sFlat.y,c.y);
    InterlockedAdd(sFlat.z,c.z);
  }
  GroupMemoryBarrierWithGroupSync();
  if (id.x < gWidth && id.y < gHeight) {
    const uint at = id.y*gWidth+id.x;
    const float3 sum = float3(sFlat+uint3(g.light[3u*at],g.light[3u*at+1u],g.light[3u*at+2u]))/(16777216.0f*float(many));
    const float3 e = float3(encoded(sum.x),encoded(sum.y),encoded(sum.z));
    g.picture[2u*at] = uint(e.x*65535.0f+0.5f)|(uint(e.y*65535.0f+0.5f)<<16);
    g.picture[2u*at+1u] = uint(e.z*65535.0f+0.5f);
  }
}
