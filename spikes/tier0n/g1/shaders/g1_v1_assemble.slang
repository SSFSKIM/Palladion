// G1 round one (b46c44823), kept so a stage can be switched back for bisecting (G1_V1=<stage>,...; g1.cpp).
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

// pc.a: 0 count (R_ROWCNT), 1 write (R_ROWPAIRS at the scanned offsets). One group of 256 per strip row.
[shader("compute")]
[numthreads(256, 1, 1)]
void rows_v1(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  int R = int(gid.x);
  uint n = gCtr[K_NITEMS];
  uint base = pc.a != 0u ? wget(R_ROWCNT, uint(R)) : 0u;
  for (uint c0 = 0u; c0 < n; c0 += 256u) {
    uint it = c0 + lid;
    bool inr = false;
    int r0 = 0;
    if (it < n) {
      r0 = int(wget(R_ITEMS, it * G1_ITEM_WORDS + 11u));
      int r1 = int(wget(R_ITEMS, it * G1_ITEM_WORDS + 12u));
      inr = r0 <= R && R <= r1;
    }
    uint t;
    uint rank = wg_exclusive(inr ? 1u : 0u, lid, t);
    if (pc.a != 0u && inr) wput(R_ROWPAIRS, base + rank, wget(R_PCNT, it) + uint(R - r0));
    base += t;
  }
  if (pc.a == 0u && lid == 0u) wput(R_ROWCNT, uint(R), base);
}

uint row_first(uint R) { return wget(R_ROWCNT, R); }
uint row_end(uint R) { return R + 1u < cU(C_NROWS) ? wget(R_ROWCNT, R + 1u) : gCtr[K_NPAIRS]; }

[numthreads(64, 1, 1)]
void rowdata_unused(uint3 tid : SV_DispatchThreadID) {
  uint e = tid.x;
  if (e >= gCtr[K_NPAIRS]) return;
  uint p = wget(R_ROWPAIRS, e);
  wput(R_ROWDATA, e, wget(R_PAIRS, p * G1_PAIR_WORDS + P_DATAN));
}

// one group of 32 per row-major pair: its data words to their final place (R_ROWDATA scanned)
[numthreads(32, 1, 1)]
void data_copy_unused(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  uint e = gid.x;
  if (e >= gCtr[K_NPAIRS]) return;
  uint p = wget(R_ROWPAIRS, e);
  uint n = wget(R_PAIRS, p * G1_PAIR_WORDS + P_DATAN), dst = wget(R_ROWDATA, e), src = wget(R_PSIZE, 3u * p + 1u);
  if (lid == 0u) wput(R_PAIRS, p * G1_PAIR_WORDS + P_FINAL, dst);
  uint cap = gConst[C_OCAP + 0u];
  for (uint i = lid; i < n; i += 32u) {
    if (dst + i < cap) gData[dst + i] = wget(R_DATAUB, src + i);
    else overflow(O_DATA, dst + i + 1u);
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

// pc.a: 0 count (each wide tile's commands to its tile word 1, the row's total to R_ROWCMD), 1 write.
// One group of 256 per strip row; wide tiles in chunks of 256.
[shader("compute")]
[numthreads(256, 1, 1)]
void assemble_v1(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  uint R = gid.x;
  uint ntw = cU(C_NTW), ww = cU(C_WW), nt4 = cU(C_NT4);
  int WA = int(cU(C_WA));
  uint e0 = row_first(R), e1 = row_end(R);
  uint rowbase = e0 < e1 ? wget(R_ROWDATA, e0) : 0u;
  uint cbase = pc.a != 0u ? wget(R_ROWCMD, R) : 0u;
  uint ccap = gConst[C_OCAP + 1u];
  for (uint w0 = 0u; w0 < ntw; w0 += 256u) {
    uint wt = w0 + lid;
    bool act = wt < ntw;
    int wx0 = int(wt * ww), wx1 = wx0 + int(ww);
    uint tile = R * ntw + wt;
    uint count = 0u;
    if (pc.a != 0u && act) count = gTiles[4u * tile + 1u];
    uint t;
    uint start = cbase + wg_exclusive(count, lid, t);
    uint k = 0u;
    if (act)
      for (uint e = e0; e < e1; ++e) {
        uint p = wget(R_ROWPAIRS, e), q = p * G1_PAIR_WORDS;
        uint ns = wget(R_PAIRS, q + P_SPANN);
        if (ns == 0u) continue;
        uint sb = wget(R_PSIZE, 3u * p + 2u);
        uint item = wget(R_PAIRS, q + P_ITEM);
        uint pdata = pc.a != 0u ? wget(R_PAIRS, q + P_FINAL) - rowbase : 0u;
        for (uint i = first_span_after(sb, ns, wx0); i < ns; ++i) {
          uint o = (sb + i) * 4u;
          int sx0 = int(wget(R_SPANS, o)), sx1 = int(wget(R_SPANS, o + 1u));
          if (sx0 >= wx1) break;
          int cx0 = max(max(sx0, 0), wx0), cx1 = min(min(sx1, WA), wx1);
          if (cx0 >= cx1) continue;
          if (pc.a != 0u) {
            uint op = wget(R_SPANS, o + 2u), off = wget(R_SPANS, o + 3u);
            uint c = start + k;
            uint w0w = op | (uint(cx0 - wx0) << 4) | (uint(cx1 - 1 - wx0) << 10) | (item << 16);
            uint w1w = op != kOpFill ? pdata + off + uint(cx0 - sx0) * (op == kOpMask ? 8u : 2u) : 0u;
            if (2u * c + 1u < ccap) {
              gCmds[2u * c] = w0w;
              gCmds[2u * c + 1u] = w1w;
            } else {
              overflow(O_CMDS, 2u * c + 2u);
            }
          }
          k += 1u;
        }
      }
    if (pc.a == 0u) {
      if (act) gTiles[4u * tile + 1u] = k;
      uint tt;
      wg_exclusive(k, lid, tt);
      cbase += tt;
    } else {
      if (act) {
        uint cb = 0u;
        if (k > 0u)
          for (uint b = 0u; b < ww / 4u; ++b)
            if ((wget(R_OWNER, R * nt4 + (ww / 4u) * wt + b) & 0x80000000u) != 0u) cb |= 1u << b;
        gTiles[4u * tile] = k > 0u ? start : 0u;
        gTiles[4u * tile + 1u] = k;
        gTiles[4u * tile + 2u] = k > 0u ? rowbase : 0u;
        gTiles[4u * tile + 3u] = cb;
        wput(R_WTFLAG, tile, cb != 0u ? 1u : 0u);
      }
      cbase += t;
    }
  }
  if (pc.a == 0u && lid == 0u) wput(R_ROWCMD, R, cbase);
}

// after the scan of R_WTFLAG: simple tiles ascending, then complex ones ascending
[numthreads(64, 1, 1)]
void lists_unused(uint3 tid : SV_DispatchThreadID) {
  uint t = tid.x, nt = cU(C_NTW) * cU(C_NROWS);
  if (t >= nt) return;
  uint rank = wget(R_WTFLAG, t);
  uint nsimple = nt - gCtr[K_NCOMPLEX];
  if (gTiles[4u * t + 3u] != 0u) gLists[nsimple + rank] = t;
  else gLists[t - rank] = t;
}
