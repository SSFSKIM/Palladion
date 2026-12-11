// G1 assembly: production's process_row tail and build()'s assembly (strips.cpp), from the sweep's per-pair spans
// to production's strip buffer, byte for byte: per strip row its pairs in item order (`rows`), every pair's data at
// its place in the row-major concatenation (`rowdata`, `data_copy`), per wide tile its commands in item order then
// span order with offsets relative to the row's data, the tile words, and the simple and complex lists (`lists`).
#include "g1_common.slang"

static const uint P_ITEM = 0u, P_ROW = 1u, P_DATAN = 11u, P_SPANN = 12u, P_FINAL = 14u;

groupshared uint sWave[32];
groupshared uint sTot;
uint wg_exclusive(uint v, uint lid, out uint total) {  // 256 threads
  uint pre = WavePrefixSum(v);
  uint ws = WaveActiveSum(v);
  uint w = lid / 32u;
  if (WaveIsFirstLane()) sWave[w] = ws;
  GroupMemoryBarrierWithGroupSync();
  if (lid < 32u) {
    uint x = lid < 8u ? sWave[lid] : 0u;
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

// ---------------------------------------------------------------- the rows' pair lists
// Per strip row, its pairs in item order. Blocks of 32 consecutive items (one subgroup): `rw_span` finds a block's
// rows, `rw_count` counts per (block, row) its items in the row, `rw_rows` (a thread per row) turns them into the
// block's offsets in the row, in block order, and the row's count (R_ROWCNT, then scanned), and `rw_write` places
// every pair at its row's base + its block's offset + its rank among the block's lanes (a ballot).
struct ItemLane {
  uint it;
  int r0, r1;
  bool has;
};
ItemLane item_lane(uint j, uint l) {
  ItemLane x;
  x.it = 32u * j + l;
  x.has = x.it < gCtr[K_NITEMS];
  x.r0 = 0;
  x.r1 = -1;
  if (x.has) {
    x.r0 = int(wget(R_ITEMS, x.it * G1_ITEM_WORDS + 11u));
    x.r1 = int(wget(R_ITEMS, x.it * G1_ITEM_WORDS + 12u));
    x.has = x.r0 <= x.r1;
  }
  return x;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void rw_span(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint j = tid.x / 32u, l = tid.x % 32u;
  if (j >= gCtr[K_NIBLK]) return;
  ItemLane x = item_lane(j, l);
  int mn = WaveActiveMin(x.has ? x.r0 : 0x7fffffff), mx = WaveActiveMax(x.has ? x.r1 : -0x7fffffff);
  if (l == 0u) {
    bool any = mn <= mx;
    wput(R_RBSPAN, 2u * j, uint(any ? mn : 0));
    wput(R_RBSPAN, 2u * j + 1u, uint(any ? mx : -1));
    wput(R_RBSZ, j, any ? uint(mx - mn + 1) : 0u);
  }
}

// one subgroup per item block, over the rows of its span (per row a ballot of its items in registers: light work,
// and an item block of small scattered items spans many rows sparsely, so per-row records would cost more)
[shader("compute")]
[numthreads(64, 1, 1)]
void rw_count(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint j = tid.x / 32u, l = tid.x % 32u;
  if (j >= gCtr[K_NIBLK]) return;
  ItemLane x = item_lane(j, l);
  int mn = max(int(wget(R_RBSPAN, 2u * j)), 0), mx = min(int(wget(R_RBSPAN, 2u * j + 1u)), int(cU(C_NROWS)) - 1);
  uint base = wget(R_RBSZ, j);
  for (int R = mn; R <= mx; ++R) {
    uint c = wave_count(x.has && x.r0 <= R && R <= x.r1);
    if (l == 0u) wput(R_RBROW, base + uint(R - mn), c);
  }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void rw_rows(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  int R = int(tid.x / 32u);
  uint l = tid.x % 32u;
  if (uint(R) >= cU(C_NROWS)) return;
  // a subgroup per row: the item blocks whose span holds R, 32 at a time, in block order
  uint nb = gCtr[K_NIBLK], run = 0u;
  for (uint j0 = 0u; j0 < nb; j0 += 32u) {
    uint j = j0 + l;
    int mn = 0, mx = -1;
    if (j < nb) {
      mn = int(wget(R_RBSPAN, 2u * j));
      mx = int(wget(R_RBSPAN, 2u * j + 1u));
    }
    bool in = j < nb && mn <= R && R <= mx;
    uint o = in ? wget(R_RBSZ, j) + uint(R - mn) : 0u;
    uint c = in ? wget(R_RBROW, o) : 0u;
    uint before = WavePrefixSum(c);
    if (in) wput(R_RBROW, o, run + before);
    run += WaveActiveSum(c);
  }
  if (l == 0u) wput(R_ROWCNT, uint(R), run);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void rw_write(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint j = tid.x / 32u, l = tid.x % 32u;
  if (j >= gCtr[K_NIBLK]) return;
  ItemLane x = item_lane(j, l);
  int mn = max(int(wget(R_RBSPAN, 2u * j)), 0), mx = min(int(wget(R_RBSPAN, 2u * j + 1u)), int(cU(C_NROWS)) - 1);
  uint base = wget(R_RBSZ, j);
  for (int R = mn; R <= mx; ++R) {
    bool c = x.has && x.r0 <= R && R <= x.r1;
    uint rank = wave_prefix_count(c);
    if (c) {
      uint pos = wget(R_ROWCNT, uint(R)) + wget(R_RBROW, base + uint(R - mn)) + rank;
      wput(R_ROWPAIRS, pos, wget(R_PCNT, x.it) + uint(R - x.r0));
    }
  }
}

uint row_first(uint R) { return wget(R_ROWCNT, R); }
uint row_end(uint R) { return R + 1u < cU(C_NROWS) ? wget(R_ROWCNT, R + 1u) : gCtr[K_NPAIRS]; }

[shader("compute")]
[numthreads(64, 1, 1)]
void rowdata(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint e = tid.x;
  if (e >= gCtr[K_NPAIRS]) return;
  uint p = wget(R_ROWPAIRS, e);
  wput(R_ROWDATA, e, wget(R_PAIRS, p * G1_PAIR_WORDS + P_DATAN));
}

// one group of 32 per row-major pair: its data words to their final place (R_ROWDATA scanned). pc.a = 1: from the
// sweep's tile slots (each tile's words at slot k of the pair's data region, its offset in the pair's data in the
// tile list's second word, written by sw_spans); 0: contiguous at the region's start (round one's sweep)
[shader("compute")]
[numthreads(32, 1, 1)]
void data_copy(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;
  uint e = gid.x;
  if (e >= gCtr[K_NPAIRS]) return;
  uint p = wget(R_ROWPAIRS, e);
  uint q = p * G1_PAIR_WORDS;
  uint n = min(wget(R_PAIRS, q + P_DATAN), 32u * cU(C_NT4)), dst = wget(R_ROWDATA, e), src = wget(R_PSIZE, 3u * p + 1u);
  if (lid == 0u) wput(R_PAIRS, q + P_FINAL, dst);
  uint cap = gConst[C_OCAP + 0u];
  if (pc.a == 0u) {
    for (uint i = lid; i < n; i += 32u) {
      if (dst + i < cap) gData[dst + i] = wget(R_DATAUB, src + i);
      else overflow(O_DATA, dst + i + 1u);
    }
    return;
  }
  uint nt = min(wget(R_PAIRS, q + 13u), cU(C_NT4)), tb = wget(R_TCNT, 2u * p + 1u);
  uint npt = wget(R_PAIRS, q + 6u), nd = wget(R_PAIRS, q + 7u), scr = wget(R_PSIZE, 3u * p);
  uint ndp = nd <= 1u ? nd : 1u << (firstbithigh(nd - 1u) + 1u), ntp = npt <= 1u ? npt : 1u << (firstbithigh(npt - 1u) + 1u);
  uint tlist = scr + ndp + ntp + 4u * nd;
  // 32 tiles at a time, then each data tile among them copied by the subgroup (the fill and empty tiles skipped)
  for (uint c0 = 0u; c0 < nt; c0 += 32u) {
    uint k = c0 + lid;
    uint words = k < nt ? (wget(R_TRES, tb + k) >> 8) & 63u : 0u;
    uint off = words > 0u ? wget(R_SCRATCH, tlist + 2u * k + 1u) : 0u;
    uint bal = WaveActiveBallot(words > 0u).x;
    while (bal != 0u) {
      uint b = firstbitlow(bal);
      bal &= bal - 1u;
      uint wb = WaveReadLaneAt(words, b), o = dst + WaveReadLaneAt(off, b) + lid;
      if (lid < wb) {
        if (o < cap) gData[o] = wget(R_DATAUB, src + 32u * (c0 + b) + lid);
        else overflow(O_DATA, o + 1u);
      }
    }
  }
}

// the first span of pair p with x1 > x (spans ascending and disjoint), and the span's words
uint first_span_after(uint sb, uint ns, int x) {
  uint lo = 0u, hi = ns;
  while (lo < hi) {
    uint mid = (lo + hi) >> 1;
    if (int(wget(R_SPANS, (sb + mid) * 4u + 1u)) <= x) lo = mid + 1u;
    else hi = mid;
  }
  return lo;
}

// ---------------------------------------------------------------- commands
// Per wide tile, the commands of its row's pairs in pair (item) order, each pair's in span order. Blocks of 32
// consecutive row-major pairs (one subgroup; a block may straddle two rows, so wide tiles are keyed by their global
// index row * ntw + wt): `as_span` finds a block's wide tiles, `as_count` counts per (block, wide tile) its
// commands, `as_tiles` (a thread per wide tile) turns them into the block's offsets in the wide tile, in block order,
// and the wide tile's count (R_TCMD, then scanned to its first command), `as_write` writes every command at its wide
// tile's first + its block's offset + the commands of earlier lanes (a prefix sum) + its rank in its pair, and
// `as_finish` writes the tile words.
struct PairLane {
  uint p, item, sb, ns, pdata, R;
  int wt0, wt1;  // wide tiles in the row it reaches (wt1 < wt0: none)
  bool has;
};
PairLane pair_lane(uint j, uint l) {
  PairLane x;
  uint e = 32u * j + l;
  x.has = e < gCtr[K_NPAIRS];
  x.wt0 = 0;
  x.wt1 = -1;
  x.p = 0u; x.item = 0u; x.sb = 0u; x.ns = 0u; x.pdata = 0u; x.R = 0u;
  if (!x.has) return x;
  x.p = wget(R_ROWPAIRS, e);
  uint q = x.p * G1_PAIR_WORDS;
  x.R = wget(R_PAIRS, q + P_ROW);
  x.ns = wget(R_PAIRS, q + P_SPANN);
  x.sb = wget(R_PSIZE, 3u * x.p + 2u);
  x.item = wget(R_PAIRS, q + P_ITEM);
  uint e0 = row_first(x.R);
  uint rowbase = wget(R_ROWDATA, e0);
  x.pdata = wget(R_PAIRS, q + P_FINAL) - rowbase;
  if (x.ns == 0u) { x.has = false; return x; }
  int WA = int(cU(C_WA)), ww = int(cU(C_WW));
  int lo = max(int(wget(R_SPANS, x.sb * 4u)), 0), hi = min(int(wget(R_SPANS, (x.sb + x.ns - 1u) * 4u + 1u)), WA);
  if (lo >= hi) { x.has = false; return x; }
  x.wt0 = lo / ww;
  x.wt1 = (hi - 1) / ww;
  return x;
}
// the commands pair lane x makes in wide tile wt of its row; with `write`, written from command index c
uint pair_commands(PairLane x, int wt, bool write, uint c) {
  if (!x.has || wt < x.wt0 || wt > x.wt1) return 0u;
  int WA = int(cU(C_WA)), ww = int(cU(C_WW));
  int wx0 = wt * ww, wx1 = wx0 + ww;
  uint ccap = gConst[C_OCAP + 1u];
  uint k = 0u;
  uint ns = min(x.ns, 2u * cU(C_NT4) + 2u);  // a pair's span bound (pair_sizes)
  for (uint i = first_span_after(x.sb, ns, wx0); i < ns; ++i) {
    uint o = (x.sb + i) * 4u;
    int sx0 = int(wget(R_SPANS, o)), sx1 = int(wget(R_SPANS, o + 1u));
    if (sx0 >= wx1 || sx1 <= sx0) break;  // spans are ascending and non-empty (the second guards stale data)
    int cx0 = max(max(sx0, 0), wx0), cx1 = min(min(sx1, WA), wx1);
    if (cx0 >= cx1) continue;
    if (write) {
      uint op = wget(R_SPANS, o + 2u), off = wget(R_SPANS, o + 3u);
      uint w0w = op | (uint(cx0 - wx0) << 4) | (uint(cx1 - 1 - wx0) << 10) | (x.item << 16);
      uint w1w = op != kOpFill ? x.pdata + off + uint(cx0 - sx0) * (op == kOpMask ? 8u : 2u) : 0u;
      uint cc = c + k;
      if (2u * cc + 1u < ccap) {
        gCmds[2u * cc] = w0w;
        gCmds[2u * cc + 1u] = w1w;
      } else {
        overflow(O_CMDS, 2u * cc + 2u);
      }
    }
    k += 1u;
  }
  return k;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void as_span(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint j = tid.x / 32u, l = tid.x % 32u;
  if (j >= gCtr[K_NABLK]) return;
  PairLane x = pair_lane(j, l);
  uint ntw = cU(C_NTW);
  int g0 = int(x.R * ntw) + x.wt0, g1 = int(x.R * ntw) + x.wt1;
  int mn = WaveActiveMin(x.has ? g0 : 0x7fffffff), mx = WaveActiveMax(x.has ? g1 : -0x7fffffff);
  if (l == 0u) {
    bool any = mn <= mx;
    wput(R_ABSPAN, 2u * j, uint(any ? mn : 0));
    wput(R_ABSPAN, 2u * j + 1u, uint(any ? mx : -1));
    wput(R_ABSZ, j, any ? uint(mx - mn + 1) : 0u);
  }
}

// one subgroup per (pair block, wide tile) record, 2 per group of 64
[shader("compute")]
[numthreads(64, 1, 1)]
void as_count(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint r = tid.x / 32u, l = tid.x % 32u;
  if (r >= gCtr[K_NABROW]) return;
  uint j = record_block(r, R_ABSZ, gCtr[K_NABLK]);
  int T = int(wget(R_ABSPAN, 2u * j)) + int(r - wget(R_ABSZ, j));
  PairLane x = pair_lane(j, l);
  uint ntw = cU(C_NTW);
  uint n = WaveActiveSum(pair_commands(x, T - int(x.R * ntw), false, 0u));
  if (l == 0u) wput(R_ABROW, r, n);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void as_tiles(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint T = tid.x / 32u, l = tid.x % 32u, ntw = cU(C_NTW);
  if (T >= ntw * cU(C_NROWS)) return;
  uint R = T / ntw;
  uint e1 = min(row_end(R), gCtr[K_NPAIRS]), e0 = min(row_first(R), e1);
  // a subgroup per wide tile: the row's pair blocks whose span holds T, 32 at a time, in block order
  uint run = 0u;
  if (e0 < e1) {
    uint jb = e0 / 32u, je = (e1 - 1u) / 32u;
    for (uint j0 = jb; j0 <= je; j0 += 32u) {
      uint j = j0 + l;
      int mn = 0, mx = -1;
      if (j <= je) {
        mn = int(wget(R_ABSPAN, 2u * j));
        mx = int(wget(R_ABSPAN, 2u * j + 1u));
      }
      bool in = j <= je && mn <= int(T) && int(T) <= mx;
      uint o = in ? wget(R_ABSZ, j) + (T - uint(mn)) : 0u;
      uint c = in ? wget(R_ABROW, o) : 0u;
      uint before = WavePrefixSum(c);
      if (in) wput(R_ABROW, o, run + before);
      run += WaveActiveSum(c);
    }
  }
  if (l == 0u) {
    wput(R_TCMD, T, run);
    gTiles[4u * T + 1u] = run;
  }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void as_write(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint r = tid.x / 32u, l = tid.x % 32u;
  if (r >= gCtr[K_NABROW]) return;
  uint j = record_block(r, R_ABSZ, gCtr[K_NABLK]);
  int T = int(wget(R_ABSPAN, 2u * j)) + int(r - wget(R_ABSZ, j));
  uint ntw = cU(C_NTW);
  if (T < 0 || T >= int(ntw * cU(C_NROWS))) return;
  PairLane x = pair_lane(j, l);
  int wt = T - int(x.R * ntw);
  uint n = pair_commands(x, wt, false, 0u);
  uint before = WavePrefixSum(n);
  if (n > 0u) pair_commands(x, wt, true, wget(R_TCMD, uint(T)) + wget(R_ABROW, r) + before);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void as_finish(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint T = tid.x, ntw = cU(C_NTW), ww = cU(C_WW), nt4 = cU(C_NT4);
  if (T >= ntw * cU(C_NROWS)) return;
  uint R = T / ntw, wt = T % ntw;
  uint k = gTiles[4u * T + 1u];
  uint e0 = row_first(R), e1 = row_end(R);
  uint rowbase = e0 < e1 ? wget(R_ROWDATA, e0) : 0u;
  uint cb = 0u;
  if (k > 0u)
    for (uint b = 0u; b < ww / 4u; ++b)
      if ((wget(R_OWNER, R * nt4 + (ww / 4u) * wt + b) & 0x80000000u) != 0u) cb |= 1u << b;
  gTiles[4u * T] = k > 0u ? wget(R_TCMD, T) : 0u;
  gTiles[4u * T + 2u] = k > 0u ? rowbase : 0u;
  gTiles[4u * T + 3u] = cb;
  wput(R_WTFLAG, T, cb != 0u ? 1u : 0u);
}

// after the scan of R_WTFLAG: simple tiles ascending, then complex ones ascending
[shader("compute")]
[numthreads(64, 1, 1)]
void lists(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint t = tid.x, nt = cU(C_NTW) * cU(C_NROWS);
  if (t >= nt) return;
  uint rank = wget(R_WTFLAG, t);
  uint nsimple = nt - gCtr[K_NCOMPLEX];
  if (gTiles[4u * t + 3u] != 0u) gLists[nsimple + rank] = t;
  else gLists[t - rank] = t;
}
