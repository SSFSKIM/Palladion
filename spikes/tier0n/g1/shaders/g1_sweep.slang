// G1 sweep: production's StripBuilder::Impl::sweep (strips.cpp) for an (item, strip row) pair, in kernels:
// `sw_prep` (a subgroup per pair) sorts the pair's deltas by column (key column, then piece index: production's
// stable order) and its (tile, piece) entries by tile then piece, writes the deltas as compact records and lists the
// pair's distinct tiles; a pair with more than 1024 keys of a kind is listed instead and `sw_big` does the same for
// it with a group of 1024; `sw_tmap` maps each global tile to its pair; `sw_tile` (a subgroup per tile, every
// pair's tiles at once) recomputes the winding at the tile from the pair's deltas in order (so the float sums Wa are
// summed exactly as the serial sweep sums them) and does production's per-tile work (gap test, analytic_exact, mask
// or analytic coverage), writing the tile's data in its slot of the pair's data region; `sw_spans` (a subgroup per
// pair, 32 tiles at a time) builds the spans as production's push_span does and gives each tile its data offset.
// Lane l holds the 64-sample pattern's samples l and l + 32; their winding counters are ints, exact where
// production's bit-sliced counters are.
// Output per pair: its tiles' data words in their slots of its upper-bound region (R_DATAUB) with each tile's offset
// in the pair's data (the tile list's second word), its spans (x0, x1, op, offset in the pair's data) and their
// counts; the assembly copies the data to its place and turns spans into production's commands and layout.
#include "g1_common.slang"

static const uint P_ITEM = 0u, P_ROW = 1u, P_POFF = 4u, P_PN = 5u, P_PT = 6u, P_ND = 7u, P_SCR = 8u, P_DUB = 9u,
                  P_SPAN = 10u, P_DATAN = 11u, P_SPANN = 12u;

struct Piece {
  uint r;
  int dir;
  bool near;
  uint k0, k1, k40, k41;
  uint seg;
  int j0, j1;
  float la, lb, xa, xb;
#if G1_FXP
  int Xt, Yt, DX, DY;  // the canonical edge on the grid of 2^-8 px
#else
  double x0, slope;
  float slopef;
#endif
};

Piece load_piece(uint pos) {
  uint o = pos * G1_PIECE_WORDS;
  uint f = wget(R_PIECES, o);
  Piece p;
  p.r = f & 3u;
  p.dir = int((f >> 2) & 3u) - 1;
  p.near = ((f >> 4) & 1u) != 0u;
  p.k40 = (f >> 5) & 7u;
  p.k41 = (f >> 8) & 7u;
  p.k0 = (f >> 16) & 127u;
  p.k1 = (f >> 24) & 127u;
  p.seg = wget(R_PIECES, o + 1u);
  p.j0 = int(wget(R_PIECES, o + 2u));
  p.j1 = int(wget(R_PIECES, o + 3u));
  p.la = wgetf(R_PIECES, o + 4u);
  p.lb = wgetf(R_PIECES, o + 5u);
  p.xa = wgetf(R_PIECES, o + 6u);
  p.xb = wgetf(R_PIECES, o + 7u);
#if G1_FXP
  p.Xt = int(wget(R_PIECES, o + 8u));
  p.Yt = int(wget(R_PIECES, o + 9u));
  p.DX = int(wget(R_PIECES, o + 10u));
  p.DY = int(wget(R_PIECES, o + 11u));
#else
  p.x0 = wgetd(R_PIECES, o + 8u);
  p.slope = wgetd(R_PIECES, o + 10u);
  p.slopef = wgetf(R_PIECES, o + 12u);
#endif
  return p;
}

#if G1_FXP
// FXP's side test: the sample (X, Y) = (j 2^8 + sxq, py 2^8 + syq) on the grid is right of the canonical edge
// exactly when (X - Xt) DY - (Y - Yt) DX > 0, in int64: side_c(j) + side_a(sample) > 0 (strips_fxp.cpp's C(j) + A[k])
int64_t side_a(Piece p, int sxq, int syq) { return int64_t(sxq) * int64_t(p.DY) - int64_t(syq) * int64_t(p.DX); }
int64_t side_c(Piece p, int j, int py) {
  return (int64_t(j) * 256 - int64_t(p.Xt)) * int64_t(p.DY) - (int64_t(py) * 256 - int64_t(p.Yt)) * int64_t(p.DX);
}
int cI(uint i) { return int(gConst[i]); }
#else
// the canonical edge's x at sample (sx, sy) minus sx: production's `t[k]`
float edge_t(Piece p, float sx, float sy) {
  if (p.near) return (p.xa + (sy - p.la) * p.slopef) - sx;
  return float(p.x0 + (double(sy) - double(p.la)) * p.slope) - sx;
}
#endif

bool cover(int w, uint rule) { return rule != 0u ? (w & 1) != 0 : w != 0; }

// coverage.h area_right
float area_F(float u) { return u <= 0.0f ? 0.0f : (u >= 1.0f ? u - 0.5f : (0.5f * u) * u); }
float area_right(float xa, float xb, float j) {
  float u0 = (j + 1.0f) - xa, u1 = (j + 1.0f) - xb, du = u1 - u0;
  if (abs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0.0f ? 0.0f : (u >= 1.0f ? 1.0f : u);
  }
  return div_rn(area_F(u1) - area_F(u0), du);
}

int lround_pos(float x) {  // std::lround for x >= 0
  float f = floor(x);
  return int(f) + ((x - f) >= 0.5f ? 1 : 0);
}

// ---------------------------------------------------------------- single_arc (coverage.cpp)
struct Seg {
  float x0, y0, x1, y1;
};
Seg load_seg(uint seg_base, uint s) {
  uint o = (seg_base + s) * 4u;
  Seg g;
  g.x0 = wgetf(R_SEGS, o);
  g.y0 = wgetf(R_SEGS, o + 1u);
  g.x1 = wgetf(R_SEGS, o + 2u);
  g.y1 = wgetf(R_SEGS, o + 3u);
  return g;
}
#if G1_FXP
// On snapped segments (multiples of 2^-8 below 2^16 px) production's binary64 orientation, box and joint tests are
// exact, so they equal these on the grid's integers (|differences| < 2^25, products < 2^50).
typealias Coord = int64_t;
Coord qc(float v) { return Coord(int(v * 256.0f)); }
Coord orient(Coord ax, Coord ay, Coord bx, Coord by, Coord cx, Coord cy) {
  return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}
