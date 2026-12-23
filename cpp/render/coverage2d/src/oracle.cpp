// X1: scalar coverage and independent direct / record walks. Ported
// from the verified G2 checkpoint; do not substitute host AA primitives.
#include "palladion/render/coverage2d/oracle.h"

#include "denorm.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/key.h"
#include "palladion/render/coverage2d/transfer.h"

namespace palladion::render::coverage2d {
namespace {

namespace curve = palladion::curve;

constexpr int kTileGrid = kTile * kGrid;
constexpr int kMaxShortcut = 8;
constexpr float kInvGrid = 1.f / kGrid;
constexpr int kAreaUnit = 65536 / kGrid;

struct Seg { int32_t x0, y0, x1, y1; };

uint32_t offset(size_t n) {
  if (n > UINT32_MAX) throw std::length_error("coverage2d: record region too large");
  return uint32_t(n);
}

// The two hardware-independent tiny-float rules apply even before culling.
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
void flatten_curve(const curve::Point* cp, int npts, float tolerance, const curve::Bounds* view,
                   std::vector<curve::Point>& out) {
  bool rev = false;
  for (int i = 0; i < npts; ++i) {
    curve::Point f = cp[i], r = cp[npts - 1 - i];
    {  // rule 2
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
curve::Point flushed(curve::Point p) { return {flush_denormal(p.x), flush_denormal(p.y)}; }  // rule 1
LastMap flushed(const LastMap& m) {
  return {flush_denormal(m.a), flush_denormal(m.b), flush_denormal(m.c), flush_denormal(m.d),
          flushed(m.about), flushed(m.at)};
}
void flatten(const curve::Path& path, const LastMap& m0, float tolerance, std::vector<curve::Segment>& out,
             const curve::Bounds* view) {
  const LastMap m = flushed(m0);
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
        begin(m.apply(flushed(*pts++)));
        break;
      case curve::Verb::Line: {
        curve::Point p = m.apply(flushed(*pts++));
        line(p);
        open = true;
        break;
      }
      case curve::Verb::Quad:
      case curve::Verb::Cubic: {
        int np = v == curve::Verb::Quad ? 3 : 4;
        curve::Point cp[4];
        cp[0] = cur;
        for (int k = 1; k < np; ++k) cp[k] = m.apply(flushed(*pts++));
        flatten_curve(cp, np, tolerance, view, buf);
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
  void reset(const C4& base) {
    for (int f = 0; f < kFragments; ++f) fm[f] = 0, fc[f] = {0, 0, 0, 0};
    fm[0] = ~0ull;
    fc[0] = base;
  }
  void apply_mask(uint64_t M, const C4& c, uint32_t mode) {
    if (!M) return;
    if (replaces(mode, c)) {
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
      C4 nc = blend(mode, fc[f], c);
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
      }
    }
  }
  void apply_all(const C4& c, uint32_t mode) {
    if (replaces(mode, c)) {
      for (int f = 0; f < kFragments; ++f) fm[f] = 0;
      fm[0] = ~0ull;
      fc[0] = c;
      return;
    }
    for (int f = 0; f < kFragments; ++f) fc[f] = blend(mode, fc[f], c);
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
struct PreparedPaint {
  Paint paint;
  bool opaque;
  int rule;
};

struct DrawWork {
  bool visible = false;
  PreparedPaint paint;
  std::vector<Seg> segs;
  int tx0 = 0, tx1 = -1, ty0 = 0, ty1 = -1;  // its tiles (clamped to the frame)
  // path tiles over its bounding box, row-major: in-list segment count, backdrop (after the prefix)
  std::vector<uint32_t> count;
  std::vector<int32_t> backdrop;
  std::vector<std::pair<uint32_t, uint32_t>> inc;  // (path tile, segment), sorted by path tile
  std::vector<uint32_t> first;                      // per path tile: its first incidence (size + 1)
};

struct Entry {
  uint32_t draw, pt;  // draw, its path tile
  bool edged;
};


Y5 pack(const C4& c, const float (&t)[4]) {
  auto pair = [](float a, float b) { return uint32_t(half_bits(a)) | (uint32_t(half_bits(b)) << 16); };
  return {pair(float(c[0])*0x1p-24f, float(c[1])*0x1p-24f),
          pair(float(c[2])*0x1p-24f, float(c[3])*0x1p-24f),
          pair(1.f - t[0], 1.f - t[1]), pair(1.f - t[2], 1.f - t[3])};
}
}  // namespace

void Model::render(const t0::DisplayList& dl, Output& out, std::span<const uint8_t> demand, float tolerance,
                   std::span<const LastMap> maps, const Paints* paints) {
  run(dl, out, demand, tolerance, maps, paints, nullptr);
}

OracleBins Model::bins(const t0::DisplayList& dl, std::span<const LastMap> maps, float tolerance) {
  OracleBins bins;
  Output unused;
  run(dl, unused, {}, tolerance, maps, nullptr, &bins);
  return bins;
}

void Model::run(const t0::DisplayList& dl, Output& out, std::span<const uint8_t> demand, float tolerance,
                std::span<const LastMap> maps, const Paints* paints, OracleBins* bins) {
  if (dl.width > kGridLimit || dl.height > kGridLimit || dl.draws.size() > size_t(kIndexMask) + 1 ||
      !(tolerance > 0 && tolerance <= curve::kMaxDeviceTolerance))
    throw std::invalid_argument("coverage2d: invalid dimensions, draw index or tolerance");
  if (!maps.empty() && maps.size() != dl.draws.size()) throw std::invalid_argument("coverage2d: a map per draw");
  if (paints && paints->draws.size() != dl.draws.size()) throw std::invalid_argument("coverage2d: a paint per draw");
  const std::span<const PlacedGradient> gradients = paints ? paints->gradients : std::span<const PlacedGradient>{};
  const std::optional<C4> based = paints ? paints->base : std::nullopt;
  const int W = dl.width, H = dl.height;
  if (W <= 0 || H <= 0) throw std::invalid_argument("g2: empty frame");
  const int TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
  // FXP's frame alignment (production's wide tiles of 64 and rows of 4): the flatten view and the bands, so the
  // snapped geometry is FxpBuilder's.
  const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
  const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  Grid grid;
  {
    const float b = guard_band(WA, HA);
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
    w.visible = false;
    if (d.color[3] == 0.f) return;  // its path is never read
    if (!d.path) throw std::invalid_argument("coverage2d: missing path");
    if (d.path->empty()) return;
    w.visible = true;
    if (paints) w.paint.paint = paints->draws[size_t(di)];
    else {
      w.paint.paint.entity = d.entity;
      for (size_t k = 0; k < 4; ++k) w.paint.paint.color[k] = d.color[k] == 0.f ? 0.f : d.color[k];  // one zero (production's prepare)
    }
    w.paint.opaque = w.paint.paint.opaque();
    w.paint.rule = d.rule == t0::FillRule::EvenOdd ? 1 : 0;
    const LastMap map = maps.empty() ? plain_map(d.transform) : maps[size_t(di)];
    // tiles: the path's local bounds through the draw's transform, grown by a margin covering the rounding of the
    // transform and the snap (the kernels compute the same before flattening)
    {
      float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
      for (const auto& p0 : d.path->points()) {
        const curve::Point p = flat::flushed(p0);
        lx0 = std::min(lx0, p.x), lx1 = std::max(lx1, p.x), ly0 = std::min(ly0, p.y), ly1 = std::max(ly1, p.y);
      }
      const LastMap m = flat::flushed(map);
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
                           std::max(std::fabs(m.at.x), std::fabs(m.at.y)));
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
    flat::flatten(*d.path, map, tolerance, raw, &view);
    for (const auto& s : raw) clip(grid, s.x0, s.y0, s.x1, s.y1, 0, w.segs);
    const int bw = w.tx1 - w.tx0 + 1, bh = w.ty1 - w.ty0 + 1;
    w.count.assign(size_t(bw) * size_t(bh), 0);
    std::vector<int32_t> delta(size_t(bw) * size_t(bh), 0);
    if (w.segs.size() > INT32_MAX) throw std::length_error("coverage2d: winding range");
    for (uint32_t si = 0; si < w.segs.size(); ++si) {
      const Edge e = edge_of(w.segs[si]);
      const int64_t ymin = e.yt, ymax = e.yt + e.dy;
      // in-list: every tile whose closed box the segment meets
      int r0 = int(std::max<int64_t>(first_closed_tile(ymin), w.ty0)), r1 = int(std::min<int64_t>(fdiv(ymax, kTileGrid), w.ty1));
      for (int r = r0; r <= r1; ++r) {
        XRange xr;
        if (!x_in_band(e, int64_t(r) * kTileGrid, int64_t(r + 1) * kTileGrid, xr)) continue;
        int c0 = int(std::max<int64_t>(first_closed_tile(xr.lo, xr.den), w.tx0));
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
    std::sort(w.inc.begin(), w.inc.end());
    w.first.assign(w.count.size() + 1, 0);
    for (size_t pt = 0, k = 0; pt <= w.count.size(); ++pt) {
      while (k < w.inc.size() && w.inc[k].first < pt) ++k;
      w.first[pt] = offset(k);
    }
  });

  // ---- tile lists: per tile its draws in paint order (edged, or solid where the winding there covers)
  std::vector<std::vector<Entry>> tiles(size_t(TX) * size_t(TY));
  for (uint32_t di = 0; di < ND; ++di) {
    const DrawWork& w = work[di];
    if (!w.visible) continue;
    const int bw = w.tx1 - w.tx0 + 1;
    for (uint32_t pt = 0; pt < w.count.size(); ++pt) {
      bool edged = w.count[pt] > 0;
      if (!edged && !cover(w.backdrop[pt], w.paint.rule)) continue;
      int tx = w.tx0 + int(pt) % bw, ty = w.ty0 + int(pt) / bw;
      tiles[size_t(ty) * size_t(TX) + size_t(tx)].push_back({di, pt, edged});
    }
  }

  if (bins) {
    bins->resize(tiles.size());
    for (size_t i = 0; i < tiles.size(); ++i) {
      for (const auto& e : tiles[i]) {
        const auto& w = work[e.draw];
        OracleEntry entry{e.draw, w.backdrop[e.pt], bool(w.paint.rule), w.paint.opaque, {}};
        for (uint32_t k = w.first[e.pt]; k < w.first[e.pt + 1]; ++k) {
          const auto& s = w.segs[w.inc[k].second];
          entry.segments.push_back({s.x0, s.y0, s.x1, s.y1});
        }
        std::sort(entry.segments.begin(), entry.segments.end());
        bins->at(i).push_back(std::move(entry));
      }
    }
    return;
  }

  // ---- 4: per tile, per pixel
  out.width = W, out.height = H;
  if (!demand.empty() && demand.size() != tiles.size())
    throw std::invalid_argument("coverage2d: need one promotion flag per tile");
  const Key seed = frame_seed(W, H, tolerance, sxq, syq, pos);
  std::vector<std::vector<uint32_t>> recs(tiles.size());
  std::vector<int> side(demand.size(), -1);
  out.index.resize(tiles.size());
  out.masks.clear();
  for (size_t i = 0; i < demand.size(); ++i) if (demand[i]) {
    side[i] = int(out.masks.size());
    out.masks.push_back({uint32_t(i), {}, std::vector<uint32_t>(8)});
  }
  out.pixels.resize(size_t(W) * H);
  out.entity.resize(out.pixels.size());
  pool_.parallel_for(TX * TY, [&](int ti, int) {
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
    Key& key = out.index[ti].key;
    key = tile_seed(seed, tx, ty, uint32_t(all.size() - cut));
    Masks* extra = !side.empty() && side[ti] >= 0 ? &out.masks[side[ti]] : nullptr;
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
      uint32_t rank = uint32_t(i - cut);
      key_entry(key, rank, w.paint.rule, w.backdrop[en.pt], en.edged, !en.edged && w.paint.opaque, w.count[en.pt]);
      if (!en.edged) continue;
      Ed& ed = eds[i];
      int64_t K = w.backdrop[en.pt];
      for (uint32_t k = w.first[en.pt]; k < w.first[en.pt + 1]; ++k) {
        const auto& seg = w.segs[w.inc[k].second];
        key_segment(key, rank, seg.x0, seg.y0, seg.x1, seg.y1);
        Edge e = edge_of(seg);
        if (in_rows(e, top) && right_of(e, L, top)) K -= e.dir;
        ed.edges.push_back(e);
      }
      ed.K = K;
    }
    if (extra) extra->key = key;
    // what the record keeps per (entry from the cut, pixel): 0 none, 1 full (no segment meets it), 2 met in a simple
    // pixel (val: cov | bits << 17), 3 met in a complex pixel (val: the mask)
    const size_t kn = all.size() - cut;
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
        if (complex) kcx[(ly * 16 + lx) >> 6] |= 1ull << ((ly * 16 + lx) & 63);
        C4 sc = based.value_or(kClear);
        Frags fr;
        if (complex) fr.reset(sc);
        float t[4];
        std::ranges::fill(t, based ? 0.f : 1.f);
        uint32_t entity = 0;
        for (size_t i = cut; i < all.size(); ++i) {
          const Entry& en = all[i];
          const PreparedPaint& p = work[en.draw].paint;
          uint32_t cov = 65536;  // 2^-16
          uint64_t M = ~0ull;    // the coverage mask, when it is one
          bool mask = false;
          unsigned bits = 15;
          if (en.edged && !touches[i]) {
            bool c = cover(winding(eds[i], Xp0 + kGrid / 2, Yp0 + kGrid / 2), p.rule);
            cov = c ? 65536 : 0;
            bits = c ? 15 : 0;
            M = c ? ~0ull : 0;
          } else if (en.edged) {
            const Ed& ed = eds[i];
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
              bits = 0;
              for (int j = 0; j < 4; ++j)
                if (cover(winding(ed, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]]), p.rule)) bits |= 1u << j;
            } else {
              mask = true;
              M = 0;
              for (int k = 0; k < 64; ++k)
                if (cover(winding(ed, Xp0 + sxq[k], Yp0 + syq[k]), p.rule)) M |= 1ull << k;
              cov = uint32_t(std::popcount(M)) * 1024u;
              bits = 0;
              for (int j = 0; j < 4; ++j) bits |= unsigned((M >> pos[j]) & 1) << j;
            }
          }
          if (extra && !complex && touches[i]) {
            if (!mask) {
              M = 0;
              for (int k = 0; k < 64; ++k)
                if (cover(winding(eds[i], Xp0 + sxq[k], Yp0 + syq[k]), p.rule)) M |= 1ull << k;
            }
            const unsigned q = unsigned(ly * 16 + lx);
            extra->words[q >> 5] |= 1u << (q & 31);
            extra->words.push_back(uint32_t(M));
            extra->words.push_back(uint32_t(M >> 32));
          }
          if (en.edged) {
            const size_t q = (i - cut) * 256 + size_t(ly * 16 + lx);
            if (!touches[i]) kst[q] = cov ? 1 : 0;
            else if (complex) kst[q] = 3, kval[q] = M;
            else kst[q] = 2, kval[q] = uint64_t(cov) | (uint64_t(bits) << 17);
          }
          // composite in paint order
          const uint32_t mode = p.paint.blend();
          const C4 color = cov || bits ? colour_at(p.paint, gradients, px, py) : kClear;
          if (complex) {
            if (mask) fr.apply_mask(M, color, mode);
            else if (cov) fr.apply_all(color, mode);
          } else if (cov) {
            C4 cc = scale(color, cov);
            sc = replaces(mode, color) && cov >= 65536 ? cc : blend(mode, sc, cc);
          }
          if (bits & 1) entity = p.paint.entity;
          const float keep = keep_of(p.paint, color);
          for (int j = 0; j < 4; ++j)
            if ((bits >> j) & 1) t[j] = t[j] * keep;
        }
        C4 c = complex ? fr.mean() : sc;
        const size_t pixel = size_t(py) * W + px;
        out.pixels[pixel] = pack(c, t);
        out.entity[pixel] = entity;
      }
    if (kn > 0) {
      std::vector<uint32_t>& r = recs[size_t(ti)];
      size_t ne = 0;
      for (size_t j = 0; j < kn; ++j) ne += all[cut + j].edged ? 1 : 0;
      const bool cxf = ne >= 2;
      r.push_back(uint32_t(kn));
      r.push_back(cxf ? kHasComplex : 0);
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
          r[tab + 8 * e + size_t(c)] = offset(r.size());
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
  out.words.clear();
  for (size_t i = 0; i < recs.size(); ++i) {
    const auto& r = recs[i];
    offset(out.words.size() + r.size());
    out.index[i].offset = offset(out.words.size());
    out.index[i].length = offset(r.size());
    out.words.insert(out.words.end(), r.begin(), r.end());
  }
}

FlatValue composite_solids(Record entries, const Paints& paints) {
  C4 c = paints.base.value_or(kClear);
  float t[4];
  std::ranges::fill(t, paints.base ? 0.f : 1.f);
  uint32_t entity = 0;
  for (const uint32_t e : entries) {
    if (e & kEdged || (e & kIndexMask) >= paints.draws.size() || paints.draws[e & kIndexMask].kind() != PAINT_SOLID)
      throw std::invalid_argument("coverage2d: not a solid");
    const auto& paint = paints.draws[e & kIndexMask];
    const C4 color = colour_at(paint, {}, 0, 0);
    c = blend(paint.blend(), c, color);
    for (float& a : t) a *= keep_of(paint, color);
    entity = paint.entity;
  }
  return {pack(c, t), entity};
}

// Walk expanded rows, not geometry. This also checks that a stored
// record is sufficient: no flatten, winding, cut or classification here.
Overlay replay(Coverage coverage, const Paints& paints) {
  const int w = coverage.width, h = coverage.height;
  if (w <= 0 || h <= 0 || w > kGridLimit || h > kGridLimit)
    throw std::invalid_argument("coverage2d: invalid replay size");
  const int cols = (w + 15) / 16;
  if (coverage.index.size() != size_t(cols) * ((h + 15) / 16))
    throw std::invalid_argument("coverage2d: incomplete directory");
  Overlay out;
  out.pixels.resize(size_t(w) * h);
  out.entity.resize(out.pixels.size());
  const auto& pos = t0::standard_pattern().bits;
  struct Cursor {
    const uint32_t* rows = nullptr;
    const uint32_t* data = nullptr;
    const Paint* paint = nullptr;
  };
  const FlatValue nothing = composite_solids({}, paints);
  for (size_t tile = 0; tile < coverage.index.size(); ++tile) {
    auto words = canonical(coverage.tile(tile));
    if (words.empty()) {
      if (paints.base)
        for (int y = int(tile / cols) * 16; y < std::min(int(tile / cols) * 16 + 16, h); ++y)
          for (int x = int(tile % cols) * 16; x < std::min(int(tile % cols) * 16 + 16, w); ++x) out.pixels[size_t(y) * w + x] = nothing.y5;
      continue;
    }
    const auto* cx = words[1] ? words.data() + 2 : nullptr;
    const auto* entry = words.data() + (cx ? 10 : 2);
    const auto* read = entry + words[0];
    std::vector<Cursor> list(words[0]);
    for (auto& cmd : list) {
      const uint32_t e = *entry++, index = e & kIndexMask;
      if (index >= paints.draws.size()) throw std::invalid_argument("coverage2d: draw index");
      const auto& paint = paints.draws[index];
      cmd.paint = &paint;
      if ((paint.plain() && paint.color[3] == 0) || (!(e & kEdged) && bool(e & kOpaqueSolid) != paint.opaque()))
        throw std::invalid_argument("coverage2d: stale visibility or opaque cut");
      if (e & kEdged) {
        cmd.rows = read;
        cmd.data = read += 16;
        for (int y = 0; y < 16; ++y) {
          const uint32_t touched = cmd.rows[y] >> 16;
          const uint32_t complex = cx ? cx[y/2] >> (16*(y%2)) : 0;
          read += std::popcount(touched) + std::popcount(touched & complex);
        }
      }
    }
    for (int q = 0; q < 256; ++q) {
      const int x = int(tile % cols) * 16 + q%16, y = int(tile / cols) * 16 + q/16;
      const bool complex = cx && ((cx[q/32] >> (q%32)) & 1);
      C4 simple = paints.base.value_or(kClear);
      Frags fr;
      if (complex) fr.reset(simple);
      float t[4];
      std::ranges::fill(t, paints.base ? 0.f : 1.f);
      uint32_t entity = 0;
      for (auto& cmd : list) {
        const uint32_t row = cmd.rows ? cmd.rows[q/16] : 0xffff;
        const bool touched = row & (1u << (16 + q%16));
        if (!touched && !(row & (1u << (q%16)))) continue;
        const uint32_t mode = cmd.paint->blend();
        const C4 color = colour_at(*cmd.paint, paints.gradients, x, y);
        unsigned bits = 15;
        if (touched && complex) {
          uint64_t mask = cmd.data[0] | (uint64_t(cmd.data[1]) << 32);
          cmd.data += 2;
          fr.apply_mask(mask, color, mode);
          bits = 0;
          for (int k = 0; k < 4; ++k) bits |= unsigned((mask >> pos[k]) & 1) << k;
        } else if (touched) {
          const uint32_t v = *cmd.data++;
          simple = blend(mode, simple, scale(color, v & 0x1ffff));
          bits = v >> 17;
        } else if (complex) fr.apply_all(color, mode);
        else simple = blend(mode, simple, color);
        if (bits & 1) entity = cmd.paint->entity;
        const float keep = keep_of(*cmd.paint, color);
        for (int k = 0; k < 4; ++k) if ((bits >> k) & 1) t[k] *= keep;
      }
      if (x >= w || y >= h) continue;
      const size_t pixel = size_t(y) * w + x;
      out.pixels[pixel] = pack(complex ? fr.mean() : simple, t);
      out.entity[pixel] = entity;
    }
  }
  return out;
}

}  // namespace palladion::render::coverage2d
