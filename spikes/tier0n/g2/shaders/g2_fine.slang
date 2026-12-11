// G2's fine stage (P6; model.cpp step 4): a group per 16 x 16 tile, a thread per pixel. The tile's entries are
// sorted by draw (rank sort in shared memory), cut below the topmost opaque solid, and composited in paint order;
// every pixel of the frame is written.
//
// The cost follows the segments and the pixels they touch, not pixels x segments:
//   - complexity first: every segment of every edged entry after the cut marks the pixels it meets (compare-and-swap
//     on the pixel's first entry: two different entries make the pixel complex; the result is order-free);
//   - then per edged entry, two phases. A (a thread per segment): the entry's K, the crossings of every pixel-corner
//     line (a winding delta at the first corner right of it), the corner corrections, and per pixel the list of
//     segments meeting it. B (a thread per pixel): the corner winding by a prefix along the row (model.cpp's tile
//     form at (Xp0, Yp0)), then the pixel form on the segments meeting the pixel: analytic area, or the 64-sample
//     mask through bit-sliced counters (32-bit sample tests where the segment allows). The integers are the model's:
//     both forms are the exact winding, and the analytic parts round per segment the same way.
#include "g2_common.slang"

static const uint kTileGrid = uint(G2_TILE_GRID);
static const float kInvGrid = 1.0f / float(G2_GRID);  // 2^-G2_GRID_BITS: grid units to pixels, exactly

// G2_PROFILE (a SPIR-V variant, `tier0n-g2 profile`): cycle counts of the fine pass's phases (thread 0, barrier to
// barrier: the group's critical path) and of each pixel form (every thread), into the debug counters
#ifndef G2_PROFILE
#define G2_PROFILE 0
#endif
#if G2_PROFILE
uint pclk() { return clock2x32ARB().x; }
void pwave(uint slot, uint v) {
  uint t = WaveActiveSum(v);
  if (WaveIsFirstLane() && t != 0u) InterlockedAdd(gCtr[K_DBG + slot], t);
}
#define PROF(...) __VA_ARGS__
#else
#define PROF(...)
#endif
static const uint kFixedOne = 1u << 24;

// G2_LITE (a variant measuring threadgroup memory on Metal): 128 entries a tile, the queue in its own arrays, and no
// per-pixel segment lists (phase B2 finds a pixel's segments by a subgroup scan of the entry's): about 16 KB instead
// of 31 KB. The same function; a tile beyond 128 entries fails the frame.
#ifndef G2_LITE
#define G2_LITE 0
#endif
#if G2_LITE
#define FINE_ENT 128
#else
#define FINE_ENT G2_MAX_ENT
#endif
groupshared uint sKey[FINE_ENT];   // entry i: its draw
groupshared uint sPt[FINE_ENT];    // entry i: its path tile
groupshared uint sOrd[FINE_ENT];   // sorted position s: entry
groupshared uint sDraw[FINE_ENT];  // sorted position s: draw
groupshared uint sCnt[FINE_ENT];   // segments (0: solid)
groupshared uint sBase[FINE_ENT];  // first segment slot
groupshared int sK[FINE_ENT];      // the backdrop, then K
groupshared uint sCut;
groupshared uint sHash[4];
groupshared uint sSegPre[FINE_ENT + 1];  // segments of the sorted entries before s, from the cut (edged only)
groupshared int sDelta[2][256];            // per (pixel row, column): winding deltas at the pixel corners (two buffers)
groupshared uint sTN[2][256];              // per pixel: segments of the current entry meeting it
#if G2_LITE
groupshared uint sQI[256];   // the queue: pixels
groupshared uint sQW[512];   // per pixel: corner winding (two words), then the analytic result
groupshared uint sQM[512];   // per pixel: the sample mask
#define QI sQI
#define QW sQW
#define QM sQM
#else
groupshared uint sTL[256 * 8];             // per pixel: the first 8 of them (segment index in the entry)
#define QI sKey  // dead after the sort: the queue's arrays
#define QW sPt
#define QM sOrd
#endif
groupshared int sKacc[2];                  // the current entry's K less its backdrop
groupshared uint sFirst[256];              // per pixel: the first edged entry meeting it (~0: none)
groupshared uint sCx[256];                 // per pixel: complex (two edged entries meet it)
groupshared uint sKeep;
groupshared uint sKH;     // kept coverage: this tile's record in R_KC (0: none, or its allocation failed)
groupshared uint sKFail;  // kept coverage: a chunk allocation failed (the tile gets no record)
groupshared uint sCHash[4];  // kept coverage: the coverage key's lanes
groupshared uint sRef;       // kept coverage: the reference's record this tile composites (0: none)
groupshared uint sQN;
groupshared uint sEdged;  // edged entries from the cut  // phase B's queue of pixels whose samples a subgroup computes (its items alias dead arrays)
groupshared int sSX[64], sSY[64];  // the pattern on the grid

// ---------------------------------------------------------------- fixed point (production's fixed.h)
uint mul_fixed(uint a, uint b) {
  uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
  uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
  return ah * bh + ((mid + (low >> 12)) >> 12);
}
// mul_fixed's value through one 64-bit product (a, b below 2^25: (a b + 2^23) >> 24 exactly, the same bits)
uint mul_fixed64(uint a, uint b) { return uint((uint64_t(a) * uint64_t(b) + 8388608ull) >> 24); }
uint4 over64(uint4 dst, uint4 c) {
  uint k = kFixedOne - c.w;
  return uint4(c.x + mul_fixed64(k, dst.x), c.y + mul_fixed64(k, dst.y), c.z + mul_fixed64(k, dst.z),
               c.w + mul_fixed64(k, dst.w));
}
uint4 scale_fixed64(uint4 c, uint cov16) {
  if (cov16 >= 65536u) return c;
  uint b = cov16 << 8;
  return uint4(mul_fixed64(c.x, b), mul_fixed64(c.y, b), mul_fixed64(c.z, b), mul_fixed64(c.w, b));
}
uint4 over(uint4 dst, uint4 c) {
  uint k = kFixedOne - c.w;
  return uint4(c.x + mul_fixed(k, dst.x), c.y + mul_fixed(k, dst.y), c.z + mul_fixed(k, dst.z), c.w + mul_fixed(k, dst.w));
}
uint4 mean_fixed(uint4 a, uint na, uint4 b, uint nb) {
  uint n = na + nb;
  return (a * na + b * nb + n / 2u) / n;
}
uint distance_fixed(uint4 a, uint4 b) {
  uint4 e = uint4(a.x > b.x ? a.x - b.x : b.x - a.x, a.y > b.y ? a.y - b.y : b.y - a.y,
                  a.z > b.z ? a.z - b.z : b.z - a.z, a.w > b.w ? a.w - b.w : b.w - a.w) >> 10;
  return e.x * e.x + e.y * e.y + e.z * e.z + e.w * e.w;
}
uint4 scale_fixed(uint4 c, uint cov16) {
  if (cov16 >= 65536u) return c;
  uint b = cov16 << 8;
  return uint4(mul_fixed(c.x, b), mul_fixed(c.y, b), mul_fixed(c.z, b), mul_fixed(c.w, b));
}
uint popc2(uint2 m) { return countbits(m.x) + countbits(m.y); }
bool any2(uint2 m) { return (m.x | m.y) != 0u; }

// A complex pixel's fragments: production's resolve (resolve.cpp apply_mask, apply_all, the mean). Every loop over
// the slots is unrolled and a chosen slot is written through a compare, so the slots stay in registers.
struct Frags {
  uint2 fm[6];
  uint4 fc[6];
  uint overflows;

  [mutating] void reset() {
    [ForceUnroll] for (uint f = 0u; f < 6u; ++f) {
      fm[f] = uint2(0u, 0u);
      fc[f] = uint4(0u, 0u, 0u, 0u);
    }
    fm[0] = uint2(0xffffffffu, 0xffffffffu);
  }
  [mutating] void apply_mask(uint2 M, uint4 c, bool opaque) {
    if (!any2(M)) return;
    if (opaque) {
      int same = -1, free_slot = -1;
      [ForceUnroll] for (uint f = 0u; f < 6u; ++f) {
        fm[f] &= ~M;
        bool nz = any2(fm[f]);
        if (nz && same < 0 && all(fc[f] == c)) same = int(f);
        if (!nz && free_slot < 0) free_slot = int(f);
      }
      int g = same >= 0 ? same : free_slot;
      if (g < 0) {
        uint best = 0xffffffffu;
        [ForceUnroll] for (uint f = 0u; f < 6u; ++f) {
          uint d = distance_fixed(fc[f], c);
          if (d < best) {
            best = d;
            g = int(f);
          }
        }
        const uint nm = popc2(M);
        [ForceUnroll] for (uint f = 0u; f < 6u; ++f) {
          if (int(f) == g) {
            fc[f] = mean_fixed(fc[f], popc2(fm[f]), c, nm);
            fm[f] |= M;
          }
        }
        overflows += 1u;
        return;
      }
      const bool fresh = g == free_slot;
      [ForceUnroll] for (uint f = 0u; f < 6u; ++f) {
        if (int(f) == g) {
          if (fresh) fc[f] = c;
          fm[f] |= M;
        }
      }
      return;
    }
    uint occupied = 0u;
    [ForceUnroll] for (uint f = 0u; f < 6u; ++f)
      if (any2(fm[f])) occupied |= 1u << f;
    uint taken = occupied;
    [ForceUnroll] for (uint f = 0u; f < 6u; ++f) {
      if (((occupied >> f) & 1u) == 0u) continue;
      uint2 in_ = fm[f] & M, out_ = fm[f] & ~M;
      if (!any2(in_)) continue;
      uint4 nc = over(fc[f], c);
      if (!any2(out_)) {
        fc[f] = nc;
        continue;
      }
      const uint freem = ~taken & 63u;
      if (freem != 0u) {
        const uint g = firstbitlow(freem);
        taken |= 1u << g;
        [ForceUnroll] for (uint k = 0u; k < 6u; ++k) {
          if (k == g) {
            fm[k] = in_;
            fc[k] = nc;
          }
        }
        fm[f] = out_;
      } else {
        fc[f] = mean_fixed(fc[f], popc2(out_), nc, popc2(in_));
        overflows += 1u;
      }
    }
  }
  [mutating] void apply_all(uint4 c, bool opaque) {
    if (opaque) {
      [ForceUnroll] for (uint f = 0u; f < 6u; ++f) fm[f] = uint2(0u, 0u);
      fm[0] = uint2(0xffffffffu, 0xffffffffu);
      fc[0] = c;
      return;
    }
    [ForceUnroll] for (uint f = 0u; f < 6u; ++f) fc[f] = over(fc[f], c);
  }
  uint4 mean() {
    uint4 acc = uint4(0u, 0u, 0u, 0u);
    [ForceUnroll] for (uint f = 0u; f < 6u; ++f) acc += popc2(fm[f]) * fc[f];
    return (acc + 32u) >> 6;
  }
};

