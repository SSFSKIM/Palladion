// G1 rows: production's bucket_all and make_pieces (strips.cpp), in parallel per block of 32 consecutive segments
// of an item (one subgroup each). Production's order within a pair (item, strip row) is segment order, and within a
// segment pixel-row order, so a piece's position is: the pair's base, plus the pieces of the item's earlier blocks
// in that row, plus those of earlier lanes of its block (a subgroup prefix sum), plus its rank in its segment.
// `bk_span` finds each block's span of strip rows, `bk_count` counts per (block, row) the entries and pieces,
// `bk_pairs` (one thread per pair) turns them into the block's offsets in the pair, in block order, and the pair's
// totals, and `bk_pieces` cuts each segment into its per-pixel-row pieces exactly as make_pieces does, marks each
// 4 x 4 tile it touches with its item (a tile two items touch is complex: production's counts >= 2), and counts the
// pair's (tile, piece) entries and winding deltas for the sweep (commutative integer sums).
#include "g1_common.slang"

// pair record words
#define P_ITEM 0u
#define P_ROW 1u
#define P_BOFF 2u
#define P_BN 3u
#define P_POFF 4u
#define P_PN 5u
#define P_PT 6u
#define P_ND 7u

void seg_rows(uint it, uint s, int r0, int r1, out int a, out int b, out float4 g) {
  uint sb = wget(R_ITEMS, it * G1_ITEM_WORDS + 3u);
  uint o = (sb + s) * 4u;
  g = float4(wgetf(R_SEGS, o), wgetf(R_SEGS, o + 1u), wgetf(R_SEGS, o + 2u), wgetf(R_SEGS, o + 3u));
  int HA = int(cU(C_HA));
  a = max(floor_clamped(fminp(g.y, g.w), -1, HA) >> 2, r0);
  b = min(floor_clamped(fmaxp(g.y, g.w), -1, HA) >> 2, r1);
}

// make_pieces' pixel rows of segment g in strip row R: the pieces it makes there
uint piece_count(float4 g, int R) {
  int y0 = 4 * R;
  if (g.y == g.w) {
    int r = floor_clamped(g.y, y0 - 1, y0 + 4) - y0;
    return (r < 0 || r > 3) ? 0u : 1u;
  }
  bool down = g.w > g.y;
  float yt = down ? g.y : g.w, yb = down ? g.w : g.y;
  int rb = max(0, floor_clamped(yt, y0 - 1, y0 + 4) - y0);
  int re = min(3, -floor_clamped(-yb, -(y0 + 5), -(y0 - 1)) - 1 - y0);
  uint n = 0u;
  for (int r = rb; r <= re; ++r) {
    float py = float(y0 + r);
    float ya = fmaxp(yt, py), yb2 = fminp(yb, py + 1.0f);
    if (ya < yb2) n += 1u;
  }
  return n;
}

// per item: its blocks (none without rows)
[shader("compute")]
[numthreads(64, 1, 1)]
void bk_items(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint it = tid.x;
  if (it >= gCtr[K_NITEMS]) return;
  uint ib = it * G1_ITEM_WORDS;
  int r0 = int(wget(R_ITEMS, ib + 11u)), r1 = int(wget(R_ITEMS, ib + 12u));
  uint nseg = wget(R_ITEMS, ib + 4u);
  wput(R_IB, it, r1 >= r0 ? (nseg + 31u) / 32u : 0u);
}

// per pair: its record (item, row, zeros); the item from the scanned R_PCNT (fl_finish clamps the rows to the frame)
[shader("compute")]
[numthreads(64, 1, 1)]
void bk_pairinit(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint p = tid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  uint it = record_block(p, R_PCNT, gCtr[K_NITEMS]);
  int r0 = int(wget(R_ITEMS, it * G1_ITEM_WORDS + 11u));
  uint q = p * G1_PAIR_WORDS;
  wput(R_PAIRS, q + P_ITEM, it);
  wput(R_PAIRS, q + P_ROW, uint(r0 + int(p - wget(R_PCNT, it))));
  for (uint k = 2u; k < G1_PAIR_WORDS; ++k) wput(R_PAIRS, q + k, 0u);
}

// the item holding block j (R_IB scanned; an item without blocks shares its base with the next item)
uint item_of_block(uint j) { return record_block(j, R_IB, gCtr[K_NITEMS]); }

