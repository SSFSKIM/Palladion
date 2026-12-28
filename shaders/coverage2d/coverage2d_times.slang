// Of a sweep (bin_layout.h, "Sweeps"): each pixel finds the times of its part of the shutter at which a line of an outline comes into it
// or leaves it. Between two of them it changes evenly, so few looks say its mean: one where no edge lies in it, two where one
// does, three where several do. A pixel that too many pass is looked at in even times, so close that no edge goes far between two.
// The looks go to the lists of the kernels that composite (coverage2d_looks.slang), each with what it counts.
#define PAST SW_TIMES
#include "coverage2d_groups_common.slang"
#define gCover g.cover
#include "coverage2d_covers_at.slang"
#define gLooks ((uint2*)g.pixels)
#define gSums ((uint*)g.tiles)

groupshared uint2 sSums[256], sSixteens[16], sBase;
uint2 before_mine(uint2 v, uint lid, out uint2 total) {
  sSums[lid] = v;
  GroupMemoryBarrierWithGroupSync();
  const uint row = lid>>4, col = lid&15u;
  uint2 before = uint2(0u);
  [ForceUnroll] for (uint c=0u; c<15u; ++c) if (c < col) before += sSums[16u*row+c];
  if (col == 15u) sSixteens[row] = before+v;
  GroupMemoryBarrierWithGroupSync();
  total = uint2(0u);
  [ForceUnroll] for (uint r=0u; r<16u; ++r) {
    if (r < row) before += sSixteens[r];
    total += sSixteens[r];
  }
  return before;
}

float apart(float4 p) {  // the pixel's middle from the line, px
  const float2 d = p.zw-p.xy, a = float2(0.5f)-p.xy;
  return (a.x*d.y-a.y*d.x)/max(length(d),1e-6f);
}
struct Times {
  int when[SW_EVENTS];  // the time << 8 | 128 more than how many edges come then
  uint many;
  int inside;           // how many lie in the pixel at the part's begin
  float most;           // the furthest that a line goes across itself, px
  [mutating] void start() {
    [ForceUnroll] for (uint k=0u; k<SW_EVENTS; ++k) when[k] = 0;
    many = 0u;
    inside = 0;
    most = 0.0f;
  }
  // Those of one 2^-9 of the part are one, at the earliest of their times: where two lines meet, one comes as the other leaves. The
  // pieces come in any order, and what they leave here must not tell which it was.
  [mutating] void put(int time, int comes) {
    uint k = 0u;
    for (; k<min(many,SW_EVENTS); ++k) {
      if ((when[k]>>11) != (time>>3)) continue;
      when[k] = (min(when[k]>>8,time)<<8)|((when[k]&255)+comes);
      return;
    }
    if (many < SW_EVENTS) {
      for (k=many; k>0u && (when[k-1u]>>8) > time; --k) when[k] = when[k-1u];
      when[k] = (time<<8)|(128+comes);
    }
    ++many;
  }
  [mutating] void add(Swept p) {
    const float4 m = float4(p.m)*(1.0f/1024.0f), w = float4(p.w)*(1.0f/1024.0f), b = float4(p.b)*(1.0f/1024.0f);
    const float2 d = m.zw-m.xy;
    const float size = length(d);
    if (size == 0.0f) return;
    // How far the pixel's middle is from the line at the part's begin, its middle and its end.
    const float d0 = apart(m), dn = apart(m-0.5f*w+0.25f*b), dp = apart(m+0.5f*w+0.25f*b), d1 = dp-dn, d2 = 2.0f*(dp+dn)-4.0f*d0;
    most = max(most,abs(dp-d0)+abs(d0-dn));
    const float half_ = 0.5f*(abs(d.x)+abs(d.y))/size;
    if (abs(dn) < half_+0.004f) ++inside;  // one that is just coming in may have no time of its own: one too many costs a look, one too few an edge
    // One that turns back in the pixel is a time too: its light, which goes by more than the square of the cover, is no even way there.
    const float turn = -0.5f*d1/d2;
    if (abs(d2) > 0.4f && abs(turn) < 0.5f && abs(d0+0.5f*d1*turn) < half_) put(int(round(turn*4096.0f)),0);
    [ForceUnroll] for (uint root=0u; root<4u; ++root) {
      const float side = (root&1u) != 0u ? 1.0f : -1.0f, to = side*half_-d0, under = d1*d1+4.0f*d2*to;
      if (under < 0.0f) continue;
      const float both = d1+(d1 < 0.0f ? -sqrt(under) : sqrt(under));
      if (root >= 2u && abs(d2) < 1e-3f) continue;
      const float time = root < 2u ? 2.0f*to/both : -both/(2.0f*d2);
      if (!(abs(time) < 0.5f)) continue;
      put(int(round(time*4096.0f)),side*(d1+2.0f*d2*time) > 0.0f ? -1 : 1);
    }
  }
  // Of one path near the pixel.
  [mutating] void add(Near n, int2 corner) {
    Pieces pieces = Pieces(n);
    uint* p;
    [loop] while (pieces.next(p)) add(piece_at(p,corner));
  }
};
uint looks_for(int edges) { return edges <= 0 ? 1u : edges == 1 ? 2u : 3u; }

