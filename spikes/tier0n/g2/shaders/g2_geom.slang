// G2's geometry passes (model.cpp, steps 1-3, and the tile lists): P0 draws, P1 prep, P2 count, P3 rows, P4 scan,
// P5 place.
//   P0 (a thread per draw): its tiles (the path's local bounds through the transform, grown by the margin), its
//      verbs, path tiles and tile rows; its entry hash.
//   P1 (one group): those counts scanned to bases; the counters reset; the indirect arguments.
//   P2 (a thread per verb): production's flatten of the verb (G1's per-verb form of curve::flatten), FXP's grid (cut
//      and snap), and per snapped segment: a count in every path tile whose closed box it meets, and a backdrop
//      delta at every tile row top line it crosses (atomics: integer sums, so the order is free).
//   P3 (a thread per draw tile row): the backdrop by a prefix along the row (the deltas zeroed for the next frame);
//      each non-empty path tile (segments, or none and a covering winding) counted into its tile; the row's segment
//      slots allocated.
//   P4 (one group): tiles' entry offsets.
//   P5 (a thread per row, then per verb): entries placed in their tiles; every (segment, path tile) incidence
//      written to its path tile's slots (the flatten run again). Slot order is free: the fine stage sorts entries
//      by draw and sums over segments in integers.
#include "g2_common.slang"

// ---------------------------------------------------------------- P1
groupshared uint sWave[32 * 3];
groupshared uint sTot[3];

// exclusive scan of three components over the 1024 threads of a group (subgroups of 32)
uint3 group_exclusive3(uint3 v, uint lid, out uint3 total) {
  uint3 pre = uint3(WavePrefixSum(v.x), WavePrefixSum(v.y), WavePrefixSum(v.z));
  uint3 ws = uint3(WaveActiveSum(v.x), WaveActiveSum(v.y), WaveActiveSum(v.z));
  uint w = lid / 32u;
  if (WaveIsFirstLane()) {
    sWave[w] = ws.x;
    sWave[32u + w] = ws.y;
    sWave[64u + w] = ws.z;
  }
  GroupMemoryBarrierWithGroupSync();
  if (lid < 32u) {
    uint3 x = uint3(sWave[lid], sWave[32u + lid], sWave[64u + lid]);
    uint3 p = uint3(WavePrefixSum(x.x), WavePrefixSum(x.y), WavePrefixSum(x.z));
    uint3 t = uint3(WaveActiveSum(x.x), WaveActiveSum(x.y), WaveActiveSum(x.z));
    sWave[lid] = p.x;
    sWave[32u + lid] = p.y;
    sWave[64u + lid] = p.z;
    if (lid == 0u) {
      sTot[0] = t.x;
      sTot[1] = t.y;
      sTot[2] = t.z;
    }
  }
  GroupMemoryBarrierWithGroupSync();
  uint3 r = pre + uint3(sWave[w], sWave[32u + w], sWave[64u + w]);
  total = uint3(sTot[0], sTot[1], sTot[2]);
  return r;
}

int tile_of(float v, int n) {  // floor(v / 16), clamped to [-1, n]
  float t = floor(v * 0.0625f);
  if (!(t >= 0.0f)) return -1;
  if (t >= float(n)) return n;
  return int(t);
}

void set_args(uint set, uint n) {
  gCtr[K_ARGS + 4u * set] = (n + 63u) / 64u;
  gCtr[K_ARGS + 4u * set + 1u] = 1u;
  gCtr[K_ARGS + 4u * set + 2u] = 1u;
}

