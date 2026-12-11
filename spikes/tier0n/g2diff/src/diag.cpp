// G2 against production, pixel by pixel (diag.h). Lines marked "copied" are G2's model.cpp at 5930ffa88,
// verbatim, so that V0 is G2's function (and checked against the real model at every pixel).
// ---- copied: model.cpp (5930ffa88) lines 4-151
#include "diag.h"
#include "model.h"
#include "denorm.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <stdexcept>

#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"
#include "tier0n/judge.h"

namespace tier0n::g2diff {
using g2::kTile;
// The snap grid (diag.h Diag::grid): 2^-F px, F = 8 by default (G2's); set at the start of each render, read only
// while it runs. At F = 8 every value below is G2's constant (model.h kGrid, kTileGrid; the 2^16 coverage unit is
// kGrid^2 there, written as 65536 / kGrid per grid unit so that it stays 2^16 at every F).
int64_t kGrid = g2::kGrid, kTileGrid = g2::kTileGrid;
float kInvGrid = 0x1p-8f;
using g2::kMaxShortcut;
using g2::Seg;
using g2::Stats;
using g2::kFragments;
namespace {

namespace curve = palladion::curve;

uint64_t mix64(uint64_t x) {  // splitmix64's finaliser (the candidate reuse keys)
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}
namespace judge = tier0n::judge;

// ---- copied: model.cpp (spike/tier0-native-g2 at 7d397f488) lines 34-169, the flatten with G2's two denormal rules
using g2::flush_denormal;
using g2::tiny_to_zero;
// ------------------------------------------------------------------ flattening (production's curve::flatten)
// cpp/curve/src/flatten.cpp's flatten, flatten_curve and emit, unchanged but for the two denormal rules (denorm.h)
// when `rules`: the path's points and the transform's entries flushed as read, and the canonical direction compared
// with tiny coordinates as 0. Without the rules it is production's flatten bit for bit (the kernels' Walk follows it).
namespace flat {
constexpr size_t kMaxCurveSegments = size_t(1) << 22;
constexpr int kMaxDepth = 160;
curve::Point eval(const curve::Point* q, int npts, float t) {
  float mt = 1 - t;
  if (npts == 3) {
    float a = mt * mt, b = 2 * mt * t, c = t * t;
    return {a * q[0].x + b * q[1].x + c * q[2].x, a * q[0].y + b * q[1].y + c * q[2].y};
  }
  float a = mt * mt * mt, b = 3 * mt * mt * t, c = 3 * mt * t * t, d = t * t * t;
  return {a * q[0].x + b * q[1].x + c * q[2].x + d * q[3].x, a * q[0].y + b * q[1].y + c * q[2].y + d * q[3].y};
}
bool less(curve::Point a, curve::Point b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }
curve::Point mid(curve::Point a, curve::Point b) { return {0.5f * a.x + 0.5f * b.x, 0.5f * a.y + 0.5f * b.y}; }
bool outside(const curve::Point* q, int npts, const curve::Bounds& v) {
  bool l = true, r = true, t = true, b = true;
  for (int i = 0; i < npts; ++i) {
    l &= q[i].x < v.x0;
    r &= q[i].x > v.x1;
    t &= q[i].y < v.y0;
    b &= q[i].y > v.y1;
  }
  return l || r || t || b;
}
void emit(const curve::Point* q, int npts, float tol, const curve::Bounds* view, int depth, std::vector<curve::Point>& out) {
  if (view && outside(q, npts, *view)) {
    out.push_back(q[npts - 1]);
    return;
  }
  double n = curve::curve_steps(q, npts, tol);
  if (!(n == n)) throw std::range_error("curve: non-finite control points");
  if (depth >= kMaxDepth) throw std::range_error("curve: subdivision deeper than 160 halvings");
  if (n <= curve::kMaxCurveSteps) {
    if (out.size() + size_t(n) > kMaxCurveSegments)
      throw std::length_error("curve: more than 2^22 segments within the tolerance");
    int k = int(n);
    for (int i = 1; i < k; ++i) out.push_back(eval(q, npts, float(i) / float(k)));
    out.push_back(q[npts - 1]);
    return;
  }
  curve::Point a[4], b[4];
  if (npts == 3) {
    curve::Point m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), c = mid(m01, m12);
    a[0] = q[0], a[1] = m01, a[2] = c;
    b[0] = c, b[1] = m12, b[2] = q[2];
  } else {
    curve::Point m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), m23 = mid(q[2], q[3]);
    curve::Point m012 = mid(m01, m12), m123 = mid(m12, m23), c = mid(m012, m123);
    a[0] = q[0], a[1] = m01, a[2] = m012, a[3] = c;
    b[0] = c, b[1] = m123, b[2] = m23, b[3] = q[3];
  }
  emit(a, npts, tol, view, depth + 1, out);
  emit(b, npts, tol, view, depth + 1, out);
}
void flatten_curve(const curve::Point* cp, int npts, float tolerance, const curve::Bounds* view, bool rules,
                   std::vector<curve::Point>& out) {
  bool rev = false;
  for (int i = 0; i < npts; ++i) {
    curve::Point f = cp[i], r = cp[npts - 1 - i];
    if (rules) {  // rule 2
      f = {tiny_to_zero(f.x), tiny_to_zero(f.y)};
      r = {tiny_to_zero(r.x), tiny_to_zero(r.y)};
    }
    if (less(r, f)) {
      rev = true;
      break;
    }
    if (less(f, r)) break;
  }
  curve::Point q[4];
  for (int i = 0; i < npts; ++i) q[i] = cp[rev ? npts - 1 - i : i];
  out.clear();
  out.push_back(q[0]);
  emit(q, npts, tolerance, view, 0, out);
  if (rev) std::reverse(out.begin(), out.end());
}
curve::Affine flushed(const curve::Affine& m, bool rules) {  // rule 1
  if (!rules) return m;
  curve::Affine o = m;
  o.a = flush_denormal(m.a), o.b = flush_denormal(m.b), o.c = flush_denormal(m.c);
  o.d = flush_denormal(m.d), o.e = flush_denormal(m.e), o.f = flush_denormal(m.f);
  return o;
}
curve::Point flushed(curve::Point p, bool rules) { return rules ? curve::Point{flush_denormal(p.x), flush_denormal(p.y)} : p; }
void flatten(const curve::Path& path, const curve::Affine& m0, float tolerance, std::vector<curve::Segment>& out,
             const curve::Bounds* view, bool rules) {
  const curve::Affine m = flushed(m0, rules);
  const curve::Point* pts = path.points().data();
  curve::Point start, cur;
  bool open = false;
  std::vector<curve::Point> buf;
  auto line = [&](curve::Point p) {
    if (!(p == cur)) out.push_back({cur.x, cur.y, p.x, p.y});
    cur = p;
  };
  auto begin = [&](curve::Point p) {
    start = cur = p;
    open = false;
  };
  for (curve::Verb v : path.verbs()) {
    switch (v) {
      case curve::Verb::Move:
        if (open) line(start);
        begin(m.apply(flushed(*pts++, rules)));
        break;
      case curve::Verb::Line: {
        curve::Point p = m.apply(flushed(*pts++, rules));
        line(p);
        open = true;
        break;
      }
      case curve::Verb::Quad:
      case curve::Verb::Cubic: {
        int np = v == curve::Verb::Quad ? 3 : 4;
        curve::Point cp[4];
        cp[0] = cur;
        for (int k = 1; k < np; ++k) cp[k] = m.apply(flushed(*pts++, rules));
        flatten_curve(cp, np, tolerance, view, rules, buf);
        for (size_t i = 1; i < buf.size(); ++i) line(buf[i]);
        cur = cp[np - 1];
        open = true;
        break;
      }
      case curve::Verb::Close:
        if (open) line(start);
        begin(start);
        break;
    }
  }
  if (open) line(start);
}
}  // namespace flat