bool in_box(Seg s, Coord x, Coord y) {
  Coord x0 = qc(s.x0), x1 = qc(s.x1), y0 = qc(s.y0), y1 = qc(s.y1);
  return min(x0, x1) <= x && x <= max(x0, x1) && min(y0, y1) <= y && y <= max(y0, y1);
}
bool touch(Seg a, Seg b) {
  Coord ax0 = qc(a.x0), ay0 = qc(a.y0), ax1 = qc(a.x1), ay1 = qc(a.y1);
  Coord bx0 = qc(b.x0), by0 = qc(b.y0), bx1 = qc(b.x1), by1 = qc(b.y1);
  Coord o1 = orient(ax0, ay0, ax1, ay1, bx0, by0), o2 = orient(ax0, ay0, ax1, ay1, bx1, by1);
  Coord o3 = orient(bx0, by0, bx1, by1, ax0, ay0), o4 = orient(bx0, by0, bx1, by1, ax1, ay1);
  if (((o1 > 0 && o2 < 0) || (o1 < 0 && o2 > 0)) && ((o3 > 0 && o4 < 0) || (o3 < 0 && o4 > 0))) return true;
  return (o1 == 0 && in_box(a, bx0, by0)) || (o2 == 0 && in_box(a, bx1, by1)) || (o3 == 0 && in_box(b, ax0, ay0)) ||
         (o4 == 0 && in_box(b, ax1, ay1));
}
// production's joint test: the segments' directions are opposite and collinear
bool reverses(Seg a, Seg b) {
  Coord ux = qc(a.x1) - qc(a.x0), uy = qc(a.y1) - qc(a.y0), vx = qc(b.x1) - qc(b.x0), vy = qc(b.y1) - qc(b.y0);
  return ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0;
}
#else
double orient(double ax, double ay, double bx, double by, double cx, double cy) {
  return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}
bool in_box(Seg s, double x, double y) {
  return dminp(double(s.x0), double(s.x1)) <= x && x <= dmaxp(double(s.x0), double(s.x1)) &&
         dminp(double(s.y0), double(s.y1)) <= y && y <= dmaxp(double(s.y0), double(s.y1));
}
bool touch(Seg a, Seg b) {
  double o1 = orient(a.x0, a.y0, a.x1, a.y1, b.x0, b.y0), o2 = orient(a.x0, a.y0, a.x1, a.y1, b.x1, b.y1);
  double o3 = orient(b.x0, b.y0, b.x1, b.y1, a.x0, a.y0), o4 = orient(b.x0, b.y0, b.x1, b.y1, a.x1, a.y1);
  if (((o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0)) && ((o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0))) return true;
  return (o1 == 0.0 && in_box(a, b.x0, b.y0)) || (o2 == 0.0 && in_box(a, b.x1, b.y1)) ||
         (o3 == 0.0 && in_box(b, a.x0, a.y0)) || (o4 == 0.0 && in_box(b, a.x1, a.y1));
}
bool reverses(Seg a, Seg b) {
  double ux = double(a.x1) - double(a.x0), uy = double(a.y1) - double(a.y0);
  double vx = double(b.x1) - double(b.x0), vy = double(b.y1) - double(b.y0);
  return ux * vy - uy * vx == 0.0 && ux * vx + uy * vy < 0.0;
}
#endif

bool single_arc(inout uint seg[8], uint n, float px, float py, uint seg_base, uint nseg, uint cont_base, uint ncont) {
  for (uint i = 1u; i < n; ++i) {  // std::sort
    uint v = seg[i];
    uint j = i;
    while (j > 0u && seg[j - 1u] > v) { seg[j] = seg[j - 1u]; j -= 1u; }
    seg[j] = v;
  }
  uint lo = 0u, hi = ncont;  // upper_bound(contours, seg[0])
  while (lo < hi) {
    uint mid = (lo + hi) >> 1;
    if (wget(R_CONT, cont_base + mid) <= seg[0]) lo = mid + 1u;
    else hi = mid;
  }
  uint c = lo - 1u;
  uint cs = wget(R_CONT, cont_base + c), ce = c + 1u < ncont ? wget(R_CONT, cont_base + c + 1u) : nseg;
  if (seg[n - 1u] >= ce) return false;
  bool whole = n == ce - cs;
  uint first = 0u, breaks = 0u;
  for (uint k = 0u; k < n; ++k) {
    uint nx = seg[k] + 1u == ce ? cs : seg[k] + 1u;
    if (seg[(k + 1u) % n] != nx) {
      breaks += 1u;
      first = (k + 1u) % n;
    }
  }
  if (breaks != (whole ? 0u : 1u)) return false;
  uint run[8];
  for (uint k = 0u; k < n; ++k) run[k] = seg[(first + k) % n];
  uint joints = whole ? n : n - 1u;
  for (uint k = 0u; k < joints; ++k) {
    Seg a = load_seg(seg_base, run[k]), b = load_seg(seg_base, run[(k + 1u) % n]);
    if (!(a.x1 >= px && a.x1 <= px + 1.0f && a.y1 >= py && a.y1 <= py + 1.0f)) return false;
    if (reverses(a, b)) return false;
  }
  for (uint k = 0u; k < n; ++k)
    for (uint l = k + 2u; l < n; ++l) {
      if (whole && k == 0u && l == n - 1u) continue;
      if (touch(load_seg(seg_base, run[k]), load_seg(seg_base, run[l]))) return false;
    }
  return true;
}