// ---------------------------------------------------------------- coverage helpers (model.cpp)
float area_right(float xa, float xb, float j) {
  float u0 = (j + 1.0f) - xa, u1 = (j + 1.0f) - xb, du = u1 - u0;
  if (abs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0.0f ? 0.0f : (u >= 1.0f ? 1.0f : u);
  }
  float F1 = u1 <= 0.0f ? 0.0f : (u1 >= 1.0f ? u1 - 0.5f : (0.5f * u1) * u1);
  float F0 = u0 <= 0.0f ? 0.0f : (u0 >= 1.0f ? u0 - 0.5f : (0.5f * u0) * u0);
  return div_rn(F1 - F0, du);
}
// bit m of x (m < 8) to bits 4m .. 4m + 3 (the 16-sample probe's mask)
uint spread4(uint x) {
  x = (x | (x << 12)) & 0x000F000Fu;
  x = (x | (x << 6)) & 0x03030303u;
  x = (x | (x << 3)) & 0x11111111u;
  return x * 15u;
}
uint cov_of(int64_t a, uint rule) {
  if (a < 0) a = -a;
  if (rule != 0u) {
    a = a & 131071;
    return uint(a > 65536 ? 131072 - a : a);
  }
  return uint(min(a, int64_t(65536)));
}

// the corner corrections of e at row Y, with left side Lx and top Ty (model.cpp corr)
int corr(Edge e, gc Lx, gc Ty, gc Y) {
  int c = 0;
  if (e.sx < Lx && e.sy > Ty && e.sy <= Y) c -= 1;
  if (e.ex < Lx && e.ey > Ty && e.ey <= Y) c += 1;
  return c;
}
int64_t corr_area(Edge e, gc Lx, gc Ty, gc Yp1) {
  int64_t a = 0;
  if (e.sx < Lx && e.sy > Ty) a -= gi(clamp(Yp1 - e.sy, gc(0), gc(G2_GRID))) * G2_AREA_UNIT;
  if (e.ex < Lx && e.ey > Ty) a += gi(clamp(Yp1 - e.ey, gc(0), gc(G2_GRID))) * G2_AREA_UNIT;
  return a;
}
// e's signed part of the pixel's winding integral (2^16 a pixel; model.cpp's analytic branch)
int64_t part(Edge e, gc Xp0, gc Yp0, gc Xp1, gc Yp1) {
  if (e.dir == 0) return 0;
  gc ya = max(e.yt, Yp0), yb = min(e.yt + e.dy, Yp1);
  if (ya >= yb) return 0;
  gc na = gmul(e.xt, e.dy) + gmul(ya - e.yt, e.dx), nb = gmul(e.xt, e.dy) + gmul(yb - e.yt, e.dx);
  gc lo = min(na, nb), hi = max(na, nb);
  int64_t p;
  if (hi <= gmul(Xp0, e.dy)) {
    p = gi(yb - ya) * G2_AREA_UNIT;
  } else if (lo >= gmul(Xp1, e.dy)) {
    p = 0;
  } else {
    // every integer here is below 2^24 in magnitude (the grid's band), so the conversions through int32 are exact
    float sl = div_rn(gf(e.dx), gf(e.dy));
    float xa, xb;
    if (ya - e.yt <= e.yt + e.dy - yb) {
      float x0 = gf(e.xt - Xp0);
      xa = x0 + gf(ya - e.yt) * sl;
      xb = x0 + gf(yb - e.yt) * sl;
    } else {
      float x1 = gf(e.xt + e.dx - Xp0);
      xa = x1 - gf(e.yt + e.dy - ya) * sl;
      xb = x1 - gf(e.yt + e.dy - yb) * sl;
    }
    float h = gf(yb - ya) * kInvGrid;
    // j from the constants, not a literal: with a literal 0, Slang's SPIR-V backend folds (1 - a) - (1 - b) to b - a
    // and 0.5 (u0 + u1) to 0.5 (2 - (a + b)), which are not the model's float operations
    float v = h * area_right(xa * kInvGrid, xb * kInvGrid, cF(C_FZERO));
    p = int64_t(int(floor(v * 65536.0f + 0.5f)));
  }
  return int64_t(e.dir) * p;
}

int4 raw_at(uint slot) {
  uint b = at(R_SEGT, G2_SEG_WORDS, slot, 0u);
  return int4(int(gWork[b]), int(gWork[b + 1u]), int(gWork[b + 2u]), int(gWork[b + 3u]));
}
Edge seg_at(uint slot) { return edge_of(raw_at(slot)); }

// model.cpp's single_arc with a lane per segment (lanes i, i + 8, ... hold segment i; has: i < n): one chain linked
// end to start, joints in the closed pixel, no fold back, open, and weakly monotone in x or in y.
// Each lane finds its successor by broadcasts of the starts; the links of all 8 are gathered by 4 ballots, so the
// counts and the walk run in registers; a link's far segment comes by one shuffle.
bool arc_lanes(int4 r, bool has, uint i, uint n, gc Xp0, gc Yp0, gc Xp1, gc Yp1) {
  if (n < 2u) return true;
  const uint lane = WaveGetLaneIndex();
  uint nx = 15u;
  bool ok = true;
  [ForceUnroll] for (uint b = 0u; b < 8u; ++b) {
    const int2 sb = WaveReadLaneAt(r.xy, b);
    if (has && b < n && b != i && sb.x == r.z && sb.y == r.w) {
      if (nx != 15u) ok = false;  // two successors
      nx = b;
    }
  }
  // every lane's link, from 4 ballots of its bits (lanes 0..7)
  uint nextp = 0u;
  [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
    const uint bq = WaveActiveBallot(((nx >> q) & 1u) != 0u).x;
    [ForceUnroll] for (uint a = 0u; a < 8u; ++a) nextp |= ((bq >> a) & 1u) << (4u * a + q);
  }
  uint inc = 0u;
  [ForceUnroll] for (uint a = 0u; a < 8u; ++a) {
    const uint na = (nextp >> (4u * a)) & 15u;
    if (a < n && na != 15u) {
      if (((inc >> na) & 1u) != 0u) ok = false;  // two predecessors
      inc |= 1u << na;
    }
  }
  bool all_ok = WaveActiveAllTrue(ok || lane >= 8u || !has);
  const uint heads_m = ~inc & ((1u << n) - 1u);
  if (countbits(heads_m) != 1u) all_ok = false;  // none: closed; more: not one chain
  if (all_ok) {  // the chain from its head covers every segment
    const uint head = firstbithigh(heads_m);
    uint cur = head, len = 0u;
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
      if (k < n && cur != 15u) {
        len += 1u;
        cur = (nextp >> (4u * cur)) & 15u;
        if (cur == head) cur = 15u;
      }
    }
    if (len != n) all_ok = false;
  }
  // each link: the joint in the closed pixel, and no fold back
  const int4 rb = WaveShuffle(r, (lane & ~7u) | (nx & 7u));
  bool link_ok = true;
  if (has && nx != 15u) {
    Edge ea = edge_of(r), eb = edge_of(rb);
    if (ea.ex < Xp0 || ea.ex > Xp1 || ea.ey < Yp0 || ea.ey > Yp1) link_ok = false;
    gc ux = ea.ex - ea.sx, uy = ea.ey - ea.sy, vx = eb.ex - eb.sx, vy = eb.ey - eb.sy;
    if (gmul(ux, vy) - gmul(uy, vx) == gc(0) && gmul(ux, vx) + gmul(uy, vy) < gc(0)) link_ok = false;
  }
  if (!WaveActiveAllTrue(link_ok || lane >= 8u)) all_ok = false;
  // weakly monotone in x or in y
  const bool live = lane < 8u && has;
  const bool xp = WaveActiveAllTrue(!live || r.z >= r.x), xn = WaveActiveAllTrue(!live || r.z <= r.x);
  const bool yp = WaveActiveAllTrue(!live || r.w >= r.y), yn = WaveActiveAllTrue(!live || r.w <= r.y);
  if (!(xp || xn || yp || yn)) all_ok = false;
  return all_ok;
}

uint to_half(float f) {
  uint x = asuint(f);
  uint sign = (x >> 16) & 0x8000u, ax = x & 0x7FFFFFFFu;
  if (ax >= 0x7F800000u) return sign | 0x7C00u | (ax > 0x7F800000u ? 0x200u : 0u);
  if (ax >= 0x477FF000u) return sign | 0x7C00u;
  if (ax >= 0x38800000u) {
    uint h = (((ax >> 23) - 112u) << 10) | ((ax >> 13) & 0x3FFu);
    uint rem = ax & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1u) != 0u)) h += 1u;
    return sign | h;
  }
  uint e = ax >> 23;
  if (e < 101u) return sign;
  uint m = (ax & 0x7FFFFFu) | 0x800000u;
  uint s = 126u - e;
  uint h = m >> s;
  uint rem = m & ((1u << s) - 1u), half = 1u << (s - 1u);
  if (rem > half || (rem == half && (h & 1u) != 0u)) h += 1u;
  return sign | h;
}
uint q8(float x) {
  float c = fminp(1.0f, fmaxp(0.0f, x));
  return uint(floor(c * 255.0f + 0.5f));
}


// ---------------------------------------------------------------- the per-entry sweep's pieces
// The pixels of pixel row py of the tile a segment meets (closed boxes): the columns from a float estimate of its x
// extent in the row's band, each confirmed by the exact test (meets). mode 0: mark the pixel's first edged entry (id:
// the entry; a second entry makes the pixel complex); mode 1: list the segment (id: its index in the entry) in buffer
// buf.
void visit_row(Edge e, gc L, gc top, int py, uint mode, uint id, uint buf) {
  const gc Y0 = top + gc(py) * G2_GRID, Y1 = Y0 + G2_GRID;
  gc lo, hi, den;
  if (!x_in_band(e, Y0, Y1, lo, hi, den)) return;
  const float fl = float(lo) / float(den), fh = float(hi) / float(den);
  const int c0 = max(int(floor((fl - float(L)) * kInvGrid)) - 1, 0);
  const int c1 = min(int(floor((fh - float(L)) * kInvGrid)) + 1, 15);
  for (int c = c0; c <= c1; ++c) {
    const gc X0 = L + gc(c) * G2_GRID;
    if (lo > gmul(X0 + G2_GRID, den) || hi < gmul(X0, den)) continue;
    const uint pp = uint(py) * 16u + uint(c);
    if (mode == 0u) {
      uint old;
      InterlockedCompareExchange(sFirst[pp], 0xffffffffu, id, old);
      if (old != 0xffffffffu && old != id) sCx[pp] = 1u;
    } else {
      uint slot;
      InterlockedAdd(sTN[buf][pp], 1u, slot);
#if !G2_LITE
      if (slot < 8u) sTL[pp * 8u + slot] = id;
#endif
    }
  }
}
// every pixel row of the tile the segment's closed y extent reaches
void visit(Edge e, gc L, gc top, uint mode, uint id, uint buf) {
  const int py0 = int(clamp(gpx(e.yt - top) - gc(1), gc(0), gc(15)));
  const int py1 = int(clamp(gpx(e.yt + e.dy - top), gc(0), gc(15)));
  for (int py = py0; py <= py1; ++py) visit_row(e, L, top, py, mode, id, buf);
}

// The first column whose corner (L + G2_GRID c, Y) lies right of e (0 to 16), e crossing the row (in_rows(e, Y))
int first_right(Edge e, gc L, gc Y) {
  const float x = float(e.xt) + float(Y - e.yt) * (float(e.dx) / float(e.dy));
  int c = clamp(int(floor((x - float(L)) * kInvGrid)) + 1, 0, 16);
  for (int i = 0; i < 17 && c > 0 && right_of(e, L + gc(c - 1) * G2_GRID, Y); ++i) c -= 1;
  for (int i = 0; i < 17 && c < 16 && !right_of(e, L + gc(c) * G2_GRID, Y); ++i) c += 1;
  return c;
}

