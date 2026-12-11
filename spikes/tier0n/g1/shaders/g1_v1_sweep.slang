// G1 round one (b46c44823), kept so a stage can be switched back for bisecting (G1_V1=<stage>,...; g1.cpp).
// G1 sweep: production's StripBuilder::Impl::sweep (strips.cpp) for one (item, strip row) pair per 32-thread group
// (one subgroup). Lane l holds the 64-sample pattern's samples l and l + 32; their winding counters are ints, exact
// where production's bit-sliced counters are (production picks enough planes that no winding wraps). Everything
// order-dependent keeps production's order: the deltas stable-sorted by column (key column, then piece index), the
// (tile, piece) entries sorted by tile then piece, the float sums of the analytic tiles in piece order per pixel.
// Output per pair: its data words at its fixed upper-bound region (R_DATAUB), its spans (x0, x1, op, offset in the
// pair's data) and their counts; the assembly turns spans into production's commands and layout.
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
  double x0, slope;
  float slopef;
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
  p.x0 = wgetd(R_PIECES, o + 8u);
  p.slope = wgetd(R_PIECES, o + 10u);
  p.slopef = wgetf(R_PIECES, o + 12u);
  return p;
}

// the canonical edge's x at sample (sx, sy) minus sx: production's `t[k]`
float edge_t(Piece p, float sx, float sy) {
  if (p.near) return (p.xa + (sy - p.la) * p.slopef) - sx;
  return float(p.x0 + (double(sy) - double(p.la)) * p.slope) - sx;
}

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
    double ux = double(a.x1) - double(a.x0), uy = double(a.y1) - double(a.y0);
    double vx = double(b.x1) - double(b.x0), vy = double(b.y1) - double(b.y0);
    if (ux * vy - uy * vx == 0.0 && ux * vx + uy * vy < 0.0) return false;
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

// ---------------------------------------------------------------- the sweep's state
struct Sweep {
  uint lane, rule, poff, dbase, nd, di;
  float sxA, syA, sxB, syB;
  int wmA[4], wmB[4];  // winding of samples lane and lane + 32 per pixel row (production's Wm)
  int w4[4][4];        // the 3D positions' winding per pixel row (production's W4), in every lane
  float wa[4];         // production's Wa, in every lane
  // span being built (production's s.spans.back()), and what has been flushed
  bool hs;
  int sx0, sx1;
  uint sop, soff, nsp, span_base;

  [mutating] void apply_deltas(int upto) {
    while (di < nd) {
      uint key = wget(R_SCRATCH, dbase + di);
      if (int(key >> 16) > upto) break;
      Piece p = load_piece(poff + (key & 0xffffu));
      uint sA = lane, sB = lane + 32u;
      bool inA = p.k0 <= sA && sA < p.k1, inB = p.k0 <= sB && sB < p.k1;
      float add = float(p.dir) * (p.lb - p.la);
      [ForceUnroll] for (uint r = 0u; r < 4u; ++r)
        if (r == p.r) {
          if (inA) wmA[r] += p.dir;
          if (inB) wmB[r] += p.dir;
          wa[r] = wa[r] + add;
          [ForceUnroll] for (uint j = 0u; j < 4u; ++j)
            if (p.k40 <= j && j < p.k41) w4[r][j] += p.dir;
        }
      di += 1u;
    }
  }
  bool gap_filled() { return WaveReadLaneFirst(cover(wmA[0], rule) ? 1u : 0u) != 0u; }
  [mutating] void flush() {
    if (!hs) return;
    uint o = (span_base + nsp) * 4u;
    if (lane == 0u) {
      wput(R_SPANS, o, uint(sx0));
      wput(R_SPANS, o + 1u, uint(sx1));
      wput(R_SPANS, o + 2u, sop);
      wput(R_SPANS, o + 3u, soff);
    }
    nsp += 1u;
    hs = false;
  }
  [mutating] void push_span(int x0, int x1, uint op, uint off) {
    if (hs) {
      uint words = uint(sx1 - sx0) * (op == kOpMask ? 8u : 2u);
      if (sx1 == x0 && sop == op && (op == kOpFill || soff + words == off)) {
        sx1 = x1;
        return;
      }
      flush();
    }
    hs = true;
    sx0 = x0;
    sx1 = x1;
    sop = op;
    soff = off;
  }
};