// P0 (a thread per draw): its tiles (the path's local bounds through the transform, grown by the margin); its
// verbs, path tiles and tile rows (DRAWX words 4-6, P1 turns them into bases); its entry hash
[shader("compute")]
[numthreads(64, 1, 1)]
void g2_draws(uint3 tid : SV_DispatchThreadID) {
  const uint d = tid.x;
  if (d >= cU(C_ND)) return;
  const int TX = cI(C_TX), TY = cI(C_TY);
  uint db = d * G2_DRAW_WORDS, path = gDraws[db];
  float m[6];
  for (uint k = 0u; k < 6u; ++k) m[k] = asfloat(gDraws[db + 1u + k]);
  uint pb = path * G2_PATH_WORDS;
  float lx0 = asfloat(gPaths[pb + 4u]), ly0 = asfloat(gPaths[pb + 5u]);
  float lx1 = asfloat(gPaths[pb + 6u]), ly1 = asfloat(gPaths[pb + 7u]);
  float2 c0 = affine_apply(m, float2(lx0, ly0)), c1 = affine_apply(m, float2(lx1, ly0));
  float2 c2 = affine_apply(m, float2(lx0, ly1)), c3 = affine_apply(m, float2(lx1, ly1));
  float x0 = fminp(fminp(c0.x, c1.x), fminp(c2.x, c3.x)), x1 = fmaxp(fmaxp(c0.x, c1.x), fmaxp(c2.x, c3.x));
  float y0 = fminp(fminp(c0.y, c1.y), fminp(c2.y, c3.y)), y1 = fmaxp(fmaxp(c0.y, c1.y), fmaxp(c2.y, c3.y));
  float mag = fmaxp(fmaxp(fmaxp(abs(x0), abs(x1)), fmaxp(abs(y0), abs(y1))), fmaxp(abs(m[4]), abs(m[5])));
  float margin = 1.0f + mag * 1.52587890625e-05f;  // 2^-16
  int ta = tile_of(x0 - margin, TX), tb = tile_of(x1 + margin, TX);
  int tc = tile_of(y0 - margin, TY), te = tile_of(y1 + margin, TY);
  int tx0 = max(ta, 0), tx1 = min(tb, TX - 1), ty0 = max(tc, 0), ty1 = min(te, TY - 1);
  uint bw = 0u, bh = 0u, nv = 0u;
  if (tx0 <= tx1 && ty0 <= ty1) {
    bw = uint(tx1 - tx0 + 1);
    bh = uint(ty1 - ty0 + 1);
    nv = gPaths[pb + 1u];
  } else {
    tx0 = 0;
    ty0 = 0;
  }
  uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
  gWork[xb] = uint(tx0);
  gWork[xb + 1u] = uint(ty0);
  gWork[xb + 2u] = bw;
  gWork[xb + 3u] = bh;
  gWork[xb + 4u] = nv;
  gWork[xb + 5u] = bw * bh;
  gWork[xb + 6u] = bh;
  gWork[xb + 7u] = 0u;
  // the entry hash: 4 independent 32-bit lanes over the draw's index and record (path, transform, colour, rule)
  uint4 h = uint4(hash_lane(0u, d), hash_lane(1u, d), hash_lane(2u, d), hash_lane(3u, d));
  for (uint w = 0u; w < 12u; ++w) {
    const uint v = gDraws[db + w];
    h = uint4(hash_step(h.x, v), hash_step(h.y, v), hash_step(h.z, v), hash_step(h.w, v));
  }
  gWork[xb + 8u] = hash_final(h.x);
  gWork[xb + 9u] = hash_final(h.y);
  gWork[xb + 10u] = hash_final(h.z);
  gWork[xb + 11u] = hash_final(h.w);
}