// ---------------------------------------------------------------- sorting (scratch, 32 lanes)
void bitonic(uint base, uint n, uint lane) {
  for (uint k = 2u; k <= n; k <<= 1)
    for (uint j = k >> 1; j > 0u; j >>= 1) {
      for (uint i = lane; i < n; i += 32u) {
        uint l = i ^ j;
        if (l > i) {
          uint a = wget(R_SCRATCH, base + i), b = wget(R_SCRATCH, base + l);
          bool up = (i & k) == 0u;
          if ((a > b) == up) {
            wput(R_SCRATCH, base + i, b);
            wput(R_SCRATCH, base + l, a);
          }
        }
      }
      AllMemoryBarrierWithGroupSync();
    }
}

// The keys are distinct (each holds its piece index), so every correct sort gives the same order: up to 1024 keys
// in group memory, more in place in the scratch.
groupshared uint sKeys[1024];
void sort_keys(uint base, uint n, uint lane) {
  if (n <= 1u) return;
  if (n <= 32u) {  // in registers: the same network, partners exchanged by shuffle (n a power of 2, so lane < n
                   // only ever meets lane < n)
    uint v = lane < n ? wget(R_SCRATCH, base + lane) : 0xffffffffu;
    for (uint k = 2u; k <= n; k <<= 1)
      for (uint j = k >> 1; j > 0u; j >>= 1) {
        uint o = WaveReadLaneAt(v, lane ^ j);
        bool keep_min = ((lane & k) == 0u) == ((lane & j) == 0u);
        v = keep_min ? min(v, o) : max(v, o);
      }
    if (lane < n) wput(R_SCRATCH, base + lane, v);
    AllMemoryBarrierWithGroupSync();
    return;
  }
  if (n > 1024u) {
    bitonic(base, n, lane);
    return;
  }
  for (uint i = lane; i < n; i += 32u) sKeys[i] = wget(R_SCRATCH, base + i);
  GroupMemoryBarrierWithGroupSync();
  for (uint k = 2u; k <= n; k <<= 1)
    for (uint j = k >> 1; j > 0u; j >>= 1) {
      for (uint i = lane; i < n; i += 32u) {
        uint l = i ^ j;
        if (l > i) {
          uint a = sKeys[i], b = sKeys[l];
          bool up = (i & k) == 0u;
          if ((a > b) == up) {
            sKeys[i] = b;
            sKeys[l] = a;
          }
        }
      }
      GroupMemoryBarrierWithGroupSync();
    }
  for (uint i = lane; i < n; i += 32u) wput(R_SCRATCH, base + i, sKeys[i]);
  AllMemoryBarrierWithGroupSync();
}

// ---------------------------------------------------------------- the pair's scratch layout
// R_SCRATCH at the pair's R_PSIZE offset: sorted delta keys (pow2(nd)), sorted tile keys (pow2(npt)), delta records
// (4 words each, sorted order: column, r | dir + 1 << 2 | k0 << 8 | k1 << 16, k40 | k41 << 4, add), tile list (2 words
// per distinct tile: tile, first entry)
uint pow2up(uint n) { return n <= 1u ? n : 1u << (firstbithigh(n - 1u) + 1u); }

struct PairInfo {
  uint q, it, poff, pn, npt, nd, scr, dub, spb, rule, seg_base, nseg, cont_base, ncont;
  int R;
  uint dbase, tbase, drec, tlist;

  [mutating] void load(uint p) {
    q = p * G1_PAIR_WORDS;
    it = wget(R_PAIRS, q + P_ITEM);
    R = int(wget(R_PAIRS, q + P_ROW));
    poff = wget(R_PAIRS, q + P_POFF);
    pn = wget(R_PAIRS, q + P_PN);
    npt = wget(R_PAIRS, q + P_PT);
    nd = wget(R_PAIRS, q + P_ND);
    scr = wget(R_PSIZE, 3u * p);
    dub = wget(R_PSIZE, 3u * p + 1u);
    spb = wget(R_PSIZE, 3u * p + 2u);
    uint ib = it * G1_ITEM_WORDS;
    rule = wget(R_ITEMS, ib + 2u);
    seg_base = wget(R_ITEMS, ib + 3u);
    nseg = wget(R_ITEMS, ib + 4u);
    cont_base = wget(R_ITEMS, ib + 5u);
    ncont = wget(R_ITEMS, ib + 6u);
    dbase = scr;
    tbase = dbase + pow2up(nd);
    drec = tbase + pow2up(npt);
    tlist = drec + 4u * nd;
  }
};

// piece i of the pair: the 4 x 4 tiles it reaches [a, b] (none: b < a) and whether it makes a delta
void piece_keys(PairInfo pi, uint i, out int a, out int b, out bool dl, out int j1) {
  a = 0;
  b = -1;
  dl = false;
  j1 = 0;
  if (i >= pi.pn) return;
  Piece pp = load_piece(pi.poff + i);
  if (pp.j0 < int(cU(C_WA))) {
    a = max(pp.j0 >> 2, 0);
    b = min(pp.j1 >> 2, int(cU(C_NT4)) - 1);
    dl = pp.dir != 0;
    j1 = pp.j1;
  }
}
// delta record i, from sorted delta key i
void delta_record(PairInfo pi, uint i) {
  uint key = wget(R_SCRATCH, pi.dbase + i);
  Piece pp = load_piece(pi.poff + (key & 0xffffu));
  uint o = pi.drec + 4u * i;
  wput(R_SCRATCH, o, key >> 16);
  wput(R_SCRATCH, o + 1u, pp.r | (uint(pp.dir + 1) << 2) | (pp.k0 << 8) | (pp.k1 << 16));
  wput(R_SCRATCH, o + 2u, pp.k40 | (pp.k41 << 4));
  wput(R_SCRATCH, o + 3u, asuint(float(pp.dir) * (pp.lb - pp.la)));
}
// sorted tile entry i: its tile, and whether it begins a distinct tile
uint tile_entry(PairInfo pi, uint i, out bool head) {
  uint tile = i < pi.npt ? wget(R_SCRATCH, pi.tbase + i) >> 16 : 0u;
  uint before = i > 0u && i < pi.npt ? wget(R_SCRATCH, pi.tbase + i - 1u) >> 16 : 0xffffffffu;
  head = i < pi.npt && tile != before;
  return tile;
}
static const uint kBigKeys = 1024u;  // more keys of a kind than this: sw_big's pair
// tiles one subgroup of sw_tile sweeps in order, the winding carried from tile to tile (it applies the pair's delta
// records from the first only once per chunk, and loads the pair once)
static const uint kSweepChunk = 8u;

