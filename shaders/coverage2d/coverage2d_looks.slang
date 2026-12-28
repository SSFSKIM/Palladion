// Of a sweep (bin_layout.h, "Sweeps"): each look is the picture of its pixel at one instant, every drawing, group, mask and blend of it, by
// the levels' own bodies with covers that are worked out from the outlines' pieces where they are then. The looks are added up as
// light, and `looksMean` leaves each pixel their mean. A pixel that shows one value all the while keeps that value's very record.
import palladion.gpu.push;
#define PAINTS 1
#define LOOKS 1
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"
struct Looks {
  uint* constants;
  uint* work;
  uint* paints;    // the draws, as the paint table
  uint4* pixels;   // the overlay's, 256 a tile, all opaque
  uint4* records;
  uint4* places;
  uint* cover;
  uint2* looks;
  uint* sums;
  uint* report;
  [MayBeNull] uint64_t* products;
  uint width, height;
  uint points, base, ends;  // as in Compose (coverage2d_compose.slang)
  uint list;       // of the looks, SW_*; for the mean by how many words a part's report lies behind the last one's
  uint parts;      // of the shutter
  uint zero;
};
[[vk::push_constant]] ConstantBuffer<Looks> g;
#define gWork g.work
#define gCover g.cover
uint cU(uint i) { return g.constants[i]; }
uint at(uint region, uint stride, uint i, uint j) { return cU(C_REG+2u*region)+i*stride+j; }
uint2 pixelOf(uint tile, uint q) {
  const uint across = (g.width+15u)/16u;
  return uint2(tile%across,tile/across)*16u+uint2(q&15u,q>>4);
}
#include "coverage2d_compose.slang"
#include "coverage2d_bin_float.slang"
#include "coverage2d_grid.slang"
#define G2_AREA_UNIT (65536 / G2_GRID)
#include "coverage2d_meeting.slang"
#include "coverage2d_covers_at.slang"

bool failed(uint* report, uint but = 0u) {
  uint e = report[K_ERROR+5]&~but;
  [ForceUnroll] for (uint i=0u; i<5u; ++i) e |= report[K_ERROR+i];
  return e != 0u;
}
groupshared bool sRefused;
bool refused(uint lid, uint but = 0u) {
  if (lid == 0u) sRefused = failed(g.report,but);
  GroupMemoryBarrierWithGroupSync();
  return sRefused;
}

