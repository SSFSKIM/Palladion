// G1, FXP builds only: FXP's grid (spikes/tier0n/fxp/src/strips_fxp.cpp, `snap_all`), applied to flatten's output.
// Every segment reaching beyond the band O is cut at float midpoints (0.5 a + 0.5 b) until each part lies in O or
// is decided: above, below or right of the frame (band I) it is dropped, left of it it becomes a vertical line at
// x = -2 over its rows (clamped to O); a part in O is snapped to 2^-8 px (nearest, ties to even) and dropped when
// it has zero length on the grid. The parts keep the recursion's order (first half first), so a segment's outputs
// follow the serial builder's. Contour starts move to the first output of each contour that has any, and every
// item's bounds and strip rows are recomputed on the snapped segments, as FxpBuilder does.
//
// Per segment slot of flatten's layout (segment bounds), in three passes and two scans:
//   fx_count: its outputs (the clip walked without writing) and, if any, its contour's first such segment (atomic
//             min: the result does not depend on the order);
//   scan R_FXN (output places), fx_conts (which contours keep a start), scan R_FXCN (their places);
//   fx_emit: the outputs at their places and the kept contour starts; fx_items: the items' new bases, counts,
//            bounds and rows.
#include "g1_common.slang"

// nearbyint (ties to even, the sign of zero kept) of v, an integer-valued-or-not float with |v| < 2^23
float rne(float v) {
  float f = floor(v), d = v - f;
  float r = d > 0.5f ? f + 1.0f : (d < 0.5f ? f : ((f - 2.0f * floor(0.5f * f)) == 0.0f ? f : f + 1.0f));
  if (r == 0.0f) r = asfloat(asuint(v) & 0x80000000u);
  return r;
}

// the snapped segment of (a, b), or false when it has zero length on the grid
bool snapped(float4 g, out float4 o) {
  float X0 = rne(g.x * 256.0f), Y0 = rne(g.y * 256.0f), X1 = rne(g.z * 256.0f), Y1 = rne(g.w * 256.0f);
  o = float4(X0 * 0.00390625f, Y0 * 0.00390625f, X1 * 0.00390625f, Y1 * 0.00390625f);
  return !(X0 == X1 && Y0 == Y1);
}

float4 bandO() { return float4(cF(C_BANDO), cF(C_BANDO + 1u), cF(C_BANDO + 2u), cF(C_BANDO + 3u)); }
float4 bandI() { return float4(cF(C_BANDI), cF(C_BANDI + 1u), cF(C_BANDI + 2u), cF(C_BANDI + 3u)); }
bool in_o(float4 o, float x, float y) { return x >= o.x && x <= o.z && y >= o.y && y <= o.w; }

static const uint kClipOut = 0u, kClipDrop = 1u, kClipSplit = 2u;
static const uint kClipDepth = 400u;  // strips_fxp.cpp's cap (reached only by non-finite input, refused earlier)

// one node of the clip at depth d: its decision, and the segment it outputs (before snapping)
uint clip_node(float4 g, uint d, out float4 out_seg) {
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
  if (d >= kClipDepth) return kClipDrop;
  return kClipSplit;
}

// The clip's outputs of segment g, in order: counted (`write` false) or written from R_SEGS slot `at`. The
// recursion is walked without a stack: a node is its path from the root (one bit per level, 0 the first half),
// recomputed from the root when visited; only segments leaving O take more than the root.
struct Clip {
  uint bits[13];  // 416 >= kClipDepth levels
  uint n;
  bool failed;