// P1 (one group): the counters reset; the draws' counts scanned to bases, 4096 draws a step (each thread 4
// consecutive ones); the totals and the indirect arguments
[shader("compute")]
[numthreads(1024, 1, 1)]
void g2_prep(uint lid : SV_GroupIndex) {
  if (lid < uint(CTR_WORDS)) gCtr[lid] = 0u;  // nothing reads the counters before the barrier below
  AllMemoryBarrierWithGroupSync();
  const uint nd = cU(C_ND);
  uint3 carry = uint3(0u, 0u, 0u);
  for (uint c0 = 0u; c0 < nd; c0 += 4096u) {  // the bound is a constant: every thread runs every step
    const uint d0 = c0 + 4u * lid;
    uint3 v[4];
    uint3 sum = uint3(0u, 0u, 0u);
    for (uint k = 0u; k < 4u; ++k) {
      v[k] = uint3(0u, 0u, 0u);
      if (d0 + k < nd) {
        uint xb = at(R_DRAWX, G2_DX_WORDS, d0 + k, 4u);
        v[k] = uint3(gWork[xb], gWork[xb + 1u], gWork[xb + 2u]);
      }
      sum += v[k];
    }
    uint3 total;
    uint3 base = carry + group_exclusive3(sum, lid, total);
    for (uint k = 0u; k < 4u; ++k) {
      if (d0 + k < nd) {
        uint xb = at(R_DRAWX, G2_DX_WORDS, d0 + k, 4u);
        gWork[xb] = base.x;
        gWork[xb + 1u] = base.y;
        gWork[xb + 2u] = base.z;
      }
      base += v[k];
    }
    carry += total;
    GroupMemoryBarrierWithGroupSync();  // the next step's scan rewrites the shared words this one read
  }
  if (lid == 0u) {
    const uint3 total = carry;
    gCtr[K_NVERBS] = total.x;
    gCtr[K_NPT] = total.y;
    gCtr[K_NROWS] = total.z;
    bool over = total.y > regCap(R_PT);
    if (over) overflow(R_PT, total.y);
    set_args(A_P2, over ? 0u : total.x);
    set_args(A_P3, over ? 0u : total.z);
    set_args(A_P5, over ? 0u : total.x + total.z);
  }
}

// the draw whose records (base word `word` of DRAWX, ascending) hold record g: the last base <= g
uint draw_of(uint g, uint word) {
  uint lo = 0u, hi = cU(C_ND) - 1u;
  [MaxIters(32)] for (uint it = 0u; it < 32u && lo < hi; ++it) {
    uint mid = (lo + hi + 1u) >> 1;
    if (gWork[at(R_DRAWX, G2_DX_WORDS, mid, word)] <= g) lo = mid;
    else hi = mid - 1u;
  }
  return lo;
}

// ---------------------------------------------------------------- FXP's grid (g1_fxp.slang, strips_fxp.cpp)
// nearbyint (ties to even, the sign of zero kept) of v
float rne(float v) {
  float f = floor(v), d = v - f;
  float r = d > 0.5f ? f + 1.0f : (d < 0.5f ? f : ((f - 2.0f * floor(0.5f * f)) == 0.0f ? f : f + 1.0f));
  if (r == 0.0f) r = asfloat(asuint(v) & 0x80000000u);
  return r;
}
float4 bandO() { return float4(cF(C_BANDO), cF(C_BANDO + 1u), cF(C_BANDO + 2u), cF(C_BANDO + 3u)); }
float4 bandI() { return float4(cF(C_BANDI), cF(C_BANDI + 1u), cF(C_BANDI + 2u), cF(C_BANDI + 3u)); }
bool in_o(float4 o, float x, float y) { return x >= o.x && x <= o.z && y >= o.y && y <= o.w; }

static const uint kClipOut = 0u, kClipDrop = 1u, kClipSplit = 2u;
static const uint kClipDepth = 400u;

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

// ---------------------------------------------------------------- binning one snapped segment
static const uint kModeCount = 0u, kModePlace = 1u;
static const int64_t kTG = 4096;  // grid units a tile

struct Bin {
  uint mode;
  int tx0, ty0, bw, bh;
  uint ptb;
  bool failed;

  uint pt_word(int r, int c, uint w) { return at(R_PT, G2_PT_WORDS, ptb + uint((r - ty0) * bw + (c - tx0)), w); }