// Where the points of a piece are at `t` 2^-12 from the middle of the part, about the pixel's corner. Two pieces that share an end have it
// at the same place at every time, so in whole 2^-10 px.
int4 share_of(int4 v, int t) { return select(abs(v) < int4(1<<19),(v*t)>>12,((v>>6)*t)>>6); }
int4 at_time(Swept p, int t) { return p.m+share_of(p.w,t)+share_of(p.b,(t*t)>>12); }
// Whether an end has passed the ray left of the pixel's corner since the middle of the part, and to which side: then what goes on from it,
// which may be no piece near the pixel, turns the winding there.
float passed(float2 p, float2 m) {
  if ((p.y <= 0.0f) == (m.y <= 0.0f)) return 0.0f;
  return m.x-m.y*(p.x-m.x)/(p.y-m.y) < 0.0f ? (p.y <= 0.0f ? 1.0f : -1.0f) : 0.0f;
}
float end_of(float2 p, float2 m) { return (p.x < 0.0f && p.y > 0.0f ? saturate(1.0f-p.y) : 0.0f)+passed(p,m); }
float right_of_line(float xa, float xb) {  // of a strip of the pixel, what lies right of a line from xa to xb
  const float u0 = 1.0f-xa, u1 = 1.0f-xb, du = u1-u0;
  if (abs(du) < 1e-6f) return saturate(0.5f*(u0+u1));
  const float F1 = u1 <= 0.0f ? 0.0f : (u1 >= 1.0f ? u1-0.5f : (0.5f*u1)*u1), F0 = u0 <= 0.0f ? 0.0f : (u0 >= 1.0f ? u0-0.5f : (0.5f*u0)*u0);
  return (F1-F0)/du;
}
// A piece's part of the winding's mean over the pixel, px.
float area_at(float4 p, float4 m) {
  float a = end_of(p.zw,m.zw)-end_of(p.xy,m.xy);
  const bool up = p.y > p.w;
  const float4 q = up ? p.zwxy : p;
  const float ya = max(q.y,0.0f), yb = min(q.w,1.0f);
  if (ya < yb) {
    const float s = (q.z-q.x)/(q.w-q.y);
    a += (up ? -1.0f : 1.0f)*(yb-ya)*right_of_line(q.x+(ya-q.y)*s,q.x+(yb-q.y)*s);
  }
  return a;
}
// The winding at the 64 places, bit by bit, modulo 64.
struct Winding {
  uint2 plane[6];
  [mutating] void start() { [ForceUnroll] for (uint b=0u; b<6u; ++b) plane[b] = uint2(0u); }
  [mutating] void add(uint2 carry, uint2 flip) {  // one more, or one less where flip is set
    [ForceUnroll] for (uint b=0u; b<6u; ++b) {
      const uint2 c = (plane[b]^flip)&carry;
      plane[b] ^= carry;
      carry = c;
    }
  }
  // A piece's part of it against that at the corner.
  [mutating] void add(int4 p) {
    const Line l = line_of(p);
    const int64_t e = -int64_t(l.xt)*int64_t(l.dy)+int64_t(l.yt)*int64_t(l.dx);
    const int n = -int(clamp((e+7)>>3,int64_t(-(1<<30)),int64_t(1<<30)));
    uint2 right = uint2(0u);
    [ForceUnroll] for (uint k=0u; k<64u; ++k) {
      const uint s = uint(n+kG2SampleY[k]*l.dx-kG2SampleX[k]*l.dy)>>31;
      if (k < 32u) right.x |= s<<k;
      else right.y |= s<<(k-32u);
    }
    const uint64_t c = (uint64_t(right.x)|(uint64_t(right.y)<<32))&rowsAbove(l.yt+l.dy)&~rowsAbove(l.yt);
    add(uint2(uint(c),uint(c>>32)),l.dir < 0 ? ~0u : 0u);
    if (p.x < 0 && p.y > 0) { const uint64_t q = ~rowsAbove(p.y); add(uint2(uint(q),uint(q>>32)),~0u); }
    if (p.z < 0 && p.w > 0) { const uint64_t q = ~rowsAbove(p.w); add(uint2(uint(q),uint(q>>32)),0u); }
  }
  uint2 covered(int base, uint rule) {
    if (rule != 0u) return plane[0]^((base&1) != 0 ? ~0u : 0u);
    uint2 m = uint2(0u);
    [ForceUnroll] for (uint b=0u; b<6u; ++b) m |= plane[b]^(((-base)>>b&1) != 0 ? ~0u : 0u);
    return m;
  }
};

// The entries of a held tile at an instant. PLACES: by the 64 of them, for a pixel that several edges cross.
struct At<let PLACES : bool> : IWalk {
  uint* steps;
  uint* layers;
  uint* clips;
  uint n, layer, q;
  int2 corner;
  int time;
  uint touched;  // how many of its drawings' edges lie in the pixel
  uint area;
  uint2 mask;

