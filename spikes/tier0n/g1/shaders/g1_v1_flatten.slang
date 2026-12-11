// G1 round one (b46c44823), kept so a stage can be switched back for bisecting (G1_V1=<stage>,...; g1.cpp).
// G1 flattening: production's curve::flatten (cpp/curve/src/flatten.cpp) per item, one thread per item, in two
// passes: `flat_count` bounds the item's segments and contours (so their bases are prefix sums and the layout is
// fixed), `flat_emit` writes them, with the item's bounds and strip rows. A curve is cut as production cuts it:
// canonical orientation, uniform steps from curve_steps, halves by de Casteljau past 4096 steps (the subdivision
// tree walked by its path bits, each node's control points recomputed from the root, so no stack), pieces wholly
// outside the view become their chord.
#include "g1_common.slang"

static const uint kMaxCurveSteps = 4096u;
static const uint kMaxCurveSegments = 1u << 22;
static const uint kMaxDepth = 160u;

struct Curve {
  float2 q[4];
};

bool finite2(float2 p) { return !(isnan(p.x) || isinf(p.x) || isnan(p.y) || isinf(p.y)); }

// curve_steps: max(1, ceil(v)); NaN for non-finite control points; may be infinite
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

// The walk's state: production's flatten() locals plus what this item's pass writes.
struct Walk {
  bool emit;
  float2 start, cur;
  bool open, counted;
  float bx0, by0, bx1, by1;  // Bounds bb
  uint nseg, ncont;          // segments and contours so far (count pass: visits and begins)
  uint seg_base, cont_base;
  bool failed;

  [mutating] void bbadd(float2 p) {
    bx0 = fminp(bx0, p.x);
    bx1 = fmaxp(bx1, p.x);
    by0 = fminp(by0, p.y);
    by1 = fmaxp(by1, p.y);
  }
  [mutating] void line(float2 p) {
    if (!emit) {
      nseg += 1u;
      cur = p;
      return;
    }
    if (!(p.x == cur.x && p.y == cur.y)) {
      if (!counted) {
        wput(R_CONT, cont_base + ncont, nseg);
        ncont += 1u;
      }
      counted = true;
      uint s = (seg_base + nseg) * 4u;
      wputf(R_SEGS, s, cur.x);
      wputf(R_SEGS, s + 1u, cur.y);
      wputf(R_SEGS, s + 2u, p.x);
      wputf(R_SEGS, s + 3u, p.y);
      nseg += 1u;
    }
    cur = p;
  }
  [mutating] void begin(float2 p) {
    start = p;
    cur = p;
    open = false;
    counted = false;
    if (!emit) ncont += 1u;
  }

