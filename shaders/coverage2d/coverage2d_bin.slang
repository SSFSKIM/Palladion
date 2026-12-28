// N5 G.2 front passes. Port of G2's integer grid; see bin_layout.h
// for the hand-off to P6 and bin.cpp for the admission proof.
//
// RUNS: of a step whose draws are bounded by what can be seen of them (C_SEEN). Its path tiles are those of the draws' runs
// and not of their boxes: the host gives P0 each draw's, P2 and P5 look for a chord's tile among the runs of its row, and
// what a chord adds to the winding goes to the first path tile at or right of it, over a gap in the row too.
#ifndef RUNS
#define RUNS 0
#endif
// SWEEP: of a sweep (bin_layout.h, "Sweeps"), whose curves lie in three places; coverage2d_sweep.slang has what is its own.
#ifndef SWEEP
#define SWEEP 0
#endif
#include "coverage2d_bin_float.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin_layout.h"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/stroke_sides.h"
struct BinPush {
  uint* constants;
  uint* draws;
  uint* paths;  // a draw names its own by its first word
  uint* work;
  uint* report;
  uint first;
  uint count;
};
[[vk::push_constant]] ConstantBuffer<BinPush> pc;

#define gWork pc.work
#define gDraws pc.draws
#define gCtr pc.report

#include "coverage2d_grid.slang"
uint cU(uint i) { return pc.constants[i]; }
int cI(uint i) { return int(cU(i)); }
float cF(uint i) { return asfloat(cU(i)); }
uint regOff(uint r) { return cU(C_REG+2u*r); }
uint regCap(uint r) { return cU(C_REG+2u*r+1u); }
uint at(uint r,uint stride,uint k,uint word) { return regOff(r)+k*stride+word; }
uint found(uint index) { return K_PAIRS+2u*index+1u; }
uint actual(uint index) { return gCtr[found(index)]; }
uint promise(uint index) { return cU(C_PROMISE+index); }
void fail(uint stage) { InterlockedOr(gCtr[K_ERROR+stage],1u); }
bool stopped(uint stage) {
  for (uint i=0; i<stage; ++i) if (gCtr[K_ERROR+i] != 0u) return true;
  return false;
}
void put(uint stage,uint index,uint n) {
  gCtr[found(index)] = n;
  if (n > promise(index)) fail(stage);
}
void largest(uint stage,uint index,uint n) {
  InterlockedMax(gCtr[found(index)],n);
  if (n > promise(index)) fail(stage);
}
uint increase(uint stage,uint index,uint n) {
  uint base;
  InterlockedAdd(gCtr[found(index)],n,base);
  if (base+n > promise(index)) fail(stage);
  return base;
}
float2 apply(uint db, float2 p) {
  float x = p.x-asfloat(gDraws[db+6]), y = p.y-asfloat(gDraws[db+7]);
  return float2(asfloat(gDraws[db+2])*x + asfloat(gDraws[db+4])*y + asfloat(gDraws[db+8]),
                asfloat(gDraws[db+3])*x + asfloat(gDraws[db+5])*y + asfloat(gDraws[db+9]));
}
float2 apply(uint* draw, float2 p) {
  const float x = p.x - asfloat(draw[6]), y = p.y - asfloat(draw[7]);
  return float2(asfloat(draw[2])*x + asfloat(draw[4])*y + asfloat(draw[8]),
                asfloat(draw[3])*x + asfloat(draw[5])*y + asfloat(draw[9]));
}
float2 turned(uint* draw, float2 v) {  // a difference of two
  return float2(asfloat(draw[2])*v.x + asfloat(draw[4])*v.y, asfloat(draw[3])*v.x + asfloat(draw[5])*v.y);
}
uint* path_of(uint db) { return pc.paths + gDraws[db+1]; }

float fminp(float a, float b) { return (b < a) ? b : a; }  // std::min(a, b)
float fmaxp(float a, float b) { return (a < b) ? b : a; }  // std::max(a, b)
int tile_of(float v, int n) {  // floor(v / 16), clamped to [-1, n]
  float t = floor(v * 0.0625f);
  if (!(t >= 0.0f)) return -1;
  if (t >= float(n)) return n;
  return int(t);
}

// P0 (a thread per draw): its tiles (the path's local bounds through the transform, grown by the margin); its
// verbs, path tiles and tile rows (DRAWX words 4-6, P1 turns them into bases)
[shader("compute")]
[numthreads(64, 1, 1)]
void binDraws(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count) return;
  const uint d = pc.first+tid.x;
  if (d == 0u) {
    for (uint i=0; i<K_PAIRS; ++i) gCtr[i] = 0u;
    for (uint j=0; j<B_COUNT; ++j) {
      gCtr[found(j)-1u] = promise(j);
      if (j > B_CLEARED) gCtr[found(j)] = 0u;
    }
    if (cU(C_ND) == 0u) gCtr[found(B_POINTS)] = 0u;
    gWork[regOff(R_DENSE)] = gCtr[K_HARD] = 0u;
    gWork[regOff(R_DENSE)+1u] = gWork[regOff(R_DENSE)+2u] = 1u;
    gCtr[K_HARD+1u] = gCtr[K_HARD+2u] = 1u;
    gCtr[K_PIXELS] = PIXEL_GROUPS;
    gCtr[K_PIXELS+1u] = 0u;
    gCtr[K_PIXELS+2u] = 1u;
    if (regCap(R_ARGS) != 0u) {  // of coverDraws, 64 groups a row, of layTiles, and of the deep coverDraws, eight a row
      const uint args = regOff(R_ARGS);
      gWork[args] = 64u;
      gWork[args+1u] = gWork[args+3u] = gWork[args+7u] = 0u;
      gWork[args+2u] = gWork[args+4u] = gWork[args+5u] = gWork[args+8u] = 1u;
      gWork[args+6u] = 8u;
    }
  }
  if (d < regCap(R_PT)) {
    gWork[at(R_PT,G2_PT_WORDS,d,0u)] = 0u;
    gWork[at(R_PT,G2_PT_WORDS,d,1u)] = 0u;
  }
  if (d < regCap(R_TCNT)) gWork[regOff(R_TCNT)+d] = 0u;
  // Each high water mark has one writer, the lane completing that
  // range. P1 checks them after the pass boundary, not a subgroup race.
  if (d+1u == max(regCap(R_PT),regCap(R_TCNT)))
    gCtr[found(B_CLEARED)] = 2u*min(d+1u,regCap(R_PT))+min(d+1u,regCap(R_TCNT));
  if (d >= cU(C_ND)) return;
