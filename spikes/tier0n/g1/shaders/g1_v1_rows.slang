// G1 round one (b46c44823), kept so a stage can be switched back for bisecting (G1_V1=<stage>,...; g1.cpp).
// G1 rows: production's bucket_all and make_pieces (strips.cpp). `bucket` (one thread per item; pass 0 counts,
// pass 1 fills) lists, per (item, strip row) pair, the item's segments crossing the row in segment order, and gives
// every bucket entry the position of its first piece, so pieces land where production's per-row order puts them.
// `pieces` (one thread per bucket entry) cuts a segment into its per-pixel-row pieces exactly as make_pieces does,
// marks each 4 x 4 tile it touches with its item (a tile two items touch is complex: production's counts >= 2),
// and counts the pair's (tile, piece) entries and winding deltas for the sweep.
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

// pc.a: 0 count, 1 fill
[shader("compute")]
[numthreads(64, 1, 1)]
void bucket_v1(uint3 tid : SV_DispatchThreadID) {
  uint it = tid.x;
  if (it >= gCtr[K_NITEMS]) return;
  uint ib = it * G1_ITEM_WORDS;
  int r0 = int(wget(R_ITEMS, ib + 11u)), r1 = int(wget(R_ITEMS, ib + 12u));
  if (r1 < r0) return;
  uint pb = wget(R_PCNT, it);  // the item's first pair
  uint nseg = wget(R_ITEMS, ib + 4u);
  if (pc.a == 0u) {
    for (int R = r0; R <= r1; ++R) {
      uint p = pb + uint(R - r0);
      wput(R_BCNT, 2u * p, 0u);
      wput(R_BCNT, 2u * p + 1u, 0u);
    }
    for (uint s = 0u; s < nseg; ++s) {
      int a, b;
      float4 g;
      seg_rows(it, s, r0, r1, a, b, g);
      for (int R = a; R <= b; ++R) {
        uint p = pb + uint(R - r0);
        wput(R_BCNT, 2u * p, wget(R_BCNT, 2u * p) + 1u);
        wput(R_BCNT, 2u * p + 1u, wget(R_BCNT, 2u * p + 1u) + piece_count(g, R));
      }
    }
    for (int R = r0; R <= r1; ++R) {
      uint p = pb + uint(R - r0), q = p * G1_PAIR_WORDS;
      wput(R_PAIRS, q + P_ITEM, it);
      wput(R_PAIRS, q + P_ROW, uint(R));
      wput(R_PAIRS, q + P_BN, wget(R_BCNT, 2u * p));
      wput(R_PAIRS, q + P_PN, wget(R_BCNT, 2u * p + 1u));
      for (uint k = P_PT; k < G1_PAIR_WORDS; ++k) wput(R_PAIRS, q + k, 0u);
    }
    return;
  }
  for (int R = r0; R <= r1; ++R) {
    uint p = pb + uint(R - r0), q = p * G1_PAIR_WORDS;
    wput(R_PAIRS, q + P_BOFF, wget(R_BCNT, 2u * p));
    wput(R_PAIRS, q + P_POFF, wget(R_BCNT, 2u * p + 1u));
  }
  for (uint s = 0u; s < nseg; ++s) {
    int a, b;
    float4 g;
    seg_rows(it, s, r0, r1, a, b, g);
    for (int R = a; R <= b; ++R) {
      uint p = pb + uint(R - r0);
      uint e = wget(R_BCNT, 2u * p), pp = wget(R_BCNT, 2u * p + 1u);
      wput(R_BUCKET, 3u * e, s);
      wput(R_BUCKET, 3u * e + 1u, pp);
      wput(R_BUCKET, 3u * e + 2u, p);
      wput(R_BCNT, 2u * p, e + 1u);
      wput(R_BCNT, 2u * p + 1u, pp + piece_count(g, R));
    }
  }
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

void mark_tiles(uint it, int R, int j0, int j1) {
  int thi = int(cU(C_NT4)) - 1;
  int a = max(j0 >> 2, 0), b = min(j1 >> 2, thi);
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

void write_piece(uint pos, uint flags, uint s, int j0, int j1, float la, float lb, float xa, float xb, double x0,
                 double slope, float slopef) {
  uint o = pos * G1_PIECE_WORDS;
  wput(R_PIECES, o, flags);
  wput(R_PIECES, o + 1u, s);
  wput(R_PIECES, o + 2u, uint(j0));
  wput(R_PIECES, o + 3u, uint(j1));
  wputf(R_PIECES, o + 4u, la);
  wputf(R_PIECES, o + 5u, lb);
  wputf(R_PIECES, o + 6u, xa);
  wputf(R_PIECES, o + 7u, xb);
  wputd(R_PIECES, o + 8u, x0);
  wputd(R_PIECES, o + 10u, slope);
  wputf(R_PIECES, o + 12u, slopef);
}

// the (tile, piece) entries and the delta a piece gives the sweep (production's sweep skips pieces with j0 >= WA)
void count_for_sweep(uint p, int j0, int j1, int dir) {
  int WA = int(cU(C_WA));
  if (j0 >= WA) return;
  int thi = int(cU(C_NT4)) - 1;
  int a = max(j0 >> 2, 0), b = min(j1 >> 2, thi);
  if (b >= a) atomic_add_work(R_PAIRS, p * G1_PAIR_WORDS + P_PT, uint(b - a + 1));
  if (dir != 0) atomic_add_work(R_PAIRS, p * G1_PAIR_WORDS + P_ND, 1u);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void pieces_v1(uint3 tid : SV_DispatchThreadID) {
  uint e = tid.x;
  if (e >= gCtr[K_NBUCKET]) return;
  uint s = wget(R_BUCKET, 3u * e), pos = wget(R_BUCKET, 3u * e + 1u), p = wget(R_BUCKET, 3u * e + 2u);
  uint it = wget(R_PAIRS, p * G1_PAIR_WORDS + P_ITEM);
  int R = int(wget(R_PAIRS, p * G1_PAIR_WORDS + P_ROW));
  uint sb = wget(R_ITEMS, it * G1_ITEM_WORDS + 3u);
  uint o = (sb + s) * 4u;
  float gx0 = wgetf(R_SEGS, o), gy0 = wgetf(R_SEGS, o + 1u), gx1 = wgetf(R_SEGS, o + 2u), gy1 = wgetf(R_SEGS, o + 3u);
  int y0 = 4 * R;
  int WA = int(cU(C_WA));
  if (gy0 == gy1) {  // horizontal: no winding, but its tiles are swept
    int r = floor_clamped(gy0, y0 - 1, y0 + 4) - y0;
    if (r < 0 || r > 3) return;
    int j0 = floor_clamped(fminp(gx0, gx1), -1, WA + 1), j1 = floor_clamped(fmaxp(gx0, gx1), -1, WA + 1);
    write_piece(pos, uint(r) | (1u << 2), s, j0, j1, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
    mark_tiles(it, R, j0, j1);
    count_for_sweep(p, j0, j1, 0);
    return;
  }
  bool down = gy1 > gy0;
  float xt = down ? gx0 : gx1, yt = down ? gy0 : gy1;
  float xb = down ? gx1 : gx0, yb = down ? gy1 : gy0;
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
    mark_tiles(it, R, j0, j1);
    count_for_sweep(p, j0, j1, dir);
    pos += 1u;
  }
}

// per pair: its sort scratch (both key lists, each a power of two), its data bound (a 4 x 4 tile writes at most 32
// words, and the pair reaches at most min(entries, tiles in a row) distinct tiles) and its span bound
uint pow2ceil(uint n) { return n <= 1u ? n : 1u << (firstbithigh(n - 1u) + 1u); }

[numthreads(64, 1, 1)]
void pair_sizes_unused(uint3 tid : SV_DispatchThreadID) {
  uint p = tid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  uint q = p * G1_PAIR_WORDS;
  uint pt = wget(R_PAIRS, q + P_PT), nd = wget(R_PAIRS, q + P_ND);
  if (wget(R_PAIRS, q + P_PN) > 65536u) error(16u);  // the sweep's 16-bit piece index
  uint d = min(pt, cU(C_NT4));
  wput(R_PSIZE, 3u * p, pow2ceil(pt) + pow2ceil(nd));
  wput(R_PSIZE, 3u * p + 1u, 32u * d);
  wput(R_PSIZE, 3u * p + 2u, 2u * d + 2u);
}