struct Lane {
  uint it, s, pb;
  int r0, a, b;
  bool has;  // a segment with at least one row
  float4 g;
};
// lane l of block j, whose item is `it`
Lane lane_at(uint j, uint l, uint it) {
  Lane x;
  x.it = it;
  uint ib = x.it * G1_ITEM_WORDS;
  x.r0 = int(wget(R_ITEMS, ib + 11u));
  int r1 = int(wget(R_ITEMS, ib + 12u));
  x.pb = wget(R_PCNT, x.it);
  x.s = (j - wget(R_IB, x.it)) * 32u + l;
  x.has = x.s < wget(R_ITEMS, ib + 4u);
  x.a = 0;
  x.b = -1;
  x.g = float4(0.0, 0.0, 0.0, 0.0);
  if (x.has) {
    seg_rows(x.it, x.s, x.r0, r1, x.a, x.b, x.g);
    x.has = x.a <= x.b;
  }
  return x;
}
Lane lane_of(uint j, uint l) { return lane_at(j, l, item_of_block(j)); }

// 2 blocks per group of 64: block j = tid.x / 32 (a subgroup), lane = tid.x % 32
[shader("compute")]
[numthreads(64, 1, 1)]
void bk_span(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint j = tid.x / 32u, l = tid.x % 32u;
  if (j >= gCtr[K_NBLOCKS]) return;
  Lane x = lane_of(j, l);
  int mn = WaveActiveMin(x.has ? x.a : 0x7fffffff), mx = WaveActiveMax(x.has ? x.b : -0x7fffffff);
  if (l == 0u) {
    bool any = mn <= mx;
    wput(R_BSPAN, 2u * j, uint(any ? mn : 0));
    wput(R_BSPAN, 2u * j + 1u, uint(any ? mx : -1));
    wput(R_BSZ, j, any ? uint(mx - mn + 1) : 0u);
    wput(R_BITEM, j, x.it);
  }
}

// one subgroup per (block, row) record of the scanned spans, 2 per group of 64
[shader("compute")]
[numthreads(64, 1, 1)]
void bk_count(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint r = tid.x / 32u, l = tid.x % 32u;
  if (r >= gCtr[K_NBSPAN]) return;
  uint j = record_block(r, R_BSZ, gCtr[K_NBLOCKS]);
  int R = int(wget(R_BSPAN, 2u * j)) + int(r - wget(R_BSZ, j));
  if (R < 0 || R >= int(cU(C_NROWS))) return;
  Lane x = lane_at(j, l, wget(R_BITEM, j));
  bool c = x.has && x.a <= R && R <= x.b;
  uint e = wave_count(c);
  uint n = WaveActiveSum(c ? piece_count(x.g, R) : 0u);
  if (l == 0u) {
    wput(R_BROW, 2u * r, e);
    wput(R_BROW, 2u * r + 1u, n);
  }
}

// per pair: its blocks' offsets (in block order) and its totals (R_BCNT, then scanned)
[shader("compute")]
[numthreads(64, 1, 1)]
void bk_pairs(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint p = tid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  uint q = p * G1_PAIR_WORDS;
  uint it = wget(R_PAIRS, q + P_ITEM);
  int R = int(wget(R_PAIRS, q + P_ROW));
  uint j0 = wget(R_IB, it), j1 = min(it + 1u < gCtr[K_NITEMS] ? wget(R_IB, it + 1u) : gCtr[K_NBLOCKS], gCtr[K_NBLOCKS]);
  uint eo = 0u, po = 0u;
  for (uint j = j0; j < j1; ++j) {
    int mn = max(int(wget(R_BSPAN, 2u * j)), 0), mx = min(int(wget(R_BSPAN, 2u * j + 1u)), int(cU(C_NROWS)) - 1);
    if (R < mn || R > mx) continue;
    uint o = 2u * (wget(R_BSZ, j) + uint(R - mn));
    uint e = wget(R_BROW, o), n = wget(R_BROW, o + 1u);
    wput(R_BROW, o, eo);
    wput(R_BROW, o + 1u, po);
    eo += e;
    po += n;
  }
  wput(R_PAIRS, q + P_BN, eo);
  wput(R_PAIRS, q + P_PN, po);
  wput(R_BCNT, 2u * p, eo);
  wput(R_BCNT, 2u * p + 1u, po);
}

