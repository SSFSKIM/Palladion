// G2's function on the CPU (model.h). Every rule G2's kernels follow is written here once, in the order the kernels
// run it; the kernels must equal this byte for byte (that is how they are checked), so every float operation below
// is one the kernels perform in the same order without contraction, and every division of floats is IEEE's.
#include "palladion/render/coverage2d/oracle.h"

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
namespace judge {
uint8_t q(float x) {
  const float c = std::min(1.f, std::max(0.f, x));
  return uint8_t(std::floor(c * 255.f + 0.5f));
}
}  // namespace judge

namespace palladion::render::coverage2d {
namespace {

namespace curve = palladion::curve;

uint64_t mix64(uint64_t x) {  // splitmix64's finaliser (the candidate reuse keys)
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}
namespace judge = tier0n::judge;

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
struct Frags {
  uint64_t fm[kFragments];
  C4 fc[kFragments];
  uint64_t overflows = 0;
  void reset() {
    for (int f = 0; f < kFragments; ++f) fm[f] = 0, fc[f] = {0, 0, 0, 0};
    fm[0] = ~0ull;
  }
  void apply_mask(uint64_t M, const C4& c, bool opaque) {
    if (!M) return;
    if (opaque) {
      int same = -1, free_slot = -1;
      for (int f = 0; f < kFragments; ++f) {
        fm[f] &= ~M;
        bool nz = fm[f] != 0;
        if (nz && same < 0 && fc[f] == c) same = f;
        if (!nz && free_slot < 0) free_slot = f;
      }
      int g = same >= 0 ? same : free_slot;
      if (g < 0) {
        uint32_t best = UINT32_MAX;
        for (int f = 0; f < kFragments; ++f) {
          uint32_t d = t0::distance_fixed(fc[f].data(), c.data());
          if (d < best) best = d, g = f;
        }
        t0::mean_fixed(fc[g].data(), uint32_t(std::popcount(fm[g])), c.data(), uint32_t(std::popcount(M)));
        fm[g] |= M;
        ++overflows;
        return;
      }
      if (g == free_slot) fc[g] = c;
      fm[g] |= M;
      return;
    }
    uint32_t occupied = 0;
    for (int f = 0; f < kFragments; ++f)
      if (fm[f]) occupied |= 1u << f;
    uint32_t taken = occupied;
    for (int f = 0; f < kFragments; ++f) {
      if (!((occupied >> f) & 1)) continue;
      uint64_t in = fm[f] & M, out = fm[f] & ~M;
      if (!in) continue;
      C4 nc = over(fc[f], c);
      if (!out) {
        fc[f] = nc;
        continue;
      }
      int g = -1;
      for (int k = 0; k < kFragments; ++k)
        if (!((taken >> k) & 1)) {
          g = k;
          break;
        }
      if (g >= 0) {
        taken |= 1u << g;
        fm[g] = in, fc[g] = nc, fm[f] = out;
      } else {
        t0::mean_fixed(fc[f].data(), uint32_t(std::popcount(out)), nc.data(), uint32_t(std::popcount(in)));
        ++overflows;
      }
    }
  }
  void apply_all(const C4& c, bool opaque) {
    if (opaque) {
      for (int f = 0; f < kFragments; ++f) fm[f] = 0;
      fm[0] = ~0ull;
      fc[0] = c;
      return;
    }
    for (int f = 0; f < kFragments; ++f) fc[f] = over(fc[f], c);
  }
  C4 mean() const {
    uint64_t acc[4] = {0, 0, 0, 0};
    for (int f = 0; f < kFragments; ++f)
      for (int k = 0; k < 4; ++k) acc[k] += uint64_t(std::popcount(fm[f])) * fc[f][size_t(k)];
    C4 r;
    for (int k = 0; k < 4; ++k) r[size_t(k)] = uint32_t((acc[k] + 32) >> 6);
    return r;
  }
};

// ------------------------------------------------------------------ per frame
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

}  // namespace

void Model::render(const t0::DisplayList& dl, const Background& bg, Output& out, Stats* st, float tolerance) {
  const int W = dl.width, H = dl.height;
  if (W <= 0 || H <= 0) throw std::invalid_argument("g2: empty frame");
  const int TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
  // FXP's frame alignment (production's wide tiles of 64 and rows of 4): the flatten view and the bands, so the
  // snapped geometry is FxpBuilder's.
  const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
  const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  Grid grid;
  {
    const float lim = float(kGridLimit - 1);  // FxpBuilder's band: 2^(24 - F) - 1 px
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
        const curve::Point p = flat::flushed(p0, denorm_rules_);
        lx0 = std::min(lx0, p.x), lx1 = std::max(lx1, p.x), ly0 = std::min(ly0, p.y), ly1 = std::max(ly1, p.y);
      }
      const curve::Affine m = flat::flushed(d.transform, denorm_rules_);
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
    flat::flatten(*d.path, d.transform, tolerance, raw, &view, denorm_rules_);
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

  // ---- 4: per tile, per pixel
  out.width = W, out.height = H;
  // the candidate reuse keys' inputs: each visible draw's index among the visible ones and its record's mix
  std::vector<uint32_t> vis_index(ND, 0);
  std::vector<uint64_t> rec_mix(ND, 0);
  if (keys_) {
    uint32_t v = 0;
    for (size_t d = 0; d < ND; ++d) {
      vis_index[d] = v;
      if (!work[d].visible) continue;
      ++v;
      const t0::Draw& dr = dl.draws[d];
      uint64_t h = mix64(uint64_t(reinterpret_cast<uintptr_t>(dr.path)));
      const curve::Affine& t = dr.transform;
      for (float m : {t.a, t.b, t.c, t.d, t.e, t.f}) h = mix64(h ^ std::bit_cast<uint32_t>(m));
      for (int k = 0; k < 4; ++k) h = mix64(h ^ std::bit_cast<uint32_t>(work[d].paint.color[size_t(k)]));
      rec_mix[d] = mix64(h ^ uint64_t(work[d].paint.rule) ^ (uint64_t(work[d].paint.opaque) << 1));
    }
    out.key_all.assign(size_t(TX) * size_t(TY), 0);
    out.key_cut.assign(size_t(TX) * size_t(TY), 0);
    out.key_local.assign(size_t(TX) * size_t(TY), 0);
    out.tile_entries.assign(size_t(TX) * size_t(TY), 0);
  }
  out.rgba8.assign(size_t(W) * size_t(H) * 4, 0);
  out.bs.assign(size_t(W) * size_t(H) * 4, 0.f);
  std::vector<std::vector<uint32_t>> recs(keep_ ? size_t(TX) * size_t(TY) : 0);
  if (keep_) out.ckey.assign(size_t(TX) * size_t(TY), 0);
  std::vector<Stats> tstats(size_t(pool_.size()));
  pool_.parallel_for(TX * TY, [&](int ti, int thread) {
    Stats& ts = tstats[size_t(thread)];
    const int tx = ti % TX, ty = ti / TX;
    const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
    const std::vector<Entry>& all = tiles[size_t(ti)];
    // the cut: below the topmost solid with an opaque paint nothing shows
    size_t cut = 0;
    for (size_t i = all.size(); i-- > 0;)
      if (!all[i].edged && work[all[i].draw].paint.opaque) {
        cut = i;
        break;
      }
    ts.entries += all.size();
    ts.culled += cut;
    ts.tiles += 1;
    if (all.empty()) ts.empty_tiles += 1;
    ts.max_entries = std::max<uint64_t>(ts.max_entries, all.size() - cut);
    ts.max_all_entries = std::max<uint64_t>(ts.max_all_entries, all.size());
    {
      uint64_t ne = 0;
      for (size_t i = cut; i < all.size(); ++i) ne += all[i].edged ? 1 : 0;
      ts.max_edged = std::max(ts.max_edged, ne);
      ts.edged_hist[ne == 0 ? 0 : std::min<size_t>(size_t(std::bit_width(ne)), 11)] += 1;
    }
    // per edged entry: its edges and the constant K (the winding at the tile's top-left corner less what the
    // in-list edges give there)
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
    if (keys_) {
      uint64_t ka = 0, kc = 0, kl = 0;
      for (size_t i = 0; i < all.size(); ++i) {
        const uint64_t e = mix64(rec_mix[all[i].draw] ^ (uint64_t(vis_index[all[i].draw]) << 32));
        ka += e;
        if (i < cut) continue;
        kc += e;
        const Paint& p = work[all[i].draw].paint;
        uint64_t h = mix64(uint64_t(i - cut) + 0x9E3779B97F4A7C15ull);
        for (int k = 0; k < 4; ++k) h = mix64(h ^ p.fixed[size_t(k)] ^ (uint64_t(std::bit_cast<uint32_t>(p.color[size_t(k)])) << 32));
        h = mix64(h ^ uint64_t(p.rule) ^ (uint64_t(p.opaque) << 1) ^ (uint64_t(all[i].edged) << 2));
        if (all[i].edged) {
          uint64_t sh = 0;
          for (const Edge& g : eds[i].edges)
            sh += mix64(mix64(uint64_t(g.sx) ^ (uint64_t(g.sy) << 32)) ^ (uint64_t(g.ex) * 0x9E3779B1u) ^ (uint64_t(g.ey) << 29));
          h = mix64(h ^ uint64_t(eds[i].K)) + sh;
        }
        kl += mix64(h);
      }
      out.key_all[size_t(ti)] = ka;
      out.key_cut[size_t(ti)] = kc;
      out.key_local[size_t(ti)] = kl;
      out.tile_entries[size_t(ti)] = uint32_t(all.size());
    }
    if (keep_) {  // the coverage key: the tile key less paint (an opaque flip that moves the cut changes the entries);
                  // seeded by the grid, so records of two grids never share a key
      uint64_t kk = mix64(0xC0FE0000ull + uint64_t(kGridBits));
      for (size_t i = cut; i < all.size(); ++i) {
        uint64_t h = mix64(uint64_t(i - cut) + 0x9E3779B97F4A7C15ull);
        h = mix64(h ^ uint64_t(work[all[i].draw].paint.rule) ^ (uint64_t(all[i].edged) << 2));
        if (all[i].edged) {
          uint64_t sh = 0;
          for (const Edge& g : eds[i].edges)
            sh += mix64(mix64(uint64_t(g.sx) ^ (uint64_t(g.sy) << 32)) ^ (uint64_t(g.ex) * 0x9E3779B1u) ^ (uint64_t(g.ey) << 29));
          h = mix64(h ^ uint64_t(eds[i].K)) + sh;
        }
        kk += mix64(h);
      }
      out.ckey[size_t(ti)] = kk;
    }
    // what the record keeps per (entry from the cut, pixel): 0 none, 1 full (no segment meets it), 2 met in a simple
    // pixel (val: cov | bits << 17), 3 met in a complex pixel (val: the mask)
    const size_t kn = keep_ ? all.size() - cut : 0;
    std::vector<uint8_t> kst(kn * 256, 0);
    std::vector<uint64_t> kval(kn * 256, 0);
    uint64_t kcx[4] = {0, 0, 0, 0};
    // the corner corrections: an edge's contour start or end left of the tile, strictly inside the band, steps the
    // winding along the tile's left side for the rows at or below it (start -1, end +1)
    auto corr = [&](const Edge& e, int64_t Y) {
      int c = 0;
      if (e.sx < L && e.sy > top && e.sy <= Y) c -= 1;
      if (e.ex < L && e.ey > top && e.ey <= Y) c += 1;
      return c;
    };
    auto corr_area = [&](const Edge& e, int64_t Yp1) {  // the same, integrated over a pixel row, 2^16 a pixel
      int64_t a = 0;
      if (e.sx < L && e.sy > top) a -= std::clamp<int64_t>(Yp1 - e.sy, 0, kGrid) * kAreaUnit;
      if (e.ex < L && e.ey > top) a += std::clamp<int64_t>(Yp1 - e.ey, 0, kGrid) * kAreaUnit;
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
    std::vector<uint8_t> touches;
    std::vector<const Edge*> in;
    for (int ly = 0; ly < kTile; ++ly)
      for (int lx = 0; lx < kTile; ++lx) {
        const int px = tx * kTile + lx, py = ty * kTile + ly;
        if (px >= W || py >= H) continue;
        const int64_t Xp0 = int64_t(px) * kGrid, Yp0 = int64_t(py) * kGrid, Xp1 = Xp0 + kGrid, Yp1 = Yp0 + kGrid;
        // which edged draws touch this pixel (their edges meet the closed pixel): two or more make it complex
        int touching = 0;
        touches.assign(all.size(), 0);
        for (size_t i = cut; i < all.size(); ++i) {
          if (!all[i].edged) continue;
          for (const Edge& e : eds[i].edges)
            if (meets(e, Xp0, Xp1, Yp0, Yp1)) {
              touches[i] = 1;
              ++touching;
              break;
            }
        }
        const bool complex = touching >= 2;
        if (complex) ++ts.complex_px;
        if (complex) kcx[(ly * 16 + lx) >> 6] |= 1ull << ((ly * 16 + lx) & 63);
        C4 sc{0, 0, 0, 0};
        Frags fr;
        if (complex) fr.reset();
        float t[4] = {1, 1, 1, 1};
        for (size_t i = cut; i < all.size(); ++i) {
          const Entry& en = all[i];
          const Paint& p = work[en.draw].paint;
          int kind = 1;          // debug: 1 solid, 2 uniform, 3 analytic, 4 mask
          int64_t dbgA = 0;
          uint32_t cov = 65536;  // 2^-16
          uint64_t M = ~0ull;    // the coverage mask, when it is one
          bool mask = false;
          unsigned bits = 15;
          if (!en.edged) {
            ++ts.solid_px;
          } else if (!touches[i]) {  // no edge in the pixel: one winding over it
            ++ts.uniform;
            kind = 2;
            bool c = cover(winding(eds[i], Xp0 + kGrid / 2, Yp0 + kGrid / 2), p.rule);
            cov = c ? 65536 : 0;
            bits = c ? 15 : 0;
            M = c ? ~0ull : 0;
          } else {
            const Ed& ed = eds[i];
            ts.edge_evals += ed.edges.size();
            // analytic area is exact when the draw's edges in the pixel are one simple arc (production's single_arc,
            // stated on the snapped segments themselves and made cheap: one open chain linked end to start, joints
            // in the pixel, no fold back, monotone in x or y); otherwise, and in complex pixels, the 64-sample mask
            bool analytic = false;
            if (!complex) {
              in.clear();
              for (const Edge& e : ed.edges)
                if (meets(e, Xp0, Xp1, Yp0, Yp1)) in.push_back(&e);
              analytic = in.size() <= size_t(kMaxShortcut);
              if (analytic && in.size() >= 2) {
                const int n = int(in.size());
                // successor of each: the one starting where it ends; unique both ways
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
                // walk the chain from its head (or from 0 when it closes), n steps at most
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
                  // the joint in the closed pixel
                  if (a.ex < Xp0 || a.ex > Xp1 || a.ey < Yp0 || a.ey > Yp1) analytic = false;
                  // no fold back: not anti-parallel and collinear
                  int64_t ux = a.ex - a.sx, uy = a.ey - a.sy, vx = b.ex - b.sx, vy = b.ey - b.sy;
                  if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) analytic = false;
                }
                // no contact between segments not adjacent in it: an open chain weakly monotone in x or in y (with
                // no fold back) is simple; a closed one, or one turning both ways, takes the mask
                if (analytic && closed) analytic = false;
                bool xp = true, xn = true, yp = true, yn = true;
                for (int k = 0; analytic && k < n; ++k) {
                  const Edge& a = *in[size_t(k)];
                  xp = xp && a.ex >= a.sx, xn = xn && a.ex <= a.sx, yp = yp && a.ey >= a.sy, yn = yn && a.ey <= a.sy;
                }
                if (analytic && !(xp || xn || yp || yn)) analytic = false;
              }
            }
            if (analytic) {
              ++ts.analytic;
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
                  part = (yb - ya) * kAreaUnit;  // the pixel lies right of the edge over these rows
                } else if (lo >= Xp1 * e.dy) {
                  part = 0;
                } else {
                  // the crossings from the canonical endpoint nearer the rows, in float32 (FXP's float setup)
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
              cov = cov_of(A, p.rule);
              kind = 3;
              dbgA = A;
              bits = 0;
              for (int j = 0; j < 4; ++j)
                if (cover(winding(ed, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]]), p.rule)) bits |= 1u << j;
            } else {
              ++ts.masked;
              kind = 4;
              {
                uint64_t nt = 0;
                for (const Edge& e : ed.edges) nt += meets(e, Xp0, Xp1, Yp0, Yp1);
                ts.mask_touch += nt, ts.mask_cnt += ed.edges.size();
                if (nt > uint64_t(kMaxShortcut)) ++ts.many, ts.many_touch += nt, ts.many_cnt += ed.edges.size();
              }
              mask = true;
              M = 0;
              for (int k = 0; k < 64; ++k)
                if (cover(winding(ed, Xp0 + sxq[k], Yp0 + syq[k]), p.rule)) M |= 1ull << k;
              cov = uint32_t(std::popcount(M)) * 1024u;
              bits = 0;
              for (int j = 0; j < 4; ++j) bits |= unsigned((M >> pos[j]) & 1) << j;
            }
          }
          if (px == dbg_x_ && py == dbg_y_)
            std::fprintf(stderr, "model px (%d,%d) s=%zu draw=%u kind=%d complex=%d cov=%u bits=%u A=%lld\n", px, py, i,
                         en.draw, kind, int(complex), cov, bits, (long long)dbgA);
          if (keep_ && en.edged) {
            const size_t q = (i - cut) * 256 + size_t(ly * 16 + lx);
            if (!touches[i]) kst[q] = cov ? 1 : 0;
            else if (complex) kst[q] = 3, kval[q] = M;
            else kst[q] = 2, kval[q] = uint64_t(cov) | (uint64_t(bits) << 17);
          }
          // composite in paint order
          if (complex) {
            if (mask) fr.apply_mask(M, p.fixed, p.opaque);
            else if (cov) fr.apply_all(p.fixed, p.opaque);
          } else if (cov) {
            C4 cc = scale(p.fixed, cov);
            sc = (p.opaque && cov >= 65536) ? cc : over(sc, cc);
          }
          const float a = p.color[3];
          for (int j = 0; j < 4; ++j)
            if ((bits >> j) & 1) t[j] = t[j] * (1.f - a);
        }
        C4 c = complex ? fr.mean() : sc;
        if (complex) ts.frag_overflows += fr.overflows;
        // the final colour over the background (the judge's rule: q(c + (1 - c.a) bg), float32)
        const float k = 1.f - float(c[3]) * 0x1p-24f;
        uint8_t* o = &out.rgba8[(size_t(py) * size_t(W) + size_t(px)) * 4];
        for (int i = 0; i < 4; ++i) o[i] = judge::q(float(c[size_t(i)]) * 0x1p-24f + k * bg[size_t(i)]);
        float* b = &out.bs[(size_t(py) * size_t(W) + size_t(px)) * 4];
        for (int j = 0; j < 4; ++j) b[j] = 1.f - t[j];
      }
    if (keep_ && kn > 0) {  // the record (chunk offsets relative to the record; made absolute when joined)
      std::vector<uint32_t>& r = recs[size_t(ti)];
      size_t ne = 0;
      for (size_t j = 0; j < kn; ++j) ne += all[cut + j].edged ? 1 : 0;
      const bool cxf = ne >= 2;
      r.push_back(uint32_t(kn) | (cxf ? 1u << 16 : 0u));
      if (cxf)
        for (int k = 0; k < 4; ++k) r.push_back(uint32_t(kcx[k])), r.push_back(uint32_t(kcx[k] >> 32));
      for (size_t j = 0; j < kn; ++j) {
        const Entry& en = all[cut + j];
        const bool os = !en.edged && work[en.draw].paint.opaque;
        r.push_back(en.draw | (en.edged ? 1u << 31 : 0u) | (os ? 1u << 30 : 0u));
      }
      const size_t tab = r.size();
      r.resize(tab + 8 * ne, 0);
      for (size_t j = 0, e = 0; j < kn; ++j) {
        if (!all[cut + j].edged) continue;
        for (int c = 0; c < 8; ++c) {
          uint32_t rw[2] = {0, 0};
          for (int h = 0; h < 2; ++h)
            for (int lx = 0; lx < 16; ++lx) {
              const uint8_t k = kst[j * 256 + size_t((2 * c + h) * 16 + lx)];
              if (k == 1) rw[h] |= 1u << lx;
              if (k >= 2) rw[h] |= 1u << (16 + lx);
            }
          if ((rw[0] | rw[1]) == 0) continue;
          r[tab + 8 * e + size_t(c)] = uint32_t(r.size());
          r.push_back(rw[0]), r.push_back(rw[1]);
          for (int p = 32 * c; p < 32 * c + 32; ++p) {
            const uint8_t k = kst[j * 256 + size_t(p)];
            const uint64_t v = kval[j * 256 + size_t(p)];
            if (k == 2) r.push_back(uint32_t(v));
            if (k == 3) r.push_back(uint32_t(v)), r.push_back(uint32_t(v >> 32));
          }
        }
        ++e;
      }
    }
  });
  if (keep_) {  // joined in tile order (the GPU's order is its allocator's; the content is the same)
    out.gkey = geometry_key(dl);
    out.kc.assign(1, 0);
    out.kc_off.assign(size_t(TX) * size_t(TY), 0);
    for (size_t t = 0; t < recs.size(); ++t) {
      if (recs[t].empty()) continue;
      const uint32_t base = uint32_t(out.kc.size());
      out.kc_off[t] = base;
      const uint32_t n = recs[t][0] & 0xFFFFu;
      const size_t e0 = (recs[t][0] >> 16 & 1u) ? 9 : 1;
      size_t ne = 0;
      for (size_t j = 0; j < n; ++j) ne += recs[t][e0 + j] >> 31;
      for (size_t k = e0 + n; k < e0 + n + 8 * ne; ++k)
        if (recs[t][k]) recs[t][k] += base;
      out.kc.insert(out.kc.end(), recs[t].begin(), recs[t].end());
    }
  }

  if (st) {
    for (const Stats& t : tstats) {
      s.entries += t.entries, s.culled += t.culled, s.tiles += t.tiles, s.empty_tiles += t.empty_tiles;
      s.complex_px += t.complex_px, s.analytic += t.analytic, s.masked += t.masked, s.uniform += t.uniform;
      s.solid_px += t.solid_px, s.edge_evals += t.edge_evals, s.frag_overflows += t.frag_overflows;
      s.max_entries = std::max(s.max_entries, t.max_entries);
      s.max_all_entries = std::max(s.max_all_entries, t.max_all_entries);
      s.max_edged = std::max(s.max_edged, t.max_edged);
      for (int b = 0; b < 12; ++b) s.edged_hist[b] += t.edged_hist[b];
      s.mask_touch += t.mask_touch, s.mask_cnt += t.mask_cnt, s.many += t.many, s.many_touch += t.many_touch;
      s.many_cnt += t.many_cnt, s.max_cnt = std::max(s.max_cnt, t.max_cnt);
    }
    *st = s;
  }
}

