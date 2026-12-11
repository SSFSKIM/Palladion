// G1: production's strip builder (cpp/render/tier0/src/strips.cpp, coverage.cpp, cpp/curve/src/flatten.cpp) as
// GPU kernels computing the same function. Shared declarations: the binding table (g1_layout.h), region access with
// capacity checks, and production's small float helpers, each written as production writes it (no contraction:
// spv_tool.py decorates every float op NoContraction; division and sqrt through exact.slang).
#pragma once
#include "g1_layout.h"
// G1_FXP=1 builds FXP's canonical-edge rule (spikes/tier0n/fxp, notes/fxp.md: segments snapped to 2^-8 px, the
// side test in int64, no binary64) instead of production's binary64 rule; Metal has no binary64.
#ifndef G1_FXP
#define G1_FXP 0
#endif
#include "exact.slang"

[[vk::binding(G1_B_CONST, 0)]] RWStructuredBuffer<uint> gConst;
[[vk::binding(G1_B_DRAWS, 0)]] RWStructuredBuffer<uint> gDraws;
[[vk::binding(G1_B_PATHS, 0)]] RWStructuredBuffer<uint> gPaths;
[[vk::binding(G1_B_VERBS, 0)]] RWStructuredBuffer<uint> gVerbs;
[[vk::binding(G1_B_POINTS, 0)]] RWStructuredBuffer<uint> gPoints;
[[vk::binding(G1_B_WORK, 0)]] RWStructuredBuffer<uint> gWork;
[[vk::binding(G1_B_PAINTS, 0)]] RWStructuredBuffer<uint> gPaints;
[[vk::binding(G1_B_DATA, 0)]] RWStructuredBuffer<uint> gData;
[[vk::binding(G1_B_TILES, 0)]] RWStructuredBuffer<uint> gTiles;
[[vk::binding(G1_B_CMDS, 0)]] RWStructuredBuffer<uint> gCmds;
[[vk::binding(G1_B_LISTS, 0)]] RWStructuredBuffer<uint> gLists;
[[vk::binding(G1_B_CTR, 0)]] RWStructuredBuffer<uint> gCtr;

struct Push { uint a, b, c, d, e, f, g, h; };
[[vk::push_constant]] ConstantBuffer<Push> pc;

uint cU(uint i) { return gConst[i]; }
float cF(uint i) { return asfloat(gConst[i]); }
uint regOff(uint r) { return gConst[C_REG + 2u * r]; }
uint regCap(uint r) { return gConst[C_REG + 2u * r + 1u]; }

void overflow(uint slot, uint needed) {
  InterlockedOr(gCtr[K_ERROR], E_OVERFLOW);
  InterlockedMax(gCtr[K_OVER + slot], needed);
}
void error(uint e) { InterlockedOr(gCtr[K_ERROR], e); }
// A stage after an overflow computes nothing (the frame runs again, grown), so it cannot loop on data the overflow
// left stale. Uniform within a subgroup; used only where a subgroup is the whole group or nothing synchronises.
bool overflowed() { return WaveReadLaneFirst((gCtr[K_ERROR] & E_OVERFLOW) != 0u ? 1u : 0u) != 0u; }

// region word i (capacity-checked: a write beyond records the need, a read beyond returns 0)
uint wget(uint r, uint i) { return i < regCap(r) ? gWork[regOff(r) + i] : 0u; }
void wput(uint r, uint i, uint v) {
  if (i < regCap(r)) gWork[regOff(r) + i] = v;
  else overflow(r, i + 1u);
}
float wgetf(uint r, uint i) { return asfloat(wget(r, i)); }
void wputf(uint r, uint i, float v) { wput(r, i, asuint(v)); }
double wgetd(uint r, uint i) { return asdouble(wget(r, i), wget(r, i + 1u)); }
void wputd(uint r, uint i, double v) {
  uint lo, hi;
  asuint(v, lo, hi);
  wput(r, i, lo);
  wput(r, i + 1u, hi);
}
bool wfits(uint r, uint i) { return i < regCap(r); }

// WavePrefixCountBits / WaveActiveCountBits through the ballot (Slang has no Metal form of the two; the same bits)
uint wave_prefix_count(bool b) { return countbits(WaveActiveBallot(b).x & ((1u << WaveGetLaneIndex()) - 1u)); }
uint wave_count(bool b) { return countbits(WaveActiveBallot(b).x); }

// the block holding record r, given the blocks' record counts scanned in `sizes` (a block without records shares
// its base with the next one, so the largest base <= r is a block that holds r)
uint record_block(uint r, uint sizes, uint nblocks) {
  if (nblocks == 0u) return 0u;  // callers never ask then; without it, hi wraps and the search never ends
  uint lo = 0u, hi = nblocks - 1u;
  while (lo < hi) {
    uint mid = (lo + hi + 1u) >> 1;
    if (wget(sizes, mid) <= r) lo = mid;
    else hi = mid - 1u;
  }
  return lo;
}

// production's floor_clamped: floor(v) clamped to [lo, hi], defined for any float
int floor_clamped(float v, int lo, int hi) {
  if (!(v >= float(lo))) return lo;
  if (!(v <= float(hi))) return hi;
  return int(floor(v));
}
float fminp(float a, float b) { return (b < a) ? b : a; }  // std::min(a, b)
float fmaxp(float a, float b) { return (a < b) ? b : a; }  // std::max(a, b)
double dminp(double a, double b) { return (b < a) ? b : a; }
double dmaxp(double a, double b) { return (a < b) ? b : a; }

// curve::Affine::apply: {a x + c y + e, b x + d y + f}
float2 affine_apply(float m[6], float2 p) { return float2((m[0] * p.x + m[2] * p.y) + m[4], (m[1] * p.x + m[3] * p.y) + m[5]); }
// the anchor form: the subtraction first, in float32 (exact for a = 0: p - 0 is p, signed zeros included)
float2 anchored_apply(float m[6], float2 an, float2 p) { return affine_apply(m, float2(p.x - an.x, p.y - an.y)); }

static const uint kOpFill = 1u, kOpMask = 2u, kOpAlpha = 3u;
static const uint kPaintOpaque = 256u;
static const float kViewPad = 1.0;