  [mutating] void grid_segment(int4 s) {
    Edge e = edge_of(s);
    const int64_t ymin = e.yt, ymax = e.yt + e.dy;
    const int TY = cI(C_TY), TX = cI(C_TX);
    const int rlast = ty0 + bh - 1, clast = tx0 + bw - 1;
    int r0 = int(max(fdiv(ymin, kTG), int64_t(ty0))), r1 = int(min(fdiv(ymax, kTG), int64_t(rlast)));
    for (int r = r0; r <= r1 && r < TY; ++r) {
      int64_t lo, hi, den;
      if (!x_in_band(e, int64_t(r) * kTG, int64_t(r + 1) * kTG, lo, hi, den)) continue;
      int c0 = int(max(fdiv(lo, den * kTG), int64_t(tx0)));
      int c1 = int(min(fdiv(hi, den * kTG), int64_t(clast)));
      for (int c = c0; c <= c1 && c < TX; ++c) {
        if (mode == kModeCount) {
          InterlockedAdd(gWork[pt_word(r, c, 0u)], 1u);
        } else {
          uint slot;
          InterlockedAdd(gWork[pt_word(r, c, 1u)], 1u, slot);
          slot += gWork[pt_word(r, c, 3u)];
          if (slot < regCap(R_SEGT)) {
            uint sb = at(R_SEGT, G2_SEG_WORDS, slot, 0u);
            gWork[sb] = uint(s.x);
            gWork[sb + 1u] = uint(s.y);
            gWork[sb + 2u] = uint(s.z);
            gWork[sb + 3u] = uint(s.w);
          } else {
            overflow(R_SEGT, slot + 1u);
          }
        }
      }
    }
    if (mode != kModeCount || e.dy <= 0) return;
    int q0 = int(max(fdiv(ymin + kTG - 1, kTG), int64_t(ty0)));
    int q1 = int(min(fdiv(ymax - 1, kTG), int64_t(rlast)));
    for (int r = q0; r <= q1 && r < TY; ++r) {
      int64_t top = int64_t(r) * kTG;
      int64_t Q = e.xt * e.dy + (top - e.yt) * e.dx;
      int64_t t = fdiv(Q, e.dy * kTG) + 1;
      if (t < int64_t(tx0)) t = int64_t(tx0);
      if (t > int64_t(clast)) continue;
      InterlockedAdd(gWork[pt_word(r, int(t), 1u)], uint(e.dir));
    }
  }

  // FXP's clip of a flattened segment (strips_fxp.cpp clip, walked without a stack as g1_fxp.slang does), each part
  // snapped and binned
  [mutating] void float_segment(float4 g) {
    float4 os;
    uint c = clip_node(g, 0u, os);
    if (c != kClipSplit) {
      if (c == kClipOut) out_part(os);
      return;
    }
    uint bits[13];
    for (uint i = 0u; i < 13u; ++i) bits[i] = 0u;
    uint d = 1u;
    for (uint guard = 0u; guard < (1u << 16); ++guard) {
      float4 s = g;
      for (uint i = 0u; i < d && i < 416u; ++i) {
        float mx = 0.5f * s.x + 0.5f * s.z, my = 0.5f * s.y + 0.5f * s.w;
        s = ((bits[i >> 5] >> (i & 31u)) & 1u) == 0u ? float4(s.x, s.y, mx, my) : float4(mx, my, s.z, s.w);
      }
      c = clip_node(s, d, os);
      if (c == kClipSplit) {
        bits[d >> 5] &= ~(1u << (d & 31u));
        d += 1u;
        continue;
      }
      if (c == kClipOut) out_part(os);
      while (d > 0u && ((bits[(d - 1u) >> 5] >> ((d - 1u) & 31u)) & 1u) == 1u) d -= 1u;
      if (d == 0u) return;
      bits[(d - 1u) >> 5] |= 1u << ((d - 1u) & 31u);
    }
    failed = true;
    error(E_CLIP);
  }

