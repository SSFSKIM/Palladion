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

static const uint kTileGrid = 4096u;
static const uint kFixedOne = 1u << 24;

groupshared uint sKey[G2_MAX_ENT];   // entry i: its draw
groupshared uint sPt[G2_MAX_ENT];    // entry i: its path tile
groupshared uint sOrd[G2_MAX_ENT];   // sorted position s: entry
groupshared uint sDraw[G2_MAX_ENT];  // sorted position s: draw
groupshared uint sCnt[G2_MAX_ENT];   // segments (0: solid)
groupshared uint sBase[G2_MAX_ENT];  // first segment slot
groupshared int sK[G2_MAX_ENT];      // the backdrop, then K
groupshared uint sCut;
groupshared uint sHash[4];
groupshared uint sSegPre[G2_MAX_ENT + 1];  // segments of the sorted entries before s, from the cut (edged only)
groupshared int sDelta[2][256];            // per (pixel row, column): winding deltas at the pixel corners (two buffers)
groupshared uint sTN[2][256];              // per pixel: segments of the current entry meeting it
groupshared uint sTL[256 * 8];             // per pixel: the first 8 of them (segment index in the entry)
groupshared int sKacc[2];                  // the current entry's K less its backdrop
groupshared uint sFirst[256];              // per pixel: the first edged entry meeting it (~0: none)
groupshared uint sCx[256];                 // per pixel: complex (two edged entries meet it)
groupshared uint sKeep;
groupshared int sSX[64], sSY[64];  // the pattern on the grid