[shader("compute")]
[numthreads(32, 1, 1)]
void sw_prep(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;
  uint p = gid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  PairInfo pi;
  pi.load(p);
  // hard bounds: the sweep's 16-bit piece index, and the scratch its sizes were given (pair_sizes)
  if (pi.pn > 65536u) {
    error(16u);
    return;
  }
  uint need = (pi.tlist - pi.dbase) + 2u * min(pi.npt, cU(C_NT4));
  if (pi.npt > regCap(R_SCRATCH) || pi.nd > regCap(R_SCRATCH) || pi.scr + need > regCap(R_SCRATCH)) {
    overflow(R_SCRATCH, pi.scr + need);
    return;
  }
  uint lane = lid;
  uint ndp = pow2up(pi.nd), ntp = pow2up(pi.npt);
  if (ndp > kBigKeys || ntp > kBigKeys) {
    if (lane == 0u) {
      uint at;
      InterlockedAdd(gCtr[K_ARGS + 4u * A_BIG], 1u, at);
      wput(R_BIGLIST, at, p);
    }
    return;
  }
  // the keys: deltas (column, piece) and (tile, piece) entries, in piece order, then sorted
  uint dpos = 0u, tpos = 0u;
  for (uint c0 = 0u; c0 < pi.pn; c0 += 32u) {
    uint i = c0 + lane;
    int a, b, j1;
    bool dl;
    piece_keys(pi, i, a, b, dl, j1);
    uint nt = b >= a ? uint(b - a + 1) : 0u;
    uint dp = dpos + wave_prefix_count(dl), tp = tpos + WavePrefixSum(nt);
    if (dl) wput(R_SCRATCH, pi.dbase + dp, (uint(j1 + 1) << 16) | i);
    for (int t = a; t <= b; ++t) wput(R_SCRATCH, pi.tbase + tp + uint(t - a), (uint(t) << 16) | i);
    dpos += wave_count(dl);
    tpos += WaveActiveSum(nt);
  }
  for (uint i = pi.nd + lane; i < ndp; i += 32u) wput(R_SCRATCH, pi.dbase + i, 0xffffffffu);
  for (uint i = pi.npt + lane; i < ntp; i += 32u) wput(R_SCRATCH, pi.tbase + i, 0xffffffffu);
  AllMemoryBarrierWithGroupSync();
  sort_keys(pi.dbase, ndp, lane);
  sort_keys(pi.tbase, ntp, lane);
  for (uint i = lane; i < pi.nd; i += 32u) delta_record(pi, i);
  // the distinct tiles, in order
  uint nt = 0u;
  for (uint c0 = 0u; c0 < pi.npt; c0 += 32u) {
    uint i = c0 + lane;
    bool head;
    uint tile = tile_entry(pi, i, head);
    uint at = nt + wave_prefix_count(head);
    if (head) {
      wput(R_SCRATCH, pi.tlist + 2u * at, tile);
      wput(R_SCRATCH, pi.tlist + 2u * at + 1u, i);
    }
    nt += wave_count(head);
  }
  if (lane == 0u) {
    wput(R_PAIRS, pi.q + 13u, nt);
    wput(R_TCNT, 2u * p, (nt + kSweepChunk - 1u) / kSweepChunk);
    wput(R_TCNT, 2u * p + 1u, nt);
  }
}

// ---------------------------------------------------------------- big pairs: sw_prep's work with a group of 1024
static const uint kBigThreads = 1024u, kBigChunk = 4096u;
groupshared uint sBig[4096];
groupshared uint sG[64];
groupshared uint sGT[2];
groupshared uint sStop;

// exclusive prefix sums of two values over the group's 1024 threads, with their totals
uint2 group_excl2(uint2 v, uint lid, out uint2 total) {
  uint2 pre = uint2(WavePrefixSum(v.x), WavePrefixSum(v.y));
  uint2 ws = uint2(WaveActiveSum(v.x), WaveActiveSum(v.y));
  uint w = lid / 32u;
  if (WaveIsFirstLane()) {
    sG[w] = ws.x;
    sG[32u + w] = ws.y;
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid < 32u) {
    uint a = sG[lid], b = sG[32u + lid];
    uint pa = WavePrefixSum(a), pb = WavePrefixSum(b);
    uint ta = WaveActiveSum(a), tb = WaveActiveSum(b);
    sG[lid] = pa;
    sG[32u + lid] = pb;
    if (lid == 0u) {
      sGT[0] = ta;
      sGT[1] = tb;
    }
  }
  GroupMemoryBarrierWithGroupSync();
  uint2 r = pre + uint2(sG[w], sG[32u + w]);
  total = uint2(sGT[0], sGT[1]);
  GroupMemoryBarrierWithGroupSync();
  return r;
}