int64_t fdiv(int64_t a, int64_t b) {  // floor(a / b), b > 0
  int64_t q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}

// ------------------------------------------------------------------ the edge rule (FXP's)
// A segment in canonical form: top (xt, yt), bottom - top (dx, dy >= 0), and its direction in its contour (+1 down,
// -1 up, 0 horizontal). A point on the grid (X, Y) is right of it exactly when (X - xt) dy - (Y - yt) dx > 0, and
// the edge spans the rows yt <= Y < yt + dy: a sample exactly on an edge counts for neither side, so two draws that
// share an edge partition its samples.
struct Edge {
  int64_t xt, yt, dx, dy;
  int dir;
  int64_t sx, sy, ex, ey;  // start and end in contour order
};
Edge edge_of(const Seg& s) {
  Edge e;
  e.sx = s.x0, e.sy = s.y0, e.ex = s.x1, e.ey = s.y1;
  if (s.y0 < s.y1) {
    e.xt = s.x0, e.yt = s.y0, e.dx = int64_t(s.x1) - s.x0, e.dy = int64_t(s.y1) - s.y0, e.dir = 1;
  } else if (s.y0 > s.y1) {
    e.xt = s.x1, e.yt = s.y1, e.dx = int64_t(s.x0) - s.x1, e.dy = int64_t(s.y0) - s.y1, e.dir = -1;
  } else {
    e.xt = s.x0, e.yt = s.y0, e.dx = int64_t(s.x1) - s.x0, e.dy = 0, e.dir = 0;
  }
  return e;
}
bool in_rows(const Edge& e, int64_t Y) { return e.yt <= Y && Y < e.yt + e.dy; }
bool right_of(const Edge& e, int64_t X, int64_t Y) { return (X - e.xt) * e.dy - (Y - e.yt) * e.dx > 0; }

// The segment's x extent where it meets the closed band ylo <= y <= yhi, as numerators over e.dy (x * dy; for a
// horizontal segment over 1). False when it does not meet the band.
struct XRange {
  int64_t lo, hi, den;
};
bool x_in_band(const Edge& e, int64_t ylo, int64_t yhi, XRange& r) {
  if (e.dy == 0) {
    if (e.yt < ylo || e.yt > yhi) return false;
    r.lo = std::min(e.xt, e.xt + e.dx), r.hi = std::max(e.xt, e.xt + e.dx), r.den = 1;
    return true;
  }
  int64_t a = std::max(ylo, e.yt), b = std::min(yhi, e.yt + e.dy);
  if (a > b) return false;
  int64_t na = e.xt * e.dy + (a - e.yt) * e.dx, nb = e.xt * e.dy + (b - e.yt) * e.dx;
  r.lo = std::min(na, nb), r.hi = std::max(na, nb), r.den = e.dy;
  return true;
}
// Does the segment meet the closed box [x0, x1] x [y0, y1]?
bool meets(const Edge& e, int64_t x0, int64_t x1, int64_t y0, int64_t y1) {
  XRange r;
  if (!x_in_band(e, y0, y1, r)) return false;
  return r.lo <= x1 * r.den && r.hi >= x0 * r.den;
}

// ------------------------------------------------------------------ FXP's grid (strips_fxp.cpp, float setup)
struct Grid {
  curve::Bounds o, v;  // the band O (cut beyond it) and the frame grown by 1 px
};
void push_snapped(float x0, float y0, float x1, float y1, std::vector<Seg>& out) {
  const double s = double(kGrid);
  const double X0 = std::nearbyint(double(x0) * s), Y0 = std::nearbyint(double(y0) * s);
  const double X1 = std::nearbyint(double(x1) * s), Y1 = std::nearbyint(double(y1) * s);
  if (X0 == X1 && Y0 == Y1) return;  // zero length on the grid
  out.push_back({int32_t(X0), int32_t(Y0), int32_t(X1), int32_t(Y1)});
}
void clip(const Grid& g, float x0, float y0, float x1, float y1, int depth, std::vector<Seg>& out) {
  const curve::Bounds& o = g.o;
  const curve::Bounds& v = g.v;
  auto in_o = [&](float x, float y) { return x >= o.x0 && x <= o.x1 && y >= o.y0 && y <= o.y1; };
  if (in_o(x0, y0) && in_o(x1, y1)) return push_snapped(x0, y0, x1, y1, out);
  const float ymn = std::min(y0, y1), ymx = std::max(y0, y1), xmn = std::min(x0, x1), xmx = std::max(x0, x1);
  if (!(ymx >= v.y0) || !(ymn <= v.y1)) return;
  if (!(xmn <= v.x1)) return;
  if (!(xmx >= v.x0)) {
    auto cl = [&](float y) { return std::min(std::max(y, o.y0), o.y1); };
    return push_snapped(-2.f, cl(y0), -2.f, cl(y1), out);
  }
  if (depth >= 400) return;
  const float mx = 0.5f * x0 + 0.5f * x1, my = 0.5f * y0 + 0.5f * y1;
  clip(g, x0, y0, mx, my, depth + 1, out);
  clip(g, mx, my, x1, y1, depth + 1, out);
}

// ------------------------------------------------------------------ coverage helpers
float area_right(float xa, float xb, float j) {  // coverage.h's: the mean of clamp(j + 1 - x, 0, 1) over the piece
  auto F = [](float u) { return u <= 0 ? 0.f : (u >= 1 ? u - 0.5f : (0.5f * u) * u); };
  float u0 = (j + 1) - xa, u1 = (j + 1) - xb, du = u1 - u0;
  if (std::fabs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0 ? 0.f : (u >= 1 ? 1.f : u);
  }
  return (F(u1) - F(u0)) / du;
}
bool cover(int64_t w, int rule) { return rule ? (w & 1) != 0 : w != 0; }
// Coverage from the winding integral (2^16 a pixel): the fill rule on the mean winding, exact where the winding takes
// two adjacent values over the pixel (the analytic case).
uint32_t cov_of(int64_t a, int rule) {
  if (a < 0) a = -a;
  if (rule) {
    a %= 2 * 65536;
    return uint32_t(a > 65536 ? 2 * 65536 - a : a);
  }
  return uint32_t(std::min<int64_t>(a, 65536));
}