// e's contribution to the winding at sample (sx, sy) of the pixel at (Xp0, Yp0): d right of it in its rows, and the
// pixel form's corner corrections
int at_sample(Edge e, gc Xp0, gc Yp0, int sx, int sy) {
  const gc X = Xp0 + gc(sx), Y = Yp0 + gc(sy);
  int c = (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) ? e.dir : 0;
  if (e.sx < Xp0 && e.sy > Yp0 && e.sy <= Y) c -= 1;
  if (e.ex < Xp0 && e.ey > Yp0 && e.ey <= Y) c += 1;
  return c;
}

// e's value at the pixel corner (Xp0, Yp0): what it adds to the winding there
int at_corner(Edge e, gc Xp0, gc Yp0) {
  return (e.dir != 0 && in_rows(e, Yp0) && right_of(e, Xp0, Yp0)) ? e.dir : 0;
}

// kept coverage: a word of R_KC, and an allocation of `words` in this tile's partition (0: over the budget)
uint kcw(uint i) { return regOff(R_KC) + i; }
uint kbank() { return cU(C_KBANK) & 1u; }       // the bank this frame writes
uint rbank() { return (cU(C_KBANK) >> 1) & 3u; }  // the reference's (3: none)
uint kc_bank0(uint b) { return b * (regCap(R_KC) / 2u); }  // a bank's first word (its header)
uint kci_at(uint b, uint t, uint w) { return at(R_KCI, 5u, b * (regCap(R_KCI) / 2u) + t, w); }
uint kc_alloc(uint t, uint words) {
  const uint part = t % G2_KC_PARTS, size = regCap(R_KC) / 2u / G2_KC_PARTS, first = part == 0u ? G2_KC_HDR : 1u;
  uint o;
  InterlockedAdd(gCtr[K_KC + part], words, o);
  if (o >= size || words > size - first - o) {
    InterlockedAdd(gCtr[K_STAT + S_KCFAIL], 1u);
    return 0u;
  }
  return kc_bank0(kbank()) + part * size + first + o;
}
// a visible draw's display-list index, and a display-list draw's visible ordinal (~0: not drawn)
uint dl_of(uint d) { return gDraws[cU(C_ND) * G2_DRAW_WORDS + d]; }
uint vis_of(uint i) { return gDraws[cU(C_ND) * (G2_DRAW_WORDS + 1u) + i]; }
// a chunk offset or payload index read from a record, checked against the region (records another executor wrote
// are not parsed on the host): its two words lie inside, or the frame fails (E_BOUNDS) and it reads as none
uint kc_chunk(uint ch) {
  if (ch != 0u && ch >= regCap(R_KC) - 1u) {
    error(E_BOUNDS);
    return 0u;
  }
  return ch;
}

// ---------------------------------------------------------------- composite from kept coverage
// The tile's pixels from a record r (its coverage) and this frame's draws: the entry of rank j is sDraw[d0 + j] (the
// composite-only entry: the record's own draws; the fine pass: this frame's at the same rank). The composite is the
// fine pass's, in the same order. Three loaders of the per-entry data, byte for byte the same (the kernel shape is
// per backend): plain (every pixel loads what it needs), lanes (32 entries a batch loaded across a subgroup's lanes,
// taken by broadcast), tg (32 entries a batch staged in threadgroup memory by the group, two barriers a batch).
struct KPix {
  uint4 sc;
  Frags fr;
  float4 tr;
  bool complex;
  uint q, cx32;
  [mutating] void init(uint lid, uint cxw) {
    q = lid & 31u;
    cx32 = cxw;
    complex = ((cx32 >> q) & 1u) != 0u;
    sc = uint4(0u, 0u, 0u, 0u);
    fr.overflows = 0u;
    if (complex) fr.reset();
    tr = float4(1.0f, 1.0f, 1.0f, 1.0f);
  }
  // one entry: its paint (flags, fixed colour, alpha) and, for an edged one, this subgroup's chunk and its two rows
  [mutating] void entry(uint fli, uint4 fx, float alpha, bool edged, uint chi, uint ri0, uint ri1) {
    const bool opaque = (fli & 2u) != 0u;
    uint cov = 65536u, bits = 15u;
    uint2 M = uint2(0xffffffffu, 0xffffffffu);
    bool mask = false;
    if (edged) {
      cov = 0u;
      bits = 0u;
      M = uint2(0u, 0u);
      const uint met = (ri0 >> 16) | (ri1 & 0xFFFF0000u), full = (ri0 & 0xFFFFu) | (ri1 << 16);
      if (((met >> q) & 1u) != 0u) {
        const uint before = met & ((1u << q) - 1u);
        const uint a = kc_chunk(chi + 2u + countbits(before) + countbits(before & cx32));
        if (complex) {
          M = uint2(gWork[kcw(a)], gWork[kcw(a + 1u)]);
          mask = true;
          cov = popc2(M) * 1024u;
          [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            const uint s = cU(C_POS + k);
            bits |= ((((s >> 5) != 0u ? M.y : M.x) >> (s & 31u)) & 1u) << k;
          }
        } else {
          const uint w = gWork[kcw(a)];
          cov = w & 0x1FFFFu;
          bits = w >> 17;
        }
      } else if (((full >> q) & 1u) != 0u) {
        cov = 65536u;
        bits = 15u;
        M = uint2(0xffffffffu, 0xffffffffu);
      }
    }
    if (complex) {
      if (mask) fr.apply_mask(M, fx, opaque);
      else if (cov != 0u) fr.apply_all(fx, opaque);
    } else if (cov != 0u) {
      uint4 cc = scale_fixed(fx, cov);
      sc = (opaque && cov >= 65536u) ? cc : over(sc, cc);
    }
    const float om = 1.0f - alpha;
    if ((bits & 1u) != 0u) tr.x = tr.x * om;
    if ((bits & 2u) != 0u) tr.y = tr.y * om;
    if ((bits & 4u) != 0u) tr.z = tr.z * om;
    if ((bits & 8u) != 0u) tr.w = tr.w * om;
  }
  void write(bool inframe, uint p) {
    uint4 c = complex ? fr.mean() : sc;
    if (!inframe) return;
    const float k = 1.0f - float(c.w) * 5.9604644775390625e-08f;  // 2^-24
    uint o = 0u;
    o |= q8(float(c.x) * 5.9604644775390625e-08f + k * cF(C_BG)) << 0u;
    o |= q8(float(c.y) * 5.9604644775390625e-08f + k * cF(C_BG + 1u)) << 8u;
    o |= q8(float(c.z) * 5.9604644775390625e-08f + k * cF(C_BG + 2u)) << 16u;
    o |= q8(float(c.w) * 5.9604644775390625e-08f + k * cF(C_BG + 3u)) << 24u;
    gOut[p] = o;
    if ((cU(C_FLAGS) & F_BS) != 0u) {
      gBs[2u * p] = to_half(1.0f - tr.x) | (to_half(1.0f - tr.y) << 16);
      gBs[2u * p + 1u] = to_half(1.0f - tr.z) | (to_half(1.0f - tr.w) << 16);
    }
  }
};

void compose_pixels(uint r, uint d0, uint lid, bool inframe, uint p) {  // plain
  const uint hdr = gWork[kcw(r)], n = min(hdr & 0xFFFFu, uint(FINE_ENT));
  const bool cxf = (hdr & 0x10000u) != 0u;
  const uint e0 = r + 1u + (cxf ? 8u : 0u), tab0 = e0 + (hdr & 0xFFFFu), sg = lid >> 5;
  KPix k;
  k.init(lid, cxf ? gWork[kcw(r + 1u + sg)] : 0u);
  uint er = 0u;
  for (uint j = 0u; j < n; ++j) {
    const uint db = sDraw[d0 + j] * G2_DRAW_WORDS;
    const bool ed = (gWork[kcw(e0 + j)] & 0x80000000u) != 0u;
    uint ch = 0u, r0 = 0u, r1 = 0u;
    if (ed) {
      ch = kc_chunk(gWork[kcw(tab0 + 8u * er + sg)]);
      er += 1u;
      if (ch != 0u) {
        r0 = gWork[kcw(ch)];
        r1 = gWork[kcw(ch + 1u)];
      }
    }
    k.entry(gDraws[db + 11u], uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]),
            asfloat(gDraws[db + 10u]), ed, ch, r0, r1);
  }
  k.write(inframe, p);
}

void compose_pixels_lanes(uint r, uint d0, uint lid, bool inframe, uint p) {
  const uint hdr = gWork[kcw(r)], n = min(hdr & 0xFFFFu, uint(FINE_ENT));
  const bool cxf = (hdr & 0x10000u) != 0u;
  const uint e0 = r + 1u + (cxf ? 8u : 0u), tab0 = e0 + (hdr & 0xFFFFu), q = lid & 31u, sg = lid >> 5;
  KPix k;
  k.init(lid, cxf ? gWork[kcw(r + 1u + sg)] : 0u);
  uint erb = 0u;
  for (uint j0 = 0u; j0 < n; j0 += 32u) {
    const uint jl = j0 + q;
    uint ew = 0u, fl = 0u, ch = 0u, r0 = 0u, r1 = 0u, al = 0u;
    uint4 fxl = uint4(0u, 0u, 0u, 0u);
    if (jl < n) {
      ew = gWork[kcw(e0 + jl)];
      const uint db = sDraw[d0 + jl] * G2_DRAW_WORDS;
      al = gDraws[db + 10u];
      fl = gDraws[db + 11u];
      fxl = uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]);
    }
    const bool ed = jl < n && (ew & 0x80000000u) != 0u;
    const uint eb = WaveActiveBallot(ed).x;
    if (ed) {
      ch = kc_chunk(gWork[kcw(tab0 + 8u * (erb + countbits(eb & ((1u << q) - 1u))) + sg)]);
      if (ch != 0u) {
        r0 = gWork[kcw(ch)];
        r1 = gWork[kcw(ch + 1u)];
      }
    }
    erb += countbits(eb);
    const uint m = min(32u, n - j0);
    for (uint i = 0u; i < m; ++i)
      k.entry(WaveReadLaneAt(fl, i), uint4(WaveReadLaneAt(fxl.x, i), WaveReadLaneAt(fxl.y, i), WaveReadLaneAt(fxl.z, i),
              WaveReadLaneAt(fxl.w, i)), asfloat(WaveReadLaneAt(al, i)), ((eb >> i) & 1u) != 0u,
              WaveReadLaneAt(ch, i), WaveReadLaneAt(r0, i), WaveReadLaneAt(r1, i));
  }
  k.write(inframe, p);
}