  __init(uint held, uint q_, uint2 pixel, uint start, uint start_layer, uint time_) {
    const uint h = at(R_HELD,G2_HELD_WORDS,held,0u), all_ = gWork[h+2u]&0xffffu;
    uint* list = gWork+cU(C_REG+2u*R_STEPS)+gWork[h+1u];
    layers = list+all_;
    clips = layers+2u*(gWork[h+3u]&0xffffu);
    steps = list+start;
    n = all_-start;
    layer = start_layer;
    q = q_;
    corner = int2(pixel)*1024;
    time = int(time_)-2048;
    touched = 0u;
    area = 0u;
    mask = uint2(0u);
  }
  uint count() { return n; }
  uint entryAt(uint j) { return steps[j]; }
  uint coverOf(uint hit) { return area; }
  uint2 maskOf(uint hit) { return mask; }
  Row row(uint entry) { return rowOf(entry); }
  [mutating] uint next(uint entry) {
    if ((entry>>31) == 0u) return 1u;
    uint of = layers[2u*layer], clip = layers[2u*layer+1u];
    ++layer;
    uint sources = 0u;
    bool moving = false, in_ = true;
    mask = uint2(~0u);
    [loop] for (; ; ) {
      if (of != G2_NONE) {
        const Near near = near_at(of,q);
        if (near.touched) {
          const uint head = gCover[near.at_], rule = gCover[near.raw+24u]>>31;
          const int base = int(head<<8)>>8;
          Pieces pieces = Pieces(near);
          uint* p;
          if ((head&SW_MOVES) == 0u) {  // as in a still picture
            Meeting m;
            m.start(Meeting.less(base));
            [loop] while (pieces.next(p)) m.add(piece_at(p,corner).m,int2(0));
            const Sampled v = m.done(rule,int2(0));
            area = v.area&0x1ffffu;
            mask &= v.mask;
            ++sources;
          } else if (PLACES) {
            Winding w;
            w.start();
            int turned = base;
            [loop] while (pieces.next(p)) {
              const Swept s = piece_at(p,corner);
              const int4 now = at_time(s,time);
              const float4 is = float4(now), was = float4(s.m);
              turned += int(passed(is.zw,was.zw)-passed(is.xy,was.xy));
              w.add(now);
            }
            mask &= w.covered(turned,rule);
            ++sources;
          } else {
            int sum = base*(1<<20);  // in whole numbers, for the pieces come in any order
            [loop] while (pieces.next(p)) {
              const Swept s = piece_at(p,corner);
              sum += int(round(area_at(float4(at_time(s,time))*(1.0f/1024.0f),float4(s.m)*(1.0f/1024.0f))*1048576.0f));
            }
            float a = float(abs(sum))*(1.0f/1048576.0f);
            if (rule != 0u) {
              a = a-2.0f*floor(0.5f*a);
              a = min(a,2.0f-a);
            }
            if (a <= 0.0005f) in_ = false;
            else if (a < 0.9995f) {
              area = uint(a*65536.0f+0.5f);
              moving = true;
              ++sources;
            }
          }
        } else in_ = near.in_;
      }
      if (clip == G2_NONE || !in_) break;
      of = clips[2u*clip];
      clip = clips[2u*clip+1u];
    }
    if (!in_) return 0u;
    if (sources == 0u) return 1u;
    ++touched;
    if (PLACES) return 2u;
    if (sources > 1u) {
      if (moving) ++touched;  // which the places tell
      area = bitsOf(mask)*1024u;
    }
    return 2u;
  }
};

float light_of(float c) { return c <= 0.04045f ? c*(1.0f/12.92f) : pow((c+0.055f)*(1.0f/1.055f),2.4f); }
float code_of(float l) { return l <= 0.0031308f ? 12.92f*l : 1.055f*pow(l,1.0f/2.4f)-0.055f; }
float3 light_of(uint3 c) {
  const float3 v = float3(c)*(((g.base&COMPOSE_ABOVE) != 0u ? float(1u<<ABOVE_BITS) : 1.0f)*asfloat(0x33800000u));
  return float3(light_of(v.x),light_of(v.y),light_of(v.z));
}
uint4 fixed_of(float3 light) {
  const float3 v = float3(code_of(light.x),code_of(light.y),code_of(light.z))*(16777216.0f/((g.base&COMPOSE_ABOVE) != 0u ? float(1u<<ABOVE_BITS) : 1.0f));
  return uint4(uint3(v+0.5f),kOne);
}
uint mark_of(uint2 y5) {  // of a value, never 0
  uint h = (y5.x^(y5.y*0x9e3779b9u))*0x85ebca6bu;
  h ^= h>>13;
  h = (h+y5.y)*0xc2b2ae35u;
  h ^= h>>16;
  return (h&0x7fffffffu)|1u;
}
// Adds a value that counts `share` to the sums at `to`, and marks them. `whole`: it is the only one of its part.
void add(uint* to, uint mark, uint4 color, float share, bool whole, uint2 y5) {
  const uint3 light = uint3(light_of(color.xyz)*(share*SW_LIGHT)+0.5f);
  InterlockedAdd(to[0],light.x);
  InterlockedAdd(to[1],light.y);
  InterlockedAdd(to[2],light.z);
  if (!whole) {
    InterlockedOr(to[3],SW_VARIES);
    return;
  }
  uint was;
  InterlockedCompareExchange(to[3],0u,mark,was);
  if (was != 0u && was != mark) InterlockedOr(to[3],SW_VARIES);
}
uint* sums_of(uint tile, uint q) { return g.sums+SW_TILE_SUMS*cU(C_TX)*cU(C_TY)+SW_PIXEL_SUMS*(256u*tile+q); }
void leave(uint tile, uint q, uint4 color, float4 keep, uint counts) {
  const uint2 y5 = recordOf(color,keep).xy;
  const bool whole = counts == 4096u;
  if (whole) ((uint2*)(g.pixels+256u*tile))[q] = y5;
  add(sums_of(tile,q),mark_of(y5),color,float(counts)/float(4096u*g.parts),whole,y5);
}