// one bitonic step (k, j) over the chunk at c0 held in sBig (direction from the global index)
void big_step(uint c0, uint ch, uint k, uint j, uint lid) {
  for (uint i = lid; i < ch; i += kBigThreads) {
    uint l = i ^ j;
    if (l > i) {
      uint a = sBig[i], b = sBig[l];
      bool up = ((c0 + i) & k) == 0u;
      if ((a > b) == up) {
        sBig[i] = b;
        sBig[l] = a;
      }
    }
  }
}
// on every chunk of ch keys, in group memory: the steps (k, j) for k from k0 to k1 and j from k / 2 (j0 for k0)
// down to 1
void big_chunks(uint base, uint n, uint ch, uint k0, uint k1, uint j0, uint lid) {
  for (uint c0 = 0u; c0 < n; c0 += ch) {
    for (uint i = lid; i < ch; i += kBigThreads) sBig[i] = wget(R_SCRATCH, base + c0 + i);
    GroupMemoryBarrierWithGroupSync();
    for (uint k = k0; k <= k1; k <<= 1)
      for (uint j = k == k0 ? j0 : k >> 1; j > 0u; j >>= 1) {
        big_step(c0, ch, k, j, lid);
        GroupMemoryBarrierWithGroupSync();
      }
    for (uint i = lid; i < ch; i += kBigThreads) wput(R_SCRATCH, base + c0 + i, sBig[i]);
    GroupMemoryBarrierWithGroupSync();
  }
  AllMemoryBarrierWithGroupSync();
}
// n keys (a power of 2) at base, sorted ascending: bitonic, its steps with j < 4096 on chunks in group memory and
// the wider ones in the scratch (the same compare-exchanges as one global bitonic sort)
void big_sort(uint base, uint n, uint lid) {
  if (n <= 1u) return;
  uint ch = min(n, kBigChunk);
  big_chunks(base, n, ch, 2u, ch, 1u, lid);
  for (uint k = ch << 1; k <= n; k <<= 1) {
    for (uint j = k >> 1; j >= ch; j >>= 1) {
      for (uint i = lid; i < n; i += kBigThreads) {
        uint l = i ^ j;
        if (l > i) {
          uint a = wget(R_SCRATCH, base + i), b = wget(R_SCRATCH, base + l);
          bool up = (i & k) == 0u;
          if ((a > b) == up) {
            wput(R_SCRATCH, base + i, b);
            wput(R_SCRATCH, base + l, a);
          }
        }
      }
      AllMemoryBarrierWithGroupSync();
    }
    big_chunks(base, n, ch, k, k, ch >> 1, lid);
  }
}

// one group of 1024 per listed big pair (sw_prep checked its bounds)
[shader("compute")]
[numthreads(1024, 1, 1)]
void sw_big(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  // the overflow flag read once for the whole group (overflowed() is uniform only within a subgroup)
  if (lid == 0u) sStop = (gCtr[K_ERROR] & E_OVERFLOW) != 0u ? 1u : 0u;
  GroupMemoryBarrierWithGroupSync();
  if (sStop != 0u) return;
  uint p = wget(R_BIGLIST, gid.x);
  PairInfo pi;
  pi.load(p);
  uint ndp = pow2up(pi.nd), ntp = pow2up(pi.npt);
  uint dpos = 0u, tpos = 0u;
  for (uint c0 = 0u; c0 < pi.pn; c0 += kBigThreads) {
    uint i = c0 + lid;
    int a, b, j1;
    bool dl;
    piece_keys(pi, i, a, b, dl, j1);
    uint nt = b >= a ? uint(b - a + 1) : 0u;
    uint2 tot;
    uint2 at = group_excl2(uint2(dl ? 1u : 0u, nt), lid, tot);
    if (dl) wput(R_SCRATCH, pi.dbase + dpos + at.x, (uint(j1 + 1) << 16) | i);
    for (int t = a; t <= b; ++t) wput(R_SCRATCH, pi.tbase + tpos + at.y + uint(t - a), (uint(t) << 16) | i);
    dpos += tot.x;
    tpos += tot.y;
  }
  for (uint i = pi.nd + lid; i < ndp; i += kBigThreads) wput(R_SCRATCH, pi.dbase + i, 0xffffffffu);
  for (uint i = pi.npt + lid; i < ntp; i += kBigThreads) wput(R_SCRATCH, pi.tbase + i, 0xffffffffu);
  AllMemoryBarrierWithGroupSync();
  big_sort(pi.dbase, ndp, lid);
  big_sort(pi.tbase, ntp, lid);
  for (uint i = lid; i < pi.nd; i += kBigThreads) delta_record(pi, i);
  uint nt = 0u;
  for (uint c0 = 0u; c0 < pi.npt; c0 += kBigThreads) {
    uint i = c0 + lid;
    bool head;
    uint tile = tile_entry(pi, i, head);
    uint2 tot;
    uint2 at = group_excl2(uint2(head ? 1u : 0u, 0u), lid, tot);
    if (head) {
      wput(R_SCRATCH, pi.tlist + 2u * (nt + at.x), tile);
      wput(R_SCRATCH, pi.tlist + 2u * (nt + at.x) + 1u, i);
    }
    nt += tot.x;
  }
  if (lid == 0u) {
    wput(R_PAIRS, pi.q + 13u, nt);
    wput(R_TCNT, 2u * p, (nt + kSweepChunk - 1u) / kSweepChunk);
    wput(R_TCNT, 2u * p + 1u, nt);
  }
}

// per pair, a group of 32: each of its sweep chunks' pair, at the chunk's global index (R_TCNT scanned)
[shader("compute")]
[numthreads(32, 1, 1)]
void sw_tmap(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;
  uint p = gid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  uint nt = min(wget(R_PAIRS, p * G1_PAIR_WORDS + 13u), cU(C_NT4)), cb = wget(R_TCNT, 2u * p);
  uint nc = (nt + kSweepChunk - 1u) / kSweepChunk;
  for (uint k = lid; k < nc; k += 32u) wput(R_TPAIR, cb + k, p);
}

// ---------------------------------------------------------------- winding at a column, from the delta records
struct Wind {
  uint lane, drec, nd, di;
  int wmA[4], wmB[4];  // winding of samples lane and lane + 32 per pixel row (production's Wm)
  int w4[4][4];        // the 3D positions' winding per pixel row (production's W4), in every lane
  float wa[4];         // production's Wa, in every lane
  // the records from cbase on, 32 at a time: lane l holds record cbase + l (applied in order from the subgroup's
  // registers, so the float sums Wa are summed in the serial order)
  uint cbase, ccol, cf, cf4;
  float cadd;