groupshared uint tEw[32], tFl[32], tAl[32], tRk[32], tFx[128], tCh[256], tR[512];
groupshared uint tTot;
void compose_pixels_tg(uint r, uint d0, uint lid, bool inframe, uint p) {
  const uint hdr = gWork[kcw(r)], n = min(hdr & 0xFFFFu, uint(FINE_ENT));
  const bool cxf = (hdr & 0x10000u) != 0u;
  const uint e0 = r + 1u + (cxf ? 8u : 0u), tab0 = e0 + (hdr & 0xFFFFu), sg = lid >> 5;
  KPix k;
  k.init(lid, cxf ? gWork[kcw(r + 1u + sg)] : 0u);
  uint erb = 0u;
  for (uint j0 = 0u; j0 < n; j0 += 32u) {
    GroupMemoryBarrierWithGroupSync();  // the previous batch's reads are done
    if (lid < 32u) {  // the batch's entries: word, paint, edged rank (one subgroup)
      const uint jl = j0 + lid;
      uint ew = 0u;
      if (jl < n) {
        ew = gWork[kcw(e0 + jl)];
        const uint db = sDraw[d0 + jl] * G2_DRAW_WORDS;
        tAl[lid] = gDraws[db + 10u];
        tFl[lid] = gDraws[db + 11u];
        [ForceUnroll] for (uint c = 0u; c < 4u; ++c) tFx[4u * lid + c] = gDraws[db + 12u + c];
      }
      const bool ed = jl < n && (ew & 0x80000000u) != 0u;
      const uint eb = WaveActiveBallot(ed).x;
      tEw[lid] = ew;
      tRk[lid] = countbits(eb & ((1u << lid) - 1u));
      if (lid == 0u) tTot = countbits(eb);
    }
    GroupMemoryBarrierWithGroupSync();
    {  // one thread per (entry, subgroup's chunk): the chunk offset and its two rows
      const uint i = lid >> 3, c = lid & 7u;
      uint ch = 0u, a0 = 0u, a1 = 0u;
      if (j0 + i < n && (tEw[i] & 0x80000000u) != 0u) {
        ch = kc_chunk(gWork[kcw(tab0 + 8u * (erb + tRk[i]) + c)]);
        if (ch != 0u) {
          a0 = gWork[kcw(ch)];
          a1 = gWork[kcw(ch + 1u)];
        }
      }
      tCh[lid] = ch;
      tR[2u * lid] = a0;
      tR[2u * lid + 1u] = a1;
    }
    GroupMemoryBarrierWithGroupSync();
    erb += tTot;
    const uint m = min(32u, n - j0);
    for (uint i = 0u; i < m; ++i) {
      const uint x = 8u * i + sg;
      k.entry(tFl[i], uint4(tFx[4u * i], tFx[4u * i + 1u], tFx[4u * i + 2u], tFx[4u * i + 3u]), asfloat(tAl[i]),
              (tEw[i] & 0x80000000u) != 0u, tCh[x], tR[2u * x], tR[2u * x + 1u]);
    }
  }
  k.write(inframe, p);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void g2_fine(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  PROF(const uint pc0 = pclk(); uint pAcc[8] = {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};)
  if (overflowed()) return;  // the frame runs again
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const bool listed = (cU(C_FLAGS) & F_TLIST) != 0u && TX * cU(C_TY) <= regCap(R_TLIST);
  const uint t = listed ? gWork[at(R_TLIST, 1u, gid.x, 0u)] : gid.x, tx = t % TX, ty = t / TX;
  if (t >= TX * cU(C_TY)) {
    if (lid == 0u) error(E_BOUNDS);
    return;
  }
  const uint base = gWork[at(R_TOFF, 1u, t, 0u)];
  const uint n = gWork[at(R_TOFF, 1u, t + 1u, 0u)] - base;
  const uint px = tx * 16u + (lid & 15u), py = ty * 16u + (lid >> 4);
  const bool inframe = px < W && py < H;
  const uint p = py * W + px;
  if (lid == 0u) {
    gWork[at(R_TCNT, 1u, t, 0u)] = 0u;
    sCut = 0u;
    sKeep = 0u;
  }
  if (lid == 0u && (cU(C_FLAGS) & F_KEEP) != 0u) {
    gWork[kci_at(kbank(), t, 0u)] = n == 0u ? 0u : 0xFFFFFFFFu;  // no entries; or no record until the end
    if (t == 0u) {  // the bank's header: the geometry of the frame whose index it holds
      const uint h0 = kc_bank0(kbank());
      [ForceUnroll] for (uint k = 0u; k < 4u; ++k) gWork[kcw(h0 + k)] = cU(C_GKEY + k);
      gWork[kcw(h0 + 4u)] = cU(C_NDL);
      gWork[kcw(h0 + 5u)] = G2_KC_MAGIC;
    }
  }
  if (n == 0u) {  // nothing reaches the tile: the background, written at once (its key recorded, with reuse)
    if (lid == 0u && (cU(C_FLAGS) & F_KEYS) != 0u) {
      uint kb = at(R_KEYS, 4u, t, 0u);
      gWork[kb] = cU(C_HDR);
      gWork[kb + 1u] = cU(C_HDR + 1u);
      gWork[kb + 2u] = cU(C_HDR + 2u);
      gWork[kb + 3u] = cU(C_HDR + 3u) | 1u;
    }
    if (inframe) {
      gOut[p] = cU(C_BGPIX);
      if ((cU(C_FLAGS) & F_BS) != 0u) {
        gBs[2u * p] = 0u;
        gBs[2u * p + 1u] = 0u;
      }
    }
    return;
  }
  if (lid < 4u) sHash[lid] = 0u;
  if (lid < 4u) sCHash[lid] = 0u;
  if (lid < 64u) {
    sSX[lid] = cI(C_SXQ + lid);
    sSY[lid] = cI(C_SYQ + lid);
  }
  sFirst[lid] = 0xffffffffu;
  if (lid == 0u) sQN = 0u;
  sCx[lid] = 0u;
  sDelta[0][lid] = 0;
  sDelta[1][lid] = 0;
  sTN[0][lid] = 0u;
  sTN[1][lid] = 0u;
  if (lid < 2u) sKacc[lid] = 0;
  if (n > uint(FINE_ENT)) {  // beyond the stage's capacity: keep the path tiles clean, report, write nothing
    for (uint i = lid; i < n && i < regCap(R_ENT); i += 256u) {
      uint pt = gWork[at(R_ENT, G2_ENT_WORDS, base + i, 1u)];
      gWork[at(R_PT, G2_PT_WORDS, pt, 0u)] = 0u;
      gWork[at(R_PT, G2_PT_WORDS, pt, 1u)] = 0u;
    }
    if (lid == 0u) {
      error(E_ENTRIES);
      gWork[at(R_KEYS, 4u, t, 3u)] = 0u;  // its pixels are not this frame's
    }
    return;
  }
  // every count and index another pass wrote is checked against its region before a loop or a read uses it (a
  // dropped barrier must not reach an unbounded loop or a read outside the buffer); a failure fails the frame
  if (base > regCap(R_ENT) || n > regCap(R_ENT) - base) {
    if (lid == 0u) {
      error(E_BOUNDS);
      gWork[at(R_KEYS, 4u, t, 3u)] = 0u;
    }
    return;
  }
  for (uint i = lid; i < n; i += 256u) {
    uint eb = at(R_ENT, G2_ENT_WORDS, base + i, 0u);
    uint k = gWork[eb], pt = gWork[eb + 1u];
    if (k >= cU(C_ND) || pt >= regCap(R_PT)) {
      error(E_BOUNDS);
      k = i;
      pt = 0u;
    }
    sKey[i] = k;
    sPt[i] = pt;
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint i = lid; i < n; i += 256u) {  // rank sort: draws are distinct within a tile
    uint k = sKey[i], rank = 0u;
    for (uint j = 0u; j < n; ++j) rank += sKey[j] < k ? 1u : 0u;
    sOrd[rank] = i;
  }
  GroupMemoryBarrierWithGroupSync();
  for (uint s = lid; s < n; s += 256u) {
    uint i = sOrd[s], d = sKey[i], pw = at(R_PT, G2_PT_WORDS, sPt[i], 0u);
    uint cnt = gWork[pw], sb = gWork[pw + 3u];
    if (cnt > regCap(R_SEGT) || sb > regCap(R_SEGT) - cnt) {
      error(E_BOUNDS);
      cnt = 0u;
      sb = 0u;
    }
    sDraw[s] = d;
    sCnt[s] = cnt;
    sK[s] = int(gWork[pw + 2u]);
    sBase[s] = sb;
    if (cnt > 0u) {  // clean for the next frame (P2 counts and P5 fills from zero)
      gWork[pw] = 0u;
      gWork[pw + 1u] = 0u;
    } else if ((gDraws[d * G2_DRAW_WORDS + 11u] & 2u) != 0u) {
      InterlockedMax(sCut, s);
    }
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u) {  // the segments of the entries from the cut, prefix-summed (the key's and the complexity pass's walk)
    uint acc = 0u, edged = 0u;
    for (uint s = 0u; s < n; ++s) {
      sSegPre[s] = acc;
      if (s >= sCut) {
        acc += sCnt[s];
        edged += sCnt[s] > 0u ? 1u : 0u;
      }
    }
    sSegPre[n] = acc;
    sEdged = edged;
    sKH = 0u;
    sKFail = 0u;
    sRef = 0u;
  }
  GroupMemoryBarrierWithGroupSync();
  // the tile key (with reuse): what the tile's pixels are a function of. The header; per entry from the cut, its
  // rank in the tile, paint, rule and opacity flags, backdrop and class; per segment of those entries, its entry's
  // rank and its snapped ends. Order-free sums of 4 x 32-bit mixes; draws below the cut, draw indices and transforms
  // stay out, so a draw that moves without changing what reaches the tile keeps the tile.
  if ((cU(C_FLAGS) & (F_KEYS | F_KEEP)) != 0u) {
    uint4 hsum = uint4(0u, 0u, 0u, 0u), csum = uint4(0u, 0u, 0u, 0u);  // the tile key; the coverage key (no paint)
    const uint cut0 = sCut;
    for (uint s = cut0 + lid; s < n; s += 256u) {
      const uint db = sDraw[s] * G2_DRAW_WORDS;
      const uint w[7] = {gDraws[db + 10u], gDraws[db + 11u], gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u],
                         gDraws[db + 15u], uint(sK[s])};
      [ForceUnroll] for (uint l = 0u; l < 4u; ++l) {
        uint h = hash_lane(l, s - cut0);
        [ForceUnroll] for (uint k = 0u; k < 7u; ++k) h = hash_step(h, w[k]);
        hsum[l] += hash_final(hash_step(h, sCnt[s] > 0u ? 1u : 0u));
        const uint hc = hash_step(hash_step(hash_lane(l, s - cut0), w[1] & 1u), w[6]);
        csum[l] += hash_final(hash_step(hc, sCnt[s] > 0u ? 1u : 0u));
      }
    }
    const uint total = sSegPre[n];
    for (uint i = lid; i < total; i += 256u) {
      uint lo = cut0, hi = n - 1u;  // the last s with sSegPre[s] <= i
      for (uint it = 0u; it < 12u && lo < hi; ++it) {
        uint mid = (lo + hi + 1u) >> 1;
        if (sSegPre[mid] <= i) lo = mid;
        else hi = mid - 1u;
      }
      const int4 r = raw_at(sBase[lo] + (i - sSegPre[lo]));
      [ForceUnroll] for (uint l = 0u; l < 4u; ++l) {
        uint h = hash_lane(l, (lo - cut0) | 0x80000000u);
        h = hash_step(hash_step(hash_step(hash_step(h, uint(r.x)), uint(r.y)), uint(r.z)), uint(r.w));
        hsum[l] += hash_final(h);
        csum[l] += hash_final(h);
      }
    }
    hsum = uint4(WaveActiveSum(hsum.x), WaveActiveSum(hsum.y), WaveActiveSum(hsum.z), WaveActiveSum(hsum.w));
    csum = uint4(WaveActiveSum(csum.x), WaveActiveSum(csum.y), WaveActiveSum(csum.z), WaveActiveSum(csum.w));
    if (WaveIsFirstLane()) {
      InterlockedAdd(sHash[0], hsum.x);
      InterlockedAdd(sHash[1], hsum.y);
      InterlockedAdd(sHash[2], hsum.z);
      InterlockedAdd(sHash[3], hsum.w);
      InterlockedAdd(sCHash[0], csum.x);
      InterlockedAdd(sCHash[1], csum.y);
      InterlockedAdd(sCHash[2], csum.z);
      InterlockedAdd(sCHash[3], csum.w);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lid == 0u && (cU(C_FLAGS) & F_KEEP) != 0u) {  // the coverage key, beside the record's offset (set at the end)
      const uint4 ck = uint4(sCHash[0] + cU(C_CHDR), sCHash[1] + cU(C_CHDR + 1u), sCHash[2] + cU(C_CHDR + 2u),
                             sCHash[3] + cU(C_CHDR + 3u));
      const uint kb = kci_at(kbank(), t, 0u);
      gWork[kb + 1u] = ck.x;
      gWork[kb + 2u] = ck.y;
      gWork[kb + 3u] = ck.z;
      gWork[kb + 4u] = ck.w;
      if (rbank() < 2u) {  // the reference's record for this tile, when its coverage key is this tile's
        const uint rb = kci_at(rbank(), t, 0u), ro = gWork[rb];
        const uint4 rk = uint4(gWork[rb + 1u], gWork[rb + 2u], gWork[rb + 3u], gWork[rb + 4u]);
        if (ro != 0u && ro != 0xFFFFFFFFu && ro < regCap(R_KC) && all(rk == ck)) {
          sRef = ro;
          InterlockedAdd(gCtr[K_STAT + S_KREF], 1u);
        }
      }
      // this tile's own record (not when the reference's serves, unless the oracle wants it to compare)
      if (sRef == 0u || (cU(C_KBANK) & 8u) != 0u)
        sKH = kc_alloc(t, 1u + (sEdged >= 2u ? 8u : 0u) + (n - sCut) + 8u * sEdged);
      if (sRef != 0u) gWork[kb] = sRef;  // points at the reference's record
    }
    if (lid == 0u && (cU(C_FLAGS) & F_KEYS) != 0u) {  // equal to the key of the pixels OUT holds for this tile: they are this frame's too
      uint4 key = uint4(sHash[0] + cU(C_HDR), sHash[1] + cU(C_HDR + 1u), sHash[2] + cU(C_HDR + 2u),
                        (sHash[3] + cU(C_HDR + 3u)) | 1u);
      uint kb = at(R_KEYS, 4u, t, 0u);
      uint4 old = uint4(gWork[kb], gWork[kb + 1u], gWork[kb + 2u], gWork[kb + 3u]);
      if (cU(C_REUSE) != 0u && all(old == key)) {
        sKeep = 1u;
        InterlockedAdd(gCtr[K_STAT + S_KEPT], 1u);
      } else {
        gWork[kb] = key.x;
        gWork[kb + 1u] = key.y;
        gWork[kb + 2u] = key.z;
        gWork[kb + 3u] = key.w;
      }
    }
    GroupMemoryBarrierWithGroupSync();
  }
  if (sKeep != 0u) return;
  if (sRef != 0u && (cU(C_KBANK) & 8u) == 0u) {  // kept from the reference: its coverage, this frame's draws by rank
    compose_pixels(sRef, sCut, lid, inframe, p);
    return;
  }
  PROF(uint pc1 = pclk(); pAcc[0] = pc1 - pc0;)
  const uint cut = sCut;
  const gc L = gc(tx) * gc(kTileGrid), top = gc(ty) * gc(kTileGrid);
  if (lid == 0u) {
    InterlockedAdd(gCtr[K_STAT + S_CULLED], cut);
    InterlockedMax(gCtr[K_STAT + S_MAXENT], n - cut);
  }

  const uint knob = cU(C_KNOB);  // timing probes: 1 no complexity, 2 no phase A, 4 no pixel forms, 8 no entries,
                                 // 0x1000 masks without sample tests (all ones), 0x2000 masks from 16 of the 64 samples
  if (WaveGetLaneIndex() != (lid & 31u)) error(E_LANES);
  // complexity: two different edged entries meeting a pixel make it complex
  if (sEdged >= 2u && (knob & 1u) == 0u) {
    const uint total = sSegPre[n];
    for (uint i = lid; i < total; i += 256u) {
      uint lo = cut, hi = n - 1u;  // the last s with sSegPre[s] <= i
      for (uint it = 0u; it < 12u && lo < hi; ++it) {
        uint mid = (lo + hi + 1u) >> 1;
        if (sSegPre[mid] <= i) lo = mid;
        else hi = mid - 1u;
      }
      const uint s = lo;
      visit(seg_at(sBase[s] + (i - sSegPre[s])), L, top, 0u, s, 0u);
    }
    GroupMemoryBarrierWithGroupSync();
  }
  PROF(const uint pc2 = pclk(); pAcc[1] = pc2 - pc1;)

  const bool complex = sCx[lid] != 0u;
  const gc Xp0 = gc(px) * G2_GRID, Yp0 = gc(py) * G2_GRID, Xp1 = Xp0 + G2_GRID, Yp1 = Yp0 + G2_GRID;
  uint4 sc = uint4(0u, 0u, 0u, 0u);
  Frags fr;
  fr.overflows = 0u;
  if (complex) fr.reset();
  float4 tr = float4(1.0f, 1.0f, 1.0f, 1.0f);
  uint buf = 0u;
  // kept coverage: this tile's record (uniform), its chunk table, and the edged entries done so far
  const uint kh = sKH, ktab = kh + 1u + (sEdged >= 2u ? 8u : 0u) + (n - cut);
  uint ker = 0u;
  for (uint s = cut; s < n && (knob & 8u) == 0u; ++s) {
    const uint d = sDraw[s], db = d * G2_DRAW_WORDS;
    const uint flags = gDraws[db + 11u], rule = flags & 1u;
    const bool opaque = (flags & 2u) != 0u;
    const uint4 fx = uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]);
    const float alpha = asfloat(gDraws[db + 10u]);
    const uint cnt = sCnt[s];
    PROF(const uint pe0 = pclk(); uint pe1 = pe0; uint pe2 = pe0;)
    uint kind = 1u;
    int64_t dbgA = 0;
    uint cov = 65536u, bits = 15u;
    uint2 M = uint2(0xffffffffu, 0xffffffffu);
    bool mask = false;
    if (cnt > 0u) {
      // phase A: a thread per (segment, pixel row r): K (r = 0), the crossing of the corner line at r, the corner
      // corrections of r, and the pixels of row r it meets
      for (uint i = lid; i < cnt * 16u && (knob & 2u) == 0u; i += 256u) {
        const uint j = i >> 4;
        const int r = int(i & 15u);
        Edge e = seg_at(sBase[s] + j);
        const gc Y = top + gc(r) * G2_GRID;
        if (r == 0 && e.dir != 0 && in_rows(e, top) && right_of(e, L, top)) InterlockedAdd(sKacc[buf], -e.dir);
        int corr0 = 0;
        if (e.sx < L && e.sy > top && e.sy <= Y) corr0 -= 1;
        if (e.ex < L && e.ey > top && e.ey <= Y) corr0 += 1;
        if (corr0 != 0) InterlockedAdd(sDelta[buf][uint(r) * 16u], corr0);
        if (Y > e.yt + e.dy || Y + G2_GRID < e.yt) continue;  // the segment does not reach the row's closed band
        if (e.dir != 0 && in_rows(e, Y)) {
          const int c = first_right(e, L, Y);
          if (c < 16) InterlockedAdd(sDelta[buf][uint(r) * 16u + uint(c)], e.dir);
        }
        visit_row(e, L, top, r, 1u, j, buf);
      }
      GroupMemoryBarrierWithGroupSync();
      PROF(pe1 = pclk();)
      // phase B: a thread per pixel (B1), the queued pixels' samples (B2)
      bool need = false;
      {
        // the corner winding: K plus the inclusive prefix of the row's deltas (a subgroup holds two rows of 16)
        const int dv = sDelta[buf][lid];
        const int inc = WavePrefixSum(dv) + dv;
        const int below = WaveReadLaneAt(inc, 15u);
        const int64_t Wc = int64_t(sK[s] + sKacc[buf]) + int64_t((lid & 16u) != 0u ? inc - below : inc);
        const uint nt = (knob & 4u) != 0u ? 0u : sTN[buf][lid];
        PROF(const uint pk0 = pclk();)
        if (nt == 0u) {
          kind = 2u;
          const bool c = cover(Wc, rule);
          cov = c ? 65536u : 0u;
          bits = c ? 15u : 0u;
          M = c ? uint2(0xffffffffu, 0xffffffffu) : uint2(0u, 0u);
        } else {  // to B2: the arc test and analytic area (a simple pixel, at most 8 segments), else the 64 samples
          need = true;
        }
        if (need) {  // into the queue, with its corner winding
          uint q;
          InterlockedAdd(sQN, 1u, q);
          QI[q] = lid;
          QW[2u * lid] = uint(Wc);
          QW[2u * lid + 1u] = uint(Wc >> 32);
        }
#if G2_PROFILE
        {  // per pixel form: uniform, analytic, mask (simple), mask (complex, listed), more than 8
          const uint pk = (pclk() - pk0) >> 6;
          const uint ki = nt == 0u ? 0u : (kind == 3u ? 1u : (nt > 8u ? 4u : (complex ? 3u : 2u)));
          [ForceUnroll] for (uint q = 0u; q < 5u; ++q) {
            pwave(24u + 2u * q, ki == q ? pk : 0u);
            pwave(25u + 2u * q, ki == q ? 1u : 0u);
          }
        }
#endif
      }
      GroupMemoryBarrierWithGroupSync();
      // phase B2: a subgroup per queued pixel, a lane per two samples; the winding at each sample from the pixel's
      // corner winding and the segments meeting it (listed, or every segment of the entry when more than 8 do)
      PROF(const uint pq0 = pclk();)
      const uint nq = sQN;
      if (nq > 0u) {
        const uint lane = WaveGetLaneIndex(), wv = lid >> 5;
        const int sx0 = sSX[lane], sy0 = sSY[lane], sx1 = sSX[lane + 32u], sy1 = sSY[lane + 32u];
        for (uint q = wv; q < nq && q < 256u; q += 8u) {
          const uint pp = QI[q];
          const gc X0 = L + gc(pp & 15u) * G2_GRID, Y0 = top + gc(pp >> 4) * G2_GRID;
          const uint ntq = sTN[buf][pp];
          const bool listed = ntq <= 8u;
          const uint m = listed ? ntq : cnt;
          int64_t Kq = int64_t(QW[2u * pp]) | (int64_t(QW[2u * pp + 1u]) << 32);
          if (listed && sCx[pp] == 0u) {
            // a simple pixel: the arc test and the analytic area with a lane per segment (lanes i, i + 8, i + 16,
            // i + 24 hold segment i; for the 3D positions, lane 8 j + i is position j's term of segment i)
            const uint i = lane & 7u, j = lane >> 3;
            const bool has = i < ntq;
#if G2_LITE
            int4 r = int4(0, 0, 0, 0);
            {  // the segments meeting the pixel, in entry order: hit k to lanes k, k + 8, ...
              uint rank = 0u;
              for (uint j0 = 0u; j0 < cnt; j0 += 32u) {
                const uint jl = j0 + lane;
                const int4 rl = jl < cnt ? raw_at(sBase[s] + jl) : int4(0, 0, 0, 0);
                uint hit = WaveActiveBallot(jl < cnt && meets(edge_of(rl), X0, X0 + G2_GRID, Y0, Y0 + G2_GRID)).x;
                for (uint b = 0u; b < 32u && hit != 0u; ++b) {
                  const uint l = firstbitlow(hit);
                  hit &= hit - 1u;
                  const int4 g = WaveReadLaneAt(rl, l);
                  if (i == rank) r = g;
                  rank += 1u;
                }
              }
            }
#else
            const int4 r = has ? raw_at(sBase[s] + sTL[pp * 8u + i]) : int4(0, 0, 0, 0);
#endif
            const Edge e = edge_of(r);
            const int64_t Kp = Kq - int64_t(WaveActiveSum(lane < 8u && has ? at_corner(e, X0, Y0) : 0));
            if (arc_lanes(r, has, i, ntq, X0, Y0, X0 + G2_GRID, Y0 + G2_GRID)) {
              const gc X1 = X0 + G2_GRID, Y1 = Y0 + G2_GRID;
              const int a = lane < 8u && has ? int(corr_area(e, X0, Y0, Y1) + part(e, X0, Y0, X1, Y1)) : 0;
              const int64_t A = Kp * 65536 + int64_t(WaveActiveSum(a));
              const uint k = cU(C_POS + j);
              const int t = has ? at_sample(e, X0, Y0, sSX[k], sSY[k]) : 0;
              uint bq = 0u;
              [ForceUnroll] for (uint jj = 0u; jj < 4u; ++jj)
                if (cover(Kp + int64_t(WaveActiveSum(j == jj ? t : 0)), rule)) bq |= 1u << jj;
              if (lane == 0u) {
                QW[2u * pp] = cov_of(A, rule);
                QW[2u * pp + 1u] = 0x100u | bq | (uint(A) & 0xFFFF0000u);
              }
              continue;
            }
          }
          int w0 = 0, w1 = 0;
          // probes (bytes unchecked): k16 tests sample 4 lane on lanes 0-15 and no second sample, each bit then
          // standing for its 4; knob 0x1000 tests nothing
          const bool k16 = (knob & 0x2000u) != 0u;
          const int sxa = k16 ? sSX[(lane & 15u) * 4u] : sx0, sya = k16 ? sSY[(lane & 15u) * 4u] : sy0;
          if ((knob & 0x1000u) != 0u) {
          } else if (listed && !G2_LITE) {
            for (uint i = 0u; i < m; ++i) {
#if !G2_LITE
              Edge e = seg_at(sBase[s] + sTL[pp * 8u + i]);
#else
              Edge e = seg_at(sBase[s]);
#endif
              Kq -= at_corner(e, X0, Y0);
              w0 += at_sample(e, X0, Y0, sxa, sya);
              if (!k16) w1 += at_sample(e, X0, Y0, sx1, sy1);
            }
          } else {  // more than 8 (or no lists): 32 segments a step, one a lane, tested; those meeting the pixel in turn
            for (uint j0 = 0u; j0 < cnt; j0 += 32u) {
              const uint jl = j0 + lane;
              const int4 rl = jl < cnt ? raw_at(sBase[s] + jl) : int4(0, 0, 0, 0);
              uint hit = WaveActiveBallot(jl < cnt && meets(edge_of(rl), X0, X0 + G2_GRID, Y0, Y0 + G2_GRID)).x;
              for (uint b = 0u; b < 32u && hit != 0u; ++b) {
                const uint l = firstbitlow(hit);
                hit &= hit - 1u;
                const Edge e = edge_of(WaveReadLaneAt(rl, l));
                Kq -= at_corner(e, X0, Y0);
                w0 += at_sample(e, X0, Y0, sxa, sya);
                if (!k16) w1 += at_sample(e, X0, Y0, sx1, sy1);
              }
            }
          }
          uint b0, b1;
          if ((knob & 0x1000u) != 0u) {
            b0 = 0xffffffffu;
            b1 = 0xffffffffu;
          } else if (k16) {
            const uint bq = WaveActiveBallot(lane < 16u && cover(Kq + w0, rule)).x;
            b0 = spread4(bq & 0xFFu);
            b1 = spread4(bq >> 8);
          } else {
            b0 = WaveActiveBallot(cover(Kq + w0, rule)).x;
            b1 = WaveActiveBallot(cover(Kq + w1, rule)).x;
          }
          if (lane == 0u) {
            QM[2u * pp] = b0;
            QM[2u * pp + 1u] = b1;
            QW[2u * pp + 1u] = 0u;
          }
        }
        GroupMemoryBarrierWithGroupSync();
      }
      PROF(pAcc[5] += pclk() - pq0;)
      if (need) {
        const uint fl = QW[2u * lid + 1u];
        if ((fl & 0x100u) != 0u) {  // analytic
          kind = 3u;
          mask = false;
          cov = QW[2u * lid];
          bits = fl & 15u;
          dbgA = int64_t(fl & 0xFFFF0000u);
        } else {
          kind = 4u;
          mask = true;
          M = uint2(QM[2u * lid], QM[2u * lid + 1u]);
        }
      }
      if (mask) {
        cov = popc2(M) * 1024u;
        bits = 0u;
        [ForceUnroll] for (uint j = 0u; j < 4u; ++j) {
          const uint k = cU(C_POS + j);
          bits |= ((((k >> 5) != 0u ? M.y : M.x) >> (k & 31u)) & 1u) << j;
        }
      }
      if (kh != 0u) {  // kept coverage: this subgroup's two rows of the entry as a chunk, and its offset in the table
        const bool met = inframe && need, full = inframe && !need && cov != 0u, cxp = inframe && complex;
        const uint words = met ? (cxp ? 2u : 1u) : 0u;
        const uint bf = WaveActiveBallot(full).x, bm = WaveActiveBallot(met).x;
        const uint tot = WaveActiveSum(words), pre = WavePrefixSum(words);
        uint cb = 0u;
        if ((bf | bm) != 0u) {
          if (WaveIsFirstLane()) cb = kc_alloc(t, 2u + tot);
          cb = WaveReadLaneFirst(cb);
          if (cb != 0u) {
            const uint lane = lid & 31u;
            if (lane == 0u) gWork[kcw(cb)] = (bf & 0xFFFFu) | (bm << 16);
            if (lane == 1u) gWork[kcw(cb + 1u)] = (bf >> 16) | (bm & 0xFFFF0000u);
            if (met) {
              const uint a = cb + 2u + pre;
              if (cxp) {
                gWork[kcw(a)] = M.x;
                gWork[kcw(a + 1u)] = M.y;
              } else {
                gWork[kcw(a)] = cov | (bits << 17);
              }
            }
          } else if (WaveIsFirstLane()) {
            sKFail = 1u;
          }
        }
        if (WaveIsFirstLane()) gWork[kcw(ktab + 8u * ker + (lid >> 5))] = cb;
        ker += 1u;
      }
      if (lid == 0u) sQN = 0u;
      // clear the other buffer (last read in the previous entry's phase B, before the barrier above)
      sDelta[buf ^ 1u][lid] = 0;
      sTN[buf ^ 1u][lid] = 0u;
      if (lid == 0u) sKacc[buf ^ 1u] = 0;
      GroupMemoryBarrierWithGroupSync();
      buf ^= 1u;
      PROF(pe2 = pclk(); pAcc[2] += pe1 - pe0; pAcc[3] += pe2 - pe1; pAcc[6] += 1u;)
    }
    if (cU(C_DEBUG) == p + 1u && inframe && s < 12u) {
      gCtr[K_DBG + 4u * s] = d;
      gCtr[K_DBG + 4u * s + 1u] = kind | (complex ? 8u : 0u) | (bits << 4);
      gCtr[K_DBG + 4u * s + 2u] = cov;
      gCtr[K_DBG + 4u * s + 3u] = uint(dbgA);
    }
    PROF(const uint pf0 = pclk();)
    if (complex) {
      if (mask) fr.apply_mask(M, fx, opaque);
      else if (cov != 0u) fr.apply_all(fx, opaque);
    } else if (cov != 0u) {
      uint4 cc = scale_fixed(fx, cov);
      sc = (opaque && cov >= 65536u) ? cc : over(sc, cc);
    }
