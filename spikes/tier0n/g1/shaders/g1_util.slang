// G1 utilities: indirect dispatch arguments, an exclusive scan over interleaved records in WORK, and the frame's
// item list and paints (production's StripBuilder::Impl::prepare).
#include "g1_common.slang"

// ---------------------------------------------------------------- indirect arguments
// a: CTR slot of a count, b: threads per group (or items per group), c: argument set, d: multiplier
[shader("compute")]
[numthreads(1, 1, 1)]
void set_args(uint3 tid : SV_DispatchThreadID) {
  // after an overflow every later dispatch is empty: its counts may come from regions a skipped stage left stale
  uint n = overflowed() ? 0u : gCtr[pc.a] * max(pc.d, 1u);
  uint g = (n + pc.b - 1u) / pc.b;
  gCtr[K_ARGS + 4u * pc.c] = g;
  gCtr[K_ARGS + 4u * pc.c + 1u] = 1u;
  gCtr[K_ARGS + 4u * pc.c + 2u] = 1u;
}

// gCtr[pc.c] = ceil(gCtr[pc.a] / pc.b)
[shader("compute")]
[numthreads(1, 1, 1)]
void set_div(uint3 tid : SV_DispatchThreadID) {
  gCtr[pc.c] = overflowed() ? 0u : (gCtr[pc.a] + pc.b - 1u) / pc.b;
}

// ---------------------------------------------------------------- scan
// Exclusive prefix sums, in place, of n records of k words (k <= 4, each component on its own) at region pc.a.
// pc.b = k; n = pc.c != ~0 ? gCtr[pc.c] : pc.d; totals to CTR[pc.e + c] (pc.e != ~0) and CTR[K_SCANTOTAL + c].
// pc.f != 0: also argument set pc.g for ceil(total of component 0 / pc.f) groups (set_args folded into the scan, a
// dispatch and a barrier fewer; after an overflow the scan returns first, so the set keeps the frame's zero).
static const uint kScanGroup = 256u, kScanPer = 4u, kScanBlock = 1024u;
groupshared uint sWave[32];
groupshared uint sTot;

uint scan_n() { return pc.c != 0xffffffffu ? gCtr[pc.c] : pc.d; }
void scan_total(uint c, uint t) {
  gCtr[K_SCANTOTAL + c] = t;
  if (pc.e != 0xffffffffu) gCtr[pc.e + c] = t;
  if (c == 0u && pc.f != 0u) {
    gCtr[K_ARGS + 4u * pc.g] = (t + pc.f - 1u) / pc.f;
    gCtr[K_ARGS + 4u * pc.g + 1u] = 1u;
    gCtr[K_ARGS + 4u * pc.g + 2u] = 1u;
  }
}

uint wg_exclusive(uint v, uint lid, uint nthreads, out uint total) {
  uint pre = WavePrefixSum(v);
  uint ws = WaveActiveSum(v);
  uint w = lid / 32u;
  if (WaveIsFirstLane()) sWave[w] = ws;
  GroupMemoryBarrierWithGroupSync();
  if (lid < 32u) {
    uint x = lid < nthreads / 32u ? sWave[lid] : 0u;
    uint p = WavePrefixSum(x);
    uint t = WaveActiveSum(x);
    sWave[lid] = p;
    if (lid == 0u) sTot = t;
  }
  GroupMemoryBarrierWithGroupSync();
  uint r = pre + sWave[w];
  total = sTot;
  GroupMemoryBarrierWithGroupSync();
  return r;
}

[shader("compute")]
[numthreads(256, 1, 1)]
void scan_reduce(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // before any barrier, so uniform in the group
  uint n = scan_n(), k = pc.b;
  for (uint c = 0u; c < k; ++c) {
    uint s = 0u;
    for (uint e = 0u; e < kScanPer; ++e) {
      uint i = gid.x * kScanBlock + lid * kScanPer + e;
      if (i < n) s += wget(pc.a, i * k + c);
    }
    uint t;
    wg_exclusive(s, lid, kScanGroup, t);
    if (lid == 0u) wput(R_SCANTMP, gid.x * k + c, t);
  }
}