[shader("compute")]
[numthreads(32, 1, 1)]
void sweep_v1(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  uint p = gid.x;
  if (p >= gCtr[K_NPAIRS]) return;
  uint q = p * G1_PAIR_WORDS;
  uint it = wget(R_PAIRS, q + P_ITEM);
  int R = int(wget(R_PAIRS, q + P_ROW));
  uint poff = wget(R_PAIRS, q + P_POFF), pn = wget(R_PAIRS, q + P_PN);
  uint npt = wget(R_PAIRS, q + P_PT), nd = wget(R_PAIRS, q + P_ND);
  uint scr = wget(R_PSIZE, 3u * p), dub = wget(R_PSIZE, 3u * p + 1u), spb = wget(R_PSIZE, 3u * p + 2u);
  uint ib = it * G1_ITEM_WORDS;
  uint rule = wget(R_ITEMS, ib + 2u), seg_base = wget(R_ITEMS, ib + 3u), nseg = wget(R_ITEMS, ib + 4u);
  uint cont_base = wget(R_ITEMS, ib + 5u), ncont = wget(R_ITEMS, ib + 6u);
  int WA = int(cU(C_WA)), thi = int(cU(C_NT4)) - 1;
  int y0 = 4 * R;
  uint lane = lid;
  uint ndp = nd <= 1u ? nd : 1u << (firstbithigh(nd - 1u) + 1u);
  uint ntp = npt <= 1u ? npt : 1u << (firstbithigh(npt - 1u) + 1u);
  uint dbase = scr, tbase = scr + ndp;

  // the keys: deltas (column, piece) and (tile, piece) entries, in piece order, then sorted
  uint dpos = 0u, tpos = 0u;
  for (uint c0 = 0u; c0 < pn; c0 += 32u) {
    uint i = c0 + lane;
    bool have = i < pn;
    Piece pp;
    int a = 0, b = -1;
    bool dl = false;
    if (have) {
      pp = load_piece(poff + i);
      if (pp.j0 < WA) {
        a = max(pp.j0 >> 2, 0);
        b = min(pp.j1 >> 2, thi);
        dl = pp.dir != 0;
      }
    }
    uint nt = b >= a ? uint(b - a + 1) : 0u;
    uint dp = dpos + WavePrefixCountBits(dl), tp = tpos + WavePrefixSum(nt);
    if (dl) wput(R_SCRATCH, dbase + dp, (uint(pp.j1 + 1) << 16) | i);
    for (int t = a; t <= b; ++t) wput(R_SCRATCH, tbase + tp + uint(t - a), (uint(t) << 16) | i);
    dpos += WaveActiveCountBits(dl);
    tpos += WaveActiveSum(nt);
  }
  for (uint i = nd + lane; i < ndp; i += 32u) wput(R_SCRATCH, dbase + i, 0xffffffffu);
  for (uint i = npt + lane; i < ntp; i += 32u) wput(R_SCRATCH, tbase + i, 0xffffffffu);
  AllMemoryBarrierWithGroupSync();
  bitonic(dbase, ndp, lane);
  bitonic(tbase, ntp, lane);

  Sweep s;
  s.lane = lane;
  s.rule = rule;
  s.poff = poff;
  s.dbase = dbase;
  s.nd = nd;
  s.di = 0u;
  s.sxA = cF(C_SX + lane);
  s.syA = cF(C_SY + lane);
  s.sxB = cF(C_SX + lane + 32u);
  s.syB = cF(C_SY + lane + 32u);
  [ForceUnroll] for (uint r = 0u; r < 4u; ++r) {
    s.wmA[r] = 0;
    s.wmB[r] = 0;
    s.wa[r] = 0.0f;
    [ForceUnroll] for (uint j = 0u; j < 4u; ++j) s.w4[r][j] = 0;
  }
  s.hs = false;
  s.nsp = 0u;
  s.span_base = spb;
  uint data_n = 0u;
  float p4x[4], p4y[4];
  uint ord[4];
  [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
    p4x[k] = cF(C_P4X + k);
    p4y[k] = cF(C_P4Y + k);
    ord[k] = cU(C_ORDER4 + k);
  }
  uint owner_base = uint(R) * cU(C_NT4);
  uint myr = lane & 3u, myjj = (lane >> 2) & 3u;  // the pixel of lanes 0..15 in an analytic tile

  int cur = 0;
  uint ti = 0u;
  for (uint guard = 0u; ti < npt && guard < 0x1000000u; ++guard) {
    uint tile = wget(R_SCRATCH, tbase + ti) >> 16;
    uint te = ti + 1u;
    while (te < npt && (wget(R_SCRATCH, tbase + te) >> 16) == tile) te += 1u;
    int xt = int(tile) * 4;
    s.apply_deltas(cur);
    if (xt > cur && s.gap_filled()) s.push_span(cur, xt, kOpFill, 0u);
    bool cplx = (wget(R_OWNER, owner_base + tile) & 0x80000000u) != 0u;
    bool tmask = cplx;
    if (!tmask) {  // analytic_exact: lanes 0..15 each take one pixel
      uint segs[8];
      uint n = 0u;
      bool over = false;
      int myj = xt + int(myjj);
      if (lane < 16u)
        for (uint e = ti; e < te; ++e) {
          Piece pp = load_piece(poff + (wget(R_SCRATCH, tbase + e) & 0xffffu));
          if (pp.r == myr && myj >= max(pp.j0, xt) && myj <= min(pp.j1, xt + 3)) {
            if (n == 8u) over = true;
            else { segs[n] = pp.seg; n += 1u; }
          }
        }
      bool exact;
      if (WaveActiveAnyTrue(over)) exact = false;
      else if (!WaveActiveAnyTrue(n > 1u)) exact = true;
      else {
        bool ok = n <= 1u || single_arc(segs, n, float(myj), float(y0 + int(myr)), seg_base, nseg, cont_base, ncont);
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
        Piece pp = load_piece(poff + (wget(R_SCRATCH, tbase + e) & 0xffffu));
        if (pp.k0 >= pp.k1) continue;
        float tA = edge_t(pp, s.sxA, s.syA), tB = edge_t(pp, s.sxB, s.syB);
        bool inA = pp.k0 <= lane && lane < pp.k1, inB = pp.k0 <= lane + 32u && lane + 32u < pp.k1;
        int ja = max(pp.j0, xt), jb = min(pp.j1, xt + 3);
        [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj) {
          int j = xt + int(jj);
          if (j < ja || j > jb) continue;
          [ForceUnroll] for (uint r = 0u; r < 4u; ++r)
            if (r == pp.r) {
              if (inA && tA < float(j)) aA[r * 4u + jj] += pp.dir;
              if (inB && tB < float(j)) aB[r * 4u + jj] += pp.dir;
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
        s.push_span(xt, xt + 4, kOpFill, 0u);
      } else if (!empty) {
        // word w = (jj * 4 + r) * 2 + half: production writes column-major, low word first
        uint jj = lane >> 3, r = (lane >> 1) & 3u, half = lane & 1u;
        uint v = 0u;
        [ForceUnroll] for (uint x = 0u; x < 16u; ++x)
          if (x == r * 4u + jj) v = half != 0u ? hi[x] : lo[x];
        wput(R_DATAUB, dub + data_n + lane, v);
        s.push_span(xt, xt + 4, kOpMask, data_n);
        data_n += 32u;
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
              [ForceUnroll] for (uint k = 0u; k < 4u; ++k) my4[k] = s.w4[r][k];
            }
        }
      }
      int myj = xt + int(myjj);
      if (lane < 16u)
        for (uint e = ti; e < te; ++e) {
          Piece pp = load_piece(poff + (wget(R_SCRATCH, tbase + e) & 0xffffu));
          if (pp.r != myr) continue;
          int ja = max(pp.j0, xt), jb = min(pp.j1, xt + 3);
          if (myj < ja || myj > jb) continue;
          float h = pp.lb - pp.la;
          myacc = myacc + (float(pp.dir) * h) * area_right(pp.xa, pp.xb, float(myj));
          if (pp.k40 < pp.k41) {
            [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
              float t4 = edge_t(pp, p4x[k], p4y[k]);
              if (t4 < float(myj) && pp.k40 <= k && k < pp.k41) my4[k] += pp.dir;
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
      [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
        if (cover(my4[k], rule)) bits |= 1u << ord[k];
      bool act = lane < 16u;
      bool full = WaveActiveAllTrue(!act || (q8 == 255u && bits == 15u));
      bool empty = WaveActiveAllTrue(!act || (q8 == 0u && bits == 0u));
      uint aw[4], bw[4];
      [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj) {
        aw[jj] = WaveActiveBitOr(act && myjj == jj ? q8 << (8u * myr) : 0u);
        bw[jj] = WaveActiveBitOr(act && myjj == jj ? bits << (4u * myr) : 0u);
      }
      if (full) {
        s.push_span(xt, xt + 4, kOpFill, 0u);
      } else if (!empty) {
        if (lane < 8u) {
          uint jj = lane >> 1;
          uint v = 0u;
          [ForceUnroll] for (uint x = 0u; x < 4u; ++x)
            if (x == jj) v = (lane & 1u) != 0u ? bw[x] : aw[x];
          wput(R_DATAUB, dub + data_n + lane, v);
        }
        s.push_span(xt, xt + 4, kOpAlpha, data_n);
        data_n += 8u;
      }
    }
    cur = xt + 4;
    ti = te;
  }
  s.apply_deltas(cur);
  if (WA > cur && s.gap_filled()) s.push_span(cur, WA, kOpFill, 0u);
  s.flush();
  if (lane == 0u) {
    wput(R_PAIRS, q + P_DATAN, data_n);
    wput(R_PAIRS, q + P_SPANN, s.nsp);
  }
}