#if RUNS
  uint* seen = gDraws+cU(C_SEEN)+4u*d;
  const uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u), size = seen[1];
  gWork[xb] = seen[0]&0xffffu;
  gWork[xb + 1u] = seen[0]>>16;
  gWork[xb + 2u] = size&0xffffu;
  gWork[xb + 3u] = size>>16;
  gWork[xb + 4u] = path_of(d*G2_DRAW_WORDS)[0];
  gWork[xb + 5u] = seen[2];
  gWork[xb + 6u] = size>>16;
  gWork[xb + 7u] = seen[3];
#elif SWEEP
  uint* swept = gDraws+cU(C_SWEPT)+G2_SWEPT_WORDS*d;
  const uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u), size = swept[1], across = size&0xffffu, down = size>>16;
  gWork[xb] = swept[0]&0xffffu;
  gWork[xb + 1u] = swept[0]>>16;
  gWork[xb + 2u] = across;
  gWork[xb + 3u] = down;
  gWork[xb + 4u] = across != 0u ? path_of(d*G2_DRAW_WORDS)[0] : 0u;
  gWork[xb + 5u] = across*down;
  gWork[xb + 6u] = down;
  gWork[xb + 7u] = 0u;
#else
  const int TX = cI(C_TX), TY = cI(C_TY);
  uint db = d * G2_DRAW_WORDS;
  uint* path = path_of(db);
  float lx0 = asfloat(path[2]), ly0 = asfloat(path[3]);
  float lx1 = asfloat(path[4]), ly1 = asfloat(path[5]);
  float2 c0 = apply(db, float2(lx0, ly0)), c1 = apply(db, float2(lx1, ly0));
  float2 c2 = apply(db, float2(lx0, ly1)), c3 = apply(db, float2(lx1, ly1));
  float x0 = fminp(fminp(c0.x, c1.x), fminp(c2.x, c3.x)), x1 = fmaxp(fmaxp(c0.x, c1.x), fmaxp(c2.x, c3.x));
  float y0 = fminp(fminp(c0.y, c1.y), fminp(c2.y, c3.y)), y1 = fmaxp(fmaxp(c0.y, c1.y), fmaxp(c2.y, c3.y));
  float mag = fmaxp(fmaxp(fmaxp(abs(x0), abs(x1)), fmaxp(abs(y0), abs(y1))), fmaxp(abs(asfloat(gDraws[db+8])), abs(asfloat(gDraws[db+9]))));
  float margin = 1.0f + mag * 1.52587890625e-05f;  // 2^-16
  int ta = tile_of(x0 - margin, TX), tb = tile_of(x1 + margin, TX);
  int tc = tile_of(y0 - margin, TY), te = tile_of(y1 + margin, TY);
  int tx0 = max(ta, 0), tx1 = min(tb, TX - 1), ty0 = max(tc, 0), ty1 = min(te, TY - 1);
  uint bw = 0u, bh = 0u, nv = 0u;
  if (tx0 <= tx1 && ty0 <= ty1) {
    bw = uint(tx1 - tx0 + 1);
    bh = uint(ty1 - ty0 + 1);
    nv = path[0];
  } else {
    tx0 = 0;
    ty0 = 0;
  }
  uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
  gWork[xb] = uint(tx0);
  gWork[xb + 1u] = uint(ty0);
  gWork[xb + 2u] = bw;
  gWork[xb + 3u] = bh;
  gWork[xb + 4u] = nv;
  gWork[xb + 5u] = bw * bh;
  gWork[xb + 6u] = bh;
  gWork[xb + 7u] = 0u;
#endif
  if (d+1u == cU(C_ND)) gCtr[found(B_POINTS)] = 4u*(d+1u);
}

// P1/P4: G2_SCAN_LOADS items per lane, one group per scan. No assumption about
// subgroup width or the mapping between lanes and subgroup invocations: each
// lane adds up the lanes before it in its sixteen, then the sixteens before.
// (A doubling scan takes eight rounds of two barriers for the same.)
groupshared uint3 sums[G2_SCAN], sixteens[16];
uint3 group_exclusive3(uint3 v, uint lid, out uint3 total) {
  sums[lid] = v;
  GroupMemoryBarrierWithGroupSync();
  const uint row = lid>>4, col = lid&15u;
  uint3 before = uint3(0u);
  [ForceUnroll] for (uint c=0u; c<15u; ++c) {
    const uint3 w = sums[16u*row+c];
    if (c < col) before += w;
  }
  if (col == 15u) sixteens[row] = before+v;
  GroupMemoryBarrierWithGroupSync();
  total = uint3(0u);
  [ForceUnroll] for (uint r=0u; r<16u; ++r) {
    const uint3 w = sixteens[r];
    if (r < row) before += w;
    total += w;
  }
  return before;
}