[shader("compute")]
[numthreads(256,1,1)]
void lookTimes(uint3 group : SV_GroupID, uint lid : SV_GroupIndex) {
  if (refused(lid)) return;
  const uint h = at(R_HELD,G2_HELD_WORDS,group.x,0u), tile = gWork[h], what = gWork[h+2u];
  if ((what&H_VALUE) != 0u) return;
  const uint n = what&0xffffu, layers_n = gWork[h+3u]&0xffffu, clips_n = gWork[h+3u]>>16;
  uint* steps = gWork+regOff(R_STEPS)+gWork[h+1u];
  uint* layers = steps+n;
  uint* clips = layers+2u*layers_n;
  uint* covers = gWork+at(R_COVERS,G2_COVER_WORDS,0u,0u);
  if (lid == 0u) gSums[SW_TILE_SUMS*tile+4u] = 1u;
  const uint2 p = pixelOf(tile,lid);
  const bool shown = p.x < g.width && p.y < g.height;
  const int2 corner = int2(p)*1024;
  // From the last draw that hides all below it, or the first.
  uint start = 0u, start_layer = 0u, touched = 0u, depth = 0u, layer = 0u;
  if (shown) for (uint i=0u; i<n; ++i) {
    const uint e = steps[i];
    if ((e>>30) == 3u) {
      const uint kind = (e>>28)&3u;
      depth += kind == 0u ? 1u : kind == 2u ? ~0u : 0u;
      continue;
    }
    if ((e>>31) == 0u) continue;
    const uint own = layers[2u*layer];
    uint clip = layers[2u*layer+1u];
    bool in_ = true, near = false;
    for (uint of = own; ; ) {
      if (of != G2_NONE) {
        const Near at_ = near_at(of,lid);
        near = near || at_.touched;
        in_ = in_ && (at_.in_ || at_.touched);
      }
      if (clip == G2_NONE || !in_) break;
      of = clips[2u*clip];
      clip = clips[2u*clip+1u];
    }
    if (in_ && !near && depth == 0u && own != G2_NONE && (covers[G2_COVER_WORDS*own]&G2_COVER_OPAQUE) != 0u && i < 256u && layer < 128u) {
      start = i;
      start_layer = layer;
      touched = 0u;
    }
    if (in_ && near) ++touched;
    ++layer;
  }
  Times t;
  t.start();
  bool moves = false;
  if (shown && touched != 0u) {
    layer = start_layer;
    for (uint i=start; i<n; ++i) {
      if ((steps[i]>>30) == 3u || (steps[i]>>31) == 0u) continue;
      const uint own = layers[2u*layer];
      ++layer;
      if (own == G2_NONE) continue;
      const Near at_ = near_at(own,lid);
      if (!at_.touched || (gCover[at_.at_]&SW_MOVES) == 0u) continue;
      moves = true;
      t.add(at_,corner);
    }
    for (uint c=0u; c<clips_n; ++c) {
      const Near at_ = near_at(clips[2u*c],lid);
      if (!at_.touched || (gCover[at_.at_]&SW_MOVES) == 0u) continue;
      moves = true;
      t.add(at_,corner);
    }
  }
  const uint parts = cU(C_PARTS), kind = (what>>28)&3u;
  const bool sampled = (what&H_SAMPLED) != 0u, several = !moves && touched >= (sampled ? 1u : 2u);
  // Even times lie .55 px of its way apart at most, and an edge that is slower than that gets two or three.
  uint even = t.most <= 0.125f ? 1u : min(uint(ceil(1.0f+1.8f*t.most)),SW_MOST_LOOKS/parts), looks = 0u;
  bool evenly = even == 1u || t.many >= SW_EVENTS;
  if (!evenly) {
    int inside = t.inside;
    looks = looks_for(inside);
    for (uint k=0u; k<t.many; ++k) {
      inside += (t.when[k]&255)-128;
      looks += looks_for(inside);
    }
    evenly = looks > even;
  }
  if (evenly) looks = even;
  if (!shown) looks = 0u;
  uint2 total;
  const uint2 mine = before_mine(several ? uint2(0u,looks) : uint2(looks,0u),lid,total);
  const uint drawn = kind != 0u ? SW_DRAWN : 0u, pool = B_LOOKS+drawn, room = cU(C_PROMISE+pool);
  if (lid == 0u) {
    uint2 base = uint2(0u);
    uint was;
    InterlockedAdd(gCtr[found(pool)],total.x+total.y,was);
    bool fits = was+total.x+total.y <= room;
    if (total.x != 0u) InterlockedAdd(gCover[SW_COUNTS+drawn],total.x,base.x);
    if (total.y != 0u) InterlockedAdd(gCtr[SW_MANY_ARGS+4u*drawn+3u],total.y,base.y);
    if (fits) {
      if (total.x != 0u) InterlockedMax(gCover[3u*drawn],(base.x+total.x+SW_LANES-1u)/SW_LANES);
      if (total.y != 0u) InterlockedMax(gCtr[SW_MANY_ARGS+4u*drawn],(base.y+total.y+SW_LANES_MANY-1u)/SW_LANES_MANY);
    } else {
      InterlockedOr(gCtr[K_ERROR+5],PAST);
      base = uint2(G2_NONE);
    }
    sBase = base;
  }
  GroupMemoryBarrierWithGroupSync();
  if (sBase.x == G2_NONE || looks == 0u) return;
  // The lists of a kind share its room, the one of few edges from the front and the other from the back.
  uint2* pools = gLooks+(drawn != 0u ? cU(C_PROMISE+B_LOOKS) : 0u);
  uint at_ = several ? room-1u-(sBase.y+mine.y) : sBase.x+mine.x;
  const uint step = several ? ~0u : 1u;
  const uint head = group.x|(lid<<16)|(start << 24), tail = start_layer << 25;
  if (evenly) {
    for (uint k=0u; k<looks; ++k, at_+=step)
      pools[at_] = uint2(head,((2u*k+1u)*2048u/looks)|(((k+1u)*4096u/looks-k*4096u/looks)<<12)|tail);
    return;
  }
  int inside = t.inside, from = 0;
  for (uint k=0u; k<=t.many; ++k) {
    const int to = k == t.many ? 4096 : clamp((t.when[k]>>8)+2048,0,4095), len = to-from;
    const uint here = looks_for(inside);
    const float length = float(len);
    if (here == 1u) {
      pools[at_] = uint2(head,uint(from+(len>>1))|(uint(len)<<12)|tail);
      at_ += step;
    } else if (here == 2u) {
      const uint half_ = uint(len)>>1;
      pools[at_] = uint2(head,uint(from+int(length*0.2113249f+0.5f))|(half_<<12)|tail);
      pools[at_+step] = uint2(head,uint(from+int(length*0.7886751f+0.5f))|((uint(len)-half_)<<12)|tail);
      at_ += 2u*step;
    } else {
      const uint side = uint(length*(5.0f/18.0f)+0.5f);
      pools[at_] = uint2(head,uint(from+int(length*0.1127017f+0.5f))|(side<<12)|tail);
      pools[at_+step] = uint2(head,uint(from+(len>>1))|((uint(len)-2u*side)<<12)|tail);
      pools[at_+2u*step] = uint2(head,uint(from+int(length*0.8872983f+0.5f))|(side<<12)|tail);
      at_ += 3u*step;
    }
    if (k < t.many) inside += (t.when[k]&255)-128;
    from = to;
  }
}