#if G2_PROFILE
    {
      const uint pf = (pclk() - pf0) >> 6;
      pwave(34u, complex ? pf : 0u);
      pwave(35u, complex ? 1u : 0u);
      if (cnt == 0u) {
        pAcc[4] += pclk() - pe0;
        pAcc[7] += 1u;
      }
    }
#endif
    const float om = 1.0f - alpha;
    if ((bits & 1u) != 0u) tr.x = tr.x * om;
    if ((bits & 2u) != 0u) tr.y = tr.y * om;
    if ((bits & 4u) != 0u) tr.z = tr.z * om;
    if ((bits & 8u) != 0u) tr.w = tr.w * om;
  }
  if (kh != 0u) {  // kept coverage: the record's header, complex pixels and entry words; the index (0 on a failure)
    const uint ne = n - cut;
    if (lid == 0u) gWork[kcw(kh)] = ne | (sEdged >= 2u ? 0x10000u : 0u);
    if (sEdged >= 2u) {
      const uint bc = WaveActiveBallot(inframe && complex).x;
      if (WaveIsFirstLane()) gWork[kcw(kh + 1u + (lid >> 5))] = bc;
    }
    const uint eb = kh + 1u + (sEdged >= 2u ? 8u : 0u);
    for (uint j = lid; j < ne; j += 256u) {
      const uint d = sDraw[cut + j];
      const bool ed = sCnt[cut + j] > 0u, os = !ed && (gDraws[d * G2_DRAW_WORDS + 11u] & 2u) != 0u;
      gWork[kcw(eb + j)] = dl_of(d) | (ed ? 0x80000000u : 0u) | (os ? 0x40000000u : 0u);
    }
    if (lid == 0u && sRef == 0u) gWork[kci_at(kbank(), t, 0u)] = sKFail != 0u ? 0xFFFFFFFFu : kh;
    if (sRef != 0u) {  // the oracle: this tile's own record against the reference's, chunk by chunk
      AllMemoryBarrierWithGroupSync();
      if (sKFail == 0u) {
        const uint ro = sRef, rcx = (gWork[kcw(ro)] & 0x10000u) != 0u ? 8u : 0u;
        bool diff = gWork[kcw(ro)] != gWork[kcw(kh)];
        for (uint i = lid; i < rcx; i += 256u) diff = diff || gWork[kcw(ro + 1u + i)] != gWork[kcw(kh + 1u + i)];
        for (uint j = lid; j < ne; j += 256u)
          diff = diff || (gWork[kcw(ro + 1u + rcx + j)] & 0xC0000000u) != (gWork[kcw(kh + 1u + rcx + j)] & 0xC0000000u);
        for (uint i = lid; i < 8u * sEdged; i += 256u) {
          const uint a = gWork[kcw(ro + 1u + rcx + ne + i)], b = gWork[kcw(kh + 1u + rcx + ne + i)];
          if ((a == 0u) != (b == 0u)) {
            diff = true;
          } else if (a != 0u) {
            const uint r0 = gWork[kcw(a)], r1 = gWork[kcw(a + 1u)];
            const uint met = (r0 >> 16) | (r1 & 0xFFFF0000u), cx = rcx != 0u ? gWork[kcw(ro + 1u + (i & 7u))] : 0u;
            const uint len = 2u + countbits(met) + countbits(met & cx);
            for (uint w = 0u; w < len && w < 66u; ++w) diff = diff || gWork[kcw(a + w)] != gWork[kcw(b + w)];
          }
        }
        const uint nd = WaveActiveCountBits(diff);
        if (WaveIsFirstLane() && nd != 0u) InterlockedOr(gCtr[K_STAT + S_ORACLE + 1u], 1u << (t & 31u));
        if (WaveIsFirstLane() && nd != 0u) InterlockedAdd(gCtr[K_STAT + S_ORACLE], 1u);
      }
      if (lid == 0u) gWork[kci_at(kbank(), t, 0u)] = sRef;
    }
  }
  PROF(const uint pc3 = pclk();)
  uint4 c = complex ? fr.mean() : sc;
  {  // statistics, one atomic a subgroup
    uint nc = countbits(WaveActiveBallot(complex && inframe).x), no = WaveActiveSum(complex ? fr.overflows : 0u);
    if (WaveIsFirstLane()) {
      if (nc != 0u) InterlockedAdd(gCtr[K_STAT + S_COMPLEX], nc);
      if (no != 0u) InterlockedAdd(gCtr[K_STAT + S_OVERFLOWS], no);
    }
  }
  if (!inframe) return;
  const float k = 1.0f - float(c.w) * 5.9604644775390625e-08f;  // 2^-24
  uint o = 0u;
  o |= q8(float(c.x) * 5.9604644775390625e-08f + k * cF(C_BG)) << 0u;
  o |= q8(float(c.y) * 5.9604644775390625e-08f + k * cF(C_BG + 1u)) << 8u;
  o |= q8(float(c.z) * 5.9604644775390625e-08f + k * cF(C_BG + 2u)) << 16u;
  o |= q8(float(c.w) * 5.9604644775390625e-08f + k * cF(C_BG + 3u)) << 24u;
  gOut[p] = o;
  if ((cU(C_FLAGS) & F_BS) != 0u) {
    gBs[2u * p] = to_half(1.0f - tr.x) | (to_half(1.0f - tr.y) << 16);
    gBs[2u * p + 1u] = to_half(1.0f - tr.z) | (to_half(1.0f - tr.w) << 16);
  }