[shader("compute")]
[numthreads(G2_SCAN, 1, 1)]
void binPrep(uint lid : SV_GroupIndex) {
  if (actual(B_POINTS) > promise(B_POINTS) || actual(B_CLEARED) > promise(B_CLEARED)) {
    if (lid == 0u) fail(0);
    return;
  }
  uint blocks = 0u;
  const uint nd = cU(C_ND);
  uint3 carry = uint3(0u, 0u, 0u);
  for (uint c0 = 0u; c0 < nd; c0 += G2_BLOCK) {  // the bound is a constant: every thread runs every step
    ++blocks;
    const uint d0 = c0 + G2_SCAN_LOADS * lid;
    uint3 v[G2_SCAN_LOADS];
    uint3 sum = uint3(0u, 0u, 0u);
    [ForceUnroll] for (uint k = 0u; k < G2_SCAN_LOADS; ++k) {
      v[k] = uint3(0u, 0u, 0u);
      if (d0 + k < nd) {
        uint xb = at(R_DRAWX, G2_DX_WORDS, d0 + k, 4u);
        v[k] = uint3(gWork[xb], gWork[xb + 1u], gWork[xb + 2u]);
      }
      sum += v[k];
    }
    uint3 total;
    uint3 base = carry + group_exclusive3(sum, lid, total);
    [ForceUnroll] for (uint k = 0u; k < G2_SCAN_LOADS; ++k) {
      if (d0 + k < nd) {
        uint xb = at(R_DRAWX, G2_DX_WORDS, d0 + k, 4u);
        gWork[xb] = base.x;
        gWork[xb + 1u] = base.y;
        gWork[xb + 2u] = base.z;
      }
      base += v[k];
    }
    carry += total;
    GroupMemoryBarrierWithGroupSync();  // the next step's scan rewrites the shared words this one read
  }
  if (lid == 0u) {
    put(1,B_VERBS,carry.x);
    put(1,B_TILES,carry.y);
    put(1,B_ROWS,carry.z);
    put(1,B_PREP_DEPTH,blocks);
    if (carry.y > regCap(R_PT)) fail(1);
  }
}

// the draw whose records (base word `word` of DRAWX, ascending) hold record g: the last base <= g
uint draw_of(uint g, uint word) {
  uint lo = 0u, hi = cU(C_ND) - 1u;
  [MaxIters(32)] for (uint it = 0u; it < 32u && lo < hi; ++it) {
    uint mid = (lo + hi + 1u) >> 1;
    if (gWork[at(R_DRAWX, G2_DX_WORDS, mid, word)] <= g) lo = mid;
    else hi = mid - 1u;
  }
  return lo;
}

#if RUNS
// A run: its columns from x up to `end`, its first path tile, its draw and its row.
struct Run {
  int x, end;
  uint first, draw, row;
};
Run run_at(uint i) {
  uint* w = gDraws+cU(C_RUNS)+G2_RUN_WORDS*i;
  Run r;
  r.x = int(w[0]&0xffffu);
  r.end = int(w[0]>>16);
  r.first = w[1];
  r.draw = w[2];
  r.row = w[3];
  return r;
}
// The runs [x, y) of a row of a draw's box, by the row's place among all.
uint2 runs_of(uint row) {
  uint* w = gDraws+cU(C_ROW_RUNS)+row;
  return uint2(w[0],w[1]);
}
// The run that holds path tile g: the last that begins at it or before.
uint run_of(uint g) {
  uint lo = 0u, hi = cU(C_RUN_COUNT)-1u;
  [MaxIters(32)] for (uint it = 0u; it < 32u && lo < hi; ++it) {
    const uint mid = (lo+hi+1u)>>1;
    if (gDraws[cU(C_RUNS)+G2_RUN_WORDS*mid+1u] <= g) lo = mid;
    else hi = mid-1u;
  }
  return lo;
}
#endif

// ---------------------------------------------------------------- FXP's grid (g1_fxp.slang, strips_fxp.cpp)
// nearbyint (ties to even, the sign of zero kept) of v
float rne(float v) {
  float f = floor(v), d = v - f;
  float r = d > 0.5f ? f + 1.0f : (d < 0.5f ? f : ((f - 2.0f * floor(0.5f * f)) == 0.0f ? f : f + 1.0f));
  if (r == 0.0f) r = asfloat(asuint(v) & 0x80000000u);
  return r;
}
float4 bandO() { return float4(cF(C_BANDO), cF(C_BANDO + 1u), cF(C_BANDO + 2u), cF(C_BANDO + 3u)); }
float4 bandI() { return float4(cF(C_BANDI), cF(C_BANDI + 1u), cF(C_BANDI + 2u), cF(C_BANDI + 3u)); }
bool in_o(float4 o, float x, float y) { return x >= o.x && x <= o.z && y >= o.y && y <= o.w; }

static const uint kClipOut = 0u, kClipDrop = 1u, kClipSplit = 2u;

uint clip_node(float4 g, out float4 out_seg) {
  float4 o = bandO(), v = bandI();
  out_seg = g;
  if (in_o(o, g.x, g.y) && in_o(o, g.z, g.w)) return kClipOut;
  float ymn = fminp(g.y, g.w), ymx = fmaxp(g.y, g.w), xmn = fminp(g.x, g.z), xmx = fmaxp(g.x, g.z);
  if (!(ymx >= v.y) || !(ymn <= v.w)) return kClipDrop;
  if (!(xmn <= v.z)) return kClipDrop;
  if (!(xmx >= v.x)) {
    out_seg = float4(-2.0f, fminp(fmaxp(g.y, o.y), o.w), -2.0f, fminp(fmaxp(g.w, o.y), o.w));
    return kClipOut;
  }
  return kClipSplit;
}

// ---------------------------------------------------------------- binning one snapped segment
static const uint kModeCount = 0u, kModePlace = 1u;
static const gc kTG = gc(G2_TILE_GRID);  // grid units a tile

struct Bin {
  uint mode;
  int tx0, ty0, bw, bh;
  uint ptb;
  uint steps, rows, incidences, cursor;
  // The layout, read once: after a store the compiler would read it again.
  uint segs, cap;
  int TX, TY;
  uint stage() { return mode == kModeCount ? 2u : 5u; }

#if RUNS
  uint row_base;  // of its box's rows, the first
  uint pt_word(Run run, int c, uint w) { return ptb + G2_PT_WORDS*(run.first+uint(c-run.x)) + w; }
#else
  uint pt_word(int r, int c, uint w) { return ptb + G2_PT_WORDS*uint((r - ty0) * bw + (c - tx0)) + w; }
#endif