  [mutating] void run(float4 g, bool write, uint at) {
    n = 0u;
    failed = false;
    float4 os;
    uint c = clip_node(g, 0u, os);
    if (c != kClipSplit) {
      emit(c, os, write, at);
      return;
    }
    for (uint i = 0u; i < 13u; ++i) bits[i] = 0u;
    uint d = 1u;  // at the root's first half
    for (uint guard = 0u; guard < (1u << 16); ++guard) {
      float4 s = node(g, d);
      c = clip_node(s, d, os);
      if (c == kClipSplit) {
        set(d, 0u);
        d += 1u;
        continue;
      }
      emit(c, os, write, at);
      while (d > 0u && get(d - 1u) == 1u) d -= 1u;
      if (d == 0u) return;
      set(d - 1u, 1u);
    }
    failed = true;  // never for finite input (each level halves the part; a part shorter than O's margin is decided)
  }
  uint get(uint i) { return (bits[i >> 5] >> (i & 31u)) & 1u; }
  [mutating] void set(uint i, uint b) {
    uint m = 1u << (i & 31u);
    bits[i >> 5] = b != 0u ? (bits[i >> 5] | m) : (bits[i >> 5] & ~m);
  }
  float4 node(float4 g, uint d) {
    float4 s = g;
    for (uint i = 0u; i < d; ++i) {
      float mx = 0.5f * s.x + 0.5f * s.z, my = 0.5f * s.y + 0.5f * s.w;
      s = get(i) == 0u ? float4(s.x, s.y, mx, my) : float4(mx, my, s.z, s.w);
    }
    return s;
  }
  [mutating] void emit(uint c, float4 os, bool write, uint at) {
    if (c != kClipOut) return;
    float4 q;
    if (!snapped(os, q)) return;
    if (write) {
      uint w = (at + n) * 4u;
      wputf(R_SEGS, w, q.x);
      wputf(R_SEGS, w + 1u, q.y);
      wputf(R_SEGS, w + 2u, q.z);
      wputf(R_SEGS, w + 3u, q.w);
    }
    n += 1u;
  }
};

// the item whose slots (flatten's layout, item word `word` its base, ascending) hold slot g: an item without slots
// shares its base with the next item, so the last base <= g is the holder
uint item_of_slot(uint g, uint word) {
  uint lo = 0u, hi = gCtr[K_NITEMS] - 1u;
  while (lo < hi) {
    uint mid = (lo + hi + 1u) >> 1;
    if (wget(R_ITEMS, mid * G1_ITEM_WORDS + word) <= g) lo = mid;
    else hi = mid - 1u;
  }
  return lo;
}