struct Look {
  uint held, q, start, layer, time, counts, tile;
  uint2 pixel;
  bool sampled;
  __init(uint2 w) {
    held = w.x&0xffffu;
    q = (w.x>>16)&255u;
    start = w.x>>24;
    time = w.y&4095u;
    counts = (w.y>>12)&0x1fffu;
    layer = w.y>>25;
    const uint h = at(R_HELD,G2_HELD_WORDS,held,0u);
    tile = gWork[h];
    sampled = (gWork[h+2u]&H_SAMPLED) != 0u;
    pixel = pixelOf(tile,q);
  }
};
uint2 look_at(uint list, uint i) {
  const uint first = (list&SW_DRAWN) != 0u ? cU(C_PROMISE+B_LOOKS) : 0u, room = cU(C_PROMISE+B_LOOKS+(list&SW_DRAWN));
  return g.looks[first+((list&SW_MANY) != 0u ? room-1u-i : i)];
}
groupshared uint sLeft, sBase;

// The looks at which at most one edge lies in the pixel. The others go on to the next list.
void looks<let DRAWN : bool>(uint group, uint lid) {
  if (refused(lid,SW_LOOKS)) return;
  const uint list = DRAWN ? SW_DRAWN : 0u, i = SW_LANES*group+lid;
  uint2 word = uint2(0u);
  bool left = false;
  if (lid == 0u) sLeft = 0u;
  GroupMemoryBarrierWithGroupSync();
  if (i < gCover[SW_COUNTS+list]) {
    word = look_at(list,i);
    const Look l = Look(word);
    At<false> w = At<false>(l.held,l.q,l.pixel,l.start,l.layer,l.time);
    Shown s;
    if (DRAWN) s = levelsPixel<At<false>, kMostBelow, true, true>(w,l.pixel);
    else s = edgedPixel(w,l.pixel);
    left = w.touched >= (l.sampled ? 1u : 2u);
    if (!left) leave(l.tile,l.q,s.color,s.at.keep,l.counts);
  }
  uint mine = 0u;
  if (left) InterlockedAdd(sLeft,1u,mine);
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u && sLeft != 0u) {
    const uint pool = B_LOOKS+list, room = cU(C_PROMISE+pool);
    uint was, first;
    InterlockedAdd(g.report[K_PAIRS+2u*pool+1u],sLeft,was);
    InterlockedAdd(g.report[SW_MANY_ARGS+4u*list+3u],sLeft,first);
    if (was+sLeft <= room) {
      InterlockedMax(g.report[SW_MANY_ARGS+4u*list],(first+sLeft+SW_LANES_MANY-1u)/SW_LANES_MANY);
      sBase = first;
    } else {
      InterlockedOr(g.report[K_ERROR+5],SW_LOOKS);
      sBase = G2_NONE;
    }
  }
  GroupMemoryBarrierWithGroupSync();
  if (!left || sBase == G2_NONE) return;
  const uint first = DRAWN ? cU(C_PROMISE+B_LOOKS) : 0u, room = cU(C_PROMISE+B_LOOKS+list);
  g.looks[first+room-1u-(sBase+mine)] = word;
}
[shader("compute")] [numthreads(SW_LANES,1,1)]
void looks_plain(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) { looks<false>(group.x,lid); }
[shader("compute")] [numthreads(SW_LANES,1,1)]
void looks_drawn(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) { looks<true>(group.x,lid); }