  [mutating] void grid_segment(int4 s) {
    Edge e = edge_of(s);
    const gc ymin = e.yt, ymax = e.yt + e.dy;
    const int rlast = ty0 + bh - 1, clast = tx0 + bw - 1;
    int r0 = int(max(gtile(ymin-1), gc(ty0)));  // first_closed_tile
    int r1 = int(min(gtile(ymax), gc(rlast)));
    for (int r = r0; r <= r1 && r < TY; ++r) {
      rows++;
      gc lo, hi, den;
      if (!x_in_band(e, gc(r) * kTG, gc(r + 1) * kTG, lo, hi, den)) continue;

      int c0 = int(max(floor_tiles(lo-1, den), gc(tx0)));
      int c1 = int(min(floor_tiles(hi, den), gc(clast)));
#if RUNS
      const uint2 runs = runs_of(row_base+uint(r-ty0));
      for (uint i = runs.x; i < runs.y; ++i) {
      const Run run = run_at(i);
      if (run.x > c1) break;
#define PLACE(w) pt_word(run, c, w)
      for (int c = max(c0,run.x), last = min(c1,run.end-1); c <= last; ++c) {
#else
#define PLACE(w) pt_word(r, c, w)
      for (int c = c0; c <= c1 && c < TX; ++c) {
#endif
        incidences++;
        if (mode == kModeCount) {
          InterlockedAdd(gWork[PLACE(0u)], 1u);
        } else {
          // None of the three waits for another.
          const uint pw = PLACE(0u), most = gWork[pw], first = gWork[pw+3u];
          uint slot;
          InterlockedAdd(gWork[pw+1u], 1u, slot);
          if (slot >= most) {
            fail(5);
            continue;
          }
          slot += first;
          cursor = max(cursor,slot+1u);
          if (slot < cap) {
            uint sb = segs + G2_SEG_WORDS*slot;
            gWork[sb] = uint(s.x);
            gWork[sb + 1u] = uint(s.y);
            gWork[sb + 2u] = uint(s.z);
            gWork[sb + 3u] = uint(s.w);
          } else {
            fail(5);
          }
        }
      }
#if RUNS
      }
#endif
    }
    if (mode != kModeCount || e.dy <= gc(0)) return;
    int q0 = int(max(gtile(ymin + kTG - gc(1)), gc(ty0)));
    int q1 = int(min(gtile(ymax - gc(1)), gc(rlast)));
    for (int r = q0; r <= q1 && r < TY; ++r) {
      rows++;
      gc top = gc(r) * kTG;

      int64_t Q = mul32(e.xt, e.dy) + mul32(top - e.yt, e.dx);
      int64_t t = floor_tiles(Q, e.dy) + 1;

      if (t < gc(tx0)) t = gc(tx0);
      if (t > gc(clast)) continue;
#if RUNS
      const uint2 runs = runs_of(row_base+uint(r-ty0));
      for (uint i = runs.x; i < runs.y; ++i) {
        const Run run = run_at(i);
        if (int(t) >= run.end) continue;
        InterlockedAdd(gWork[pt_word(run, max(int(t),run.x), 1u)], uint(e.dir));
        break;
      }
#else
      InterlockedAdd(gWork[pt_word(r, int(t), 1u)], uint(e.dir));
#endif
    }
  }

  [mutating] void out_part(float4 g) {
    const float S = float(G2_GRID);
    float X0 = rne(g.x * S), Y0 = rne(g.y * S), X1 = rne(g.z * S), Y1 = rne(g.w * S);
    if (X0 == X1 && Y0 == Y1) return;
    grid_segment(int4(int(X0), int(Y0), int(X1), int(Y1)));
  }

  // Depth-first midpoint traversal. As in admission at most four
  // straddling intervals split at a level. One bit per ancestor.
  [mutating] void float_segment(float4 g) {
    uint bits = 0u, depth = 0u;
    for (uint guard=0; guard<1u+8u*G2_CLIP_DEPTH; ++guard) {
      float4 s = g;
      steps += 1u+depth;
      for (uint i=0; i<depth; ++i) {
        float2 mid = .5f*s.xy + .5f*s.zw;
        s = ((bits >> i)&1u)==0u ? float4(s.xy,mid) : float4(mid,s.zw);
      }
      float4 os;
      uint action = clip_node(s,os);
      if (action == kClipSplit) {
        if (depth == G2_CLIP_DEPTH) break;
        bits &= ~(1u << depth);
        ++depth;
        continue;
      }
      if (action == kClipOut) out_part(os);
      while (depth > 0u) {
        if ((bits & (1u<<(depth-1u))) == 0u) break;
        --depth;
        ++steps;
      }
      if (depth == 0u) return;
      bits |= 1u << (depth-1u);
    }
    fail(stage());
  }
};

struct Curve {
  float2 q[4];
};

bool finite2(float2 p) { return !(isnan(p.x) || isinf(p.x) || isnan(p.y) || isinf(p.y)); }

float curve_steps(Curve c, uint npts, float tol) {
  for (uint i = 0u; i < npts; ++i)
    if (!finite2(c.q[i])) return asfloat(0x7fc00000u);
  float v;
  if (npts == 3u) {
    float dx = (c.q[0].x - 2.0f * c.q[1].x) + c.q[2].x, dy = (c.q[0].y - 2.0f * c.q[1].y) + c.q[2].y;
    v = sqrt_rn(divide(sqrt_rn(dx * dx + dy * dy) * 0.25f, tol));
  } else {
    float ax = (c.q[0].x - 2.0f * c.q[1].x) + c.q[2].x, ay = (c.q[0].y - 2.0f * c.q[1].y) + c.q[2].y;
    float bx = (c.q[1].x - 2.0f * c.q[2].x) + c.q[3].x, by = (c.q[1].y - 2.0f * c.q[2].y) + c.q[3].y;
    float m = sqrt_rn(fmaxp(ax * ax + ay * ay, bx * bx + by * by));
    v = sqrt_rn(divide(m * 0.75f, tol));
  }
  return max(1.0f, ceil(v));
}

float2 eval_curve(Curve c, uint npts, float t) {
  float mt = 1.0f - t;
  if (npts == 3u) {
    float a = mt * mt, b = (2.0f * mt) * t, cc = t * t;
    return float2((a * c.q[0].x + b * c.q[1].x) + cc * c.q[2].x, (a * c.q[0].y + b * c.q[1].y) + cc * c.q[2].y);
  }
  float a = (mt * mt) * mt, b = ((3.0f * mt) * mt) * t, cc = ((3.0f * mt) * t) * t, d = (t * t) * t;
  return float2(((a * c.q[0].x + b * c.q[1].x) + cc * c.q[2].x) + d * c.q[3].x,
                ((a * c.q[0].y + b * c.q[1].y) + cc * c.q[2].y) + d * c.q[3].y);
}

// The end of chord i of k: off the curve by what gives curve and chords the same area (cpu_flat.cpp).
float2 chord_end(Curve c, uint npts, uint i, uint k) {
  const float t = divide(float(i),float(k)), n = float(k);
  const float2 p = eval_curve(c,npts,t);
  const float o = divide(1.0f,k < 4u ? (4.0f*n)*n : (6.0f*n)*(n-1.0f));
  const float2 a = (c.q[0]-2.0f*c.q[1])+c.q[2];
  if (npts == 3u) return p-o*a;
  const float2 b = (c.q[1]-2.0f*c.q[2])+c.q[3];
  const float w = 3.0f*o, s = 1.0f-t;
  return p-w*(s*a+t*b);
}

bool outside_view(Curve q, uint npts) {
  float vx0 = -1.0, vy0 = -1.0, vx1 = float(cU(C_WA) + 1u), vy1 = float(cU(C_HA) + 1u);
  bool l = true, r = true, t = true, b = true;
  for (uint i = 0u; i < npts; ++i) {
    l = l && q.q[i].x < vx0;
    r = r && q.q[i].x > vx1;
    t = t && q.q[i].y < vy0;
    b = b && q.q[i].y > vy1;
  }
  return l || r || t || b;
}

bool lessp(float2 a, float2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }
// the denormal rule 2 (src/denorm.h): a coordinate below 2^-100 px in magnitude compares as 0
float2 tiny_to_zero(float2 v) {
  const float t = asfloat(0x0D800000u);  // 2^-100
  return float2(abs(v.x) < t ? 0.0f : v.x, abs(v.y) < t ? 0.0f : v.y);
}

Curve points_of(uint db, uint* path, uint vb, uint np) {
  Curve c;
  c.q[2] = c.q[3] = float2(0,0);
  for (uint i=0; i<np; ++i) {
    uint p = path[1]+2u*(i==0u ? path[vb+1] : path[vb+2]+i-1u);
    c.q[i] = apply(db,float2(asfloat(path[p]),asfloat(path[p+1])));
  }
  return c;
}
// A side of a stroke's cubic (stroke_sides.h): the cubic along it, both ends, and half the stroke's width, in px.
struct Side {
  SidesCurve curve;
  float2 from, to;
  float half_width;
};
Side side_of(uint* draw, uint* path, uint vb) {
  Side s;
  uint* points = path+path[1];
  const uint from = path[vb+1], back = path[vb+2]&G2_SIDE_BACK, first = path[vb+2]&~G2_SIDE_BACK;
  const uint rests = path[path[1]-2u];
  float2 q[4];
  [ForceUnroll] for (uint i=0; i<4u; ++i) {
    const uint p = 2u*(first+(back != 0u ? 3u-i : i));
    q[i] = float2(asfloat(points[p]),asfloat(points[p+1u]));
  }
  s.curve.from = apply(draw,q[0]);
  [ForceUnroll] for (uint i=0; i<3u; ++i) s.curve.leg[i] = turned(draw,q[i+1u]-q[i]);
  if (rests != 0u) {
    [ForceUnroll] for (uint i=0; i<4u; ++i) {
      const uint p = 2u*(first+rests+(back != 0u ? 3u-i : i));
      q[i] = float2(asfloat(points[p]),asfloat(points[p+1u]));
    }
    s.curve.from += turned(draw,q[0]);
    [ForceUnroll] for (uint i=0; i<3u; ++i) s.curve.leg[i] += turned(draw,q[i+1u]-q[i]);
  }
  s.from = apply(draw,float2(asfloat(points[2u*from]),asfloat(points[2u*from+1u])));
  s.to = apply(draw,float2(asfloat(points[2u*from+2u]),asfloat(points[2u*from+3u])));
  s.half_width = asfloat(path[path[1]-1u])*sides_scale(asfloat(draw[2]),asfloat(draw[3]));
  return s;
}
float2 side_end(Side s, uint j, uint chords) {
  if (j == 0u) return s.from;
  if (j == chords) return s.to;
  return sides_end(s.curve,s.half_width,chords,j);
}
Curve reversed(Curve c, uint np) {
  Curve r = c;
  for (uint j=0; j<np; ++j) r.q[j] = c.q[np-1u-j];
  return r;
}

#if SWEEP
#include "coverage2d_sweep.slang"
#else
// P2, first half (a thread per verb): how many chords it takes, and a record
// for each. A lane a chord then does the walk, here and in P5: with a lane a
// verb both passes took as long as the frame's longest curve. The host
// certifies that every admitted curve fits a single leaf (at most 4096
// chords).
[shader("compute")]
[numthreads(64, 1, 1)]
void binCurves(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count || stopped(2)) return;
  const uint g = pc.first+tid.x;
  if (g >= actual(B_VERBS)) return;
  const uint d = draw_of(g,4u), db = d*G2_DRAW_WORDS;
  uint* path = path_of(db);
  const uint vb = G2_HEADER + G2_VERB_WORDS*(g-gWork[at(R_DRAWX,G2_DX_WORDS,d,4u)]), np = path[vb];
  uint chords = 1u, rev = 0u;
  if ((np&G2_SIDE) != 0u) {
    const Side s = side_of(gDraws+db,path,vb);
    if (!sides_away(s.curve,s.half_width,-1.0f,-1.0f,float(cU(C_WA)+1u),float(cU(C_HA)+1u))) chords = np>>8;
  } else if (np > 2u) {
    const Curve cp = points_of(db,path,vb,np);
    if (!outside_view(cp,np)) {
      for (uint i=0; i<np; ++i) {
        float2 f = tiny_to_zero(cp.q[i]), r = tiny_to_zero(cp.q[np-1u-i]);
        if (lessp(r,f)) { rev = 1u; break; }
        if (lessp(f,r)) break;
      }
      Curve q = cp;
      if (rev != 0u) q = reversed(cp,np);
      const float k = curve_steps(q,np,cF(C_TOL));
      if (!(k <= 4096.0f)) {
        largest(2,B_CHORDS+1,0xffffffffu);
        return;
      }
      chords = uint(k);
    }
  }
  largest(2,B_CHORDS+1,chords);
  const uint base = increase(2,B_CHORDS,chords);
  if (base+chords > regCap(R_CHORD)) {
    fail(2);
    return;
  }
  for (uint j=0; j<chords; ++j) {
    const uint c = at(R_CHORD,G2_CHORD_WORDS,base+j,0u);
    gWork[c] = vb;
    gWork[c+1u] = d;
    gWork[c+2u] = j|(chords<<13)|(rev<<26);
  }
}