#if G2_PROFILE
  if (lid == 0u) {  // the group's phases (2^-8 cycles), entries, its total and the histogram of totals
    const uint pend = pclk(), tot = pend - pc0;
    InterlockedAdd(gCtr[K_DBG + 0u], pAcc[0] >> 8);
    InterlockedAdd(gCtr[K_DBG + 1u], pAcc[1] >> 8);
    InterlockedAdd(gCtr[K_DBG + 2u], pAcc[2] >> 8);
    InterlockedAdd(gCtr[K_DBG + 3u], pAcc[3] >> 8);
    InterlockedAdd(gCtr[K_DBG + 4u], pAcc[4] >> 8);
    InterlockedAdd(gCtr[K_DBG + 5u], (pend - pc3) >> 8);
    InterlockedAdd(gCtr[K_DBG + 39u], pAcc[5] >> 8);
    InterlockedAdd(gCtr[K_DBG + 6u], tot >> 8);
    InterlockedMax(gCtr[K_DBG + 7u], tot >> 8);
    InterlockedAdd(gCtr[K_DBG + 8u + min(firstbithigh(max(tot >> 10, 1u)), 15u)], 1u);
    InterlockedAdd(gCtr[K_DBG + 36u], pAcc[6]);
    InterlockedAdd(gCtr[K_DBG + 37u], pAcc[7]);
    InterlockedAdd(gCtr[K_DBG + 38u], 1u);
  }