  [mutating] void out_part(float4 g) {
    float X0 = rne(g.x * 256.0f), Y0 = rne(g.y * 256.0f), X1 = rne(g.z * 256.0f), Y1 = rne(g.w * 256.0f);
    if (X0 == X1 && Y0 == Y1) return;
    grid_segment(int4(int(X0), int(Y0), int(X1), int(Y1)));
  }
};

// ---------------------------------------------------------------- production's flatten, per verb (g1_flatten.slang)
static const uint kMaxCurveSteps = 4096u;
static const uint kMaxCurveSegments = 1u << 22;
static const uint kMaxDepth = 160u;

struct Curve {
  float2 q[4];
};

bool finite2(float2 p) { return !(isnan(p.x) || isinf(p.x) || isnan(p.y) || isinf(p.y)); }

float curve_steps(Curve c, uint npts, float tol) {
  for (uint i = 0u; i < npts; ++i)
    if (!finite2(c.q[i])) return asfloat(0x7fc00000u);
  float v;
  if (npts == 3u) {
    float dx = (c.q[0].x - 2.0f * c.q[1].x) + c.q[2].x, dy = (c.q[0].y - 2.0f * c.q[1].y) + c.q[2].y;
    v = sqrt_rn(div_rn(sqrt_rn(dx * dx + dy * dy) * 0.25f, tol));
  } else {
    float ax = (c.q[0].x - 2.0f * c.q[1].x) + c.q[2].x, ay = (c.q[0].y - 2.0f * c.q[1].y) + c.q[2].y;
    float bx = (c.q[1].x - 2.0f * c.q[2].x) + c.q[3].x, by = (c.q[1].y - 2.0f * c.q[2].y) + c.q[3].y;
    float m = sqrt_rn(fmaxp(ax * ax + ay * ay, bx * bx + by * by));
    v = sqrt_rn(div_rn(m * 0.75f, tol));
  }
  return max(1.0f, ceil(v));
}

float2 eval_curve(Curve c, uint npts, float t) {
  float mt = 1.0f - t;
  if (npts == 3u) {
    float a = mt * mt, b = (2.0f * mt) * t, cc = t * t;
    return float2((a * c.q[0].x + b * c.q[1].x) + cc * c.q[2].x, (a * c.q[0].y + b * c.q[1].y) + cc * c.q[2].y);
  }
  float a = (mt * mt) * mt, b = ((3.0f * mt) * mt) * t, cc = ((3.0f * mt) * t) * t, d = (t * t) * t;
  return float2(((a * c.q[0].x + b * c.q[1].x) + cc * c.q[2].x) + d * c.q[3].x,
                ((a * c.q[0].y + b * c.q[1].y) + cc * c.q[2].y) + d * c.q[3].y);
}

float2 midp(float2 a, float2 b) { return float2(0.5f * a.x + 0.5f * b.x, 0.5f * a.y + 0.5f * b.y); }

Curve half_of(Curve q, uint npts, uint right) {
  Curve r;
  if (npts == 3u) {
    float2 m01 = midp(q.q[0], q.q[1]), m12 = midp(q.q[1], q.q[2]), c = midp(m01, m12);
    if (right == 0u) { r.q[0] = q.q[0]; r.q[1] = m01; r.q[2] = c; }
    else { r.q[0] = c; r.q[1] = m12; r.q[2] = q.q[2]; }
    r.q[3] = float2(0.0, 0.0);
  } else {
    float2 m01 = midp(q.q[0], q.q[1]), m12 = midp(q.q[1], q.q[2]), m23 = midp(q.q[2], q.q[3]);
    float2 m012 = midp(m01, m12), m123 = midp(m12, m23), c = midp(m012, m123);
    if (right == 0u) { r.q[0] = q.q[0]; r.q[1] = m01; r.q[2] = m012; r.q[3] = c; }
    else { r.q[0] = c; r.q[1] = m123; r.q[2] = m23; r.q[3] = q.q[3]; }
  }
  return r;
}