float2 end_of(Curve cp, Curve q, uint np, uint j, uint chords, bool rev) {
  if (j == 0u) return cp.q[0];
  if (j == chords) return cp.q[np-1];
  return chord_end(q,np,rev ? chords-j : j,chords);
}
void run_chord(uint i, uint mode) {
  const uint c = at(R_CHORD,G2_CHORD_WORDS,i,0u);
  const uint vb = gWork[c], d = gWork[c+1u], w = gWork[c+2u];
  const uint j = w&8191u, chords = (w>>13)&8191u;
  const bool rev = (w>>26) != 0u;
  const uint xb = at(R_DRAWX,G2_DX_WORDS,d,0u), db = d*G2_DRAW_WORDS;
  uint* path = path_of(db);
  const uint np = path[vb];
  float2 a, b;
  if ((np&G2_SIDE) != 0u) {
    const Side s = side_of(gDraws+db,path,vb);
    a = side_end(s,j,chords);
    b = side_end(s,j+1u,chords);
  } else {
    const Curve cp = points_of(db,path,vb,np);
    Curve q = cp;
    if (rev) q = reversed(cp,np);
    a = end_of(cp,q,np,j,chords,rev);
    b = end_of(cp,q,np,j+1u,chords,rev);
  }
  Bin bin;
  bin.mode = mode;
  bin.tx0 = int(gWork[xb]);
  bin.ty0 = int(gWork[xb+1]);
  bin.bw = int(gWork[xb+2]);
  bin.bh = int(gWork[xb+3]);
#if RUNS
  bin.ptb = regOff(R_PT);
  bin.row_base = gWork[xb+7];
#else
  bin.ptb = regOff(R_PT)+G2_PT_WORDS*gWork[xb+5];
#endif
  bin.segs = regOff(R_SEGT);
  bin.cap = regCap(R_SEGT);
  bin.TX = cI(C_TX);
  bin.TY = cI(C_TY);
  bin.rows = bin.incidences = bin.cursor = 0u;
  bin.steps = 1u;
  if (any(a != b)) bin.float_segment(float4(a,b));
  const uint n = mode == kModeCount ? B_COUNT_STEPS : B_PLACE_STEPS;
  const uint stage = bin.stage();
  increase(stage,n,bin.steps); largest(stage,n+1,bin.steps);
  increase(stage,n+2,bin.rows); largest(stage,n+3,bin.rows);
  increase(stage,n+4,bin.incidences); largest(stage,n+5,bin.incidences);
  if (mode == kModePlace) largest(stage,B_SEG_CURSOR,bin.cursor);
}