// pattern.h's Samples::first_at_or_above, for the 64 samples and for the four 3D positions
int first64(float v) {
  int k = min(64, max(0, int(v * 64.0)));
  if (k < 64 && cF(C_SY + uint(k)) < v) ++k;
  return k;
}
int first4(float v) {
  int k = 0;
  while (k < 4 && cF(C_P4Y + uint(k)) < v) ++k;
  return k;
}

void atomic_add_work(uint r, uint i, uint v) {
  if (i < regCap(r)) {
    uint old;
    InterlockedAdd(gWork[regOff(r) + i], v, old);
  }
}

// tiles [a, b] of row R marked as reached by item it (owner CAS; a second item makes the tile complex)
void mark_range(uint it, int R, int a, int b) {
  uint base = uint(R) * cU(C_NT4);
  for (int t = a; t <= b; ++t) {
    uint idx = base + uint(t);
    if (!wfits(R_OWNER, idx)) { overflow(R_OWNER, idx + 1u); return; }
    uint prev;
    InterlockedCompareExchange(gWork[regOff(R_OWNER) + idx], 0u, it + 1u, prev);
    if (prev != 0u && (prev & 0x7fffffffu) != it + 1u) {
      uint old;
      InterlockedOr(gWork[regOff(R_OWNER) + idx], 0x80000000u, old);
    }
  }
}

void write_head(uint o, uint flags, uint s, int j0, int j1, float la, float lb, float xa, float xb) {
  wput(R_PIECES, o, flags);
  wput(R_PIECES, o + 1u, s);
  wput(R_PIECES, o + 2u, uint(j0));
  wput(R_PIECES, o + 3u, uint(j1));
  wputf(R_PIECES, o + 4u, la);
  wputf(R_PIECES, o + 5u, lb);
  wputf(R_PIECES, o + 6u, xa);
  wputf(R_PIECES, o + 7u, xb);
}
#if G1_FXP
// words 8..11: the canonical edge on the grid (Xt, Yt, DX, DY), what FXP's side test reads
void write_piece(uint pos, uint flags, uint s, int j0, int j1, float la, float lb, float xa, float xb, int4 e) {
  uint o = pos * G1_PIECE_WORDS;
  write_head(o, flags, s, j0, j1, la, lb, xa, xb);
  wput(R_PIECES, o + 8u, uint(e.x));
  wput(R_PIECES, o + 9u, uint(e.y));
  wput(R_PIECES, o + 10u, uint(e.z));
  wput(R_PIECES, o + 11u, uint(e.w));
}
#else
void write_piece(uint pos, uint flags, uint s, int j0, int j1, float la, float lb, float xa, float xb, double x0,
                 double slope, float slopef) {
  uint o = pos * G1_PIECE_WORDS;
  write_head(o, flags, s, j0, j1, la, lb, xa, xb);
  wputd(R_PIECES, o + 8u, x0);
  wputd(R_PIECES, o + 10u, slope);
  wputf(R_PIECES, o + 12u, slopef);
}
#endif

// What a lane's pieces in one strip row give: (tile, piece) entries and deltas for the sweep (production's sweep
// skips pieces with j0 >= WA), summed so the subgroup adds them to its pair once; and the tile range the lane has
// marked so far, so a tile its next piece shares is not marked again (marking is idempotent: the same set of marks)
struct Tally {
  uint pt, nd;
  int ma, mb;  // marked [ma, mb]; mb < ma: none
  [mutating] void init() { pt = 0u; nd = 0u; ma = 0; mb = -1; }
  [mutating] void piece(uint it, int R, int j0, int j1, int dir) {
    int thi = int(cU(C_NT4)) - 1;
    int a = max(j0 >> 2, 0), b = min(j1 >> 2, thi);
    if (b >= a) {
      if (mb < ma || b < ma - 1 || a > mb + 1) {  // apart from the marked range: mark it all, track it instead
        mark_range(it, R, a, b);
        ma = a;
        mb = b;
      } else {  // touching or overlapping: mark only what extends it
        if (a < ma) mark_range(it, R, a, ma - 1);
        if (b > mb) mark_range(it, R, mb + 1, b);
        ma = min(ma, a);
        mb = max(mb, b);
      }
    }
    if (j0 >= int(cU(C_WA))) return;
    if (b >= a) pt += uint(b - a + 1);
    if (dir != 0) nd += 1u;
  }
};