bool outside_view(Curve q, uint npts) {
  float vx0 = -1.0, vy0 = -1.0, vx1 = float(cU(C_WA) + 1u), vy1 = float(cU(C_HA) + 1u);
  bool l = true, r = true, t = true, b = true;
  for (uint i = 0u; i < npts; ++i) {
    l = l && q.q[i].x < vx0;
    r = r && q.q[i].x > vx1;
    t = t && q.q[i].y < vy0;
    b = b && q.q[i].y > vy1;
  }
  return l || r || t || b;
}

bool lessp(float2 a, float2 b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }

// flatten's line() targets: a segment from the point before unless equal (the zero-length drop)
struct Emit {
  Bin bin;
  float2 cur;
  bool failed;

  [mutating] void line(float2 p) {
    if (!(p.x == cur.x && p.y == cur.y)) bin.float_segment(float4(cur.x, cur.y, p.x, p.y));
    cur = p;
  }

  [mutating] void curve(Curve cp, uint npts, float tol) {
    bool rev = false;
    for (uint i = 0u; i < npts; ++i) {
      float2 f = cp.q[i], r = cp.q[npts - 1u - i];
      if (lessp(r, f)) { rev = true; break; }
      if (lessp(f, r)) break;
    }
    Curve root;
    for (uint i = 0u; i < npts; ++i) root.q[i] = cp.q[rev ? npts - 1u - i : i];
    if (npts == 3u) root.q[3] = float2(0.0, 0.0);
    uint first = rev ? 1u : 0u, second = rev ? 0u : 1u;
    uint bits[5] = {0u, 0u, 0u, 0u, 0u};
    uint depth = 0u;
    uint total = 1u;
    [MaxIters(1u << 24)] for (uint guard = 0u; guard < (1u << 24); ++guard) {
      Curve q = root;
      for (uint l = 0u; l < depth && l < kMaxDepth; ++l) q = half_of(q, npts, (bits[l >> 5] >> (l & 31u)) & 1u);
      bool leaf = true;
      uint k = 0u;
      if (!outside_view(q, npts)) {
        float n2 = curve_steps(q, npts, tol);
        if (isnan(n2)) { error(E_NONFINITE); failed = true; return; }
        if (depth >= kMaxDepth) { error(E_CURVE); failed = true; return; }
        if (n2 <= float(kMaxCurveSteps)) {
          if (total + uint(n2) > kMaxCurveSegments) { error(E_CURVE); failed = true; return; }
          k = uint(n2);
        } else {
          leaf = false;
        }
      }
      if (!leaf) {
        uint w = depth >> 5, b = depth & 31u;
        bits[w] = (bits[w] & ~(1u << b)) | (first << b);
        depth += 1u;
        continue;
      }
      if (k == 0u) {
        line(rev ? q.q[0] : q.q[npts - 1u]);
        total += 1u;
      } else if (!rev) {
        for (uint i = 1u; i < k && i < kMaxCurveSteps; ++i) line(eval_curve(q, npts, div_rn(float(i), float(k))));
        line(q.q[npts - 1u]);
        total += k;
      } else {
        for (uint i = k - 1u; i >= 1u && i < kMaxCurveSteps; --i) line(eval_curve(q, npts, div_rn(float(i), float(k))));
        line(q.q[0]);
        total += k;
      }
      while (depth > 0u && ((bits[(depth - 1u) >> 5] >> ((depth - 1u) & 31u)) & 1u) == second) depth -= 1u;
      if (depth == 0u) break;
      uint w = (depth - 1u) >> 5, b = (depth - 1u) & 31u;
      bits[w] = (bits[w] & ~(1u << b)) | (second << b);
    }
    cur = cp.q[npts - 1u];
  }
};

static const uint kMove = 0u, kLine = 1u, kQuad = 2u, kCubic = 3u, kClose = 4u;