  [mutating] void init(uint l, uint d, uint n) {
    lane = l;
    drec = d;
    nd = n;
    di = 0u;
    cbase = 0xffffffffu;
    ccol = 0u;
    cf = 0u;
    cf4 = 0u;
    cadd = 0.0f;
    [ForceUnroll] for (uint r = 0u; r < 4u; ++r) {
      wmA[r] = 0;
      wmB[r] = 0;
      wa[r] = 0.0f;
      [ForceUnroll] for (uint j = 0u; j < 4u; ++j) w4[r][j] = 0;
    }
  }
  // every record at a column up to `upto`, in order (called in uniform control flow: di is uniform)
  [mutating] void apply_deltas(int upto) {
    while (di < nd) {
      if (cbase == 0xffffffffu || di >= cbase + 32u) {
        cbase = di;
        uint o = drec + 4u * (cbase + lane);
        bool have = cbase + lane < nd;
        ccol = have ? wget(R_SCRATCH, o) : 0xffffffffu;
        cf = have ? wget(R_SCRATCH, o + 1u) : 0u;
        cf4 = have ? wget(R_SCRATCH, o + 2u) : 0u;
        cadd = have ? asfloat(wget(R_SCRATCH, o + 3u)) : 0.0f;
      }
      uint at = di - cbase;
      if (int(WaveReadLaneAt(ccol, at)) > upto) break;
      uint f = WaveReadLaneAt(cf, at), f4 = WaveReadLaneAt(cf4, at);
      float add = WaveReadLaneAt(cadd, at);
      uint pr = f & 3u, k0 = (f >> 8) & 255u, k1 = (f >> 16) & 255u, k40 = f4 & 15u, k41 = (f4 >> 4) & 15u;
      int dir = int((f >> 2) & 3u) - 1;
      uint sA = lane, sB = lane + 32u;
      bool inA = k0 <= sA && sA < k1, inB = k0 <= sB && sB < k1;
      [ForceUnroll] for (uint r = 0u; r < 4u; ++r)
        if (r == pr) {
          if (inA) wmA[r] += dir;
          if (inB) wmB[r] += dir;
          wa[r] = wa[r] + add;
          [ForceUnroll] for (uint j = 0u; j < 4u; ++j)
            if (k40 <= j && j < k41) w4[r][j] += dir;
        }
      di += 1u;
    }
  }
};

// one chunk of up to kSweepChunk tiles of a pair per subgroup, 2 per group of 64
[shader("compute")]
[numthreads(64, 1, 1)]
void sw_tile(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint c = tid.x / 32u, lane = tid.x % 32u;
  if (c >= gCtr[K_NCHUNKS]) return;
  uint p = wget(R_TPAIR, c);
  PairInfo pi;
  pi.load(p);
  uint nt = min(wget(R_PAIRS, pi.q + 13u), cU(C_NT4)), tb = wget(R_TCNT, 2u * p + 1u);
  uint k0 = (c - wget(R_TCNT, 2u * p)) * kSweepChunk;
  if (k0 >= nt || pi.npt > regCap(R_SCRATCH)) return;
  uint k1 = min(k0 + kSweepChunk, nt);
  Wind s;
  s.init(lane, pi.drec, pi.nd);
  for (uint k = k0; k < k1; ++k) sweep_tile(pi, k, nt, tb + k, s, lane);
}