[shader("compute")]
[numthreads(1024, 1, 1)]
void scan_top(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // before any barrier, so uniform in the group
  uint n = scan_n(), k = pc.b;
  uint nb = (n + kScanBlock - 1u) / kScanBlock;
  uint per = (nb + 1023u) / 1024u;
  for (uint c = 0u; c < k; ++c) {
    uint s = 0u;
    for (uint e = 0u; e < per; ++e) {
      uint b = lid * per + e;
      if (b < nb) s += wget(R_SCANTMP, b * k + c);
    }
    uint t;
    uint base = wg_exclusive(s, lid, 1024u, t);
    for (uint e = 0u; e < per; ++e) {
      uint b = lid * per + e;
      if (b < nb) {
        uint v = wget(R_SCANTMP, b * k + c);
        wput(R_SCANTMP, b * k + c, base);
        base += v;
      }
    }
    if (lid == 0u) scan_total(c, t);
  }
}

// The whole scan in one group of 1024 (chunks of 4096 with a carry): one dispatch instead of four, for the small
// arrays most frames scan. Same sums, same results.
[shader("compute")]
[numthreads(1024, 1, 1)]
void scan_one(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // before any barrier, so uniform in the group
  uint n = scan_n(), k = pc.b;
  for (uint c = 0u; c < k; ++c) {
    uint carry = 0u;
    for (uint base = 0u; base < n; base += 4096u) {
      uint v[4];
      uint s = 0u;
      for (uint e = 0u; e < 4u; ++e) {
        uint i = base + lid * 4u + e;
        v[e] = i < n ? wget(pc.a, i * k + c) : 0u;
        s += v[e];
      }
      uint t;
      uint at = carry + wg_exclusive(s, lid, 1024u, t);
      for (uint e = 0u; e < 4u; ++e) {
        uint i = base + lid * 4u + e;
        if (i < n) wput(pc.a, i * k + c, at);
        at += v[e];
      }
      carry += t;
    }
    if (lid == 0u) scan_total(c, carry);
    AllMemoryBarrierWithGroupSync();
  }
}

[shader("compute")]
[numthreads(256, 1, 1)]
void scan_down(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // before any barrier, so uniform in the group
  uint n = scan_n(), k = pc.b;
  for (uint c = 0u; c < k; ++c) {
    uint v[4];
    uint s = 0u;
    for (uint e = 0u; e < kScanPer; ++e) {
      uint i = gid.x * kScanBlock + lid * kScanPer + e;
      v[e] = i < n ? wget(pc.a, i * k + c) : 0u;
      s += v[e];
    }
    uint t;
    uint base = wg_exclusive(s, lid, kScanGroup, t) + wget(R_SCANTMP, gid.x * k + c);
    for (uint e = 0u; e < kScanPer; ++e) {
      uint i = gid.x * kScanBlock + lid * kScanPer + e;
      if (i < n) wput(pc.a, i * k + c, base);
      base += v[e];
    }
  }
}

// ---------------------------------------------------------------- prepare
// A draw record (G1_DRAW_WORDS): path, a b c d e f (device transform), r g b a (premultiplied, sRGB-encoded,
// validated on the CPU), rule, entity, shows (the host's !(a == 0 || path empty)), anchor x y (the anchor form
// M (p - anchor) + (e, f); zero: production's apply).
bool draw_visible(uint d) {
  uint path = gDraws[d * G1_DRAW_WORDS];
  float a = asfloat(gDraws[d * G1_DRAW_WORDS + 10u]);
  return !(a == 0.0) && gPaths[4u * path + 1u] != 0u;  // production: c[3] == 0 || path->empty() leaves it out
}