// verb g (of the frame's drawn draws, in draw order) through mode
void run_verb(uint g, uint mode) {
  uint d = draw_of(g, 4u);
  uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
  uint db = d * G2_DRAW_WORDS, path = gDraws[db];
  float m[6];
  for (uint k = 0u; k < 6u; ++k) m[k] = asfloat(gDraws[db + 1u + k]);
  uint pb = path * G2_PATH_WORDS;
  uint vo = gPaths[pb], po = gPaths[pb + 2u];
  uint v = g - gWork[xb + 4u];
  uint vb = (vo + v) * G2_VERB_WORDS;
  uint w0 = gVerbs[vb], pl = gVerbs[vb + 1u], cs = gVerbs[vb + 2u];
  uint verb = w0 & 7u;
  bool after = (w0 & 8u) != 0u, last = (w0 & 16u) != 0u;
  Emit e;
  e.bin.mode = mode;
  e.bin.tx0 = int(gWork[xb]);
  e.bin.ty0 = int(gWork[xb + 1u]);
  e.bin.bw = int(gWork[xb + 2u]);
  e.bin.bh = int(gWork[xb + 3u]);
  e.bin.ptb = gWork[xb + 5u];
  e.bin.failed = false;
  e.failed = false;
  e.cur = float2(0.0, 0.0);
  const float tol = cF(C_TOL);
#define G2_POINT(l) affine_apply(m, float2(asfloat(gPoints[2u * (po + (l))]), asfloat(gPoints[2u * (po + (l)) + 1u])))
  if (verb == kMove || verb == kClose) {
    if (after) {
      e.cur = G2_POINT(pl - 1u);
      e.line(G2_POINT(cs));
    }
    return;
  }
  e.cur = G2_POINT(pl - 1u);
  if (verb == kLine) {
    e.line(G2_POINT(pl));
  } else {
    uint np = verb == kQuad ? 3u : 4u;
    Curve cp;
    cp.q[0] = e.cur;
    cp.q[3] = float2(0.0, 0.0);
    for (uint k = 1u; k < np; ++k) cp.q[k] = G2_POINT(pl + k - 1u);
    e.curve(cp, np, tol);
    if (e.failed) return;
  }
  if (last) e.line(G2_POINT(cs));
#undef G2_POINT
}

// ---------------------------------------------------------------- P2
[shader("compute")]
[numthreads(64, 1, 1)]
void g2_count(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  if (tid.x >= gCtr[K_NVERBS]) return;
  run_verb(tid.x, kModeCount);
}

// ---------------------------------------------------------------- P3
[shader("compute")]
[numthreads(64, 1, 1)]
void g2_rows(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  const uint g = tid.x;
  const bool live = g < gCtr[K_NROWS];
  const int TX = cI(C_TX);
  uint d = 0u, xb = 0u, ptb = 0u, rule = 0u;
  int tx0 = 0, ty0 = 0, bw = 0, r = 0;
  if (live) {
    d = draw_of(g, 6u);
    xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
    tx0 = int(gWork[xb]);
    ty0 = int(gWork[xb + 1u]);
    bw = int(gWork[xb + 2u]);
    r = int(g - gWork[xb + 6u]);
    ptb = gWork[xb + 5u] + uint(r * bw);
    rule = gDraws[d * G2_DRAW_WORDS + 11u] & 1u;
  }
  uint segs = 0u;
  int acc = 0;
  for (int c = 0; c < bw && c < TX; ++c) {
    uint pw = at(R_PT, G2_PT_WORDS, ptb + uint(c), 0u);
    acc += int(gWork[pw + 1u]);
    gWork[pw + 1u] = 0u;
    gWork[pw + 2u] = uint(acc);
    uint cnt = gWork[pw];
    if (cnt > 0u || cover(int64_t(acc), rule)) {
      uint tile = uint(ty0 + r) * uint(TX) + uint(tx0 + c);
      InterlockedAdd(gWork[at(R_TCNT, 1u, tile, 0u)], 1u);
    }
    segs += cnt;
  }
  uint pre = WavePrefixSum(segs), tot = WaveActiveSum(segs);
  uint base = 0u;
  if (WaveIsFirstLane()) InterlockedAdd(gCtr[K_NSEG], tot, base);
  base = WaveReadLaneFirst(base) + pre;
  if (!live) return;
  if (base + segs > regCap(R_SEGT)) {
    overflow(R_SEGT, base + segs);
    return;
  }
  for (int c = 0; c < bw && c < TX; ++c) {
    uint pw = at(R_PT, G2_PT_WORDS, ptb + uint(c), 0u);
    uint cnt = gWork[pw];
    if (cnt > 0u) {
      gWork[pw + 3u] = base;
      base += cnt;
    }
  }
}