// ------------------------------------------------------------------ fixed-point compositing (production's fixed.h)
using C4 = std::array<uint32_t, 4>;
C4 over(const C4& dst, const C4& c) {
  C4 r;
  t0::blend_fixed(r.data(), dst.data(), c.data());
  return r;
}
C4 scale(const C4& c, uint32_t cov16) {  // c * cov, cov in 2^-16
  if (cov16 >= 65536) return c;
  C4 r;
  for (int k = 0; k < 4; ++k) r[size_t(k)] = t0::mul_fixed(c[size_t(k)], cov16 << 8);
  return r;
}

// A complex pixel's fragments: production's resolve (resolve.cpp), integer throughout.
// ---- copied: model.cpp lines 234-258 (Paint, DrawWork, Entry)
struct Paint {
  std::array<float, 4> color;
  C4 fixed;
  bool opaque;
  int rule;
};

struct DrawWork {
  bool visible = false;
  Paint paint;
  std::vector<Seg> segs;
  int tx0 = 0, tx1 = -1, ty0 = 0, ty1 = -1;  // its tiles (clamped to the frame)
  // path tiles over its bounding box, row-major: in-list segment count, backdrop (after the prefix)
  std::vector<uint32_t> count;
  std::vector<int32_t> backdrop;
  std::vector<std::pair<uint32_t, uint32_t>> inc;  // (path tile, segment), sorted by path tile
  std::vector<uint32_t> first;                      // per path tile: its first incidence (size + 1)
  uint64_t crossings = 0, open = 0;
};

struct Entry {
  uint32_t draw, pt;  // draw, its path tile
  bool edged;
};

// ---- the diagnostic's own code

// Production's fragment resolve (resolve.cpp, as G2's Frags) with the fragment count a parameter: KF = 6 is
// production's and G2's; KF = 64 never merges (64 samples make at most 64 non-empty fragments).
template <int KF>
struct FragsT {
  uint64_t fm[KF];
  C4 fc[KF];
  bool overflowed = false;
  void reset() {
    for (int f = 0; f < KF; ++f) fm[f] = 0, fc[f] = {0, 0, 0, 0};
    fm[0] = ~0ull;
    overflowed = false;
  }
  void apply_mask(uint64_t M, const C4& c, bool opaque) {
    if (!M) return;
    if (opaque) {
      int same = -1, free_slot = -1;
      for (int f = 0; f < KF; ++f) {
        fm[f] &= ~M;
        bool nz = fm[f] != 0;
        if (nz && same < 0 && fc[f] == c) same = f;
        if (!nz && free_slot < 0) free_slot = f;
      }
      int g = same >= 0 ? same : free_slot;
      if (g < 0) {
        uint32_t best = UINT32_MAX;
        for (int f = 0; f < KF; ++f) {
          uint32_t d = t0::distance_fixed(fc[f].data(), c.data());
          if (d < best) best = d, g = f;
        }
        t0::mean_fixed(fc[g].data(), uint32_t(std::popcount(fm[g])), c.data(), uint32_t(std::popcount(M)));
        fm[g] |= M;
        overflowed = true;
        return;
      }
      if (g == free_slot) fc[g] = c;
      fm[g] |= M;
      return;
    }
    uint64_t occupied = 0;
    for (int f = 0; f < KF; ++f)
      if (fm[f]) occupied |= 1ull << f;
    uint64_t taken = occupied;
    for (int f = 0; f < KF; ++f) {
      if (!((occupied >> f) & 1)) continue;
      uint64_t in = fm[f] & M, out = fm[f] & ~M;
      if (!in) continue;
      C4 nc = over(fc[f], c);
      if (!out) {
        fc[f] = nc;
        continue;
      }
      int g = -1;
      for (int k = 0; k < KF; ++k)
        if (!((taken >> k) & 1)) {
          g = k;
          break;
        }
      if (g >= 0) {
        taken |= 1ull << g;
        fm[g] = in, fc[g] = nc, fm[f] = out;
      } else {
        t0::mean_fixed(fc[f].data(), uint32_t(std::popcount(out)), nc.data(), uint32_t(std::popcount(in)));
        overflowed = true;
      }
    }
  }
  void apply_all(const C4& c, bool opaque) {
    if (opaque) {
      for (int f = 0; f < KF; ++f) fm[f] = 0;
      fm[0] = ~0ull;
      fc[0] = c;
      return;
    }
    for (int f = 0; f < KF; ++f) fc[f] = over(fc[f], c);
  }
  C4 mean() const {
    uint64_t acc[4] = {0, 0, 0, 0};
    for (int f = 0; f < KF; ++f)
      for (int k = 0; k < 4; ++k) acc[k] += uint64_t(std::popcount(fm[f])) * fc[f][size_t(k)];
    C4 r;
    for (int k = 0; k < 4; ++k) r[size_t(k)] = uint32_t((acc[k] + 32) >> 6);
    return r;
  }
};

// The final colour over the background, as G2 writes it (fixed point) and as the judge composites production's
// mirror (float); the two agree on a fragment pixel's colour, which is a fixed-point value narrowed exactly.
RGBA8 out_fixed(const C4& c, const Background& bg) {
  const float k = 1.f - float(c[3]) * 0x1p-24f;
  RGBA8 o;
  for (int i = 0; i < 4; ++i) o[size_t(i)] = judge::q(float(c[size_t(i)]) * 0x1p-24f + k * bg[size_t(i)]);
  return o;
}
RGBA8 out_float(const float* c, const Background& bg) {
  const float k = 1.f - c[3];
  RGBA8 o;
  for (int i = 0; i < 4; ++i) o[size_t(i)] = judge::q(c[i] + k * bg[size_t(i)]);
  return o;
}
constexpr float kInvSamples = 1.f / 64.f;  // resolve.cpp's constants
constexpr float kInv255 = 1.f / 255.f;
// production's simple-tile step: c * cov in float, opaque full coverage replaces, else source-over
void float_step(float* sc, const Paint& p, float cov) {
  float cc[4];
  for (int k = 0; k < 4; ++k) cc[k] = p.color[size_t(k)] * cov;
  if (p.opaque && cov >= 1.f) {
    std::memcpy(sc, cc, 16);
    return;
  }
  const float kk = 1 - cc[3];
  for (int i = 0; i < 4; ++i) sc[i] = cc[i] + kk * sc[i];
}
// production's ALPHA byte from a coverage at 2^-16 (strips.cpp: lround(c * 255) of the float coverage)
uint32_t byte_of(uint32_t cov16) { return uint32_t(std::lround(float(cov16) * 0x1p-16f * 255.f)); }