[shader("compute")]
[numthreads(64, 1, 1)]
void prep_flags(uint3 tid : SV_DispatchThreadID) {
  uint d = tid.x;
  if (d == 0u) {  // sw_prep counts its big pairs into this set's x
    gCtr[K_ARGS + 4u * A_BIG + 1u] = 1u;
    gCtr[K_ARGS + 4u * A_BIG + 2u] = 1u;
  }
  if (d >= cU(C_NDRAWS)) return;
  wput(R_FLAGS, d, draw_visible(d) ? 1u : 0u);
}

// fixed.h to_fixed: floor(double(v) * 2^24 + 0.5), v in [0, 1], in integer arithmetic (exact)
uint to_fixed(float v) {
  uint bits = asuint(v);
  if ((bits & 0x7fffffffu) == 0u) return 0u;
  int be = int(bits >> 23);
  uint m = bits & 0x7fffffu;
  if (be == 0) be = 1;
  else m |= 0x800000u;
  int sh = be - 126;  // v * 2^24 = m * 2^(be - 150 + 24)
  if (sh >= 0) return m << uint(sh);
  uint s = uint(-sh);
  if (s >= 32u) return 0u;
  return (m + (1u << (s - 1u))) >> s;
}

// production's Paint for draw `d`, visible, at paint index `i`: flags (opaque when alpha is exactly 1), entity,
// colour with one zero, the colour in fixed point
void write_paint(uint d, uint i) {
  uint base = d * G1_DRAW_WORDS;
  float c[4];
  for (uint k = 0u; k < 4u; ++k) {
    c[k] = asfloat(gDraws[base + 7u + k]);
    if (c[k] == 0.0) c[k] = 0.0;  // one zero: -0 becomes +0
  }
  uint p = i * G1_PAINT_WORDS;
  if (p + G1_PAINT_WORDS > gConst[C_OCAP + 2u]) {
    overflow(O_PAINTS, p + G1_PAINT_WORDS);
    return;
  }
  gPaints[p + 0u] = c[3] == 1.0 ? kPaintOpaque : 0u;
  gPaints[p + 1u] = gDraws[base + 12u];
  gPaints[p + 2u] = 0u;
  gPaints[p + 3u] = 0u;
  for (uint k = 0u; k < 4u; ++k) {
    gPaints[p + 4u + k] = asuint(c[k]);
    gPaints[p + 8u + k] = to_fixed(c[k]);
  }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void prep_items(uint3 tid : SV_DispatchThreadID) {
  uint d = tid.x;
  if (d >= cU(C_NDRAWS) || !draw_visible(d)) return;
  uint i = wget(R_FLAGS, d);
  if (i >= cU(C_MAXPAINTS)) {
    error(E_PAINTS);
    return;
  }
  uint base = d * G1_DRAW_WORDS;
  wput(R_ITEMS, i * G1_ITEM_WORDS + 0u, d);
  wput(R_ITEMS, i * G1_ITEM_WORDS + 1u, gDraws[base]);
  wput(R_ITEMS, i * G1_ITEM_WORDS + 2u, gDraws[base + 11u]);
  write_paint(d, i);
}

// A paint-only frame (its geometry part equal to the frame whose coverage the buffers hold): the paints alone,
// at the paint indices that build scanned into R_FLAGS (the same visible set, so the same indices). Reads no
// other part of the coverage and writes nothing else.
[shader("compute")]
[numthreads(64, 1, 1)]
void prep_paints(uint3 tid : SV_DispatchThreadID) {
  uint d = tid.x;
  // word 13: the host's shows bit, by production's expression (part of the geometry key, so equal to the build's
  // draw_visible); read instead of the path, which a per-frame regime's paint-only frame does not upload
  if (d >= cU(C_NDRAWS) || gDraws[d * G1_DRAW_WORDS + 13u] == 0u) return;
  write_paint(d, wget(R_FLAGS, d));
}
