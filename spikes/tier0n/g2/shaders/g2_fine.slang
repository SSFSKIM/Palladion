// G2's fine stage (P6; model.cpp step 4): a group per 16 x 16 tile, a thread per pixel. The tile's entries are
// sorted by draw (rank sort in shared memory), cut below the topmost opaque solid, and composited in paint order;
// every pixel of the frame is written.
//
// The winding is model.cpp's tile decomposition (K and the corner corrections), evaluated per (entry, pixel) once at
// the pixel's top-left corner; inside the pixel only the segments that meet its closed box vary it, so samples and
// the analytic integral use the same decomposition on the pixel (K_p and corrections at the pixel's left side),
// which gives the same integers as the model's tile form (both are the exact winding; the analytic area rounds the
// same per-segment parts). A pixel is complex when two edged entries meet it: the loop starts simple and, at the
// second such entry, starts again in complex form (the model decides the same from all entries).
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
    a = a % 131072;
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
    float sl = div_rn(float(e.dx), float(e.dy));
    float xa, xb;
    if (ya - e.yt <= e.yt + e.dy - yb) {
      float x0 = float(e.xt - Xp0);
      xa = x0 + float(ya - e.yt) * sl;
      xb = x0 + float(yb - e.yt) * sl;
    } else {
      float x1 = float(e.xt + e.dx - Xp0);
      xa = x1 - float(e.yt + e.dy - ya) * sl;
      xb = x1 - float(e.yt + e.dy - yb) * sl;
    }
    float h = float(yb - ya) * 0.00390625f;
    float v = h * area_right(xa * 0.00390625f, xb * 0.00390625f, 0.0f);
    p = int64_t(floor(v * 65536.0f + 0.5f));
  }
  return int64_t(e.dir) * p;
}

