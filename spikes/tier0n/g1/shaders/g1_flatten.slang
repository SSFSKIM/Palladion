// G1 flattening: production's curve::flatten (cpp/curve/src/flatten.cpp), in parallel per verb. flatten() is a
// sequence of line() targets per item (a line's point, a curve's evaluated points, the closing line to the
// contour's start at a move, a close and the path's end) and begin() points; a segment joins each target to the
// point before it (the previous target or begin) unless they are equal (the zero-length drop), and a contour start
// is recorded at the first kept segment after each begin. Every verb knows its targets from its own points, the
// point before it (a curve can only follow a move, line or curve, so that is the previous point of the path) and
// its contour's start (the last move before it, found through a scan of moves); so each pass is one thread per
// verb, joined by exclusive scans in item-then-verb order: points and moves, targets and begins (the segment and
// contour bounds, whose prefix sums are the items' bases as before), kept segments, recorded contour starts.
// A curve is cut as production cuts it: canonical orientation, uniform steps from curve_steps, halves by de
// Casteljau past 4096 steps (the subdivision tree walked by its path bits, each node's control points recomputed
// from the root, so no stack), pieces wholly outside the view become their chord. Bounds: an ordered reduction per
// item (first of equal values kept, as fminp/fmaxp keep it).
#include "g1_common.slang"

// The FXP rule's builds flatten into the raw regions; g1_fxp.slang snaps them into R_SEGS and R_CONT.
#if G1_FXP
#define G1_SEG_OUT R_RAWSEG
#define G1_CONT_OUT R_RAWCONT
#else
#define G1_SEG_OUT R_SEGS
#define G1_CONT_OUT R_CONT
#endif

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

// A verb's targets, in one of three modes: 0 counts them (a curve leaf's points without evaluating them), 1 counts
// the kept ones (evaluated, dropped when equal to the point before), 2 writes the kept ones' segments.
struct Emit {
  uint mode;
  float2 cur;
  uint n;
  uint seg_out;
  bool failed;