// ---------------------------------------------------------------- fixed point (production's fixed.h)
uint mul_fixed(uint a, uint b) {
  uint ah = a >> 12, al = a & 0xFFFu, bh = b >> 12, bl = b & 0xFFFu;
  uint low = al * bl + (1u << 23), mid = ah * bl + al * bh;
  return ah * bh + ((mid + (low >> 12)) >> 12);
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

// A complex pixel's fragments: production's resolve (resolve.cpp apply_mask, apply_all, the mean).
struct Frags {
  uint2 fm[6];
  uint4 fc[6];
  uint overflows;

  [mutating] void reset() {
    for (uint f = 0u; f < 6u; ++f) {
      fm[f] = uint2(0u, 0u);
      fc[f] = uint4(0u, 0u, 0u, 0u);
    }
    fm[0] = uint2(0xffffffffu, 0xffffffffu);
  }
  [mutating] void apply_mask(uint2 M, uint4 c, bool opaque) {
    if (!any2(M)) return;
    if (opaque) {
      int same = -1, free_slot = -1;
      for (uint f = 0u; f < 6u; ++f) {
        fm[f] &= ~M;
        bool nz = any2(fm[f]);
        if (nz && same < 0 && all(fc[f] == c)) same = int(f);
        if (!nz && free_slot < 0) free_slot = int(f);
      }
      int g = same >= 0 ? same : free_slot;
      if (g < 0) {
        uint best = 0xffffffffu;
        for (uint f = 0u; f < 6u; ++f) {
          uint d = distance_fixed(fc[f], c);
          if (d < best) {
            best = d;
            g = int(f);
          }
        }
        fc[g] = mean_fixed(fc[g], popc2(fm[g]), c, popc2(M));
        fm[g] |= M;
        overflows += 1u;
        return;
      }
      if (g == free_slot) fc[g] = c;
      fm[g] |= M;
      return;
    }
    uint occupied = 0u;
    for (uint f = 0u; f < 6u; ++f)
      if (any2(fm[f])) occupied |= 1u << f;
    uint taken = occupied;
    for (uint f = 0u; f < 6u; ++f) {
      if (((occupied >> f) & 1u) == 0u) continue;
      uint2 in_ = fm[f] & M, out_ = fm[f] & ~M;
      if (!any2(in_)) continue;
      uint4 nc = over(fc[f], c);
      if (!any2(out_)) {
        fc[f] = nc;
        continue;
      }
      int g = -1;
      for (uint k = 0u; k < 6u; ++k)
        if (((taken >> k) & 1u) == 0u) {
          g = int(k);
          break;
        }
      if (g >= 0) {
        taken |= 1u << uint(g);
        fm[g] = in_;
        fc[g] = nc;
        fm[f] = out_;
      } else {
        fc[f] = mean_fixed(fc[f], popc2(out_), nc, popc2(in_));
        overflows += 1u;
      }
    }
  }
  [mutating] void apply_all(uint4 c, bool opaque) {
    if (opaque) {
      for (uint f = 0u; f < 6u; ++f) fm[f] = uint2(0u, 0u);
      fm[0] = uint2(0xffffffffu, 0xffffffffu);
      fc[0] = c;
      return;
    }
    for (uint f = 0u; f < 6u; ++f) fc[f] = over(fc[f], c);
  }
  uint4 mean() {
    uint4 acc = uint4(0u, 0u, 0u, 0u);
    for (uint f = 0u; f < 6u; ++f) acc += popc2(fm[f]) * fc[f];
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
uint cov_of(int64_t a, uint rule) {
  if (a < 0) a = -a;
  if (rule != 0u) {
    a = a & 131071;
    return uint(a > 65536 ? 131072 - a : a);
  }
  return uint(min(a, int64_t(65536)));
}

// the corner corrections of e at row Y, with left side Lx and top Ty (model.cpp corr)
int corr(Edge e, int64_t Lx, int64_t Ty, int64_t Y) {
  int c = 0;
  if (e.sx < Lx && e.sy > Ty && e.sy <= Y) c -= 1;
  if (e.ex < Lx && e.ey > Ty && e.ey <= Y) c += 1;
  return c;
}
int64_t corr_area(Edge e, int64_t Lx, int64_t Ty, int64_t Yp1) {
  int64_t a = 0;
  if (e.sx < Lx && e.sy > Ty) a -= clamp(Yp1 - e.sy, int64_t(0), int64_t(256)) * 256;
  if (e.ex < Lx && e.ey > Ty) a += clamp(Yp1 - e.ey, int64_t(0), int64_t(256)) * 256;
  return a;
}
// e's signed part of the pixel's winding integral (2^16 a pixel; model.cpp's analytic branch)
int64_t part(Edge e, int64_t Xp0, int64_t Yp0, int64_t Xp1, int64_t Yp1) {
  if (e.dir == 0) return 0;
  int64_t ya = max(e.yt, Yp0), yb = min(e.yt + e.dy, Yp1);
  if (ya >= yb) return 0;
  int64_t na = e.xt * e.dy + (ya - e.yt) * e.dx, nb = e.xt * e.dy + (yb - e.yt) * e.dx;
  int64_t lo = min(na, nb), hi = max(na, nb);
  int64_t p;
  if (hi <= Xp0 * e.dy) {
    p = (yb - ya) * 256;
  } else if (lo >= Xp1 * e.dy) {
    p = 0;
  } else {
    // every integer here is below 2^24 in magnitude (the grid's band), so the conversions through int32 are exact
    float sl = div_rn(float(int(e.dx)), float(int(e.dy)));
    float xa, xb;
    if (ya - e.yt <= e.yt + e.dy - yb) {
      float x0 = float(int(e.xt - Xp0));
      xa = x0 + float(int(ya - e.yt)) * sl;
      xb = x0 + float(int(yb - e.yt)) * sl;
    } else {
      float x1 = float(int(e.xt + e.dx - Xp0));
      xa = x1 - float(int(e.yt + e.dy - ya)) * sl;
      xb = x1 - float(int(e.yt + e.dy - yb)) * sl;
    }
    float h = float(int(yb - ya)) * 0.00390625f;
    // j from the constants, not a literal: with a literal 0, Slang's SPIR-V backend folds (1 - a) - (1 - b) to b - a
    // and 0.5 (u0 + u1) to 0.5 (2 - (a + b)), which are not the model's float operations
    float v = h * area_right(xa * 0.00390625f, xb * 0.00390625f, cF(C_FZERO));
    p = int64_t(int(floor(v * 65536.0f + 0.5f)));
  }
  return int64_t(e.dir) * p;
}

int4 raw_at(uint slot) {
  uint b = at(R_SEGT, G2_SEG_WORDS, slot, 0u);
  return int4(int(gWork[b]), int(gWork[b + 1u]), int(gWork[b + 2u]), int(gWork[b + 3u]));
}
Edge seg_at(uint slot) { return edge_of(raw_at(slot)); }

// the touching segments of one (entry, pixel), at most 8 kept (as snapped; edge_of on use)
struct Touch {
  int4 s[8];
  uint n;  // all that meet the pixel (n > 8: only the first 8 kept)
};

// single_arc on the snapped segments (model.cpp): one chain linked end to start, joints in the closed pixel, no fold
// back, no contact between segments not adjacent in it
bool single_arc(inout Touch t, int64_t Xp0, int64_t Yp0, int64_t Xp1, int64_t Yp1) {
  // written with fixed trip counts and a flag (no return from inside a loop)
  const int n = int(t.n);
  if (n < 2) return true;
  bool ok = true;
  int next[8], prevc[8], order[8];
  for (int a = 0; a < 8; ++a) {
    next[a] = -1;
    prevc[a] = 0;
    order[a] = 0;
  }
  int heads = 0, head = 0, len = 0;
  for (int a = 0; a < 8; ++a) {
    if (a >= n) continue;
    int nx = -1;
    for (int b = 0; b < 8; ++b) {
      if (b >= n || b == a) continue;
      if (t.s[b].x == t.s[a].z && t.s[b].y == t.s[a].w) {
        if (nx >= 0) ok = false;
        nx = b;
      }
    }
    next[a] = nx;
  }
  for (int a = 0; a < 8; ++a)
    if (a < n && next[a] >= 0) prevc[next[a]] += 1;
  for (int a = 0; a < 8; ++a) {
    if (a >= n) continue;
    if (prevc[a] > 1) ok = false;
    if (prevc[a] == 0) {
      heads += 1;
      head = a;
    }
  }
  if (heads > 1) ok = false;
  {
    int a = heads == 1 ? head : 0;
    bool walking = ok;
    for (int k = 0; k < 8; ++k) {
      if (!walking || k >= n || a < 0) continue;
      order[len] = a;
      len += 1;
      a = next[a];
      if (a == order[0]) walking = false;
    }
  }
  if (len != n) ok = false;
  const bool closed = heads == 0;
  for (int k = 0; k < 8; ++k) {
    if (!ok || k + (closed ? 0 : 1) >= n) continue;
    Edge ea = edge_of(t.s[order[k]]), eb = edge_of(t.s[order[k + 1 < n ? k + 1 : 0]]);
    if (ea.ex < Xp0 || ea.ex > Xp1 || ea.ey < Yp0 || ea.ey > Yp1) ok = false;
    int64_t ux = ea.ex - ea.sx, uy = ea.ey - ea.sy, vx = eb.ex - eb.sx, vy = eb.ey - eb.sy;
    if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) ok = false;
  }
  // no contact between segments not adjacent in it (model.cpp): open, and weakly monotone in x or in y
  if (closed) ok = false;
  bool xp = true, xn = true, yp = true, yn = true;
  for (int k = 0; k < 8; ++k) {
    if (k >= n) continue;
    int4 q = t.s[k];
    xp = xp && q.z >= q.x;
    xn = xn && q.z <= q.x;
    yp = yp && q.w >= q.y;
    yn = yn && q.w <= q.y;
  }
  if (!(xp || xn || yp || yn)) ok = false;
  return ok;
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
// Every pixel of the tile a segment meets (closed boxes): per pixel row band it reaches, the columns from a float
// estimate of its x extent, each confirmed by the exact test (meets). mode 0: mark the pixel's first edged entry (id:
// the entry; a second entry makes the pixel complex); mode 1: list the segment (id: its index in the entry) in buffer
// buf.
void visit(Edge e, int64_t L, int64_t top, uint mode, uint id, uint buf) {
  const int64_t ymin = e.yt, ymax = e.yt + e.dy;
  const int py0 = int(clamp(((ymin - top) >> 8) - 1, int64_t(0), int64_t(15)));
  const int py1 = int(clamp((ymax - top) >> 8, int64_t(0), int64_t(15)));
  for (int py = py0; py <= py1; ++py) {
    const int64_t Y0 = top + int64_t(py) * 256, Y1 = Y0 + 256;
    int64_t lo, hi, den;
    if (!x_in_band(e, Y0, Y1, lo, hi, den)) continue;
    const float fl = float(lo) / float(den), fh = float(hi) / float(den);
    const int c0 = max(int(floor((fl - float(L)) * 0.00390625f)) - 1, 0);
    const int c1 = min(int(floor((fh - float(L)) * 0.00390625f)) + 1, 15);
    for (int c = c0; c <= c1; ++c) {
      const int64_t X0 = L + int64_t(c) * 256;
      if (lo > (X0 + 256) * den || hi < X0 * den) continue;
      const uint pp = uint(py) * 16u + uint(c);
      if (mode == 0u) {
        uint old;
        InterlockedCompareExchange(sFirst[pp], 0xffffffffu, id, old);
        if (old != 0xffffffffu && old != id) sCx[pp] = 1u;
      } else {
        uint slot;
        InterlockedAdd(sTN[buf][pp], 1u, slot);
        if (slot < 8u) sTL[pp * 8u + slot] = id;
      }
    }
  }
}

// The first column whose corner (L + 256 c, Y) lies right of e (0 to 16), e crossing the row (in_rows(e, Y))
int first_right(Edge e, int64_t L, int64_t Y) {
  const float x = float(e.xt) + float(Y - e.yt) * (float(e.dx) / float(e.dy));
  int c = clamp(int(floor((x - float(L)) * 0.00390625f)) + 1, 0, 16);
  for (int i = 0; i < 17 && c > 0 && right_of(e, L + int64_t(c - 1) * 256, Y); ++i) c -= 1;
  for (int i = 0; i < 17 && c < 16 && !right_of(e, L + int64_t(c) * 256, Y); ++i) c += 1;
  return c;
}

// bit-sliced signed counters over the 64 samples (two's complement over 16 bits)
struct Planes {
  uint2 p[16];
  [mutating] void zero() {
    [unroll] for (uint i = 0u; i < 16u; ++i) p[i] = uint2(0u, 0u);
  }
  [mutating] void add(uint2 m) {  // +1 where m
    uint2 c = m;
    [unroll] for (uint i = 0u; i < 16u; ++i) {
      uint2 t = p[i] & c;
      p[i] ^= c;
      c = t;
    }
  }
  [mutating] void sub(uint2 m) {  // -1 where m
    uint2 b = m;
    [unroll] for (uint i = 0u; i < 16u; ++i) {
      uint2 t = ~p[i] & b;
      p[i] ^= b;
      b = t;
    }
  }
  // the samples whose winding K + counter the rule covers (|counter| < 2^15)
  uint2 covered(int64_t K, uint rule) {
    if (rule != 0u) return (K & 1) != 0 ? ~p[0] : p[0];
    if (K >= 32768 || K <= -32768) return uint2(0xffffffffu, 0xffffffffu);
    const uint t = uint(int(-K)) & 0xFFFFu;
    uint2 eq = uint2(0xffffffffu, 0xffffffffu);
    [unroll] for (uint i = 0u; i < 16u; ++i) eq &= ((t >> i) & 1u) != 0u ? p[i] : ~p[i];
    return ~eq;
  }
};

// a segment meeting the pixel, into the counters: d at the samples right of it in its rows, the pixel form's corner
// corrections (-1 from its start, +1 from its end, when left of the pixel and inside its band)
void accumulate(inout Planes P, Edge e, int64_t Xp0, int64_t Yp0) {
  uint2 R = uint2(0u, 0u), S = uint2(0u, 0u), E = uint2(0u, 0u);
  const bool hasS = e.sx < Xp0 && e.sy > Yp0 && e.sy - Yp0 <= 255;
  const bool hasE = e.ex < Xp0 && e.ey > Yp0 && e.ey - Yp0 <= 255;
  const int sS = int(e.sy - Yp0), sE = int(e.ey - Yp0);
  if (e.dir != 0) {
    const int64_t lo64 = e.yt - Yp0, hi64 = e.yt + e.dy - Yp0;
    const int lo = int(clamp(lo64, int64_t(-1), int64_t(256))), hi = int(clamp(hi64, int64_t(-1), int64_t(256)));
    const int64_t C = (Xp0 - e.xt) * e.dy - (Yp0 - e.yt) * e.dx;
    const bool fast = abs(e.dx) < (int64_t(1) << 21) && e.dy < (int64_t(1) << 21);
    if (fast) {
      const int dx = int(e.dx), dy = int(e.dy);
      const bool allr = C >= (int64_t(1) << 30), none = C <= -(int64_t(1) << 30);
      const int C32 = allr || none ? 0 : int(C);
      for (uint k = 0u; k < 64u; ++k) {
        const int sy = sSY[k];
        const bool inr = sy >= lo && sy < hi;
        const bool right = allr || (!none && C32 + sSX[k] * dy - sy * dx > 0);
        if (inr && right) R[k >> 5] |= 1u << (k & 31u);
      }
    } else {
      for (uint k = 0u; k < 64u; ++k) {
        const int sy = sSY[k];
        if (sy >= lo && sy < hi && C + int64_t(sSX[k]) * e.dy - int64_t(sy) * e.dx > 0) R[k >> 5] |= 1u << (k & 31u);
      }
    }
  }
  if (hasS || hasE) {
    for (uint k = 0u; k < 64u; ++k) {
      const int sy = sSY[k];
      if (hasS && sy >= sS) S[k >> 5] |= 1u << (k & 31u);
      if (hasE && sy >= sE) E[k >> 5] |= 1u << (k & 31u);
    }
  }
  if (e.dir > 0) P.add(R);
  else if (e.dir < 0) P.sub(R);
  if (hasS) P.sub(S);
  if (hasE) P.add(E);
}

// e's value at the pixel corner (Xp0, Yp0): what it adds to the winding there
int at_corner(Edge e, int64_t Xp0, int64_t Yp0) {
  return (e.dir != 0 && in_rows(e, Yp0) && right_of(e, Xp0, Yp0)) ? e.dir : 0;
}

[shader("compute")]
[numthreads(256, 1, 1)]
void g2_fine(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // the frame runs again
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const uint t = gid.x, tx = t % TX, ty = t / TX;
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
  if (n == 0u) {  // nothing reaches the tile: the background, written at once (its key still recorded below)
    if (lid == 0u) {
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
  if (lid < 64u) {
    sSX[lid] = cI(C_SXQ + lid);
    sSY[lid] = cI(C_SYQ + lid);
  }
  sFirst[lid] = 0xffffffffu;
  sCx[lid] = 0u;
  sDelta[0][lid] = 0;
  sDelta[1][lid] = 0;
  sTN[0][lid] = 0u;
  sTN[1][lid] = 0u;
  if (lid < 2u) sKacc[lid] = 0;
  if (n > uint(G2_MAX_ENT)) {  // beyond the stage's capacity: keep the path tiles clean, report, write nothing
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
  for (uint i = lid; i < n; i += 256u) {
    uint eb = at(R_ENT, G2_ENT_WORDS, base + i, 0u);
    sKey[i] = gWork[eb];
    sPt[i] = gWork[eb + 1u];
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
    uint cnt = gWork[pw];
    sDraw[s] = d;
    sCnt[s] = cnt;
    sK[s] = int(gWork[pw + 2u]);
    sBase[s] = gWork[pw + 3u];
    if (cnt > 0u) {  // clean for the next frame (P2 counts and P5 fills from zero)
      gWork[pw] = 0u;
      gWork[pw + 1u] = 0u;
    } else if ((gDraws[d * G2_DRAW_WORDS + 11u] & 2u) != 0u) {
      InterlockedMax(sCut, s);
    }
  }
  // the tile key: the header plus every entry's hash (order-free sums); equal to the key of the pixels OUT holds for
  // this tile, they are this frame's too
  {
    uint4 hsum = uint4(0u, 0u, 0u, 0u);
    for (uint s = lid; s < n; s += 256u) {
      uint xb = at(R_DRAWX, G2_DX_WORDS, sDraw[s], 8u);
      hsum += uint4(gWork[xb], gWork[xb + 1u], gWork[xb + 2u], gWork[xb + 3u]);
    }
    hsum = uint4(WaveActiveSum(hsum.x), WaveActiveSum(hsum.y), WaveActiveSum(hsum.z), WaveActiveSum(hsum.w));
    if (WaveIsFirstLane()) {
      InterlockedAdd(sHash[0], hsum.x);
      InterlockedAdd(sHash[1], hsum.y);
      InterlockedAdd(sHash[2], hsum.z);
      InterlockedAdd(sHash[3], hsum.w);
    }
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u) {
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
    // the edged entries' segments from the cut, prefix-summed (for the complexity pass)
    uint acc = 0u, edged = 0u;
    for (uint s = 0u; s < n; ++s) {
      sSegPre[s] = acc;
      if (s >= sCut) {
        acc += sCnt[s];
        edged += sCnt[s] > 0u ? 1u : 0u;
      }
    }
    sSegPre[n] = acc;
    sHash[0] = edged;  // reused: edged entries after the cut
  }
  GroupMemoryBarrierWithGroupSync();
  if (sKeep != 0u) return;
  const uint cut = sCut;
  const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
  if (lid == 0u) {
    InterlockedAdd(gCtr[K_STAT + S_CULLED], cut);
    InterlockedMax(gCtr[K_STAT + S_MAXENT], n - cut);
  }

  const uint knob = cU(C_KNOB);  // timing probes: 1 no complexity, 2 no phase A, 4 no pixel forms, 8 no entries,
                                 // 16 no analytic area
  // complexity: two different edged entries meeting a pixel make it complex
  if (sHash[0] >= 2u && (knob & 1u) == 0u) {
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

  const bool complex = sCx[lid] != 0u;
  const int64_t Xp0 = int64_t(px) * 256, Yp0 = int64_t(py) * 256, Xp1 = Xp0 + 256, Yp1 = Yp0 + 256;
  uint pos[4];
  for (uint j = 0u; j < 4u; ++j) pos[j] = cU(C_POS + j);
  uint4 sc = uint4(0u, 0u, 0u, 0u);
  Frags fr;
  fr.overflows = 0u;
  if (complex) fr.reset();
  float4 tr = float4(1.0f, 1.0f, 1.0f, 1.0f);
  uint buf = 0u;
  for (uint s = cut; s < n && (knob & 8u) == 0u; ++s) {
    const uint d = sDraw[s], db = d * G2_DRAW_WORDS;
    const uint flags = gDraws[db + 11u], rule = flags & 1u;
    const bool opaque = (flags & 2u) != 0u;
    const uint4 fx = uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]);
    const float alpha = asfloat(gDraws[db + 10u]);
    const uint cnt = sCnt[s];
    uint kind = 1u;
    int64_t dbgA = 0;
    uint cov = 65536u, bits = 15u;
    uint2 M = uint2(0xffffffffu, 0xffffffffu);
    bool mask = false;
    if (cnt > 0u) {
      // phase A: a thread per segment
      for (uint j = lid; j < cnt && (knob & 2u) == 0u; j += 256u) {
        Edge e = seg_at(sBase[s] + j);
        if (e.dir != 0 && in_rows(e, top) && right_of(e, L, top)) InterlockedAdd(sKacc[buf], -e.dir);
        if (e.dir != 0) {  // the pixel-corner lines it crosses: Yp0 in [yt, yb)
          const int r0 = int(max((e.yt - top + 255) >> 8, int64_t(0)));
          const int r1 = int(min(((e.yt + e.dy - top + 255) >> 8) - 1, int64_t(15)));
          for (int r = r0; r <= r1; ++r) {
            const int c = first_right(e, L, top + int64_t(r) * 256);
            if (c < 16) InterlockedAdd(sDelta[buf][uint(r) * 16u + uint(c)], e.dir);
          }
        }
        if (e.sx < L && e.sy > top) {  // corner corrections: rows whose corner line is at or below the vertex
          for (int r = int(max((e.sy - top + 255) >> 8, int64_t(0))); r < 16; ++r) InterlockedAdd(sDelta[buf][uint(r) * 16u], -1);
        }
        if (e.ex < L && e.ey > top) {
          for (int r = int(max((e.ey - top + 255) >> 8, int64_t(0))); r < 16; ++r) InterlockedAdd(sDelta[buf][uint(r) * 16u], 1);
        }
        visit(e, L, top, 1u, j, buf);
      }
      GroupMemoryBarrierWithGroupSync();
      // phase B: a thread per pixel
      {
        int64_t Wc = sK[s] + sKacc[buf];
        const uint row = (lid >> 4) * 16u;
        for (uint c = 0u; c <= (lid & 15u); ++c) Wc += sDelta[buf][row + c];
        const uint nt = (knob & 4u) != 0u ? 0u : sTN[buf][lid];
        if (nt == 0u) {
          kind = 2u;
          const bool c = cover(Wc, rule);
          cov = c ? 65536u : 0u;
          bits = c ? 15u : 0u;
          M = c ? uint2(0xffffffffu, 0xffffffffu) : uint2(0u, 0u);
        } else if (nt <= 8u && !complex && (knob & 16u) == 0u) {  // a simple pixel: one arc gets the analytic area
          Touch tc;
          tc.n = nt;
          int64_t Kp = Wc;
          for (uint i = 0u; i < nt; ++i) {
            tc.s[i] = raw_at(sBase[s] + sTL[lid * 8u + i]);
            Kp -= at_corner(edge_of(tc.s[i]), Xp0, Yp0);
          }
          if (single_arc(tc, Xp0, Yp0, Xp1, Yp1)) {
            int64_t A = Kp * 65536;
            for (uint i = 0u; i < nt; ++i) {
              Edge e = edge_of(tc.s[i]);
              A += corr_area(e, Xp0, Yp0, Yp1) + part(e, Xp0, Yp0, Xp1, Yp1);
            }
            cov = cov_of(A, rule);
            kind = 3u;
            dbgA = A;
            bits = 0u;
            for (uint j = 0u; j < 4u; ++j) {
              const int64_t X = Xp0 + sSX[pos[j]], Y = Yp0 + sSY[pos[j]];
              int64_t w = Kp;
              for (uint i = 0u; i < nt; ++i) {
                Edge e = edge_of(tc.s[i]);
                if (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) w += e.dir;
                w += corr(e, Xp0, Yp0, Y);
              }
              if (cover(w, rule)) bits |= 1u << j;
            }
          } else {
            Planes P;
            P.zero();
            for (uint i = 0u; i < nt; ++i) accumulate(P, edge_of(tc.s[i]), Xp0, Yp0);
            M = P.covered(Kp, rule);
            mask = true;
            kind = 4u;
          }
        } else {  // the 64 samples through the counters: the listed segments, or (more than 8) every segment meeting
          Planes P;
          P.zero();
          int64_t Kp = Wc;
          const bool listed = nt <= 8u;
          const uint m = listed ? nt : cnt;
          for (uint i = 0u; i < m; ++i) {
            Edge e = seg_at(sBase[s] + (listed ? sTL[lid * 8u + i] : i));
            if (!listed && !meets(e, Xp0, Xp1, Yp0, Yp1)) continue;
            Kp -= at_corner(e, Xp0, Yp0);
            accumulate(P, e, Xp0, Yp0);
          }
          M = P.covered(Kp, rule);
          mask = true;
          kind = 4u;
        }
        if (mask) {
          cov = popc2(M) * 1024u;
          bits = 0u;
          for (uint j = 0u; j < 4u; ++j) bits |= ((M[pos[j] >> 5] >> (pos[j] & 31u)) & 1u) << j;
        }
      }
      // clear the other buffer (last read in the previous entry's phase B, before the barrier above)
      sDelta[buf ^ 1u][lid] = 0;
      sTN[buf ^ 1u][lid] = 0u;
      if (lid == 0u) sKacc[buf ^ 1u] = 0;
      GroupMemoryBarrierWithGroupSync();
      buf ^= 1u;
    }
    if (cU(C_DEBUG) == p + 1u && inframe && s < 12u) {
      gCtr[K_DBG + 4u * s] = d;
      gCtr[K_DBG + 4u * s + 1u] = kind | (complex ? 8u : 0u) | (bits << 4);
      gCtr[K_DBG + 4u * s + 2u] = cov;
      gCtr[K_DBG + 4u * s + 3u] = uint(dbgA);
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
}