// ---------------------------------------------------------------- P4
[shader("compute")]
[numthreads(1024, 1, 1)]
void g2_scan(uint lid : SV_GroupIndex) {
  if (overflowed()) return;  // uniform: nothing in this pass writes the flag before its barriers
  const uint n = cU(C_TX) * cU(C_TY);
  uint carry = 0u;
  for (uint c0 = 0u; c0 < n; c0 += 4096u) {  // 4096 tiles a step, each thread 4 consecutive ones
    const uint i0 = c0 + 4u * lid;
    uint v[4];
    uint s = 0u;
    for (uint k = 0u; k < 4u; ++k) {
      v[k] = i0 + k < n ? gWork[at(R_TCNT, 1u, i0 + k, 0u)] : 0u;
      s += v[k];
    }
    uint3 total;
    uint o = carry + group_exclusive3(uint3(s, 0u, 0u), lid, total).x;
    for (uint k = 0u; k < 4u; ++k) {
      if (i0 + k < n) {
        gWork[at(R_TOFF, 1u, i0 + k, 0u)] = o;
        gWork[at(R_TCNT, 1u, i0 + k, 0u)] = 0u;
      }
      o += v[k];
    }
    carry += total.x;
    GroupMemoryBarrierWithGroupSync();
  }
  if (lid == 0u) {
    gWork[at(R_TOFF, 1u, n, 0u)] = carry;
    gCtr[K_NENT] = carry;
    if (carry > regCap(R_ENT)) overflow(R_ENT, carry);
  }
}

// ---------------------------------------------------------------- P5
[shader("compute")]
[numthreads(64, 1, 1)]
void g2_place(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  const uint g = tid.x, nrows = gCtr[K_NROWS];
  if (g >= nrows) {
    if (g - nrows < gCtr[K_NVERBS]) run_verb(g - nrows, kModePlace);
    return;
  }
  const int TX = cI(C_TX);
  uint d = draw_of(g, 6u);
  uint xb = at(R_DRAWX, G2_DX_WORDS, d, 0u);
  int tx0 = int(gWork[xb]), ty0 = int(gWork[xb + 1u]), bw = int(gWork[xb + 2u]);
  int r = int(g - gWork[xb + 6u]);
  uint ptb = gWork[xb + 5u] + uint(r * bw);
  uint rule = gDraws[d * G2_DRAW_WORDS + 11u] & 1u;
  for (int c = 0; c < bw && c < TX; ++c) {
    uint pw = at(R_PT, G2_PT_WORDS, ptb + uint(c), 0u);
    if (gWork[pw] > 0u || cover(int64_t(int(gWork[pw + 2u])), rule)) {
      uint tile = uint(ty0 + r) * uint(TX) + uint(tx0 + c);
      uint slot;
      InterlockedAdd(gWork[at(R_TCNT, 1u, tile, 0u)], 1u, slot);
      slot += gWork[at(R_TOFF, 1u, tile, 0u)];
      uint eb = at(R_ENT, G2_ENT_WORDS, slot, 0u);
      gWork[eb] = d;
      gWork[eb + 1u] = ptb + uint(c);
    }
  }
}