// And those at which several do, by the 64 places.
void looks_many<let DRAWN : bool>(uint group, uint lid) {
  if (refused(lid)) return;
  const uint kind = DRAWN ? SW_DRAWN : 0u, list = kind|SW_MANY, n = g.report[SW_MANY_ARGS+4u*kind+3u];
  for (uint i=SW_LANES_MANY*group+lid, k=0u; k<SW_LANES_MANY/32u && i<n; ++k, i+=32u) {
    const Look l = Look(look_at(list,i));
    At<true> w = At<true>(l.held,l.q,l.pixel,l.start,l.layer,l.time);
    Shown s;
    if (DRAWN) s = levelsComplexPixel<At<true>, kMostBelow, true, true>(w,l.pixel);
    else s = complexPixel(w,l.pixel);
    leave(l.tile,l.q,s.color,s.at.keep,l.counts);
  }
}
[shader("compute")] [numthreads(32,1,1)]
void looks_plain_many(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) { looks_many<false>(group.x,lid); }
[shader("compute")] [numthreads(32,1,1)]
void looks_drawn_many(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) { looks_many<true>(group.x,lid); }

// The tiles of one value in this part, a lane each.
[shader("compute")] [numthreads(64,1,1)]
void looks_values(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint slot = 64u*group.x+lid;
  if (failed(g.report) || slot >= g.report[K_PAIRS+2u*B_HELD+1u]) return;
  const uint h = at(R_HELD,G2_HELD_WORDS,slot,0u), tile = gWork[h], what = gWork[h+2u];
  if ((what&H_VALUE) == 0u) return;
  const Shown s = valueOf(gWork+cU(C_REG+2u*R_STEPS)+gWork[h+1u],what&0xffffu,tile);
  const uint4 y5 = recordOf(s.color,s.at.keep);
  g.records[tile] = y5;
  add(g.sums+SW_TILE_SUMS*tile,mark_of(y5.xy),s.color,1.0f/float(g.parts),true,y5.xy);
}

// A group of 256 a tile; `clear` of them all first, once.
[shader("compute")] [numthreads(64,1,1)]
void looks_clear(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {  // the tiles' own words, before any part
  const uint tile = 64u*group.x+lid;
  if (tile < cU(C_TX)*cU(C_TY)) [ForceUnroll] for (uint k=0u; k<SW_TILE_SUMS; ++k) g.sums[SW_TILE_SUMS*tile+k] = 0u;
}
[shader("compute")] [numthreads(256,1,1)]
void looks_clear_pixels(uint3 group : SV_GroupID, uint q : SV_GroupIndex) {  // and those of the pixels that have looks
  if (g.sums[SW_TILE_SUMS*group.x+4u] == 0u) return;
  *(uint4*)sums_of(group.x,q) = uint4(0u);
}
[shader("compute")] [numthreads(256,1,1)]
void looks_mean(uint3 group : SV_GroupID, uint q : SV_GroupIndex) {
  const uint tile = group.x;
  uint* all_ = g.sums+SW_TILE_SUMS*tile;
  const uint4 of_tile = uint4(all_[0],all_[1],all_[2],all_[3]);
  bool bad = false;
  for (uint p=0u; p<g.parts; ++p) bad = bad || failed(g.report+p*g.list);
  if (bad) {  // then the frame is drawn again; what reads the picture meanwhile finds a value in every tile
    if (q == 0u) g.records[tile] = uint4(0u);
    return;
  }
  if (all_[4] == 0u) {
    if (q == 0u && (of_tile.w&SW_VARIES) != 0u) g.records[tile] = recordOf(fixed_of(float3(of_tile.xyz)*(1.0f/SW_LIGHT)),float4(0.0f));
    return;
  }
  if (q == 0u) g.records[tile] = uint4(OVERLAY_OPAQUE,256u*tile,0u,0u);
  const uint4 own = *(uint4*)sums_of(tile,q);
  if (((own.w|of_tile.w)&SW_VARIES) == 0u && (of_tile.w == 0u || of_tile.w == own.w)) return;
  ((uint2*)(g.pixels+256u*tile))[q] = recordOf(fixed_of(float3(own.xyz+of_tile.xyz)*(1.0f/SW_LIGHT)),float4(0.0f)).xy;
}
