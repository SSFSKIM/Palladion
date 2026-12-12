// G2's kernels (notes/g2.md): shared declarations. Every rule is model.cpp's (the CPU model is the oracle these
// kernels equal byte for byte); float operations are written in the model's order and decorated NoContraction
// (spv_tool.py), division and sqrt go through exact.slang.
#pragma once
#include "g2_layout.h"
#include "exact.slang"

// G2_FLOAT: a measurement variant, NOT G2's function (its bytes differ from the model by design). Coordinates and
// their products in float32 (the snap stays: coordinates are whole grid units, so only products round), native
// division and sqrt, the snap a native round, fast math. Tiles, passes, the opaque cut, the complexity rule and the
// composite are the same. `gc` is a grid coordinate or a product of two: int64 in G2, float in the variant.
#ifndef G2_FLOAT
#define G2_FLOAT 0
#endif
// G2_FASTDIV: G2's function bit for bit, with div_rn's 64-bit division replaced by a native estimate corrected in
// 32-bit integers (exact.slang div_rn_fast); Metal stays in safe math.
#ifndef G2_FASTDIV
#define G2_FASTDIV 0
#endif
#if G2_FLOAT
typedef float gc;
#define div_rn(a, b) ((a) / (b))
#define sqrt_rn(a) sqrt(a)
#else
typedef int64_t gc;
#if G2_FASTDIV
#define div_rn(a, b) div_rn_fast(a, b)
#endif
#endif

[[vk::binding(G2_B_CONST, 0)]] StructuredBuffer<uint> gConst;  // read only: the read-only data path
[[vk::binding(G2_B_DRAWS, 0)]] StructuredBuffer<uint> gDraws;  // read only: the read-only data path
[[vk::binding(G2_B_PATHS, 0)]] StructuredBuffer<uint> gPaths;  // read only: the read-only data path
[[vk::binding(G2_B_VERBS, 0)]] StructuredBuffer<uint> gVerbs;  // read only: the read-only data path
[[vk::binding(G2_B_POINTS, 0)]] StructuredBuffer<uint> gPoints;  // read only: the read-only data path
[[vk::binding(G2_B_WORK, 0)]] RWStructuredBuffer<uint> gWork;
[[vk::binding(G2_B_OUT, 0)]] RWStructuredBuffer<uint> gOut;
[[vk::binding(G2_B_BS, 0)]] RWStructuredBuffer<uint> gBs;
[[vk::binding(G2_B_CTR, 0)]] RWStructuredBuffer<uint> gCtr;

struct Push { uint a, b, c, d; };
[[vk::push_constant]] ConstantBuffer<Push> pc;

uint cU(uint i) { return gConst[i]; }
int cI(uint i) { return int(gConst[i]); }
float cF(uint i) { return asfloat(gConst[i]); }
uint regOff(uint r) { return gConst[C_REG + 2u * r]; }
uint regCap(uint r) { return gConst[C_REG + 2u * r + 1u]; }

void overflow(uint r, uint needed) {
  InterlockedOr(gCtr[K_ERROR], E_OVERFLOW);
  InterlockedMax(gCtr[K_NEED + r], needed);
}
void error(uint e) { InterlockedOr(gCtr[K_ERROR], e); }
// After an overflow every later stage does nothing (the frame runs again, grown); uniform per subgroup.
bool overflowed() { return WaveReadLaneFirst((gCtr[K_ERROR] & E_OVERFLOW) != 0u ? 1u : 0u) != 0u; }

// record k of region r, word w (callers check k < regCap(r))
uint at(uint r, uint stride, uint k, uint w) { return regOff(r) + k * stride + w; }

float fminp(float a, float b) { return (b < a) ? b : a; }  // std::min(a, b)
float fmaxp(float a, float b) { return (a < b) ? b : a; }  // std::max(a, b)
// curve::Affine::apply: {a x + c y + e, b x + d y + f}
float2 affine_apply(float m[6], float2 p) { return float2((m[0] * p.x + m[2] * p.y) + m[4], (m[1] * p.x + m[3] * p.y) + m[5]); }

int64_t fdiv(int64_t a, int64_t b) {  // floor(a / b), b > 0
  int64_t q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}

// A product of two grid quantities, exact: every operand the kernels multiply is a snapped coordinate (|v| < 2^24:
// frames and the band stay below 2^(24 - G2_GRID_BITS) px), a difference of two, a pixel or tile corner, a count of
// tiles, or a side of the band (< 2^25 in magnitude), so each fits int32 and the 32 x 32 -> 64 product is exact.
// Backends without a native 64-bit multiply (Apple GPUs) do this in two 32-bit multiplies instead of four.
int64_t mul32(int64_t a, int64_t b) { return int64_t(int(a)) * int64_t(int(b)); }
#if G2_FLOAT
gc gmul(gc a, gc b) { return a * b; }
float gf(gc v) { return v; }                     // a coordinate as a float (exact: whole units below 2^24)
int64_t gi(gc v) { return int64_t(int(v)); }    // a whole-unit value as an integer
gc gpx(gc v) { return floor(v * (1.0f / float(G2_GRID))); }            // floor(v / G2_GRID), exact
gc gtile(gc v) { return floor(v * (1.0f / float(G2_TILE_GRID))); }     // floor(v / G2_TILE_GRID), exact
#else
gc gmul(gc a, gc b) { return mul32(a, b); }
float gf(gc v) { return float(int(v)); }
int64_t gi(gc v) { return v; }
gc gpx(gc v) { return v >> G2_GRID_BITS; }
gc gtile(gc v) { return v >> G2_TILE_GRID_BITS; }
#endif

