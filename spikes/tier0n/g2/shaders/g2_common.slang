// G2's kernels (notes/g2.md): shared declarations. Every rule is model.cpp's (the CPU model is the oracle these
// kernels equal byte for byte); float operations are written in the model's order and decorated NoContraction
// (spv_tool.py), division and sqrt go through exact.slang.
#pragma once
#include "g2_layout.h"
#include "exact.slang"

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

// floor(num / (den * G2_TILE_GRID)) for den > 0 (the tile column of a crossing): a float estimate corrected by exact
// products, so no 64-bit division (|num| < 2^50, den < 2^25: the estimate is within 2 of the quotient, which lies
// within 2^14 of the frame; far outside it the result is clamped, and the callers clamp to the frame's tiles anyway;
// |q den G2_TILE_GRID| < 2^20 2^25 2^14 = 2^59)
int64_t floor_tiles(int64_t num, int64_t den) {
  int q = int(clamp(floor(float(num) / (float(den) * float(G2_TILE_GRID))), -1048576.0f, 1048576.0f));
  for (int i = 0; i < 8 && mul32(q, den) * G2_TILE_GRID > num; ++i) q -= 1;
  for (int i = 0; i < 8 && mul32(q + 1, den) * G2_TILE_GRID <= num; ++i) q += 1;
  return q;
}

// ---------------------------------------------------------------- the edge rule (FXP's; model.cpp Edge)
struct Edge {
  int64_t xt, yt, dx, dy;
  int dir;
  int64_t sx, sy, ex, ey;
};
Edge edge_of(int4 s) {
  Edge e;
  e.sx = s.x; e.sy = s.y; e.ex = s.z; e.ey = s.w;
  if (s.y < s.w) {
    e.xt = s.x; e.yt = s.y; e.dx = int64_t(s.z) - s.x; e.dy = int64_t(s.w) - s.y; e.dir = 1;
  } else if (s.y > s.w) {
    e.xt = s.z; e.yt = s.w; e.dx = int64_t(s.x) - s.z; e.dy = int64_t(s.y) - s.w; e.dir = -1;
  } else {
    e.xt = s.x; e.yt = s.y; e.dx = int64_t(s.z) - s.x; e.dy = 0; e.dir = 0;
  }
  return e;
}
bool in_rows(Edge e, int64_t Y) { return e.yt <= Y && Y < e.yt + e.dy; }
bool right_of(Edge e, int64_t X, int64_t Y) { return mul32(X - e.xt, e.dy) - mul32(Y - e.yt, e.dx) > 0; }
// x extent where the segment meets the closed band ylo <= y <= yhi, as numerators over den
bool x_in_band(Edge e, int64_t ylo, int64_t yhi, out int64_t lo, out int64_t hi, out int64_t den) {
  lo = 0; hi = 0; den = 1;
  if (e.dy == 0) {
    if (e.yt < ylo || e.yt > yhi) return false;
    lo = min(e.xt, e.xt + e.dx); hi = max(e.xt, e.xt + e.dx); den = 1;
    return true;
  }
  int64_t a = max(ylo, e.yt), b = min(yhi, e.yt + e.dy);
  if (a > b) return false;
  int64_t na = mul32(e.xt, e.dy) + mul32(a - e.yt, e.dx), nb = mul32(e.xt, e.dy) + mul32(b - e.yt, e.dx);
  lo = min(na, nb); hi = max(na, nb); den = e.dy;
  return true;
}
bool meets(Edge e, int64_t x0, int64_t x1, int64_t y0, int64_t y1) {
  int64_t lo, hi, den;
  if (!x_in_band(e, y0, y1, lo, hi, den)) return false;
  return lo <= mul32(x1, den) && hi >= mul32(x0, den);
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