int orient(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t cx, int64_t cy) {
  int64_t o = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
  return o > 0 ? 1 : (o < 0 ? -1 : 0);
}
bool in_box(Edge s, int64_t x, int64_t y) {
  return min(s.sx, s.ex) <= x && x <= max(s.sx, s.ex) && min(s.sy, s.ey) <= y && y <= max(s.sy, s.ey);
}
bool touch(Edge a, Edge b) {
  int o1 = orient(a.sx, a.sy, a.ex, a.ey, b.sx, b.sy), o2 = orient(a.sx, a.sy, a.ex, a.ey, b.ex, b.ey);
  int o3 = orient(b.sx, b.sy, b.ex, b.ey, a.sx, a.sy), o4 = orient(b.sx, b.sy, b.ex, b.ey, a.ex, a.ey);
  if (o1 * o2 < 0 && o3 * o4 < 0) return true;
  return (o1 == 0 && in_box(a, b.sx, b.sy)) || (o2 == 0 && in_box(a, b.ex, b.ey)) ||
         (o3 == 0 && in_box(b, a.sx, a.sy)) || (o4 == 0 && in_box(b, a.ex, a.ey));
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
bool single_arc(Touch t, int64_t Xp0, int64_t Yp0, int64_t Xp1, int64_t Yp1) {
  const int n = int(t.n);
  if (n < 2) return true;
  int next[8], prevc[8];
  for (int a = 0; a < 8; ++a) {
    next[a] = -1;
    prevc[a] = 0;
  }
  for (int a = 0; a < n; ++a) {
    for (int b = 0; b < n; ++b)
      if (b != a && t.s[b].x == t.s[a].z && t.s[b].y == t.s[a].w) {
        if (next[a] >= 0) return false;
        next[a] = b;
      }
    if (next[a] >= 0) prevc[next[a]] += 1;
  }
  int heads = 0, head = 0;
  for (int a = 0; a < n; ++a) {
    if (prevc[a] > 1) return false;
    if (prevc[a] == 0) {
      heads += 1;
      head = a;
    }
  }
  if (heads > 1) return false;
  int order[8], len = 0;
  {
    int a = heads == 1 ? head : 0;
    for (int k = 0; k < n && a >= 0; ++k) {
      order[len] = a;
      len += 1;
      a = next[a];
      if (a == order[0]) break;
    }
  }
  if (len != n) return false;
  const bool closed = heads == 0;
  for (int k = 0; k + (closed ? 0 : 1) < n; ++k) {
    Edge a = edge_of(t.s[order[k]]), b = edge_of(t.s[order[(k + 1) % n]]);
    if (a.ex < Xp0 || a.ex > Xp1 || a.ey < Yp0 || a.ey > Yp1) return false;
    int64_t ux = a.ex - a.sx, uy = a.ey - a.sy, vx = b.ex - b.sx, vy = b.ey - b.sy;
    if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) return false;
  }
  for (int k = 0; k < n; ++k)
    for (int l = k + 2; l < n; ++l) {
      if (closed && k == 0 && l == n - 1) continue;
      if (touch(edge_of(t.s[order[k]]), edge_of(t.s[order[l]]))) return false;
    }
  return true;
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

[shader("compute")]
[numthreads(256, 1, 1)]
void g2_fine(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // the frame runs again
  const uint TX = cU(C_TX), W = cU(C_W), H = cU(C_H);
  const uint t = gid.x, tx = t % TX, ty = t / TX;
  const uint base = gWork[at(R_TOFF, 1u, t, 0u)];
  const uint n = gWork[at(R_TOFF, 1u, t + 1u, 0u)] - base;
  if (lid == 0u) {
    gWork[at(R_TCNT, 1u, t, 0u)] = 0u;
    sCut = 0u;
  }
  if (lid < 64u) {
    sSX[lid] = cI(C_SXQ + lid);
    sSY[lid] = cI(C_SYQ + lid);
  }
  if (n > uint(G2_MAX_ENT)) {  // beyond the stage's capacity: keep the path tiles clean, report, write nothing
    for (uint i = lid; i < n && i < regCap(R_ENT); i += 256u) {
      uint pt = gWork[at(R_ENT, G2_ENT_WORDS, base + i, 1u)];
      gWork[at(R_PT, G2_PT_WORDS, pt, 0u)] = 0u;
      gWork[at(R_PT, G2_PT_WORDS, pt, 1u)] = 0u;
    }
    if (lid == 0u) error(E_ENTRIES);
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
  GroupMemoryBarrierWithGroupSync();
  const uint cut = sCut;
  const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
  for (uint s = cut + lid; s < n; s += 256u) {  // K: the backdrop less what the in-list segments give at (L, top)
    uint cnt = sCnt[s];
    if (cnt == 0u) continue;
    int K = sK[s];
    for (uint j = 0u; j < cnt; ++j) {
      Edge e = seg_at(sBase[s] + j);
      if (in_rows(e, top) && right_of(e, L, top)) K -= e.dir;
    }
    sK[s] = K;
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid == 0u) {
    InterlockedAdd(gCtr[K_STAT + S_CULLED], cut);
    InterlockedMax(gCtr[K_STAT + S_MAXENT], n - cut);
  }

  const uint px = tx * 16u + (lid & 15u), py = ty * 16u + (lid >> 4);
  if (px >= W || py >= H) return;
  const int64_t Xp0 = int64_t(px) * 256, Yp0 = int64_t(py) * 256, Xp1 = Xp0 + 256, Yp1 = Yp0 + 256;
  uint pos[4];
  for (uint j = 0u; j < 4u; ++j) pos[j] = cU(C_POS + j);

  bool complex = false, seen = false;
  uint4 sc = uint4(0u, 0u, 0u, 0u);
  Frags fr;
  fr.reset();
  fr.overflows = 0u;
  float tr[4] = {1.0f, 1.0f, 1.0f, 1.0f};
  uint s = cut;
  for (uint guard = 0u; guard < 2u * uint(G2_MAX_ENT) + 2u && s < n; ++guard) {
    const uint d = sDraw[s], db = d * G2_DRAW_WORDS;
    const uint flags = gDraws[db + 11u], rule = flags & 1u;
    const bool opaque = (flags & 2u) != 0u;
    const uint4 fx = uint4(gDraws[db + 12u], gDraws[db + 13u], gDraws[db + 14u], gDraws[db + 15u]);
    const float alpha = asfloat(gDraws[db + 10u]);
    const uint cnt = sCnt[s];
    uint cov = 65536u, bits = 15u;
    uint2 M = uint2(0xffffffffu, 0xffffffffu);
    bool mask = false, touching = false;
    if (cnt > 0u) {
      // one pass: the winding at the pixel's corner (the tile form), and the segments meeting the pixel
      const int K = sK[s];
      int64_t Wc = K;
      Touch tc;
      tc.n = 0u;
      for (uint j = 0u; j < cnt; ++j) {
        int4 r = raw_at(sBase[s] + j);
        Edge e = edge_of(r);
        if (e.dir != 0 && in_rows(e, Yp0) && right_of(e, Xp0, Yp0)) Wc += e.dir;
        Wc += corr(e, L, top, Yp0);
        if (meets(e, Xp0, Xp1, Yp0, Yp1)) {
          if (tc.n < 8u) tc.s[tc.n] = r;
          tc.n += 1u;
        }
      }
      touching = tc.n > 0u;
      if (touching && !complex) {
        if (seen) {  // the second entry meeting the pixel: the pixel is complex; start again
          complex = true;
          sc = uint4(0u, 0u, 0u, 0u);
          fr.reset();
          fr.overflows = 0u;
          for (uint j = 0u; j < 4u; ++j) tr[j] = 1.0f;
          s = cut;
          continue;
        }
        seen = true;
      }
      if (!touching) {
        bool c = cover(Wc, rule);
        cov = c ? 65536u : 0u;
        bits = c ? 15u : 0u;
        M = c ? uint2(0xffffffffu, 0xffffffffu) : uint2(0u, 0u);
      } else if (tc.n <= 8u) {
        // the pixel form: K_p, then the touching segments alone
        int64_t Kp = Wc;
        for (uint i = 0u; i < tc.n; ++i) {
          Edge e = edge_of(tc.s[i]);
          if (e.dir != 0 && in_rows(e, Yp0) && right_of(e, Xp0, Yp0)) Kp -= e.dir;
        }
        bool analytic = !complex && single_arc(tc, Xp0, Yp0, Xp1, Yp1);
        if (analytic) {
          int64_t A = Kp * 65536;
          for (uint i = 0u; i < tc.n; ++i) {
            Edge e = edge_of(tc.s[i]);
            A += corr_area(e, Xp0, Yp0, Yp1) + part(e, Xp0, Yp0, Xp1, Yp1);
          }
          cov = cov_of(A, rule);
          bits = 0u;
          for (uint j = 0u; j < 4u; ++j) {
            int64_t X = Xp0 + sSX[pos[j]], Y = Yp0 + sSY[pos[j]], w = Kp;
            for (uint i = 0u; i < tc.n; ++i) {
              Edge e = edge_of(tc.s[i]);
              if (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) w += e.dir;
              w += corr(e, Xp0, Yp0, Y);
            }
            if (cover(w, rule)) bits |= 1u << j;
          }
        } else {
          mask = true;
          M = uint2(0u, 0u);
          for (uint k = 0u; k < 64u; ++k) {
            int64_t X = Xp0 + sSX[k], Y = Yp0 + sSY[k], w = Kp;
            for (uint i = 0u; i < tc.n; ++i) {
              Edge e = edge_of(tc.s[i]);
              if (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) w += e.dir;
              w += corr(e, Xp0, Yp0, Y);
            }
            if (cover(w, rule)) M[k >> 5] |= 1u << (k & 31u);
          }
        }
      } else {  // more than 8 segments meet the pixel: every sample over all the entry's segments (the tile form)
        mask = true;
        M = uint2(0u, 0u);
        for (uint k = 0u; k < 64u; ++k) {
          int64_t X = Xp0 + sSX[k], Y = Yp0 + sSY[k], w = K;
          for (uint j = 0u; j < cnt; ++j) {
            Edge e = seg_at(sBase[s] + j);
            if (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) w += e.dir;
            w += corr(e, L, top, Y);
          }
          if (cover(w, rule)) M[k >> 5] |= 1u << (k & 31u);
        }
      }
      if (mask) {
        cov = popc2(M) * 1024u;
        bits = 0u;
        for (uint j = 0u; j < 4u; ++j) bits |= ((M[pos[j] >> 5] >> (pos[j] & 31u)) & 1u) << j;
      }
    }
    if (complex) {
      if (mask) fr.apply_mask(M, fx, opaque);
      else if (cov != 0u) fr.apply_all(fx, opaque);
    } else if (cov != 0u) {
      uint4 cc = scale_fixed(fx, cov);
      sc = (opaque && cov >= 65536u) ? cc : over(sc, cc);
    }
    for (uint j = 0u; j < 4u; ++j)
      if (((bits >> j) & 1u) != 0u) tr[j] = tr[j] * (1.0f - alpha);
    s += 1u;
  }
  uint4 c = complex ? fr.mean() : sc;
  {  // statistics, one atomic a subgroup
    uint nc = countbits(WaveActiveBallot(complex).x), no = WaveActiveSum(complex ? fr.overflows : 0u);
    if (WaveIsFirstLane()) {
      if (nc != 0u) InterlockedAdd(gCtr[K_STAT + S_COMPLEX], nc);
      if (no != 0u) InterlockedAdd(gCtr[K_STAT + S_OVERFLOWS], no);
    }
  }
  const float k = 1.0f - float(c.w) * 5.9604644775390625e-08f;  // 2^-24
  uint o = 0u;
  for (uint i = 0u; i < 4u; ++i) o |= q8(float(c[i]) * 5.9604644775390625e-08f + k * cF(C_BG + i)) << (8u * i);
  const uint p = py * W + px;
  gOut[p] = o;
  if ((cU(C_FLAGS) & F_BS) != 0u) {
    uint h0 = to_half(1.0f - tr[0]), h1 = to_half(1.0f - tr[1]), h2 = to_half(1.0f - tr[2]), h3 = to_half(1.0f - tr[3]);
    gBs[2u * p] = h0 | (h1 << 16);
    gBs[2u * p + 1u] = h2 | (h3 << 16);
  }
}