// P2, second half (a thread per chord). Its lanes also see their own pass's
// error word: then the frame is refused, whichever of them stop.
[shader("compute")]
[numthreads(64, 1, 1)]
void binCount(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count || stopped(3)) return;
  uint g = pc.first+tid.x;
  if (g < actual(B_CHORDS)) run_chord(g,kModeCount);
}
#endif

// ---------------------------------------------------------------- P3
// Path tiles side by side, from `ptb`, in row y from column tx0 on: turns the changes of winding into windings, from that
// before them, counts them among the draws of their tiles, and gives their segments places. The winding behind the last.
int row_of(uint ptb, int tx0, int y, int bw, int TX, uint rule, uint solid, int acc) {
  largest(3,B_WIDTH,uint(bw));
  uint peak = 0u;
  uint segs = 0u;
  // The row's length is this pass's time, so its loads go several at once,
  // none behind a branch.
  const int width = min(bw,TX);
  const uint pts = regOff(R_PT)+G2_PT_WORDS*ptb, tiles = regOff(R_TCNT)+uint(y)*uint(TX)+uint(tx0);
  for (int c0 = 0; c0 < width; c0 += G2_ROW_LOADS) {
    uint counts[G2_ROW_LOADS];
    int steps[G2_ROW_LOADS];
    [ForceUnroll] for (int k = 0; k < G2_ROW_LOADS; ++k) {
      const uint pw = pts+G2_PT_WORDS*uint(min(c0+k,width-1));
      counts[k] = gWork[pw];
      steps[k] = int(gWork[pw + 1u]);
    }
    [ForceUnroll] for (int k = 0; k < G2_ROW_LOADS; ++k) {
      if (c0 + k >= width) continue;
      const uint pw = pts+G2_PT_WORDS*uint(c0+k);
      acc += steps[k];
      gWork[pw + 1u] = 0u;
      gWork[pw + 2u] = uint(acc);
      if (counts[k] > 0u || cover(int64_t(acc), rule)) {
        InterlockedAdd(gWork[tiles+uint(c0+k)], counts[k] > 0u ? 0x10001u : solid);  // of them edged, or a gradient: the high half
      }
      peak = max(peak,counts[k]);
      segs += counts[k];
    }
  }
  largest(3,B_MAX_SEG,peak);
  uint base = increase(3,B_SLOTS,segs);
  if (base+segs > regCap(R_SEGT)) { fail(3); return acc; }
  for (int c0 = 0; c0 < width; c0 += G2_ROW_LOADS) {
    uint counts[G2_ROW_LOADS];
    [ForceUnroll] for (int k = 0; k < G2_ROW_LOADS; ++k)
      counts[k] = gWork[pts+G2_PT_WORDS*uint(min(c0+k,width-1))];
    [ForceUnroll] for (int k = 0; k < G2_ROW_LOADS; ++k) {
      if (c0 + k < width) gWork[pts+G2_PT_WORDS*uint(c0+k)+3u] = base;
      base += counts[k];
    }
  }
  return acc;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void binRows(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count || stopped(3)) return;
  const uint g = tid.x+pc.first;
  const bool live = g < actual(B_ROWS);
  const int TX = cI(C_TX);
#if RUNS
  if (!live) return;
  const uint2 runs = runs_of(g);
  int acc = 0;
  [loop] for (uint i = runs.x; i < runs.y; ++i) {
    const Run run = run_at(i);
    const uint flags = gDraws[run.draw*G2_DRAW_WORDS+10u];
    acc = row_of(run.first,run.x,int(run.row),run.end-run.x,TX,flags&1u,(flags&(G2_GRADIENT|G2_GROUPED)) != 0u ? 0x10001u : 1u,acc);
  }
#else
  uint d = 0u, xb = 0u, ptb = 0u, rule = 0u, solid = 1u;
  int tx0 = 0, ty0 = 0, bw = 0, r = 0;
  if (live) {
    d = draw_of(g, 6u);
    xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
    tx0 = int(gWork[xb]);
    ty0 = int(gWork[xb + 1u]);
    bw = int(gWork[xb + 2u]);
    r = int(g - gWork[xb + 6u]);
    ptb = gWork[xb + 5u] + uint(r * bw);
    const uint flags = gDraws[d * G2_DRAW_WORDS + 10u];
    rule = flags & 1u;
    if ((flags & (G2_GRADIENT|G2_GROUPED)) != 0u) solid = 0x10001u;  // no tile of it has one value, or folding says
  }
  if (!live) return;
  row_of(ptb,tx0,ty0+r,bw,TX,rule,solid,0);
#endif
}