  // flatten_curve + the line() calls of its points: cp[0] = cur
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
    uint first = rev ? 1u : 0u, second = rev ? 0u : 1u;  // the child visited first and second
    uint bits[5] = {0u, 0u, 0u, 0u, 0u};
    uint depth = 0u;
    uint total = 1u;  // production's `out`: q[0], then every point emitted
    [MaxIters(1u << 24)] for (uint guard = 0u; guard < (1u << 24); ++guard) {
      Curve q = root;
      for (uint l = 0u; l < depth; ++l) q = half_of(q, npts, (bits[l >> 5] >> (l & 31u)) & 1u);
      bool leaf = true;
      uint k = 0u;  // 0: chord
      if (!outside_view(q, npts)) {
        float n = curve_steps(q, npts, tol);
        if (isnan(n)) { error(E_NONFINITE); failed = true; return; }
        if (depth >= kMaxDepth) { error(E_CURVE); failed = true; return; }
        if (n <= float(kMaxCurveSteps)) {
          if (total + uint(n) > kMaxCurveSegments) { error(E_CURVE); failed = true; return; }
          k = uint(n);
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
      // the leaf's points, in the curve's own direction
      if (k == 0u) {
        line(rev ? q.q[0] : q.q[npts - 1u]);
        total += 1u;
      } else if (!emit) {
        nseg += k;  // k - 1 evaluated points and the end (or, reversed, k - 1 and the start)
        total += k;
      } else if (!rev) {
        for (uint i = 1u; i < k; ++i) line(eval_curve(q, npts, div_rn(float(i), float(k))));
        line(q.q[npts - 1u]);
        total += k;
      } else {
        for (uint i = k - 1u; i >= 1u; --i) line(eval_curve(q, npts, div_rn(float(i), float(k))));
        line(q.q[0]);
        total += k;
      }
      // the next node: up past every node that was its parent's second child, then to the second child
      while (depth > 0u && ((bits[(depth - 1u) >> 5] >> ((depth - 1u) & 31u)) & 1u) == second) depth -= 1u;
      if (depth == 0u) break;
      uint w = (depth - 1u) >> 5, b = (depth - 1u) & 31u;
      bits[w] = (bits[w] & ~(1u << b)) | (second << b);
    }
    cur = cp.q[npts - 1u];
  }
};

// pc.a: 0 count, 1 emit
[shader("compute")]
[numthreads(64, 1, 1)]
void flatten_v1(uint3 tid : SV_DispatchThreadID) {
  uint it = tid.x;
  if (it >= gCtr[K_NITEMS]) return;
  uint ib = it * G1_ITEM_WORDS;
  uint d = wget(R_ITEMS, ib), path = wget(R_ITEMS, ib + 1u);
  float m[6];
  for (uint k = 0u; k < 6u; ++k) m[k] = asfloat(gDraws[d * G1_DRAW_WORDS + 1u + k]);
  // the anchor form (design v3, 4.3 rule 5): px = M (p - a) + b, b in m[4], m[5]; a = (0, 0) is production's apply
  float2 an = float2(asfloat(gDraws[d * G1_DRAW_WORDS + 14u]), asfloat(gDraws[d * G1_DRAW_WORDS + 15u]));
  float tol = cF(C_TOL);
  uint vo = gPaths[4u * path], vn = gPaths[4u * path + 1u], po = gPaths[4u * path + 2u];
  Walk w;
  w.emit = pc.a != 0u;
  w.start = float2(0.0, 0.0);
  w.cur = float2(0.0, 0.0);
  w.open = false;
  w.counted = false;
  w.bx0 = 1e30;
  w.by0 = 1e30;
  w.bx1 = -1e30;
  w.by1 = -1e30;
  w.nseg = 0u;
  w.ncont = 0u;
  w.failed = false;
  w.seg_base = w.emit ? wget(R_ICNT, 2u * it) : 0u;
  w.cont_base = w.emit ? wget(R_ICNT, 2u * it + 1u) : 0u;
  uint pi = po;
  for (uint v = 0u; v < vn && !w.failed; ++v) {
    uint verb = gVerbs[vo + v];
    if (verb == 0u) {  // Move
      if (w.open) w.line(w.start);
      float2 p = anchored_apply(m, an, float2(asfloat(gPoints[2u * pi]), asfloat(gPoints[2u * pi + 1u])));
      pi += 1u;
      w.begin(p);
      w.bbadd(w.start);
    } else if (verb == 1u) {  // Line
      float2 p = anchored_apply(m, an, float2(asfloat(gPoints[2u * pi]), asfloat(gPoints[2u * pi + 1u])));
      pi += 1u;
      w.bbadd(p);
      w.line(p);
      w.open = true;
    } else if (verb == 2u || verb == 3u) {  // Quad, Cubic
      uint np = verb == 2u ? 3u : 4u;
      Curve cp;
      cp.q[0] = w.cur;
      cp.q[3] = float2(0.0, 0.0);
      for (uint k = 1u; k < np; ++k) {
        cp.q[k] = anchored_apply(m, an, float2(asfloat(gPoints[2u * pi]), asfloat(gPoints[2u * pi + 1u])));
        pi += 1u;
        w.bbadd(cp.q[k]);
      }
      w.curve(cp, np, tol);
      w.open = true;
    } else {  // Close
      if (w.open) w.line(w.start);
      w.begin(w.start);
    }
  }
  if (w.open) w.line(w.start);
  if (!w.emit) {
    wput(R_ICNT, 2u * it, w.nseg);
    wput(R_ICNT, 2u * it + 1u, w.ncont);
    return;
  }
  // it.bb: Bounds{} grown by the path's bounds when they are not empty
  float x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
  if (w.bx0 <= w.bx1 && w.by0 <= w.by1) {
    x0 = fminp(x0, w.bx0); x1 = fmaxp(x1, w.bx0); y0 = fminp(y0, w.by0); y1 = fmaxp(y1, w.by0);
    x0 = fminp(x0, w.bx1); x1 = fmaxp(x1, w.bx1); y0 = fminp(y0, w.by1); y1 = fmaxp(y1, w.by1);
  }
  int HA = int(cU(C_HA)), nrows = int(cU(C_NROWS));
  int r0 = 0, r1 = -1;
  if (w.nseg > 0u) {
    r0 = max(floor_clamped(y0, -1, HA) >> 2, 0);
    r1 = min(floor_clamped(y1, -1, HA) >> 2, nrows - 1);
    if (r1 < r0) { r0 = 0; r1 = -1; }
  }
  wput(R_ITEMS, ib + 3u, w.seg_base);
  wput(R_ITEMS, ib + 4u, w.nseg);
  wput(R_ITEMS, ib + 5u, w.cont_base);
  wput(R_ITEMS, ib + 6u, w.ncont);
  wputf(R_ITEMS, ib + 7u, x0);
  wputf(R_ITEMS, ib + 8u, y0);
  wputf(R_ITEMS, ib + 9u, x1);
  wputf(R_ITEMS, ib + 10u, y1);
  wput(R_ITEMS, ib + 11u, uint(r0));
  wput(R_ITEMS, ib + 12u, uint(r1));
  wput(R_PCNT, it, r1 >= r0 ? uint(r1 - r0 + 1) : 0u);
}