// make_pieces for segment s (g) of item it in strip row R (pair p), its first piece at position pos
void make_pieces(uint it, uint s, int R, uint p, uint pos, float4 gg, inout Tally t) {
  float gx0 = gg.x, gy0 = gg.y, gx1 = gg.z, gy1 = gg.w;
  int y0 = 4 * R;
  int WA = int(cU(C_WA));
  if (gy0 == gy1) {  // horizontal: no winding, but its tiles are swept
    int r = floor_clamped(gy0, y0 - 1, y0 + 4) - y0;
    if (r < 0 || r > 3) return;
    int j0 = floor_clamped(fminp(gx0, gx1), -1, WA + 1), j1 = floor_clamped(fmaxp(gx0, gx1), -1, WA + 1);
#if G1_FXP
    write_piece(pos, uint(r) | (1u << 2), s, j0, j1, 0.0, 0.0, 0.0, 0.0, int4(0, 0, 0, 0));
#else
    write_piece(pos, uint(r) | (1u << 2), s, j0, j1, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
#endif
    t.piece(it, R, j0, j1, 0);
    return;
  }
  bool down = gy1 > gy0;
  float xt = down ? gx0 : gx1, yt = down ? gy0 : gy1;
  float xb = down ? gx1 : gx0, yb = down ? gy1 : gy0;
#if G1_FXP
  // FXP with its float32 setup (strips_fxp.cpp, float_setup): the canonical edge on the grid (the snapped floats
  // times 2^8 are exact integers) for the side test; the crossings that place the columns and feed the analytic
  // area in float32 from the canonical endpoint nearer the row, the columns padded to cover their error
  int4 e = int4(int(xt * 256.0f), int(yt * 256.0f), 0, 0);
  e.z = int(xb * 256.0f) - e.x;
  e.w = int(yb * 256.0f) - e.y;
  float dxf = xb - xt, sl = div_rn(dxf, yb - yt);
  float pad = 1e-2f + (abs(xt) + abs(dxf)) * 9.5367431640625e-7f;  // 2^-20
  int rb = max(0, floor_clamped(yt, y0 - 1, y0 + 4) - y0);
  int re = min(3, -floor_clamped(-yb, -(y0 + 5), -(y0 - 1)) - 1 - y0);
  for (int r = rb; r <= re; ++r) {
    float py = float(y0 + r);
    float ya = fmaxp(yt, py), yb2 = fminp(yb, py + 1.0f);
    if (!(ya < yb2)) continue;
    bool top = py <= 0.5f * yt + 0.5f * yb;
    float axf = top ? xt : xb, ayf = top ? yt : yb;
    float pxa = axf + (ya - ayf) * sl, pxb = axf + (yb2 - ayf) * sl;
    float la = ya - py, lb = yb2 - py;
    float mn = fminp(pxa, pxb), mx = fmaxp(pxa, pxb);
    int j0 = floor_clamped(mn - pad, -1, WA + 1), j1 = floor_clamped(mx + pad, -1, WA + 1);
    int dir = down ? 1 : -1;
    uint k0 = uint(first64(la)), k1 = uint(first64(lb)), k40 = uint(first4(la)), k41 = uint(first4(lb));
    uint flags = uint(r) | (uint(dir + 1) << 2) | (k40 << 5) | (k41 << 8) | (k0 << 16) | (k1 << 24);
    write_piece(pos, flags, s, j0, j1, la, lb, pxa, pxb, e);
    t.piece(it, R, j0, j1, dir);
    pos += 1u;
  }
#else
  double dslope = (double(xb) - double(xt)) / (double(yb) - double(yt));
  double ymid = 0.5 * (double(yt) + double(yb));
  int rb = max(0, floor_clamped(yt, y0 - 1, y0 + 4) - y0);
  int re = min(3, -floor_clamped(-yb, -(y0 + 5), -(y0 - 1)) - 1 - y0);
  for (int r = rb; r <= re; ++r) {
    float py = float(y0 + r);
    float ya = fmaxp(yt, py), yb2 = fminp(yb, py + 1.0f);
    if (!(ya < yb2)) continue;
    bool from_top = double(py) <= ymid;
    double ax = from_top ? double(xt) : double(xb), ay = from_top ? double(yt) : double(yb);
    double x0 = ax + (double(ya) - ay) * dslope;
    double x1 = ax + (double(yb2) - ay) * dslope;
    float la = ya - py, lb = yb2 - py;
    bool near = abs(x0) <= 8192.0 && abs(dslope) <= 1024.0;
    float pxa = float(x0), pxb = float(x1);
    float mn = fminp(pxa, pxb), mx = fmaxp(pxa, pxb);
    int j0 = floor_clamped(mn - 1e-2f, -1, WA + 1), j1 = floor_clamped(mx + 1e-2f, -1, WA + 1);
    int dir = down ? 1 : -1;
    uint k0 = uint(first64(la)), k1 = uint(first64(lb)), k40 = uint(first4(la)), k41 = uint(first4(lb));
    uint flags = uint(r) | (uint(dir + 1) << 2) | ((near ? 1u : 0u) << 4) | (k40 << 5) | (k41 << 8) | (k0 << 16) | (k1 << 24);
    write_piece(pos, flags, s, j0, j1, la, lb, pxa, pxb, x0, dslope, float(dslope));
    t.piece(it, R, j0, j1, dir);
    pos += 1u;
  }
#endif
}

[shader("compute")]
[numthreads(64, 1, 1)]
void bk_pieces(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint r = tid.x / 32u, l = tid.x % 32u;
  if (r >= gCtr[K_NBSPAN]) return;
  uint j = record_block(r, R_BSZ, gCtr[K_NBLOCKS]);
  int R = int(wget(R_BSPAN, 2u * j)) + int(r - wget(R_BSZ, j));
  if (R < 0 || R >= int(cU(C_NROWS))) return;
  Lane x = lane_at(j, l, wget(R_BITEM, j));
  bool c = x.has && x.a <= R && R <= x.b;
  uint n = c ? piece_count(x.g, R) : 0u;
  uint before = WavePrefixSum(n);
  uint p = x.pb + uint(R - x.r0);  // the block's lanes share the item, so the pair
  Tally t;
  t.init();
  if (c) {
    uint pos = wget(R_BCNT, 2u * p + 1u) + wget(R_BROW, 2u * r + 1u) + before;
    make_pieces(x.it, x.s, R, p, pos, x.g, t);
  }
  uint pt = WaveActiveSum(t.pt), nd = WaveActiveSum(t.nd);
  if (l == 0u) {
    if (pt != 0u) atomic_add_work(R_PAIRS, p * G1_PAIR_WORDS + P_PT, pt);
    if (nd != 0u) atomic_add_work(R_PAIRS, p * G1_PAIR_WORDS + P_ND, nd);
  }
}

// per pair: its sort scratch (both key lists, each a power of two), its data bound (a 4 x 4 tile writes at most 32
// words, and the pair reaches at most min(entries, tiles in a row) distinct tiles) and its span bound
uint pow2ceil(uint n) { return n <= 1u ? n : 1u << (firstbithigh(n - 1u) + 1u); }

[shader("compute")]
[numthreads(64, 1, 1)]
void pair_sizes(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint p = tid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  uint q = p * G1_PAIR_WORDS;
  if (pc.a != 0u) {  // round one's bucket (G1_V1) wrote them itself
    wput(R_PAIRS, q + P_BOFF, wget(R_BCNT, 2u * p));
    wput(R_PAIRS, q + P_POFF, wget(R_BCNT, 2u * p + 1u));
  }
  uint pt = wget(R_PAIRS, q + P_PT), nd = wget(R_PAIRS, q + P_ND);
  if (wget(R_PAIRS, q + P_PN) > 65536u) error(16u);  // the sweep's 16-bit piece index
  uint d = min(pt, cU(C_NT4));
  // sort keys (both lists, each a power of two), delta records (4 words), tile list (2 words a tile)
  wput(R_PSIZE, 3u * p, pow2ceil(pt) + pow2ceil(nd) + 4u * nd + 2u * d);
  wput(R_PSIZE, 3u * p + 1u, 32u * d);
  wput(R_PSIZE, 3u * p + 2u, 2u * d + 2u);
}