// tile k of the pair (global tile g): production's per-tile work, the winding `s` applied up to the tile before
void sweep_tile(PairInfo pi, uint k, uint nt, uint g, inout Wind s, uint lane) {
  uint tile = wget(R_SCRATCH, pi.tlist + 2u * k), ti = wget(R_SCRATCH, pi.tlist + 2u * k + 1u);
  uint te = k + 1u < nt ? wget(R_SCRATCH, pi.tlist + 2u * k + 3u) : pi.npt;
  int cur = k == 0u ? 0 : int(wget(R_SCRATCH, pi.tlist + 2u * k - 2u)) * 4 + 4;
  int xt = int(tile) * 4;
  int y0 = 4 * pi.R;
  uint rule = pi.rule, poff = pi.poff;
  float sxA = cF(C_SX + lane), syA = cF(C_SY + lane), sxB = cF(C_SX + lane + 32u), syB = cF(C_SY + lane + 32u);
  float p4x[4], p4y[4];
  uint ord[4];
  [ForceUnroll] for (uint kk = 0u; kk < 4u; ++kk) {
    p4x[kk] = cF(C_P4X + kk);
    p4y[kk] = cF(C_P4Y + kk);
    ord[kk] = cU(C_ORDER4 + kk);
  }
  uint myr = lane & 3u, myjj = (lane >> 2) & 3u;  // the pixel of lanes 0..15 in an analytic tile

  s.apply_deltas(cur);
  bool gap = xt > cur && WaveReadLaneFirst(cover(s.wmA[0], rule) ? 1u : 0u) != 0u;
  uint slot = pi.dub + 32u * k;
  uint op = 0u, words = 0u;
  bool cplx = (wget(R_OWNER, uint(pi.R) * cU(C_NT4) + tile) & 0x80000000u) != 0u;
  bool tmask = cplx;
  if (!tmask) {  // analytic_exact: lanes 0..15 each take one pixel
    uint segs[8];
    uint n = 0u;
    bool over = false;
    int myj = xt + int(myjj);
    if (lane < 16u)
      for (uint e = ti; e < te; ++e) {
        Piece pp = load_piece(poff + (wget(R_SCRATCH, pi.tbase + e) & 0xffffu));
        if (pp.r == myr && myj >= max(pp.j0, xt) && myj <= min(pp.j1, xt + 3)) {
          if (n == 8u) over = true;
          else { segs[n] = pp.seg; n += 1u; }
        }
      }
    bool exact;
    if (WaveActiveAnyTrue(over)) exact = false;
    else if (!WaveActiveAnyTrue(n > 1u)) exact = true;
    else {
      bool ok = n <= 1u || single_arc(segs, n, float(myj), float(y0 + int(myr)), pi.seg_base, pi.nseg, pi.cont_base, pi.ncont);
      exact = WaveActiveAllTrue(ok);
    }
    tmask = !exact;
  }
  if (tmask) {
    int aA[16], aB[16];
    [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj) {
      s.apply_deltas(xt + int(jj));
      [ForceUnroll] for (uint r = 0u; r < 4u; ++r) {
        aA[r * 4u + jj] = s.wmA[r];
        aB[r * 4u + jj] = s.wmB[r];
      }
    }
    for (uint e = ti; e < te; ++e) {
      Piece pp = load_piece(poff + (wget(R_SCRATCH, pi.tbase + e) & 0xffffu));
      if (pp.k0 >= pp.k1) continue;
#if G1_FXP
      int64_t sA = side_a(pp, cI(C_SXQ + lane), cI(C_SYQ + lane)), sB = side_a(pp, cI(C_SXQ + lane + 32u), cI(C_SYQ + lane + 32u));
#else
      float tA = edge_t(pp, sxA, syA), tB = edge_t(pp, sxB, syB);
#endif
      bool inA = pp.k0 <= lane && lane < pp.k1, inB = pp.k0 <= lane + 32u && lane + 32u < pp.k1;
      int ja = max(pp.j0, xt), jb = min(pp.j1, xt + 3);
      [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj) {
        int j = xt + int(jj);
        if (j < ja || j > jb) continue;
#if G1_FXP
        int64_t cj = side_c(pp, j, y0 + int(pp.r));
        bool rA = cj + sA > 0, rB = cj + sB > 0;
#else
        bool rA = tA < float(j), rB = tB < float(j);
#endif
        [ForceUnroll] for (uint r = 0u; r < 4u; ++r)
          if (r == pp.r) {
            if (inA && rA) aA[r * 4u + jj] += pp.dir;
            if (inB && rB) aB[r * 4u + jj] += pp.dir;
          }
      }
    }
    uint lo[16], hi[16];
    bool full = true, empty = true;
    [ForceUnroll] for (uint x = 0u; x < 16u; ++x) {
      lo[x] = WaveActiveBallot(cover(aA[x], rule)).x;
      hi[x] = WaveActiveBallot(cover(aB[x], rule)).x;
      full = full && lo[x] == 0xffffffffu && hi[x] == 0xffffffffu;
      empty = empty && lo[x] == 0u && hi[x] == 0u;
    }
    if (full) {
      op = kOpFill;
    } else if (!empty) {
      // word w = (jj * 4 + r) * 2 + half: production writes column-major, low word first
      uint jj = lane >> 3, r = (lane >> 1) & 3u, half = lane & 1u;
      uint v = 0u;
      [ForceUnroll] for (uint x = 0u; x < 16u; ++x)
        if (x == r * 4u + jj) v = half != 0u ? hi[x] : lo[x];
      wput(R_DATAUB, slot + lane, v);
      op = kOpMask;
      words = 32u;
    }
  } else {
    float myacc = 0.0f;
    int my4[4] = {0, 0, 0, 0};
    [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj) {
      s.apply_deltas(xt + int(jj));
      if (myjj == jj) {
        [ForceUnroll] for (uint r = 0u; r < 4u; ++r)
          if (r == myr) {
            myacc = s.wa[r];
            [ForceUnroll] for (uint kk = 0u; kk < 4u; ++kk) my4[kk] = s.w4[r][kk];
          }
      }
    }
    int myj = xt + int(myjj);
    if (lane < 16u)
      for (uint e = ti; e < te; ++e) {
        Piece pp = load_piece(poff + (wget(R_SCRATCH, pi.tbase + e) & 0xffffu));
        if (pp.r != myr) continue;
        int ja = max(pp.j0, xt), jb = min(pp.j1, xt + 3);
        if (myj < ja || myj > jb) continue;
        float h = pp.lb - pp.la;
        myacc = myacc + (float(pp.dir) * h) * area_right(pp.xa, pp.xb, float(myj));
        if (pp.k40 < pp.k41) {
#if G1_FXP
          int64_t c4 = side_c(pp, myj, y0 + int(pp.r));
#endif
          [ForceUnroll] for (uint kk = 0u; kk < 4u; ++kk) {
#if G1_FXP
            bool right = c4 + side_a(pp, cI(C_SXQ4 + kk), cI(C_SYQ4 + kk)) > 0;
#else
            bool right = edge_t(pp, p4x[kk], p4y[kk]) < float(myj);
#endif
            if (right && pp.k40 <= kk && kk < pp.k41) my4[kk] += pp.dir;
          }
        }
      }
    float a = myacc, c;
    if (rule != 0u) {
      a = abs(a);
      a = a - 2.0f * floor(a * 0.5f);
      c = a > 1.0f ? 2.0f - a : a;
    } else {
      float fa = abs(a);
      c = fa < 1.0f ? fa : 1.0f;
    }
    uint q8 = uint(lround_pos(c * 255.0f));
    uint bits = 0u;
    [ForceUnroll] for (uint kk = 0u; kk < 4u; ++kk)
      if (cover(my4[kk], rule)) bits |= 1u << ord[kk];
    bool act = lane < 16u;
    bool full = WaveActiveAllTrue(!act || (q8 == 255u && bits == 15u));
    bool empty = WaveActiveAllTrue(!act || (q8 == 0u && bits == 0u));
    uint aw[4], bw[4];
    [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj) {
      aw[jj] = WaveActiveBitOr(act && myjj == jj ? q8 << (8u * myr) : 0u);
      bw[jj] = WaveActiveBitOr(act && myjj == jj ? bits << (4u * myr) : 0u);
    }
    if (full) {
      op = kOpFill;
    } else if (!empty) {
      if (lane < 8u) {
        uint jj = lane >> 1;
        uint v = 0u;
        [ForceUnroll] for (uint x = 0u; x < 4u; ++x)
          if (x == jj) v = (lane & 1u) != 0u ? bw[x] : aw[x];
        wput(R_DATAUB, slot + lane, v);
      }
      op = kOpAlpha;
      words = 8u;
    }
  }
  if (lane == 0u) wput(R_TRES, g, op | ((gap ? 1u : 0u) << 4) | (words << 8));
}

// ---------------------------------------------------------------- spans
// Production's push_span over the pair's candidate spans in order: per tile, the gap it fills before it (cur, xt) and
// its own span (xt, xt + 4); after the last tile, the gap to the row's end. A candidate extends the open span exactly
// when it extends the candidate before it (touching, same op, data contiguous: by induction the open span's end, op
// and data end are those of its last candidate), so the spans are the runs that begin at head candidates, numbered
// by a prefix count. A subgroup per pair, 32 tiles at a time; each data tile's offset in the pair's data (a prefix
// sum of the words) goes to the tile list's second word for data_copy.
void span_put(uint spb, uint si, uint w, uint v) { wput(R_SPANS, (spb + si) * 4u + w, v); }