  [mutating] void line(float2 p) {
    if (mode == 0u) {
      n += 1u;
      cur = p;
      return;
    }
    if (!(p.x == cur.x && p.y == cur.y)) {
      if (mode == 2u) {
        uint s = (seg_out + n) * 4u;
        wputf(G1_SEG_OUT, s, cur.x);
        wputf(G1_SEG_OUT, s + 1u, cur.y);
        wputf(G1_SEG_OUT, s + 2u, p.x);
        wputf(G1_SEG_OUT, s + 3u, p.y);
      }
      n += 1u;
    }
    cur = p;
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
      // the leaf's points, in the curve's own direction
      if (k == 0u) {
        line(rev ? q.q[0] : q.q[npts - 1u]);
        total += 1u;
      } else if (mode == 0u) {
        n += k;  // k - 1 evaluated points and the end (or, reversed, k - 1 and the start)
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

static const uint kMove = 0u, kLine = 1u, kQuad = 2u, kCubic = 3u, kClose = 4u;
uint verb_points(uint verb) { return verb == kMove || verb == kLine ? 1u : verb == kQuad ? 2u : verb == kCubic ? 3u : 0u; }
bool drawing(uint verb) { return verb == kLine || verb == kQuad || verb == kCubic; }

// the item whose verbs hold global verb g (R_IVB scanned: each item's first verb; every item has a verb)
uint item_of_verb(uint g) {
  uint lo = 0u, hi = gCtr[K_NITEMS] - 1u;
  while (lo < hi) {
    uint mid = (lo + hi + 1u) >> 1;
    if (wget(R_IVB, mid) <= g) lo = mid;
    else hi = mid - 1u;
  }
  return lo;
}

struct Verb {
  uint g, it, first, v, vn, vo, po, verb;
  float m[6];
  float2 an;
  bool last, after_drawing;

  [mutating] void load(uint gg) {
    g = gg;
    it = item_of_verb(g);
    first = wget(R_IVB, it);
    uint ib = it * G1_ITEM_WORDS;
    uint d = wget(R_ITEMS, ib), path = wget(R_ITEMS, ib + 1u);
    for (uint k = 0u; k < 6u; ++k) m[k] = asfloat(gDraws[d * G1_DRAW_WORDS + 1u + k]);
    // the anchor form (design v3, 4.3 rule 5): M (p - a) + b, b in m[4], m[5]; a = (0, 0) is production's apply
    an = float2(asfloat(gDraws[d * G1_DRAW_WORDS + 14u]), asfloat(gDraws[d * G1_DRAW_WORDS + 15u]));
    vo = gPaths[4u * path];
    vn = gPaths[4u * path + 1u];
    po = gPaths[4u * path + 2u];
    v = g - first;
    verb = gVerbs[vo + v];
    last = v + 1u == vn;
    after_drawing = v > 0u && drawing(gVerbs[vo + v - 1u]);
  }
  float2 point(uint l) {
    uint pi = po + l;
    return anchored_apply(m, an, float2(asfloat(gPoints[2u * pi]), asfloat(gPoints[2u * pi + 1u])));
  }
  // after the R_VP scan: the verb's first point (item-local) and the contour start (the last move before it)
  uint local_point() { return wget(R_VP, 2u * g) - wget(R_VP, 2u * first); }
  float2 start() { return point(wget(R_CSTART, wget(R_VP, 2u * g + 1u) - 1u)); }

  // every target of the verb through e (e.mode set); its begin, if any, follows them
  void targets(inout Emit e, float tol) {
    uint pl = local_point();
    if (verb == kMove || verb == kClose) {
      if (after_drawing) {
        e.cur = point(pl - 1u);
        e.line(start());
      }
      return;
    }
    e.cur = point(pl - 1u);
    if (verb == kLine) {
      e.line(point(pl));
    } else {
      uint np = verb == kQuad ? 3u : 4u;
      Curve cp;
      cp.q[0] = e.cur;
      cp.q[3] = float2(0.0, 0.0);
      for (uint k = 1u; k < np; ++k) cp.q[k] = point(pl + k - 1u);
      e.curve(cp, np, tol);
      if (e.failed) return;
    }
    if (last) e.line(start());
  }
};

Emit emit_in(uint mode) {
  Emit e;
  e.mode = mode;
  e.cur = float2(0.0, 0.0);
  e.n = 0u;
  e.seg_out = 0u;
  e.failed = false;
  return e;
}

// per item: its verb count (R_IVB, then scanned)
[shader("compute")]
[numthreads(64, 1, 1)]
void fl_items(uint3 tid : SV_DispatchThreadID) {
  uint it = tid.x;
  if (it >= gCtr[K_NITEMS]) return;
  uint path = wget(R_ITEMS, it * G1_ITEM_WORDS + 1u);
  wput(R_IVB, it, gPaths[4u * path + 1u]);
}

// per verb: points and is-a-move (R_VP, then scanned)
[shader("compute")]
[numthreads(64, 1, 1)]
void fl_points(uint3 tid : SV_DispatchThreadID) {
  uint g = tid.x;
  if (g >= gCtr[K_NVERBS]) return;
  uint it = item_of_verb(g);
  uint path = wget(R_ITEMS, it * G1_ITEM_WORDS + 1u);
  uint verb = gVerbs[gPaths[4u * path] + (g - wget(R_IVB, it))];
  wput(R_VP, 2u * g, verb_points(verb));
  wput(R_VP, 2u * g + 1u, verb == kMove ? 1u : 0u);
}

// per verb: a move's point index by its ordinal; targets and begins (R_VTB, then scanned)
[shader("compute")]
[numthreads(64, 1, 1)]
void fl_count(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  if (tid.x >= gCtr[K_NVERBS]) return;
  Verb vb;
  vb.load(tid.x);
  if (vb.verb == kMove) wput(R_CSTART, wget(R_VP, 2u * vb.g + 1u), vb.local_point());
  uint t = 0u, b = 0u;
  if (vb.verb == kMove || vb.verb == kClose) {
    t = vb.after_drawing ? 1u : 0u;
    b = 1u;
  } else if (vb.verb == kLine) {
    t = vb.last ? 2u : 1u;
  } else {
    Emit e = emit_in(0u);
    uint pl = vb.local_point();
    uint np = vb.verb == kQuad ? 3u : 4u;
    Curve cp;
    cp.q[0] = vb.point(pl - 1u);
    cp.q[3] = float2(0.0, 0.0);
    for (uint k = 1u; k < np; ++k) cp.q[k] = vb.point(pl + k - 1u);
    e.cur = cp.q[0];
    e.curve(cp, np, cF(C_TOL));
    t = e.n + (vb.last ? 1u : 0u);
  }
  wput(R_VTB, 2u * vb.g, t);
  wput(R_VTB, 2u * vb.g + 1u, b);
}

// per verb: its kept segments (R_VK, then scanned)
[shader("compute")]
[numthreads(64, 1, 1)]
void fl_kept(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  if (tid.x >= gCtr[K_NVERBS]) return;
  Verb vb;
  vb.load(tid.x);
  Emit e = emit_in(1u);
  vb.targets(e, cF(C_TOL));
  wput(R_VK, vb.g, e.n);
}

// verb g's kept segments, from the scanned R_VK
uint kept_of(uint g) { return (g + 1u < gCtr[K_NVERBS] ? wget(R_VK, g + 1u) : gCtr[K_NKEPT]) - wget(R_VK, g); }

// per begin (a move's or a close's): the segments kept up to it
[shader("compute")]
[numthreads(64, 1, 1)]
void fl_begins(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint g = tid.x;
  if (g >= gCtr[K_NVERBS]) return;
  uint it = item_of_verb(g);
  uint path = wget(R_ITEMS, it * G1_ITEM_WORDS + 1u);
  uint verb = gVerbs[gPaths[4u * path] + (g - wget(R_IVB, it))];
  if (verb == kMove || verb == kClose) wput(R_BKEPT, wget(R_VTB, 2u * g + 1u), wget(R_VK, g) + kept_of(g));
}

// per verb: whether its first kept segment is its contour's first (R_VR, then scanned)
bool records(uint g) {
  uint k = kept_of(g);
  if (k == 0u) return false;
  uint b = wget(R_VTB, 2u * g + 1u);  // begins before it (at least the item's first move)
  return wget(R_VK, g) == wget(R_BKEPT, b - 1u);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void fl_records(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  uint g = tid.x;
  if (g >= gCtr[K_NVERBS]) return;
  wput(R_VR, g, records(g) ? 1u : 0u);
}

// per verb: its segments and its contour start
[shader("compute")]
[numthreads(64, 1, 1)]
void fl_emit(uint3 tid : SV_DispatchThreadID) {
  if (overflowed()) return;
  if (tid.x >= gCtr[K_NVERBS]) return;
  Verb vb;
  vb.load(tid.x);
  uint k0 = wget(R_VK, vb.g) - wget(R_VK, vb.first);  // the item's segments before this verb's
  if (wget(R_VR, vb.g) != (vb.g + 1u < gCtr[K_NVERBS] ? wget(R_VR, vb.g + 1u) : gCtr[K_NREC])) {
    uint cont = wget(R_VTB, 2u * vb.first + 1u) + (wget(R_VR, vb.g) - wget(R_VR, vb.first));
    wput(G1_CONT_OUT, cont, k0);
  }
  if (kept_of(vb.g) == 0u) return;
  Emit e = emit_in(2u);
  e.seg_out = wget(R_VTB, 2u * vb.first) + k0;
  vb.targets(e, cF(C_TOL));
}

// per item (a group of 64): bounds (an ordered reduction), counts, bases and strip rows
groupshared float4 sBox[64];

[shader("compute")]
[numthreads(64, 1, 1)]
void fl_finish(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
  uint it = gid.x;
  if (it >= gCtr[K_NITEMS]) return;
  uint ib = it * G1_ITEM_WORDS;
  uint d = wget(R_ITEMS, ib), path = wget(R_ITEMS, ib + 1u);
  float m[6];
  for (uint k = 0u; k < 6u; ++k) m[k] = asfloat(gDraws[d * G1_DRAW_WORDS + 1u + k]);
  float2 an = float2(asfloat(gDraws[d * G1_DRAW_WORDS + 14u]), asfloat(gDraws[d * G1_DRAW_WORDS + 15u]));
  uint po = gPaths[4u * path + 2u], np = gPaths[4u * path + 3u];
  // every point of the path, transformed, in order (flatten's bb.add: a move's point, a line's, a curve's
  // control points); each thread a contiguous run, then the runs in order
  uint per = (np + 63u) / 64u, a = min(lid * per, np), b = min(a + per, np);
  float bx0 = 1e30, by0 = 1e30, bx1 = -1e30, by1 = -1e30;
  for (uint i = a; i < b; ++i) {
    uint pi = po + i;
    float2 p = anchored_apply(m, an, float2(asfloat(gPoints[2u * pi]), asfloat(gPoints[2u * pi + 1u])));
    bx0 = fminp(bx0, p.x);
    bx1 = fmaxp(bx1, p.x);
    by0 = fminp(by0, p.y);
    by1 = fmaxp(by1, p.y);
  }
  sBox[lid] = float4(bx0, by0, bx1, by1);
  GroupMemoryBarrierWithGroupSync();
  if (lid != 0u) return;
  for (uint t = 1u; t < 64u; ++t) {
    float4 q = sBox[t];
    bx0 = fminp(bx0, q.x);
    by0 = fminp(by0, q.y);
    bx1 = fmaxp(bx1, q.z);
    by1 = fmaxp(by1, q.w);
  }
  uint first = wget(R_IVB, it), nitems = gCtr[K_NITEMS];
  uint next = it + 1u < nitems ? wget(R_IVB, it + 1u) : gCtr[K_NVERBS];
  uint nverbs = gCtr[K_NVERBS];
  uint nseg = (next < nverbs ? wget(R_VK, next) : gCtr[K_NKEPT]) - wget(R_VK, first);
  uint ncont = (next < nverbs ? wget(R_VR, next) : gCtr[K_NREC]) - wget(R_VR, first);
  // it.bb: Bounds{} grown by the path's bounds when they are not empty
  float x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
  if (bx0 <= bx1 && by0 <= by1) {
    x0 = fminp(x0, bx0); x1 = fmaxp(x1, bx0); y0 = fminp(y0, by0); y1 = fmaxp(y1, by0);
    x0 = fminp(x0, bx1); x1 = fmaxp(x1, bx1); y0 = fminp(y0, by1); y1 = fmaxp(y1, by1);
  }
  int HA = int(cU(C_HA)), nrows = int(cU(C_NROWS));
  int r0 = 0, r1 = -1;
  if (nseg > 0u) {
    r0 = max(floor_clamped(y0, -1, HA) >> 2, 0);
    r1 = min(floor_clamped(y1, -1, HA) >> 2, nrows - 1);
    if (r1 < r0) { r0 = 0; r1 = -1; }
  }
  wput(R_ITEMS, ib + 3u, wget(R_VTB, 2u * first));
  wput(R_ITEMS, ib + 4u, nseg);
  wput(R_ITEMS, ib + 5u, wget(R_VTB, 2u * first + 1u));
  wput(R_ITEMS, ib + 6u, ncont);
  wputf(R_ITEMS, ib + 7u, x0);
  wputf(R_ITEMS, ib + 8u, y0);
  wputf(R_ITEMS, ib + 9u, x1);
  wputf(R_ITEMS, ib + 10u, y1);
  wput(R_ITEMS, ib + 11u, uint(r0));
  wput(R_ITEMS, ib + 12u, uint(r1));
  wput(R_PCNT, it, r1 >= r0 ? uint(r1 - r0 + 1) : 0u);
}