#endif
}

// ---------------------------------------------------------------- the composite-only entry (notes/g2.md "Kept coverage")
// A tile's pixels from kept coverage and this frame's paints: no flatten, binning or coverage. The records are those
// R_KC holds (of the frame that wrote them, R); the entry refuses (E_STALE, nothing written) unless R's geometry key
// and draw count are this frame's, every tile has a record or none is needed, every entry's draw is drawn, and every
// solid's opacity is as recorded (the cut). The composite is the fine pass's, in the same order.
groupshared uint cStale;

void compose_tile(uint3 gid, uint lid, uint variant) {
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const uint t = gid.x, tx = t % TX, ty = t / TX;
  const uint px = tx * 16u + (lid & 15u), py = ty * 16u + (lid >> 4);
  const bool inframe = px < W && py < H;
  const uint p = py * W + px;
  const uint rb = rbank() < 2u ? rbank() : 0u, h0 = kc_bank0(rb);  // the reference's bank
  bool ok = rbank() < 2u && gWork[kcw(h0 + 5u)] == G2_KC_MAGIC && gWork[kcw(h0 + 4u)] == cU(C_NDL);
  [ForceUnroll] for (uint k = 0u; k < 4u; ++k) ok = ok && gWork[kcw(h0 + k)] == cU(C_GKEY + k);
  const uint r = gWork[kci_at(rb, t, 0u)];
  if (!ok || r == 0xFFFFFFFFu || (r != 0u && r >= regCap(R_KC))) {
    if (lid == 0u) error(E_STALE);
    return;
  }
  if (r == 0u) {  // no entries: the background
    if (inframe) {
      gOut[p] = cU(C_BGPIX);
      if ((cU(C_FLAGS) & F_BS) != 0u) {
        gBs[2u * p] = 0u;
        gBs[2u * p + 1u] = 0u;
      }
    }
    return;
  }
  const uint hdr = gWork[kcw(r)], n = hdr & 0xFFFFu;
  const bool cxf = (hdr & 0x10000u) != 0u;
  if (n == 0u || n > uint(FINE_ENT)) {
    if (lid == 0u) error(E_BOUNDS);
    return;
  }
  const uint e0 = r + 1u + (cxf ? 8u : 0u), tab0 = e0 + n;
  if (lid == 0u) cStale = 0u;
  GroupMemoryBarrierWithGroupSync();
  for (uint j = lid; j < n; j += 256u) {  // this frame's draw for each entry, and the record's validity
    const uint w = gWork[kcw(e0 + j)], i = w & 0x3FFFFFFFu;
    const uint v = i < cU(C_NDL) ? vis_of(i) : 0xFFFFFFFFu;
    const bool ed = (w & 0x80000000u) != 0u;
    if (v == 0xFFFFFFFFu) {
      cStale = 1u;
    } else {
      const bool op = (gDraws[v * G2_DRAW_WORDS + 11u] & 2u) != 0u;
      if (!ed && (((w >> 30) & 1u) != 0u) != op) cStale = 1u;
    }
    sDraw[j] = v;
    sCnt[j] = ed ? 1u : 0u;
  }
  GroupMemoryBarrierWithGroupSync();
  if (cStale != 0u) {
    if (lid == 0u) error(E_STALE);
    return;
  }
  if (variant == 1u) compose_pixels_lanes(r, 0u, lid, inframe, p);
  else if (variant == 2u) compose_pixels_tg(r, 0u, lid, inframe, p);
  else compose_pixels(r, 0u, lid, inframe, p);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void g2_compose(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) { compose_tile(gid, lid, 0u); }
[shader("compute")]
[numthreads(256, 1, 1)]
void g2_compose_lanes(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) { compose_tile(gid, lid, 1u); }
[shader("compute")]
[numthreads(256, 1, 1)]
void g2_compose_tg(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) { compose_tile(gid, lid, 2u); }

// ---------------------------------------------------------------- the composite-only entry, split by pixel form
// The same composite as KPix, in two kernels that write disjoint pixels: g2_compose_s composites every simple pixel
// of every tile with no fragment state (a small register file, no divergence into the fragment path), and
// g2_compose_c32 only the tiles with complex pixels, those pixels compacted onto consecutive lanes (one pixel a lane),
// so a subgroup runs the fragment path for up to 32 complex pixels instead of the few its two rows hold.
struct KPixS {  // a simple pixel (a complex one only walks, and writes nothing)
  uint4 sc;
  float4 tr;
  bool skip;
  uint q, cx32;
  [mutating] void init(uint lid, uint cxw) {
    q = lid & 31u;
    cx32 = cxw;
    skip = ((cx32 >> q) & 1u) != 0u;
    sc = uint4(0u, 0u, 0u, 0u);
    tr = float4(1.0f, 1.0f, 1.0f, 1.0f);
  }
  [mutating] void entry(uint fli, uint4 fx, float alpha, bool edged, uint chi, uint ri0, uint ri1) {
    const bool opaque = (fli & 2u) != 0u;
    uint cov = 65536u, bits = 15u;
    if (edged) {
      cov = 0u;
      bits = 0u;
      const uint met = (ri0 >> 16) | (ri1 & 0xFFFF0000u), full = (ri0 & 0xFFFFu) | (ri1 << 16);
      if (((met >> q) & 1u) != 0u) {
        if (!skip) {
          const uint before = met & ((1u << q) - 1u);
          const uint w = gWork[kcw(kc_chunk(chi + 2u + countbits(before) + countbits(before & cx32)))];
          cov = w & 0x1FFFFu;
          bits = w >> 17;
        }
      } else if (((full >> q) & 1u) != 0u) {
        cov = 65536u;
        bits = 15u;
      }
    }
    if (cov != 0u) {
      if ((cU(C_KNOB) & 0x40000u) != 0u) {  // probe: mul_fixed's four 32-bit products (the same bits)
        uint4 cc = scale_fixed(fx, cov);
        sc = (opaque && cov >= 65536u) ? cc : over(sc, cc);
      } else {
        uint4 cc = scale_fixed64(fx, cov);
        sc = (opaque && cov >= 65536u) ? cc : over64(sc, cc);
      }
    }
    const float om = 1.0f - alpha;
    if ((bits & 1u) != 0u) tr.x = tr.x * om;
    if ((bits & 2u) != 0u) tr.y = tr.y * om;
    if ((bits & 4u) != 0u) tr.z = tr.z * om;
    if ((bits & 8u) != 0u) tr.w = tr.w * om;
  }
};

// the output and b_s of a pixel from its composite (KPix.write's)
void write_pixel(uint p, uint4 c, float4 tr) {
  const float k = 1.0f - float(c.w) * 5.9604644775390625e-08f;  // 2^-24
  uint o = 0u;
  o |= q8(float(c.x) * 5.9604644775390625e-08f + k * cF(C_BG)) << 0u;
  o |= q8(float(c.y) * 5.9604644775390625e-08f + k * cF(C_BG + 1u)) << 8u;
  o |= q8(float(c.z) * 5.9604644775390625e-08f + k * cF(C_BG + 2u)) << 16u;
  o |= q8(float(c.w) * 5.9604644775390625e-08f + k * cF(C_BG + 3u)) << 24u;
  gOut[p] = o;
  if ((cU(C_FLAGS) & F_BS) != 0u) {
    gBs[2u * p] = to_half(1.0f - tr.x) | (to_half(1.0f - tr.y) << 16);
    gBs[2u * p + 1u] = to_half(1.0f - tr.z) | (to_half(1.0f - tr.w) << 16);
  }
}

// the composite-only entry's checks and this frame's draw per entry (compose_tile's); false: the group stops (an
// error flagged when `flag`)
bool compose_begin(uint t, uint lid, bool flag, out uint r) {
  const uint rb = rbank() < 2u ? rbank() : 0u, h0 = kc_bank0(rb);
  bool ok = rbank() < 2u && gWork[kcw(h0 + 5u)] == G2_KC_MAGIC && gWork[kcw(h0 + 4u)] == cU(C_NDL);
  [ForceUnroll] for (uint k = 0u; k < 4u; ++k) ok = ok && gWork[kcw(h0 + k)] == cU(C_GKEY + k);
  r = gWork[kci_at(rb, t, 0u)];
  if (!ok || r == 0xFFFFFFFFu || (r != 0u && r >= regCap(R_KC))) {
    if (flag && lid == 0u) error(E_STALE);
    return false;
  }
  if (r == 0u) return true;
  const uint hdr = gWork[kcw(r)], n = hdr & 0xFFFFu;
  if (n == 0u || n > uint(FINE_ENT)) {
    if (flag && lid == 0u) error(E_BOUNDS);
    return false;
  }
  const uint e0 = r + 1u + (((hdr & 0x10000u) != 0u) ? 8u : 0u);
  if (lid == 0u) cStale = 0u;
  GroupMemoryBarrierWithGroupSync();
  for (uint j = lid; j < n; j += 256u) {
    const uint w = gWork[kcw(e0 + j)], i = w & 0x3FFFFFFFu;
    const uint v = i < cU(C_NDL) ? vis_of(i) : 0xFFFFFFFFu;
    const bool ed = (w & 0x80000000u) != 0u;
    if (v == 0xFFFFFFFFu) {
      cStale = 1u;
    } else {
      const bool op = (gDraws[v * G2_DRAW_WORDS + 11u] & 2u) != 0u;
      if (!ed && (((w >> 30) & 1u) != 0u) != op) cStale = 1u;
    }
    sDraw[j] = v;
  }
  GroupMemoryBarrierWithGroupSync();
  if (cStale != 0u) {
    if (flag && lid == 0u) error(E_STALE);
    return false;
  }
  return true;
}

[shader("compute")]
[numthreads(256, 1, 1)]
void g2_compose_s(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const uint t = gid.x, tx = t % TX, ty = t / TX;
  const uint px = tx * 16u + (lid & 15u), py = ty * 16u + (lid >> 4);
  const bool inframe = px < W && py < H;
  const uint p = py * W + px;
  uint r;
  if (!compose_begin(t, lid, true, r)) return;
  if (r == 0u) {  // no entries: the background
    if (inframe) {
      gOut[p] = cU(C_BGPIX);
      if ((cU(C_FLAGS) & F_BS) != 0u) {
        gBs[2u * p] = 0u;
        gBs[2u * p + 1u] = 0u;
      }
    }
    return;
  }
  const uint hdr = gWork[kcw(r)], n = hdr & 0xFFFFu;
  const bool cxf = (hdr & 0x10000u) != 0u;
  const uint e0 = r + 1u + (cxf ? 8u : 0u), tab0 = e0 + n, sg = lid >> 5;
  KPixS k;
  k.init(lid, cxf ? gWork[kcw(r + 1u + sg)] : 0u);
  uint er = 0u;
  for (uint j = 0u; j < n; ++j) {
    const bool ed = (gWork[kcw(e0 + j)] & 0x80000000u) != 0u;
    uint ch = 0u, r0 = 0u, r1 = 0u;
    if (ed) {
      ch = kc_chunk(gWork[kcw(tab0 + 8u * er + sg)]);
      er += 1u;
      if (ch == 0u) continue;  // nothing of it in these two rows: no coverage, no b_s (the subgroup skips it)
      r0 = gWork[kcw(ch)];
      r1 = gWork[kcw(ch + 1u)];
    }
    const uint db = sDraw[j] * G2_DRAW_WORDS;
    k.entry(gDraws[db + 11u], uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]),
            asfloat(gDraws[db + 10u]), ed, ch, r0, r1);
  }
  if (inframe && !k.skip) write_pixel(p, k.sc, k.tr);
}