// floor(num / (den * G2_TILE_GRID)) for den > 0 (the tile column of a crossing): a float estimate corrected by exact
// products, so no 64-bit division (|num| < 2^50, den < 2^25: the estimate is within 2 of the quotient, which lies
// within 2^14 of the frame; far outside it the result is clamped, and the callers clamp to the frame's tiles anyway;
// |q den G2_TILE_GRID| < 2^20 2^25 2^14 = 2^59)
#if G2_FLOAT
// the variant: the float quotient alone (the binning callers widen the extent by a few grid units instead, and the
// backdrop column is found by right_of itself, so the fine pass's corner tests agree with it)
gc floor_tiles(gc num, gc den) { return clamp(floor(num / (den * float(G2_TILE_GRID))), -1048576.0f, 1048576.0f); }
#else
int64_t floor_tiles(int64_t num, int64_t den) {
  int q = int(clamp(floor(float(num) / (float(den) * float(G2_TILE_GRID))), -1048576.0f, 1048576.0f));
  for (int i = 0; i < 8 && mul32(q, den) * G2_TILE_GRID > num; ++i) q -= 1;
  for (int i = 0; i < 8 && mul32(q + 1, den) * G2_TILE_GRID <= num; ++i) q += 1;
  return q;
}
#endif

// ---------------------------------------------------------------- the edge rule (FXP's; model.cpp Edge)
struct Edge {
  gc xt, yt, dx, dy;
  int dir;
  gc sx, sy, ex, ey;
};
Edge edge_of(int4 s) {
  Edge e;
  e.sx = gc(s.x); e.sy = gc(s.y); e.ex = gc(s.z); e.ey = gc(s.w);
  if (s.y < s.w) {
    e.xt = gc(s.x); e.yt = gc(s.y); e.dx = gc(s.z) - gc(s.x); e.dy = gc(s.w) - gc(s.y); e.dir = 1;
  } else if (s.y > s.w) {
    e.xt = gc(s.z); e.yt = gc(s.w); e.dx = gc(s.x) - gc(s.z); e.dy = gc(s.y) - gc(s.w); e.dir = -1;
  } else {
    e.xt = gc(s.x); e.yt = gc(s.y); e.dx = gc(s.z) - gc(s.x); e.dy = gc(0); e.dir = 0;
  }
  return e;
}
bool in_rows(Edge e, gc Y) { return e.yt <= Y && Y < e.yt + e.dy; }
bool right_of(Edge e, gc X, gc Y) { return gmul(X - e.xt, e.dy) - gmul(Y - e.yt, e.dx) > gc(0); }
// x extent where the segment meets the closed band ylo <= y <= yhi, as numerators over den
bool x_in_band(Edge e, gc ylo, gc yhi, out gc lo, out gc hi, out gc den) {
  lo = gc(0); hi = gc(0); den = gc(1);
  if (e.dy == gc(0)) {
    if (e.yt < ylo || e.yt > yhi) return false;
    lo = min(e.xt, e.xt + e.dx); hi = max(e.xt, e.xt + e.dx); den = gc(1);
    return true;
  }
  gc a = max(ylo, e.yt), b = min(yhi, e.yt + e.dy);
  if (a > b) return false;
  gc na = gmul(e.xt, e.dy) + gmul(a - e.yt, e.dx), nb = gmul(e.xt, e.dy) + gmul(b - e.yt, e.dx);
  lo = min(na, nb); hi = max(na, nb); den = e.dy;
  return true;
}
bool meets(Edge e, gc x0, gc x1, gc y0, gc y1) {
  gc lo, hi, den;
  if (!x_in_band(e, y0, y1, lo, hi, den)) return false;
  return lo <= gmul(x1, den) && hi >= gmul(x0, den);
}

// the tile key's mixer (32-bit lanes; the inputs are not adversarial, notes/g2.md): murmur3's steps and finaliser
uint hash_lane(uint lane, uint x) { return (0x9E3779B9u * (lane + 1u)) ^ (x * 0x85EBCA6Bu); }
uint hash_step(uint h, uint w) {
  uint k = w * 0xCC9E2D51u;
  k = (k << 15) | (k >> 17);
  h ^= k * 0x1B873593u;
  h = (h << 13) | (h >> 19);
  return h * 5u + 0xE6546B64u;
}
uint hash_final(uint h) {
  h ^= h >> 16;
  h *= 0x85EBCA6Bu;
  h ^= h >> 13;
  h *= 0xC2B2AE35u;
  return h ^ (h >> 16);
}

bool cover(int64_t w, uint rule) { return rule != 0u ? (w & 1) != 0 : w != 0; }