// One pixel of a strip buffer resolved as resolve.cpp does it, composited by the judge's rule (with `wide`, a
// complex pixel's fragments never merge: the exact per-sample composite).
RGBA8 resolve_cmds(const Program& p, const std::vector<Paint>& paints, const Background& bg, bool* overflowed,
                   FragsT<64>* wide = nullptr) {
  if (p.complex && wide) {
    FragsT<64>& fr = *wide;
    fr.reset();
    for (const Cmd& c : p.cmds) {
      const Paint& pt = paints[c.draw];
      if (c.op == t0::kOpMask) {
        fr.apply_mask(c.mask, pt.fixed, pt.opaque);
      } else if (c.op == t0::kOpAlpha) {
        C4 fx;
        for (int k = 0; k < 4; ++k) fx[size_t(k)] = (pt.fixed[size_t(k)] * c.cov255 + 127) / 255;
        fr.apply_all(fx, pt.opaque && c.cov255 == 255);
      } else {
        fr.apply_all(pt.fixed, pt.opaque);
      }
    }
    return out_fixed(fr.mean(), bg);
  }
  if (p.complex) {
    FragsT<kFragments> fr;
    fr.reset();
    for (const Cmd& c : p.cmds) {
      const Paint& pt = paints[c.draw];
      if (c.op == t0::kOpMask) {
        fr.apply_mask(c.mask, pt.fixed, pt.opaque);
      } else if (c.op == t0::kOpAlpha) {
        C4 fx;
        for (int k = 0; k < 4; ++k) fx[size_t(k)] = (pt.fixed[size_t(k)] * c.cov255 + 127) / 255;
        fr.apply_all(fx, pt.opaque && c.cov255 == 255);
      } else {
        fr.apply_all(pt.fixed, pt.opaque);
      }
    }
    if (overflowed) *overflowed = fr.overflowed;
    return out_fixed(fr.mean(), bg);
  }
  if (overflowed) *overflowed = false;
  float sc[4] = {0, 0, 0, 0};
  for (const Cmd& c : p.cmds) {
    const float cov = c.op == t0::kOpMask    ? float(std::popcount(c.mask)) * kInvSamples
                      : c.op == t0::kOpAlpha ? float(c.cov255) * kInv255
                                             : 1.f;
    float_step(sc, paints[c.draw], cov);
  }
  return out_float(sc, bg);
}

Paint paint_of(const t0::Draw& d) {  // production's prepare and G2's per-draw paint
  Paint p;
  for (int k = 0; k < 4; ++k) {
    p.color[size_t(k)] = d.color[size_t(k)] == 0.f ? 0.f : d.color[size_t(k)];
    p.fixed[size_t(k)] = t0::to_fixed(p.color[size_t(k)]);
  }
  p.opaque = d.color[3] == 1.f;
  p.rule = d.rule == t0::FillRule::EvenOdd ? 1 : 0;
  return p;
}

const Cmd* find_cmd(const Program& p, uint32_t draw) {
  for (const Cmd& c : p.cmds)
    if (c.draw == draw) return &c;
  return nullptr;
}

}  // namespace