// The complex pixels, one subgroup a tile (32 threads, no barrier): the tile's complex pixels in batches of 32, lane
// i taking the batch's i-th in pixel order; this frame's draw per entry looked up as it walks (vis_of). The checks are
// g2_compose_s's (a stale frame is refused whatever this writes); an entry whose draw is not drawn stops the tile here
// (nothing written). A first form (256 threads a tile, the checks again, a compaction barrier) made the pair slower
// than the fused composite on the L4; this one made it faster (notes/g2.md, Results).
uint nth_set_bit(uint w, uint k) {  // the position of the k-th (from 0) set bit of w; k < countbits(w)
  uint pos = 0u;
  [ForceUnroll] for (uint half = 16u; half >= 1u; half >>= 1u) {
    const uint lo = countbits(w & ((1u << half) - 1u));
    if (k >= lo) {
      k -= lo;
      w >>= half;
      pos += half;
    }
  }
  return pos;
}

[shader("compute")]
[numthreads(32, 1, 1)]
void g2_compose_c32(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const uint t = gid.x, tx = t % TX, ty = t / TX;
  const uint rb = rbank() < 2u ? rbank() : 0u, h0 = kc_bank0(rb);
  bool ok = rbank() < 2u && gWork[kcw(h0 + 5u)] == G2_KC_MAGIC && gWork[kcw(h0 + 4u)] == cU(C_NDL);
  [ForceUnroll] for (uint k = 0u; k < 4u; ++k) ok = ok && gWork[kcw(h0 + k)] == cU(C_GKEY + k);
  const uint r = gWork[kci_at(rb, t, 0u)];
  if (!ok || r == 0u || r == 0xFFFFFFFFu || r >= regCap(R_KC)) return;
  const uint hdr = gWork[kcw(r)], n = hdr & 0xFFFFu;
  if ((hdr & 0x10000u) == 0u || n == 0u || n > uint(FINE_ENT)) return;
  uint cw[8], pre[9];
  pre[0] = 0u;
  [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
    cw[k] = gWork[kcw(r + 1u + k)];
    pre[k + 1u] = pre[k] + countbits(cw[k]);
  }
  const uint total = pre[8], e0 = r + 9u, tab0 = e0 + n;
  for (uint b0 = 0u; b0 < total; b0 += 32u) {
    const uint g = b0 + lid;
    if (g >= total) break;
    uint sg = 0u;
    [ForceUnroll] for (uint k = 1u; k < 8u; ++k) sg = g >= pre[k] ? k : sg;
    uint wsg = cw[0];
    [ForceUnroll] for (uint k = 1u; k < 8u; ++k) wsg = sg == k ? cw[k] : wsg;
    const uint q = nth_set_bit(wsg, g - pre[sg]), pl = 32u * sg + q;
    KPix k;
    k.init(pl, wsg);
    uint er = 0u;
    bool drawn = true;
    for (uint j = 0u; j < n; ++j) {
      const uint w = gWork[kcw(e0 + j)], i = w & 0x3FFFFFFFu;
      const uint v = i < cU(C_NDL) ? vis_of(i) : 0xFFFFFFFFu;
      if (v == 0xFFFFFFFFu) {
        drawn = false;
        break;
      }
      const uint db = v * G2_DRAW_WORDS;
      const bool ed = (w & 0x80000000u) != 0u;
      uint ch = 0u, r0 = 0u, r1 = 0u;
      if (ed) {
        ch = kc_chunk(gWork[kcw(tab0 + 8u * er + sg)]);
        er += 1u;
        if (ch == 0u) continue;  // nothing of it in this pixel's two rows
        r0 = gWork[kcw(ch)];
        r1 = gWork[kcw(ch + 1u)];
      }
      k.entry(gDraws[db + 11u], uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]),
              asfloat(gDraws[db + 10u]), ed, ch, r0, r1);
    }
    const uint px = tx * 16u + (pl & 15u), py = ty * 16u + (pl >> 4);
    if (drawn && px < W && py < H) write_pixel(py * W + px, k.fr.mean(), k.tr);
  }
}

// ---------------------------------------------------------------- P6e (probe, F_TLIST): the tiles without entries
// g2_fine's n == 0 branch alone, with no threadgroup memory: every tile is launched, those with entries leave at once
// (P6 runs them from P4's list). The same writes: the background, the tile's key (reuse), its kept-coverage index,
// and tile 0 the bank's header.
[shader("compute")]
[numthreads(256, 1, 1)]
void g2_fine_e(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const uint t = gid.x, tx = t % TX, ty = t / TX;
  const uint n = gWork[at(R_TOFF, 1u, t + 1u, 0u)] - gWork[at(R_TOFF, 1u, t, 0u)];
  if (lid == 0u && t == 0u && (cU(C_FLAGS) & F_KEEP) != 0u) {  // the header (P6 writes the same when tile 0 has entries)
    const uint h0 = kc_bank0(kbank());
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) gWork[kcw(h0 + k)] = cU(C_GKEY + k);
    gWork[kcw(h0 + 4u)] = cU(C_NDL);
    gWork[kcw(h0 + 5u)] = G2_KC_MAGIC;
  }
  if (n != 0u) return;
  if (lid == 0u) {
    if ((cU(C_FLAGS) & F_KEEP) != 0u) gWork[kci_at(kbank(), t, 0u)] = 0u;
    if ((cU(C_FLAGS) & F_KEYS) != 0u) {
      uint kb = at(R_KEYS, 4u, t, 0u);
      gWork[kb] = cU(C_HDR);
      gWork[kb + 1u] = cU(C_HDR + 1u);
      gWork[kb + 2u] = cU(C_HDR + 2u);
      gWork[kb + 3u] = cU(C_HDR + 3u) | 1u;
    }
  }
  const uint px = tx * 16u + (lid & 15u), py = ty * 16u + (lid >> 4);
  if (px < W && py < H) {
    const uint p = py * W + px;
    gOut[p] = cU(C_BGPIX);
    if ((cU(C_FLAGS) & F_BS) != 0u) {
      gBs[2u * p] = 0u;
      gBs[2u * p + 1u] = 0u;
    }
  }
}

// ---------------------------------------------------------------- the barrier microprobe (C_KNOB 0x800000)
// P6's barrier sequence with no work: per tile, for each of its entries, the four group barriers an edged entry
// passes in g2_fine (after phase A, after B1, after B2's queue, at the entry's end), and with C_KNOB 0x400000 the
// threadgroup atomics around them (a scattered add a thread, as phase A's winding deltas; one counter, as B1's queue).
// Run after the frame's passes, on its R_TOFF: the fine pass's floor from barriers (and atomics) alone.
groupshared int bAcc[256];
groupshared uint bQ;
[shader("compute")]
[numthreads(256, 1, 1)]
void g2_probe_bar(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  const uint t = gid.x;
  const uint n = min(gWork[at(R_TOFF, 1u, t + 1u, 0u)] - gWork[at(R_TOFF, 1u, t, 0u)], uint(FINE_ENT));
  const bool atom = (cU(C_KNOB) & 0x400000u) != 0u;
  bAcc[lid] = 0;
  if (lid == 0u) bQ = 0u;
  GroupMemoryBarrierWithGroupSync();
  uint acc = 0u;
  for (uint s = 0u; s < n; ++s) {
    if (atom) InterlockedAdd(bAcc[(lid * 7u + s) & 255u], 1);
    GroupMemoryBarrierWithGroupSync();
    acc += uint(bAcc[lid]);
    if (atom && (lid & 3u) == 0u) {
      uint q;
      InterlockedAdd(bQ, 1u, q);
      acc += q;
    }
    GroupMemoryBarrierWithGroupSync();
    acc ^= bQ;
    GroupMemoryBarrierWithGroupSync();
    GroupMemoryBarrierWithGroupSync();
  }
  if (acc == 0xFFFFFFFFu) gCtr[K_STAT + 15u] = acc;  // keeps the loop
}