// Whether a tile is one of those that are drawn (C_WINDOW).
bool drawn_tile(uint tile) {
#if SWEEP
  // Where nothing moves in the frame its first part draws it.
  if (cU(C_PART) != 0u && ((gDraws[cU(C_STILL)+(tile>>5)]>>(tile&31u))&1u) != 0u) return false;
#endif
  const uint4 w = uint4(cU(C_WINDOW),cU(C_WINDOW+1u),cU(C_WINDOW+2u),cU(C_WINDOW+3u));
  if (w.z == 0u) return true;
  const uint TX = cU(C_TX);
  const uint2 at_ = uint2(tile%TX,tile/TX);
  return all(at_ >= w.xy) && all(at_ < w.zw);
}

// ---------------------------------------------------------------- P4
[shader("compute")]
[numthreads(G2_SCAN, 1, 1)]
void binScan(uint lid : SV_GroupIndex) {
  if (stopped(4)) return;  // uniform: nothing in this pass writes the flag before its barriers
  const uint n = cU(C_TX) * cU(C_TY);
  uint peak = 0u, pairs = 0u, blocks = 0u;
  uint carry = 0u, carry2 = 0u;
  const uint counts = regOff(R_TCNT), offs = regOff(R_TOFF), list = regOff(R_TLIST);
  for (uint c0 = 0u; c0 < n; c0 += G2_BLOCK) {  // G2_BLOCK tiles a step, each thread G2_SCAN_LOADS in a row
    ++blocks;
    const uint i0 = c0 + G2_SCAN_LOADS * lid;
    uint v[G2_SCAN_LOADS];
    // Loaded without a branch each, so that they are in flight together.
    [ForceUnroll] for (uint k = 0u; k < G2_SCAN_LOADS; ++k) v[k] = gWork[counts+min(i0+k,n-1u)];
    bool flat[G2_SCAN_LOADS];
    [ForceUnroll] for (uint k = 0u; k < G2_SCAN_LOADS; ++k) {
      if (i0 + k >= n || !drawn_tile(i0 + k)) v[k] = 0u;
      flat[k] = v[k] <= G2_MAX_FLAT;
      v[k] &= 0xffffu;
    }
    uint s = 0u, s2 = 0u;
    [ForceUnroll] for (uint k = 0u; k < G2_SCAN_LOADS; ++k) {
      s += v[k];
      peak = max(peak,v[k]);
      pairs += v[k] <= G2_MAX_ENT ? (v[k]*v[k]+255u)/256u : 0u;
      s2 += flat[k] ? 0u : 1u;
    }
    uint3 total;
    const uint3 ex = group_exclusive3(uint3(s, s2, 0u), lid, total);
    uint o = carry + ex.x, o2 = list + carry2 + ex.y;
    [ForceUnroll] for (uint k = 0u; k < G2_SCAN_LOADS; ++k) {
      if (i0 + k < n) {
        gWork[offs+i0+k] = o;
        gWork[counts+i0+k] = flat[k] ? G2_FLAT : 0u;
        if (!flat[k]) gWork[o2++] = i0 + k;
      }
      o += v[k];
    }
    carry += total.x;
    carry2 += total.y;
    GroupMemoryBarrierWithGroupSync();
  }
  largest(4,B_MAX_ENT,peak);
  increase(4,B_PAIRS,pairs);
  if (lid == 0u) {
    gWork[at(R_TOFF,1u,n,0u)] = carry;
    put(4,B_ENTRIES,carry);
    put(4,B_LIVE,carry2);
    put(4,B_SCAN_DEPTH,blocks);
    if (carry > regCap(R_ENT)) fail(4);
    const uint parts = max(pc.first,1u);  // in how many dispatches P6 draws them
    gCtr[K_ARGS] = (carry2+parts-1u)/parts;
    gCtr[K_ARGS+1] = gCtr[K_ARGS+2] = 1u;
  }
}