[shader("compute")]
[numthreads(32, 1, 1)]
void sw_spans(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;
  uint p = gid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  PairInfo pi;
  pi.load(p);
  uint lane = lid;
  int WA = int(cU(C_WA));
  uint nt = min(wget(R_PAIRS, pi.q + 13u), cU(C_NT4)), tb = wget(R_TCNT, 2u * p + 1u);
  uint nsp = 0u, data_n = 0u;
  // the last candidate before this chunk: whether there is one, its x1, op and data end
  bool ph = false;
  int px1 = 0;
  uint pop = 0u, pend = 0u;
  int cur_end = 0;
  for (uint c0 = 0u; c0 < nt; c0 += 32u) {
    uint k = c0 + lane;
    bool in = k < nt;
    int xt = 0, cur = 0;
    uint res = 0u;
    if (in) {
      xt = int(wget(R_SCRATCH, pi.tlist + 2u * k)) * 4;
      cur = k == 0u ? 0 : int(wget(R_SCRATCH, pi.tlist + 2u * k - 2u)) * 4 + 4;
      res = wget(R_TRES, tb + k);
    }
    uint op = res & 15u;
    bool ga = in && ((res >> 4) & 1u) != 0u;  // the gap before the tile
    bool gt = in && op != 0u;                  // the tile's own span
    uint w = gt && op != kOpFill ? (res >> 8) & 63u : 0u;
    uint off = data_n + WavePrefixSum(w);
    if (w > 0u) wput(R_SCRATCH, pi.tlist + 2u * k + 1u, off);
    // this lane's last candidate
    bool has = ga || gt;
    int lx1 = gt ? xt + 4 : xt;
    uint lop = gt ? op : kOpFill, lend = gt ? off + w : 0u;
    // the candidate before this lane's first: the nearest earlier lane's last, else the one before the chunk
    uint bal = WaveActiveBallot(has).x;
    uint m = bal & ((1u << lane) - 1u);
    uint src = m != 0u ? firstbithigh(m) : 0u;
    int qx1 = WaveReadLaneAt(lx1, src);
    uint qop = WaveReadLaneAt(lop, src), qend = WaveReadLaneAt(lend, src);
    bool qh = m != 0u;
    if (!qh) {
      qh = ph;
      qx1 = px1;
      qop = pop;
      qend = pend;
    }
    bool ha = ga && !(qh && qx1 == cur && qop == kOpFill);
    bool hb = gt && (ga ? op != kOpFill : !(qh && qx1 == xt && qop == op && (op == kOpFill || qend == off)));
    uint nh = (ha ? 1u : 0u) + (hb ? 1u : 0u);
    uint si = nsp + WavePrefixSum(nh);
    // a head writes its span's start, op and data offset, and closes the span before it at its previous candidate
    if (ha) {
      span_put(pi.spb, si, 0u, uint(cur));
      span_put(pi.spb, si, 2u, kOpFill);
      span_put(pi.spb, si, 3u, 0u);
      if (si > 0u) span_put(pi.spb, si - 1u, 1u, uint(qx1));
    }
    if (hb) {
      uint sb = si + (ha ? 1u : 0u);
      span_put(pi.spb, sb, 0u, uint(xt));
      span_put(pi.spb, sb, 2u, op);
      span_put(pi.spb, sb, 3u, op == kOpFill ? 0u : off);
      if (sb > 0u) span_put(pi.spb, sb - 1u, 1u, uint(ga ? xt : qx1));  // after a gap, its x1 (merged or not)
    }
    nsp += WaveActiveSum(nh);
    data_n += WaveActiveSum(w);
    if (bal != 0u) {
      uint last = firstbithigh(bal);
      ph = true;
      px1 = WaveReadLaneAt(lx1, last);
      pop = WaveReadLaneAt(lop, last);
      pend = WaveReadLaneAt(lend, last);
    }
    uint lastk = min(c0 + 31u, nt - 1u) - c0;
    cur_end = WaveReadLaneAt(xt, lastk) + 4;
  }
  // the gap after the last tile: sample 0 of pixel row 0 after every delta at or left of cur_end (the records are in
  // column order, so a chunk past it ends the walk; an int sum, so its order is free)
  int wsum = 0;
  for (uint c0 = 0u; c0 < pi.nd; c0 += 32u) {
    uint i = c0 + lane;
    bool at = false;
    int dw = 0;
    if (i < pi.nd) {
      uint o = pi.drec + 4u * i;
      at = int(wget(R_SCRATCH, o)) <= cur_end;
      uint f = wget(R_SCRATCH, o + 1u);
      if (at && (f & 3u) == 0u && ((f >> 8) & 255u) == 0u && 0u < ((f >> 16) & 255u)) dw = int((f >> 2) & 3u) - 1;
    }
    wsum += WaveActiveSum(dw);
    if (!WaveActiveAnyTrue(at)) break;
  }
  if (WA > cur_end && cover(wsum, pi.rule)) {
    bool hz = !(ph && px1 == cur_end && pop == kOpFill);
    if (hz) {
      if (lane == 0u) {
        span_put(pi.spb, nsp, 0u, uint(cur_end));
        span_put(pi.spb, nsp, 2u, kOpFill);
        span_put(pi.spb, nsp, 3u, 0u);
        if (nsp > 0u) span_put(pi.spb, nsp - 1u, 1u, uint(px1));
      }
      nsp += 1u;
    }
    ph = true;
    px1 = WA;
  }
  if (lane == 0u) {
    if (nsp > 0u) span_put(pi.spb, nsp - 1u, 1u, uint(px1));
    wput(R_PAIRS, pi.q + P_DATAN, data_n);
    wput(R_PAIRS, pi.q + P_SPANN, nsp);
  }
}