void Diag::render(const t0::DisplayList& dl, const Background& bg, const Inputs& inp, Output& out, float tolerance) {
  kGrid = int64_t(1) << grid_bits_, kTileGrid = int64_t(kTile) * kGrid, kInvGrid = std::ldexp(1.f, -grid_bits_);
  // ---- copied: model.cpp lines 262-430 (flatten, grid, bins, backdrop, tile lists)
  const int W = dl.width, H = dl.height;
  if (W <= 0 || H <= 0) throw std::invalid_argument("g2: empty frame");
  const int TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
  // FXP's frame alignment (production's wide tiles of 64 and rows of 4): the flatten view and the bands, so the
  // snapped geometry is FxpBuilder's.
  const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
  const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  Grid grid;
  {
    const float lim = float((int64_t(1) << (24 - grid_bits_)) - 1);  // model.h kGridLimit - 1 (776cc5e76)
    const float b = std::min(1024.f, lim - float(std::max(WA, HA)));
    if (!(b >= 4.f)) throw std::invalid_argument("g2: frame too large for the grid");
    grid.o = curve::Bounds{-b, -b, float(WA) + b, float(HA) + b};
    grid.v = curve::Bounds{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  }
  // The sample pattern on the grid (floor: each sample keeps its row, column and cell), and the 3D positions'
  // samples in their order.
  const t0::SamplePattern& pat = t0::standard_pattern();
  int32_t sxq[64], syq[64];
  for (int k = 0; k < 64; ++k) {
    sxq[k] = int32_t(std::floor(double(pat.x[size_t(k)]) * kGrid));
    syq[k] = int32_t(std::floor(double(pat.y[size_t(k)]) * kGrid));
  }
  int pos[4];
  for (int j = 0; j < 4; ++j) pos[j] = pat.bits[size_t(j)];

  // ---- 1-3: per draw: flatten, the grid, bins, backdrop and classes
  const size_t ND = dl.draws.size();
  std::vector<DrawWork> work(ND);
  pool_.parallel_for(int(ND), [&](int di, int) {
    const t0::Draw& d = dl.draws[size_t(di)];
    DrawWork& w = work[size_t(di)];
    w.visible = !(d.color[3] == 0.f || d.path->empty());
    if (!w.visible) return;
    for (int k = 0; k < 4; ++k) {  // one zero (production's prepare)
      w.paint.color[size_t(k)] = d.color[size_t(k)] == 0.f ? 0.f : d.color[size_t(k)];
      w.paint.fixed[size_t(k)] = t0::to_fixed(w.paint.color[size_t(k)]);
    }
    w.paint.opaque = d.color[3] == 1.f;
    w.paint.rule = d.rule == t0::FillRule::EvenOdd ? 1 : 0;
    // tiles: the path's local bounds through the draw's transform, grown by a margin covering the rounding of the
    // transform and the snap (the kernels compute the same before flattening)
    {
      float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
      for (const auto& p0 : d.path->points()) {
        const curve::Point p = flat::flushed(p0, true);
        lx0 = std::min(lx0, p.x), lx1 = std::max(lx1, p.x), ly0 = std::min(ly0, p.y), ly1 = std::max(ly1, p.y);
      }
      const curve::Affine m = flat::flushed(d.transform, true);
      float xs[4], ys[4];
      const curve::Point cs[4] = {{lx0, ly0}, {lx1, ly0}, {lx0, ly1}, {lx1, ly1}};
      for (int k = 0; k < 4; ++k) {
        curve::Point q = m.apply(cs[k]);
        xs[k] = q.x, ys[k] = q.y;
      }
      float x0 = std::min(std::min(xs[0], xs[1]), std::min(xs[2], xs[3]));
      float x1 = std::max(std::max(xs[0], xs[1]), std::max(xs[2], xs[3]));
      float y0 = std::min(std::min(ys[0], ys[1]), std::min(ys[2], ys[3]));
      float y1 = std::max(std::max(ys[0], ys[1]), std::max(ys[2], ys[3]));
      float mag = std::max(std::max(std::max(std::fabs(x0), std::fabs(x1)), std::max(std::fabs(y0), std::fabs(y1))),
                           std::max(std::fabs(m.e), std::fabs(m.f)));
      float margin = 1.f + mag * 0x1p-16f;
      // floor((v) / 16) clamped to the frame's tiles; finite by construction
      auto tile_of = [](float v, int n) {
        float t = std::floor(v * 0.0625f);
        if (!(t >= 0.f)) return -1;
        if (t >= float(n)) return n;
        return int(t);
      };
      int a = tile_of(x0 - margin, TX), b = tile_of(x1 + margin, TX), c = tile_of(y0 - margin, TY), e = tile_of(y1 + margin, TY);
      w.tx0 = std::max(a, 0), w.tx1 = std::min(b, TX - 1), w.ty0 = std::max(c, 0), w.ty1 = std::min(e, TY - 1);
    }
    if (w.tx0 > w.tx1 || w.ty0 > w.ty1) {
      w.visible = false;  // nothing of it reaches the frame
      return;
    }
    std::vector<curve::Segment> raw;
    flat::flatten(*d.path, d.transform, tolerance, raw, &view, true);
    for (const auto& s : raw) clip(grid, s.x0, s.y0, s.x1, s.y1, 0, w.segs);
    const int bw = w.tx1 - w.tx0 + 1, bh = w.ty1 - w.ty0 + 1;
    w.count.assign(size_t(bw) * size_t(bh), 0);
    std::vector<int32_t> delta(size_t(bw) * size_t(bh), 0);
    for (uint32_t si = 0; si < w.segs.size(); ++si) {
      const Edge e = edge_of(w.segs[si]);
      const int64_t ymin = e.yt, ymax = e.yt + e.dy;
      // in-list: every tile whose closed box the segment meets
      int r0 = int(std::max<int64_t>(fdiv(ymin, kTileGrid), w.ty0)), r1 = int(std::min<int64_t>(fdiv(ymax, kTileGrid), w.ty1));
      for (int r = r0; r <= r1; ++r) {
        XRange xr;
        if (!x_in_band(e, int64_t(r) * kTileGrid, int64_t(r + 1) * kTileGrid, xr)) continue;
        int c0 = int(std::max<int64_t>(fdiv(xr.lo, xr.den * kTileGrid), w.tx0));
        int c1 = int(std::min<int64_t>(fdiv(xr.hi, xr.den * kTileGrid), w.tx1));
        for (int c = c0; c <= c1; ++c) {
          uint32_t pt = uint32_t((r - w.ty0) * bw + (c - w.tx0));
          w.count[pt] += 1;
          w.inc.push_back({pt, si});
        }
      }
      // backdrop: at each tile row top line the segment crosses (yt <= top < yb), +dir at the first tile whose
      // top-left corner is right of it
      if (e.dy > 0) {
        int q0 = int(std::max<int64_t>(fdiv(ymin + kTileGrid - 1, kTileGrid), w.ty0));
        int q1 = int(std::min<int64_t>(fdiv(ymax - 1, kTileGrid), w.ty1));
        for (int r = q0; r <= q1; ++r) {
          int64_t top = int64_t(r) * kTileGrid;
          int64_t Q = e.xt * e.dy + (top - e.yt) * e.dx;
          int64_t t = fdiv(Q, e.dy * kTileGrid) + 1;
          if (t < w.tx0) t = w.tx0;
          if (t > w.tx1) continue;
          delta[size_t((r - w.ty0) * bw + (int(t) - w.tx0))] += e.dir;
          ++w.crossings;
        }
      }
    }
    w.backdrop.assign(delta.size(), 0);
    for (int r = 0; r < bh; ++r) {
      int32_t acc = 0;
      for (int c = 0; c < bw; ++c) {
        acc += delta[size_t(r * bw + c)];
        w.backdrop[size_t(r * bw + c)] = acc;
      }
    }
    {  // closure: inside the frame (grown by a pixel) every contour start is some segment's end
      std::vector<std::pair<int32_t, int32_t>> a, b;
      auto inside = [&](int32_t x, int32_t y) {
        return x > -kGrid && x < (WA + 1) * kGrid && y > -kGrid && y < (HA + 1) * kGrid;
      };
      for (const Seg& g : w.segs) {
        if (inside(g.x0, g.y0)) a.push_back({g.x0, g.y0});
        if (inside(g.x1, g.y1)) b.push_back({g.x1, g.y1});
      }
      std::sort(a.begin(), a.end());
      std::sort(b.begin(), b.end());
      std::vector<std::pair<int32_t, int32_t>> d;
      std::set_symmetric_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(d));
      w.open = d.size();
    }
    std::sort(w.inc.begin(), w.inc.end());
    w.first.assign(w.count.size() + 1, 0);
    for (size_t pt = 0, k = 0; pt <= w.count.size(); ++pt) {
      while (k < w.inc.size() && w.inc[k].first < pt) ++k;
      w.first[pt] = uint32_t(k);
    }
  });

  // ---- tile lists: per tile its draws in paint order (edged, or solid where the winding there covers)
  std::vector<std::vector<Entry>> tiles(size_t(TX) * size_t(TY));
  Stats s{};
  s.draws = ND;
  for (uint32_t di = 0; di < ND; ++di) {
    const DrawWork& w = work[di];
    if (!w.visible) continue;
    ++s.visible;
    s.segments += w.segs.size();
    s.incidences += w.inc.size();
    s.crossings += w.crossings;
    s.open_vertices += w.open;
    const int bw = w.tx1 - w.tx0 + 1;
    s.path_tiles += w.count.size();
    for (uint32_t pt = 0; pt < w.count.size(); ++pt) {
      bool edged = w.count[pt] > 0;
      if (!edged && !cover(w.backdrop[pt], w.paint.rule)) continue;
      int tx = w.tx0 + int(pt) % bw, ty = w.ty0 + int(pt) / bw;
      tiles[size_t(ty) * size_t(TX) + size_t(tx)].push_back({di, pt, edged});
      if (edged) ++s.edged;
      else ++s.solid;
    }
  }


  // ---- the diagnostic: per tile and pixel, G2's coverage (copied rules), the oracle's and production's commands,
  // and the chain V0..V9 (diag.h)
  out.width = W, out.height = H;
  const size_t NP = size_t(W) * size_t(H);
  out.g2.assign(NP * 4, 0);
  out.d.assign(NP, 0);
  out.causes.assign(NP, 0);
  out.dom.assign(NP, 255);
  out.cls.assign(NP, 0);
  out.dx.assign(NP, 0);
  out.bs.assign(NP * 4, 0.f);
  out.pre_edge.assign(inp.p ? NP * 4 : 0, 0);
  out.post_edge.assign(inp.p ? NP * 4 : 0, 0);
  std::vector<uint64_t> lane_edges(size_t(pool_.size()), 0), lane_long(size_t(pool_.size()), 0);
  out.replica_mismatch = 0;
  std::vector<Paint> dpaint(ND);
  for (size_t d = 0; d < ND; ++d) dpaint[d] = paint_of(dl.draws[d]);
  const std::vector<uint32_t> pdx = paint_draws(dl);
  std::vector<uint64_t> mism(size_t(pool_.size()), 0);
  std::vector<Stats> tstats(size_t(pool_.size()));
  pool_.parallel_for(TX * TY, [&](int ti, int thread) {
    Stats& ts = tstats[size_t(thread)];
    const int tx = ti % TX, ty = ti / TX;
    const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
    const std::vector<Entry>& all = tiles[size_t(ti)];
    // copied: the cut, the entries' edges and K, the corner corrections and the winding (model.cpp 462-569)
    size_t cut = 0;
    for (size_t i = all.size(); i-- > 0;)
      if (!all[i].edged && work[all[i].draw].paint.opaque) {
        cut = i;
        break;
      }
    struct Ed {
      std::vector<Edge> edges;
      int64_t K;
    };
    std::vector<Ed> eds(all.size());
    for (size_t i = cut; i < all.size(); ++i) {
      const Entry& en = all[i];
      const DrawWork& w = work[en.draw];
      if (!en.edged) continue;
      Ed& ed = eds[i];
      int64_t K = w.backdrop[en.pt];
      for (uint32_t k = w.first[en.pt]; k < w.first[en.pt + 1]; ++k) {
        Edge e = edge_of(w.segs[w.inc[k].second]);
        if (in_rows(e, top) && right_of(e, L, top)) K -= e.dir;
        ed.edges.push_back(e);
      }
      ed.K = K;
      ts.max_cnt = std::max<uint64_t>(ts.max_cnt, ed.edges.size());
    }
    auto corr = [&](const Edge& e, int64_t Y) {
      int c = 0;
      if (e.sx < L && e.sy > top && e.sy <= Y) c -= 1;
      if (e.ex < L && e.ey > top && e.ey <= Y) c += 1;
      return c;
    };
    auto corr_area = [&](const Edge& e, int64_t Yp1) {
      int64_t a = 0;
      if (e.sx < L && e.sy > top) a -= std::clamp<int64_t>(Yp1 - e.sy, 0, kGrid) * (65536 / kGrid);
      if (e.ex < L && e.ey > top) a += std::clamp<int64_t>(Yp1 - e.ey, 0, kGrid) * (65536 / kGrid);
      return a;
    };
    auto winding = [&](const Ed& ed, int64_t X, int64_t Y) {
      int64_t w = ed.K;
      for (const Edge& e : ed.edges) {
        if (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) w += e.dir;
        w += corr(e, Y);
      }
      return w;
    };
    std::vector<GEntry> ge;
    std::vector<const Edge*> in;
    Program xp, pp;
    for (int ly = 0; ly < kTile; ++ly)
      for (int lx = 0; lx < kTile; ++lx) {
        const int px = tx * kTile + lx, py = ty * kTile + ly;
        if (px >= W || py >= H) continue;
        const int64_t Xp0 = int64_t(px) * kGrid, Yp0 = int64_t(py) * kGrid, Xp1 = Xp0 + kGrid, Yp1 = Yp0 + kGrid;
        // G2's entries from the cut, which of them touch the pixel, and its class (copied rule)
        ge.clear();
        int touching = 0;
        for (size_t i = cut; i < all.size(); ++i) {
          GEntry g;
          g.draw = all[i].draw;
          g.edged = all[i].edged;
          if (g.edged)
            for (const Edge& e : eds[i].edges)
              if (meets(e, Xp0, Xp1, Yp0, Yp1)) {
                g.touch = true;
                ++touching;
                break;
              }
          ge.push_back(g);
        }
        const bool cg = touching >= 2;
        // per entry: the kind G2 gives it in a simple pixel, that coverage, the winding integral and the mask
        for (size_t j = 0; j < ge.size(); ++j) {
          GEntry& g = ge[j];
          const size_t i = cut + j;
          const Paint& p = work[g.draw].paint;
          if (!g.edged) {
            g.kind = 1, g.cov = 65536, g.a16 = 65536, g.mask = ~0ull;
            continue;
          }
          const Ed& ed = eds[i];
          if (!g.touch) {
            const bool c = cover(winding(ed, Xp0 + kGrid / 2, Yp0 + kGrid / 2), p.rule);
            g.kind = 2, g.cov = c ? 65536 : 0, g.a16 = g.cov, g.mask = c ? ~0ull : 0;
            continue;
          }
          // copied: the analytic test (model.cpp 618-680), without its `!complex` condition
          bool analytic = false;
          {
            in.clear();
            for (const Edge& e : ed.edges)
              if (meets(e, Xp0, Xp1, Yp0, Yp1)) in.push_back(&e);
            analytic = in.size() <= size_t(kMaxShortcut);
            if (analytic && in.size() >= 2) {
              const int n = int(in.size());
              int next[kMaxShortcut], prevc[kMaxShortcut] = {};
              for (int a = 0; a < n && analytic; ++a) {
                next[a] = -1;
                for (int b = 0; b < n; ++b)
                  if (b != a && in[b]->sx == in[a]->ex && in[b]->sy == in[a]->ey) {
                    if (next[a] >= 0) analytic = false;
                    next[a] = b;
                  }
                if (next[a] >= 0) ++prevc[next[a]];
              }
              int heads = 0, head = 0;
              for (int a = 0; a < n && analytic; ++a) {
                if (prevc[a] > 1) analytic = false;
                if (prevc[a] == 0) ++heads, head = a;
              }
              if (analytic && heads > 1) analytic = false;
              int order[kMaxShortcut], len = 0;
              if (analytic) {
                int a = heads == 1 ? head : 0;
                for (int k = 0; k < n && a >= 0; ++k) {
                  order[len++] = a;
                  a = next[a];
                  if (a == order[0]) break;
                }
                if (len != n) analytic = false;
              }
              const bool closed = analytic && heads == 0;
              for (int k = 0; analytic && k + (closed ? 0 : 1) < n; ++k) {
                const Edge& a = *in[size_t(order[k])];
                const Edge& b = *in[size_t(order[(k + 1) % n])];
                if (a.ex < Xp0 || a.ex > Xp1 || a.ey < Yp0 || a.ey > Yp1) analytic = false;
                int64_t ux = a.ex - a.sx, uy = a.ey - a.sy, vx = b.ex - b.sx, vy = b.ey - b.sy;
                if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) analytic = false;
              }
              if (analytic && closed) analytic = false;
              bool xp_ = true, xn = true, yp = true, yn = true;
              for (int k = 0; analytic && k < n; ++k) {
                const Edge& a = *in[size_t(k)];
                xp_ = xp_ && a.ex >= a.sx, xn = xn && a.ex <= a.sx, yp = yp && a.ey >= a.sy, yn = yn && a.ey <= a.sy;
              }
              if (analytic && !(xp_ || xn || yp || yn)) analytic = false;
            }
          }
          {  // copied: the winding integral (model.cpp 681-712), for every touched pair
            int64_t A = ed.K * 65536;
            for (const Edge& e : ed.edges) {
              A += corr_area(e, Yp1);
              if (e.dir == 0) continue;
              int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
              if (ya >= yb) continue;
              int64_t na = e.xt * e.dy + (ya - e.yt) * e.dx, nb = e.xt * e.dy + (yb - e.yt) * e.dx;
              int64_t lo = std::min(na, nb), hi = std::max(na, nb);
              int64_t part;
              if (hi <= Xp0 * e.dy) {
                part = (yb - ya) * (65536 / kGrid);
              } else if (lo >= Xp1 * e.dy) {
                part = 0;
              } else {
                const float sl = float(e.dx) / float(e.dy);
                float xa, xb;
                if (ya - e.yt <= e.yt + e.dy - yb) {
                  const float x0 = float(e.xt - Xp0);
                  xa = x0 + float(ya - e.yt) * sl;
                  xb = x0 + float(yb - e.yt) * sl;
                } else {
                  const float x1 = float(e.xt + e.dx - Xp0);
                  xa = x1 - float(e.yt + e.dy - ya) * sl;
                  xb = x1 - float(e.yt + e.dy - yb) * sl;
                }
                const float h = float(yb - ya) * kInvGrid;
                const float v = h * area_right(xa * kInvGrid, xb * kInvGrid, 0.f);
                part = int64_t(std::floor(v * 65536.f + 0.5f));
              }
              A += e.dir * part;
            }
            g.a16 = cov_of(A, p.rule);
          }
          {  // the CPU executor's lanes: edges meeting the pixel, and those too long for its int32 lanes at this grid
            const int64_t lim = int64_t(1) << (29 - grid_bits_);
            for (const Edge& e : ed.edges)
              if (e.dir != 0 && meets(e, Xp0, Xp1, Yp0, Yp1)) {
                ++lane_edges[size_t(thread)];
                if (!(e.dy < lim && e.dx < lim && e.dx > -lim)) ++lane_long[size_t(thread)];
              }
          }
          uint64_t M = 0;  // copied: the 64 samples (model.cpp 723-725)
          for (int k = 0; k < 64; ++k)
            if (cover(winding(ed, Xp0 + sxq[k], Yp0 + syq[k]), p.rule)) M |= 1ull << k;
          g.mask = M;
          if (analytic) g.kind = 3, g.cov = g.a16;
          else g.kind = 4, g.cov = uint32_t(std::popcount(M)) * 1024u;
        }
        const size_t o = size_t(py) * size_t(W) + size_t(px);
        {  // b_s: the transmittance at the four 3D positions, in paint order (G2's rule: the mask's bits there)
          float t[4] = {1, 1, 1, 1};
          for (const GEntry& g : ge) {
            const float a = work[g.draw].paint.color[3];
            for (int j = 0; j < 4; ++j)
              if ((g.mask >> pos[j]) & 1) t[j] = t[j] * (1.f - a);
          }
          for (int j = 0; j < 4; ++j) out.bs[4 * o + size_t(j)] = 1.f - t[j];
        }
        xp.cmds.clear(), xp.complex = false;
        if (inp.x) program_at(*inp.x, pdx, px, py, xp);
        if (inp.p) program_at(*inp.p, pdx, px, py, pp);
        const bool cx = xp.complex, cp = inp.p && pp.complex;

        // the composites the chain uses, over G2's list
        auto frag_g = [&](auto& fr) {  // G2's complex pixel: masks where touched, the winding's coverage elsewhere
          fr.reset();
          for (const GEntry& g : ge) {
            const Paint& p = work[g.draw].paint;
            if (g.touch) fr.apply_mask(g.mask, p.fixed, p.opaque);
            else if (g.cov) fr.apply_all(p.fixed, p.opaque);
          }
          return out_fixed(fr.mean(), bg);
        };
        auto fixed_g = [&]() {  // G2's simple pixel
          C4 sc{0, 0, 0, 0};
          for (const GEntry& g : ge) {
            if (!g.cov) continue;
            const Paint& p = work[g.draw].paint;
            C4 cc = scale(p.fixed, g.cov);
            sc = (p.opaque && g.cov >= 65536) ? cc : over(sc, cc);
          }
          return out_fixed(sc, bg);
        };
        auto float_g = [&](auto covf) {  // production's simple pixel over G2's list
          float sc[4] = {0, 0, 0, 0};
          for (const GEntry& g : ge) {
            const float c = covf(g);
            if (c == 0.f) continue;
            float_step(sc, work[g.draw].paint, c);
          }
          return out_float(sc, bg);
        };
        auto cov16f = [](uint32_t c) { return float(c) * 0x1p-16f; };
        auto cov8f = [](uint32_t c) { return float(byte_of(c)) * kInv255; };
        auto v5f = [&](const GEntry& g) { return g.kind == 3 ? cov8f(g.cov) : cov16f(g.cov); };

        std::array<RGBA8, 10> v;
        bool g_over = false, x_over = false, p_over = false;
        FragsT<kFragments> f6;
        FragsT<64> f64;
        // production's commands over G2's list (what the edge and merge steps swap in)
        auto frag_p = [&](auto& fr) {
          fr.reset();
          for (const GEntry& g : ge) {
            const Cmd* c = find_cmd(pp, g.draw);
            if (!c) continue;
            const Paint& p = work[g.draw].paint;
            if (c->op == t0::kOpMask) {
              fr.apply_mask(c->mask, p.fixed, p.opaque);
            } else if (c->op == t0::kOpAlpha) {
              C4 fx;
              for (int k = 0; k < 4; ++k) fx[size_t(k)] = (p.fixed[size_t(k)] * c->cov255 + 127) / 255;
              fr.apply_all(fx, p.opaque && c->cov255 == 255);
            } else {
              fr.apply_all(p.fixed, p.opaque);
            }
          }
          return out_fixed(fr.mean(), bg);
        };
        auto cmd_cov = [](const Cmd& c) {
          return c.op == t0::kOpMask    ? float(std::popcount(c.mask)) * kInvSamples
                 : c.op == t0::kOpAlpha ? float(c.cov255) * kInv255
                                        : 1.f;
        };
        auto v5c = [&](const GEntry& g) {  // V5's coverage: G2's values, production's kinds
          const Cmd* c = find_cmd(pp, g.draw);
          if (c && c->op == t0::kOpMask) return float(std::popcount(g.mask)) * kInvSamples;
          if (g.kind == 4) return cov8f(g.a16);
          return v5f(g);
        };
        if (!inp.p) {  // G2's pixel alone (the render command)
          v[0] = cg ? frag_g(f6) : fixed_g();
          std::memcpy(&out.g2[4 * o], v[0].data(), 4);
          continue;
        }
        if (cg) {
          v[0] = frag_g(f6);
          g_over = f6.overflowed;
          v[1] = frag_g(f64);
        } else {
          v[0] = v[1] = fixed_g();
        }
        if (cp) {
          v[2] = cg ? v[1] : frag_g(f64);
          v[3] = v[4] = v[5] = v[6] = v[2];
          v[7] = frag_p(f64);
          v[8] = frag_p(f6);
        } else {
          v[2] = fixed_g();
          v[3] = float_g([&](const GEntry& g) { return cov16f(g.cov); });
          v[4] = float_g(v5f);
          v[5] = float_g(v5c);
          v[6] = float_g([&](const GEntry& g) {
            const Cmd* pc = find_cmd(pp, g.draw);
            const Cmd* xc = cx ? nullptr : find_cmd(xp, g.draw);
            if (!pc && !xc && !cx && inp.x) return 0.f;
            if (pc && xc && pc->op == xc->op) return cmd_cov(*xc);
            if (!inp.x) return v5c(g);  // no oracle: the area step is folded into the edge step
            return v5c(g);
          });
          v[7] = v[8] = float_g([&](const GEntry& g) {
            const Cmd* pc = find_cmd(pp, g.draw);
            return pc ? cmd_cov(*pc) : 0.f;
          });
        }
        std::memcpy(v[9].data(), inp.p_rgba8 + 4 * o, 4);
        RGBA8 vx = v[9];
        if (inp.x) {
          std::memcpy(vx.data(), inp.x_rgba8 + 4 * o, 4);
          if (resolve_cmds(xp, dpaint, bg, &x_over) != vx) ++mism[size_t(thread)];
        }
        if (resolve_cmds(pp, dpaint, bg, &p_over) != v[9]) ++mism[size_t(thread)];

        // the pixel's figures
        auto dist = [](const RGBA8& a, const RGBA8& b) {
          int d = 0;
          for (int k = 0; k < 4; ++k) d = std::max(d, std::abs(int(a[size_t(k)]) - int(b[size_t(k)])));
          return d;
        };
        std::memcpy(&out.g2[4 * o], v[0].data(), 4);
        const int d = dist(v[0], v[9]);
        out.d[o] = uint8_t(d);
        out.cls[o] = uint8_t((cg ? 1 : 0) | (cx ? 2 : 0) | (cp ? 4 : 0) | (g_over ? 8 : 0) | (x_over ? 16 : 0) |
                             (p_over ? 32 : 0));
        out.dx[o] = uint8_t(dist(vx, v[9]));
        std::memcpy(&out.pre_edge[4 * o], v[6].data(), 4);
        std::memcpy(&out.post_edge[4 * o], v[7].data(), 4);
        if (d > 0) {
          uint16_t causes = 0;
          int best = 0, dom = 255;
          for (int s = 0; s < kSteps; ++s) {  // step s: V[s] -> V[s + 1]
            const int c = dist(v[size_t(s)], v[size_t(s + 1)]);
            if (c == 0) continue;
            causes |= uint16_t(1u << s);
            if (c > best) best = c, dom = s;
          }
          out.causes[o] = causes;
          out.dom[o] = uint8_t(dom);
        }
        if (px == dbg_.x && py == dbg_.y) {
          dbg_.cg = cg, dbg_.cx = cx, dbg_.cp = cp, dbg_.g_over = g_over, dbg_.x_over = x_over;
          dbg_.g = ge, dbg_.xp = xp, dbg_.pp = pp, dbg_.v = v, dbg_.vx = vx;
          FragsT<64> e64;
          bool dummy = false;
          dbg_.x64 = cx ? resolve_cmds(xp, dpaint, bg, &dummy, &e64) : vx;
          dbg_.p64 = cp ? resolve_cmds(pp, dpaint, bg, &dummy, &e64) : v[9];
        }
      }
  });
  for (uint64_t m : mism) out.replica_mismatch += m;
  out.lane_edges = out.lane_long = 0;
  for (size_t t = 0; t < lane_edges.size(); ++t) out.lane_edges += lane_edges[t], out.lane_long += lane_long[t];
}