// ---------------------------------------------------------------- P5
// First a thread per G2_PLACE_TILES path tiles, which puts those that show something into their screen tile's entries;
// then a thread per chord. A row of a draw as wide as the frame is one path tile after another: with a thread a row this
// took as long as such a row does.
[shader("compute")]
[numthreads(64, 1, 1)]
void binPlace(uint3 tid : SV_DispatchThreadID) {
  if (tid.x >= pc.count || stopped(5)) return;
  const uint g = tid.x+pc.first, all = actual(B_TILES), runs = (all+G2_PLACE_TILES-1u)/G2_PLACE_TILES;
  if (g >= runs) {
#if SWEEP
    if (g - runs < actual(B_PIECES)) place_piece(g - runs);
#else
    if (g - runs < actual(B_CHORDS)) run_chord(g - runs, kModePlace);
#endif
    return;
  }
  const uint TX = cU(C_TX), first = G2_PLACE_TILES*g;
  const uint pts = regOff(R_PT)+G2_PT_WORDS*first, taken = regOff(R_TCNT), offs = regOff(R_TOFF), ents = regOff(R_ENT), cap = regCap(R_ENT);
  uint counts[G2_PLACE_TILES], tile[G2_PLACE_TILES], draw[G2_PLACE_TILES], slot[G2_PLACE_TILES], begin[G2_PLACE_TILES], end[G2_PLACE_TILES];
  int winding[G2_PLACE_TILES];
  bool shows[G2_PLACE_TILES];
  // As in binRows, the loads of a kind go together, none behind a branch.
  [ForceUnroll] for (uint k = 0u; k < G2_PLACE_TILES; ++k) {
    const uint pw = pts+G2_PT_WORDS*min(k,all-1u-first);
    counts[k] = gWork[pw];
    winding[k] = int(gWork[pw+2u]);
  }
#if RUNS
  uint at_ = run_of(first), next = 0u;
  Run run;
  uint rule = 0u;
  [ForceUnroll] for (uint k = 0u; k < G2_PLACE_TILES; ++k) {
    const uint t = min(first+k,all-1u);
    if (k == 0u || t >= next) {  // each run has a path tile, so the next holds the next
      if (k != 0u) ++at_;
      run = run_at(at_);
      next = run.first+uint(run.end-run.x);
      rule = gDraws[run.draw*G2_DRAW_WORDS+10u]&1u;
    }
    draw[k] = run.draw;
    tile[k] = run.row*TX+uint(run.x)+(t-run.first);
    shows[k] = first+k < all && (counts[k] != 0u || cover(int64_t(winding[k]),rule));
  }
#else
  uint d = draw_of(first,5u), next = 0u, base = 0u, bw = 1u, corner = 0u, rule = 0u;
  [ForceUnroll] for (uint k = 0u; k < G2_PLACE_TILES; ++k) {
    const uint t = min(first+k,all-1u);
    // The draw it is of: most often the next one, and past any number that show no tile.
    [loop] for (uint tried = 0u; tried < 2u && (k == 0u ? tried == 0u : t >= next); ++tried) {
      if (k != 0u) d = tried == 0u ? min(d+1u,cU(C_ND)-1u) : draw_of(t,5u);
      const uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
      bw = max(gWork[xb+2u],1u);
      base = gWork[xb+5u];
      next = base+gWork[xb+2u]*gWork[xb+3u];
      corner = gWork[xb+1u]*TX+gWork[xb];
      rule = gDraws[d*G2_DRAW_WORDS+10u]&1u;
    }
    draw[k] = d;
    tile[k] = corner+(t-base)/bw*TX+(t-base)%bw;
    shows[k] = first+k < all && (counts[k] != 0u || cover(int64_t(winding[k]),rule)) && drawn_tile(tile[k]);
  }
#endif
  [ForceUnroll] for (uint k = 0u; k < G2_PLACE_TILES; ++k) InterlockedAdd(gWork[taken+tile[k]],shows[k] ? 1u : 0u,slot[k]);
  [ForceUnroll] for (uint k = 0u; k < G2_PLACE_TILES; ++k) {
    begin[k] = gWork[offs+tile[k]];
    end[k] = gWork[offs+tile[k]+1u];
  }
  uint cursor = 0u;
  bool bad = false;
  [ForceUnroll] for (uint k = 0u; k < G2_PLACE_TILES; ++k) {
    if (!shows[k]) continue;
    const uint to = (slot[k]&0xffffu)+begin[k];
    cursor = max(cursor,to+1u);
    if (to >= end[k] || to >= cap) {
      bad = true;
      continue;
    }
    gWork[ents+G2_ENT_WORDS*to] = draw[k];
    gWork[ents+G2_ENT_WORDS*to+1u] = first+k;
  }
  if (bad) fail(5);
  largest(5,B_ENTRY_CURSOR,cursor);
}