struct Slot {
  bool has;
  uint it, s, cont;  // item, item-local segment, its contour's slot (~0: before the first contour)
  float4 g;
};
Slot slot_of(uint g) {
  Slot x;
  x.has = false;
  x.it = 0u;
  x.s = 0u;
  x.cont = 0xffffffffu;
  x.g = float4(0.0, 0.0, 0.0, 0.0);
  if (gCtr[K_NITEMS] == 0u) return x;
  x.it = item_of_slot(g, 3u);
  uint ib = x.it * G1_ITEM_WORDS;
  uint base = wget(R_ITEMS, ib + 3u), nseg = wget(R_ITEMS, ib + 4u);
  if (g < base || g - base >= nseg) return x;
  x.has = true;
  x.s = g - base;
  uint o = g * 4u;
  x.g = float4(wgetf(R_RAWSEG, o), wgetf(R_RAWSEG, o + 1u), wgetf(R_RAWSEG, o + 2u), wgetf(R_RAWSEG, o + 3u));
  // its contour: upper_bound(contours, s) - 1
  uint cb = wget(R_ITEMS, ib + 5u), nc = wget(R_ITEMS, ib + 6u);
  uint lo = 0u, hi = nc;
  while (lo < hi) {
    uint mid = (lo + hi) >> 1;
    if (wget(R_RAWCONT, cb + mid) <= x.s) lo = mid + 1u;
    else hi = mid;
  }
  if (lo > 0u) x.cont = cb + lo - 1u;
  return x;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void fx_count(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint g = tid.x;
  if (g >= gCtr[K_NSEGBOUND]) return;
  Slot x = slot_of(g);
  uint n = 0u;
  if (x.has) {
    Clip c;
    c.run(x.g, false, 0u);
    if (c.failed) error(E_CURVE);
    n = c.n;
    if (n > 0u && x.cont != 0xffffffffu) {
      if (!wfits(R_FXCF, x.cont)) overflow(R_FXCF, x.cont + 1u);
      else {
        uint old;
        InterlockedMin(gWork[regOff(R_FXCF) + x.cont], x.s, old);
      }
    }
  }
  wput(R_FXN, g, n);
}

// per contour slot: 1 if its contour keeps a start (some segment of it snaps to an output)
[shader("compute")]
[numthreads(64, 1, 1)]
void fx_conts(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint q = tid.x;
  if (q >= gCtr[K_NCONTBOUND]) return;
  uint keep = 0u;
  if (gCtr[K_NITEMS] != 0u) {
    uint it = item_of_slot(q, 5u);
    uint ib = it * G1_ITEM_WORDS;
    uint cb = wget(R_ITEMS, ib + 5u), nc = wget(R_ITEMS, ib + 6u);
    keep = q >= cb && q - cb < nc && wget(R_FXCF, q) != 0xffffffffu ? 1u : 0u;
  }
  wput(R_FXCN, q, keep);
}

// a scanned region's value at i, or its total past the end
uint scanned_at(uint r, uint i, uint n, uint total) { return i < n ? wget(r, i) : total; }

[shader("compute")]
[numthreads(64, 1, 1)]
void fx_emit(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint g = tid.x;
  if (g >= gCtr[K_NSEGBOUND]) return;
  Slot x = slot_of(g);
  if (!x.has) return;
  uint at = wget(R_FXN, g);
  Clip c;
  c.run(x.g, true, at);
  if (c.n > 0u && x.cont != 0xffffffffu && wget(R_FXCF, x.cont) == x.s) {
    uint nb = gCtr[K_NSEGBOUND];
    uint item_base = scanned_at(R_FXN, wget(R_ITEMS, x.it * G1_ITEM_WORDS + 3u), nb, gCtr[K_NSNAP]);
    wput(R_CONT, wget(R_FXCN, x.cont), at - item_base);
  }
}

// per item (a group of 64): its snapped segments' and contours' bases and counts, bounds (Bounds::add over every
// endpoint: min and max, so any order gives the same bits) and strip rows
groupshared float4 sFxBox[64];
groupshared uint sFxStop;
[shader("compute")]
[numthreads(64, 1, 1)]
void fx_items(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  // the overflow flag read once for the whole group (overflowed() is uniform only within a subgroup)
  if (lid == 0u) sFxStop = (gCtr[K_ERROR] & E_OVERFLOW) != 0u ? 1u : 0u;
  GroupMemoryBarrierWithGroupSync();
  if (sFxStop != 0u) return;
  uint it = gid.x;
  if (it >= gCtr[K_NITEMS]) return;
  uint ib = it * G1_ITEM_WORDS;
  uint B = wget(R_ITEMS, ib + 3u), N = wget(R_ITEMS, ib + 4u), CB = wget(R_ITEMS, ib + 5u), NC = wget(R_ITEMS, ib + 6u);
  uint nb = gCtr[K_NSEGBOUND], ncb = gCtr[K_NCONTBOUND];
  uint sb = scanned_at(R_FXN, B, nb, gCtr[K_NSNAP]), se = scanned_at(R_FXN, B + N, nb, gCtr[K_NSNAP]);
  uint cb = scanned_at(R_FXCN, CB, ncb, gCtr[K_NFXCONT]), ce = scanned_at(R_FXCN, CB + NC, ncb, gCtr[K_NFXCONT]);
  uint nseg = se - sb;
  float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
  for (uint i = lid; i < nseg; i += 64u) {
    uint o = (sb + i) * 4u;
    float ax = wgetf(R_SEGS, o), ay = wgetf(R_SEGS, o + 1u), bx = wgetf(R_SEGS, o + 2u), by = wgetf(R_SEGS, o + 3u);
    x0 = fminp(fminp(x0, ax), bx);
    x1 = fmaxp(fmaxp(x1, ax), bx);
    y0 = fminp(fminp(y0, ay), by);
    y1 = fmaxp(fmaxp(y1, ay), by);
  }
  sFxBox[lid] = float4(x0, y0, x1, y1);
  GroupMemoryBarrierWithGroupSync();
  if (lid != 0u) return;
  for (uint t = 1u; t < 64u; ++t) {
    float4 q = sFxBox[t];
    x0 = fminp(x0, q.x);
    y0 = fminp(y0, q.y);
    x1 = fmaxp(x1, q.z);
    y1 = fmaxp(y1, q.w);
  }
  int HA = int(cU(C_HA)), nrows = int(cU(C_NROWS));
  int r0 = 0, r1 = -1;
  if (nseg > 0u) {
    r0 = max(floor_clamped(y0, -1, HA) >> 2, 0);
    r1 = min(floor_clamped(y1, -1, HA) >> 2, nrows - 1);
    if (r1 < r0) { r0 = 0; r1 = -1; }
  }
  wput(R_ITEMS, ib + 3u, sb);
  wput(R_ITEMS, ib + 4u, nseg);
  wput(R_ITEMS, ib + 5u, cb);
  wput(R_ITEMS, ib + 6u, ce - cb);
  wputf(R_ITEMS, ib + 7u, x0);
  wputf(R_ITEMS, ib + 8u, y0);
  wputf(R_ITEMS, ib + 9u, x1);
  wputf(R_ITEMS, ib + 10u, y1);
  wput(R_ITEMS, ib + 11u, uint(r0));
  wput(R_ITEMS, ib + 12u, uint(r1));
  wput(R_PCNT, it, r1 >= r0 ? uint(r1 - r0 + 1) : 0u);
}