uint64_t Model::geometry_key(const t0::DisplayList& dl) {
  // the grid first: records of two grids never pass each other's guard
  uint64_t h = mix64(mix64(uint64_t(kGridBits)) ^ uint64_t(dl.draws.size()) ^ (uint64_t(dl.width) << 32) ^
                     (uint64_t(dl.height) << 48));
  for (const t0::Draw& d : dl.draws) {
    const bool shows = !(d.color[3] == 0.f || d.path->empty());
    h = mix64(h ^ uint64_t(reinterpret_cast<uintptr_t>(d.path)) ^ (shows ? 1ull << 63 : 0));
    const curve::Affine& t = d.transform;
    for (float m : {t.a, t.b, t.c, t.d, t.e, t.f}) h = mix64(h ^ std::bit_cast<uint32_t>(m));
    h = mix64(h ^ uint64_t(d.rule == t0::FillRule::EvenOdd));
  }
  return h;
}

bool Model::composite_kept(const Output& kept, const t0::DisplayList& dl, const Background& bg, Output& out,
                           const Output* ranks, bool unguarded) {
  const int W = kept.width, H = kept.height, TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
  if (kept.kc_off.size() != size_t(TX) * size_t(TY)) throw std::invalid_argument("g2: no kept coverage");
  if (!ranks && !unguarded && kept.gkey != geometry_key(dl)) return false;  // stored indices are this frame's only then
  const t0::SamplePattern& pat = t0::standard_pattern();
  int pos[4];
  for (int j = 0; j < 4; ++j) pos[j] = pat.bits[size_t(j)];
  out.width = W, out.height = H;
  out.rgba8.assign(size_t(W) * size_t(H) * 4, 0);
  out.bs.assign(size_t(W) * size_t(H) * 4, 0.f);
  if (ranks) out.rgba8 = ranks->rgba8, out.bs = ranks->bs;
  const std::vector<uint32_t>& kc = kept.kc;
  for (int ti = 0; ti < TX * TY; ++ti) {
    const int tx = ti % TX, ty = ti / TX;
    const uint32_t r = kept.kc_off[size_t(ti)];
    if (ranks && (r == 0 || ranks->kc_off[size_t(ti)] == 0 || ranks->ckey[size_t(ti)] != kept.ckey[size_t(ti)])) continue;
    const uint32_t n = r ? kc[r] & 0xFFFFu : 0u;
    const bool anyc = r && ((kc[r] >> 16) & 1u);
    const uint32_t e0 = r + (anyc ? 9u : 1u);
    // with ranks: this frame's draws at the same ranks (its own record of the tile)
    const uint32_t* ewp = n ? &kc[e0] : nullptr;
    if (ranks) {
      const uint32_t rr = ranks->kc_off[size_t(ti)];
      if ((ranks->kc[rr] & 0xFFFFu) != n) throw std::logic_error("g2: equal coverage keys, different entry counts");
      ewp = &ranks->kc[rr + ((ranks->kc[rr] >> 16 & 1u) ? 9u : 1u)];
    }
    // the entries' words and chunk tables, and each edged entry's read position in its current chunk
    std::vector<uint32_t> ew(n), tab(n, 0), rd(n, 0);
    std::vector<Paint> pt(n);
    for (uint32_t j = 0, e = 0; j < n; ++j) {
      ew[j] = (kc[e0 + j] & 0xC0000000u) | (ewp[j] & 0x3FFFFFFFu);
      if (ew[j] >> 31) tab[j] = e0 + n + 8 * e++;
      if ((ew[j] & 0x3FFFFFFFu) >= dl.draws.size()) return false;
      const t0::Draw& d = dl.draws[ew[j] & 0x3FFFFFFFu];
      if (d.color[3] == 0.f || d.path->empty()) return false;  // not drawn
      if (!(ew[j] >> 31) && bool((ew[j] >> 30) & 1u) != (d.color[3] == 1.f)) return false;  // the cut moved
      for (int k = 0; k < 4; ++k) {
        pt[j].color[size_t(k)] = d.color[size_t(k)] == 0.f ? 0.f : d.color[size_t(k)];
        pt[j].fixed[size_t(k)] = t0::to_fixed(pt[j].color[size_t(k)]);
      }
      pt[j].opaque = d.color[3] == 1.f;
      pt[j].rule = 0;
    }
    for (int ly = 0; ly < kTile; ++ly)
      for (int lx = 0; lx < kTile; ++lx) {
        const int px = tx * kTile + lx, py = ty * kTile + ly, q = ly * 16 + lx;
        const bool complex = anyc && ((kc[r + 1 + uint32_t(q >> 5)] >> (q & 31)) & 1u);
        C4 sc{0, 0, 0, 0};
        Frags fr;
        if (complex) fr.reset();
        float t[4] = {1, 1, 1, 1};
        for (uint32_t j = 0; j < n; ++j) {
          const Paint& p = pt[j];
          uint32_t cov = 65536;
          uint64_t M = ~0ull;
          bool mask = false;
          unsigned bits = 15;
          if (ew[j] >> 31) {
            const uint32_t ch = kc[tab[j] + uint32_t(ly >> 1)];
            if ((ly & 1) == 0 && lx == 0) rd[j] = ch + 2;
            const uint32_t row = ch ? kc[ch + uint32_t(ly & 1)] : 0u;
            if ((row >> (16 + lx)) & 1u) {
              if (complex) {
                M = uint64_t(kc[rd[j]]) | (uint64_t(kc[rd[j] + 1]) << 32);
                rd[j] += 2;
                mask = true;
                cov = uint32_t(std::popcount(M)) * 1024u;
                bits = 0;
                for (int k = 0; k < 4; ++k) bits |= unsigned((M >> pos[k]) & 1) << k;
              } else {
                cov = kc[rd[j]] & 0x1FFFFu;
                bits = kc[rd[j]] >> 17;
                rd[j] += 1;
              }
            } else if (!((row >> lx) & 1u)) {
              cov = 0, bits = 0, M = 0;
            }
          }
          if (complex) {
            if (mask) fr.apply_mask(M, p.fixed, p.opaque);
            else if (cov) fr.apply_all(p.fixed, p.opaque);
          } else if (cov) {
            C4 cc = scale(p.fixed, cov);
            sc = (p.opaque && cov >= 65536) ? cc : over(sc, cc);
          }
          const float a = p.color[3];
          for (int k = 0; k < 4; ++k)
            if ((bits >> k) & 1) t[k] = t[k] * (1.f - a);
        }
        if (px >= W || py >= H) continue;
        C4 c = complex ? fr.mean() : sc;
        const float k = 1.f - float(c[3]) * 0x1p-24f;
        uint8_t* o = &out.rgba8[(size_t(py) * size_t(W) + size_t(px)) * 4];
        for (int i = 0; i < 4; ++i) o[i] = judge::q(float(c[size_t(i)]) * 0x1p-24f + k * bg[size_t(i)]);
        float* b = &out.bs[(size_t(py) * size_t(W) + size_t(px)) * 4];
        for (int j = 0; j < 4; ++j) b[j] = 1.f - t[j];
      }
  }
  return true;
}

}  // namespace palladion::render::coverage2d