const char* step_name(int s) {
  static const char* n[kSteps] = {"merge(G2)", "complexity", "composite", "precision", "analytic-rule",
                                  "area",      "edge-rule",  "merge(prod)", "draws"};
  return s >= 0 && s < kSteps ? n[s] : "?";
}

std::vector<uint32_t> paint_draws(const t0::DisplayList& dl) {
  std::vector<uint32_t> out;
  for (size_t i = 0; i < dl.draws.size(); ++i) {
    const t0::Draw& d = dl.draws[i];
    if (d.color[3] == 0 || !d.path || d.path->empty()) continue;
    out.push_back(uint32_t(i));
  }
  return out;
}

void program_at(const t0::StripBuffer& sb, const std::vector<uint32_t>& pd, int px, int py, Program& out) {
  out.cmds.clear();
  const int ww = sb.wide_w;
  const int tx = px / ww, ty = py / t0::kTileRows, lx = px - tx * ww, ly = py - ty * t0::kTileRows;
  const size_t tile = size_t(ty) * size_t(sb.tiles_x) + size_t(tx);
  const uint32_t* tw = &sb.tiles[size_t(t0::kTileWords) * tile];
  const uint32_t first = tw[0], count = tw[1], dbase = tw[2], complex4 = tw[3];
  out.complex = ((complex4 >> (lx / 4)) & 1) != 0;
  for (uint32_t ci = first; ci < first + count; ++ci) {
    const uint32_t w0 = sb.commands[2 * ci], off = sb.commands[2 * ci + 1];
    const uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63;
    if (uint32_t(lx) < x0 || uint32_t(lx) > x1) continue;
    const uint32_t col = uint32_t(lx) - x0;
    Cmd c;
    c.draw = pd[w0 >> 16];
    c.op = uint8_t(op);
    if (op == t0::kOpMask) {
      const uint32_t* M = &sb.data[dbase + off + (col * 4 + uint32_t(ly)) * 2];
      c.mask = uint64_t(M[0]) | (uint64_t(M[1]) << 32);
      c.cov255 = 0;
      c.bits = 0;
    } else if (op == t0::kOpAlpha) {
      const uint32_t aw = sb.data[dbase + off + col * 2], bw = sb.data[dbase + off + col * 2 + 1];
      c.cov255 = uint8_t((aw >> (8 * ly)) & 255);
      c.bits = uint8_t((bw >> (4 * ly)) & 15);
      c.mask = 0;
    }
    out.cmds.push_back(c);
  }
}

}  // namespace tier0n::g2diff
