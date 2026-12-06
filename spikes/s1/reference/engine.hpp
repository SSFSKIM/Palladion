// S1 independent 2D coverage reference: engine.
//
// Written straight from spikes/s1/common/PDL-FORMAT.md. No tiles, no strips, no masks:
// every sample is an exact point-in-polygon winding test on the path flattened in device
// space (double precision) with chord tolerance kTolPx, and compositing happens per sample.
//
// Two content renderers share the layer pipeline (filter -> clip -> opacity -> over parent):
//   Sampled : 256 samples/pixel, pattern S1_SX_R256/S1_SY_R256 (N-rooks: one sample per
//             x-stratum and per y-stratum, so a single axis-aligned edge errs < 1/256).
//   Exact   : no sampling. Each pixel row is cut into crossing-free trapezoids by every edge of
//             every draw (row_subbands); each trapezoid has a constant set of covering draws, is
//             composited exactly and weighted by its exact area per pixel (exact_render). On
//             axis-aligned rectangles this is the split-into-sub-cells definition.
#pragma once
#define R256 256  // samples.h sizes the R256 arrays with an undefined identifier `R256`.
#include "../common/pdl.h"
#include "../common/samples.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace ref {

constexpr int NS = 256;
constexpr double kTolPx = 0.001;  // flattening chord tolerance, device pixels
inline const float* const SX = S1_SX_R256;
inline const float* const SY = S1_SY_R256;
inline const int* const MSAA = S1_MSAA4_BITS_R256;  // R256 bit index of each 4x MSAA position

inline const std::array<int, NS>& msaa_of_k() {
  static const std::array<int, NS> t = [] {
    std::array<int, NS> a; a.fill(-1);
    for (int m = 0; m < 4; ++m) a[MSAA[m]] = m;
    return a;
  }();
  return t;
}

// ---------------------------------------------------------------- threading
inline int nthreads() {
  static int n = [] {
    const char* e = getenv("REF_THREADS");
    int v = e ? atoi(e) : int(std::min(8u, std::max(1u, std::thread::hardware_concurrency())));
    return std::max(1, v);
  }();
  return n;
}
template <class F> void parallel_for(int n, F&& fn) {  // fn(index, thread_id)
  if (n <= 0) return;
  std::atomic<int> next{0};
  int T = std::min(nthreads(), n);
  auto work = [&](int tid) { for (;;) { int i = next.fetch_add(1); if (i >= n) break; fn(i, tid); } };
  std::vector<std::thread> th;
  for (int t = 1; t < T; ++t) th.emplace_back(work, t);
  work(0);
  for (auto& t : th) t.join();
}
inline double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---------------------------------------------------------------- math
struct M {
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;  // x' = a x + c y + e, y' = b x + d y + f
  M operator*(const M& o) const {
    return {a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d, b * o.c + d * o.d,
            a * o.e + c * o.f + e, b * o.e + d * o.f + f};
  }
  M inv() const {
    double det = a * d - b * c;
    if (det == 0) return {0, 0, 0, 0, 0, 0};
    double ia = d / det, ib = -b / det, ic = -c / det, id = a / det;
    return {ia, ib, ic, id, -(ia * e + ic * f), -(ib * e + id * f)};
  }
  void apply(double x, double y, double& X, double& Y) const { X = a * x + c * y + e; Y = b * x + d * y + f; }
};
inline M toM(const pdl::Affine& A) { return {A.a, A.b, A.c, A.d, A.e, A.f}; }
inline M device(const pdl::DisplayList& dl, uint32_t frame, double s, uint32_t g, const pdl::Affine& local) {
  return M{s, 0, 0, s, 0, 0} * toM(dl.group(frame, g).m) * toM(local);
}

struct C4 { float r = 0, g = 0, b = 0, a = 0; };
inline C4 premul8(const uint8_t c[4]) {
  float a = c[3] / 255.f;
  return {c[0] / 255.f * a, c[1] / 255.f * a, c[2] / 255.f * a, a};
}
inline C4 scale(C4 c, float k) { return {c.r * k, c.g * k, c.b * k, c.a * k}; }
inline void over(float* d, const C4& s) {  // premultiplied source-over, sRGB-encoded values
  float ia = 1.f - s.a;
  d[0] = s.r + ia * d[0]; d[1] = s.g + ia * d[1]; d[2] = s.b + ia * d[2]; d[3] = s.a + ia * d[3];
}
inline bool is_zero(const C4& c) { return c.r == 0 && c.g == 0 && c.b == 0 && c.a == 0; }

struct IRect {
  int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  bool empty() const { return x1 <= x0 || y1 <= y0; }
  int w() const { return std::max(0, x1 - x0); }
  int h() const { return std::max(0, y1 - y0); }
  IRect operator&(const IRect& o) const { return {std::max(x0, o.x0), std::max(y0, o.y0), std::min(x1, o.x1), std::min(y1, o.y1)}; }
  IRect operator|(const IRect& o) const {
    if (empty()) return o;
    if (o.empty()) return *this;
    return {std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1)};
  }
  IRect dilate(int r) const { return empty() ? *this : IRect{x0 - r, y0 - r, x1 + r, y1 + r}; }
  IRect shift(double dx, double dy) const {  // covering rect of a fractional shift
    if (empty()) return *this;
    return {int(std::floor(x0 + dx)), int(std::floor(y0 + dy)), int(std::ceil(x1 + dx)), int(std::ceil(y1 + dy))};
  }
};

// ---------------------------------------------------------------- geometry
struct Edge { double xa, ya, xb, yb; int dir; };  // ya < yb; dir +1 if the original edge goes down (+y)

struct DevPath {
  std::vector<Edge> edges;
  bool empty = true;  // no points at all
  double bx0 = 0, by0 = 0, bx1 = 0, by1 = 0;  // device bbox of the flattened outline
  bool rectilinear = true;  // every non-horizontal edge is vertical
  int row0 = 0, row1 = 0;  // CSR over pixel rows [row0, row1) clamped to the frame
  std::vector<uint32_t> rs, ri;
  size_t n_segments = 0;
  IRect pix() const {  // pixels whose samples or area can be touched
    if (empty) return {};
    return {int(std::floor(bx0)), int(std::floor(by0)), int(std::floor(bx1)) + 1, int(std::floor(by1)) + 1};
  }
};

using P2 = std::array<double, 2>;

// Append a curve (P[0] = current point, already in pts) with uniform parameter steps whose chord
// error is <= tol. The curve is always evaluated in a canonical orientation (lexicographically
// smaller endpoint first), so a curve shared by two abutting paths in opposite directions yields
// bit-identical vertices in both.
inline void add_curve(std::vector<P2>& pts, const P2* P, int deg, double tol) {
  bool rev = P[deg][0] < P[0][0] || (P[deg][0] == P[0][0] && P[deg][1] < P[0][1]);
  P2 Q[4];
  for (int i = 0; i <= deg; ++i) Q[i] = rev ? P[deg - i] : P[i];
  int n;
  if (deg == 2) {
    double dd = std::hypot(Q[0][0] - 2 * Q[1][0] + Q[2][0], Q[0][1] - 2 * Q[1][1] + Q[2][1]);
    n = int(std::ceil(std::sqrt(dd / (4 * tol))));  // chord error <= |B''| h^2/8 = |d2|/(4 n^2)
  } else {
    double d1 = std::hypot(Q[0][0] - 2 * Q[1][0] + Q[2][0], Q[0][1] - 2 * Q[1][1] + Q[2][1]);
    double d2 = std::hypot(Q[1][0] - 2 * Q[2][0] + Q[3][0], Q[1][1] - 2 * Q[2][1] + Q[3][1]);
    n = int(std::ceil(std::sqrt(3 * std::max(d1, d2) / (4 * tol))));  // |B''| <= 6 max|d|
  }
  n = std::max(n, 1);
  std::vector<P2> t(n + 1);
  t[0] = Q[0];
  t[n] = Q[deg];
  for (int k = 1; k < n; ++k) {
    double u = double(k) / n, v = 1 - u;
    for (int c = 0; c < 2; ++c) {
      if (deg == 2) t[k][c] = v * v * Q[0][c] + 2 * v * u * Q[1][c] + u * u * Q[2][c];
      else t[k][c] = v * v * v * Q[0][c] + 3 * v * v * u * Q[1][c] + 3 * v * u * u * Q[2][c] + u * u * u * Q[3][c];
    }
  }
  if (rev) std::reverse(t.begin(), t.end());
  pts.insert(pts.end(), t.begin() + 1, t.end());
}

inline void add_edge(DevPath& D, const P2& p, const P2& q) {
  D.n_segments++;
  if (p[1] == q[1]) return;  // horizontal: no crossings
  if (p[0] != q[0]) D.rectilinear = false;
  if (p[1] < q[1]) D.edges.push_back({p[0], p[1], q[0], q[1], +1});
  else D.edges.push_back({q[0], q[1], p[0], p[1], -1});
}

// Flatten path `pi` under device matrix m. H = frame height in pixels (for the row index).
inline DevPath build_path(const pdl::DisplayList& dl, uint32_t pi, const M& m, int H, double tol = kTolPx) {
  DevPath D;
  const pdl::Path& p = dl.paths.at(pi);
  size_t pt = p.point_start;
  auto P = [&](size_t i) { P2 r; m.apply(dl.points[2 * i], dl.points[2 * i + 1], r[0], r[1]); return r; };
  std::vector<P2> cur;
  auto flush = [&]() {
    if (cur.size() > 1) {
      for (size_t i = 0; i + 1 < cur.size(); ++i) add_edge(D, cur[i], cur[i + 1]);
      add_edge(D, cur.back(), cur.front());  // implicit/explicit close
    }
    for (auto& q : cur) {
      if (D.empty) { D.bx0 = D.bx1 = q[0]; D.by0 = D.by1 = q[1]; D.empty = false; }
      D.bx0 = std::min(D.bx0, q[0]); D.bx1 = std::max(D.bx1, q[0]);
      D.by0 = std::min(D.by0, q[1]); D.by1 = std::max(D.by1, q[1]);
    }
  };
  for (uint32_t v = 0; v < p.verb_count; ++v) {
    uint8_t verb = dl.verbs[p.verb_start + v];
    switch (verb) {
      case pdl::MoveTo: flush(); cur.assign(1, P(pt++)); break;
      case pdl::LineTo: if (cur.empty()) cur.push_back(P(pt - 1)); cur.push_back(P(pt++)); break;
      case pdl::QuadTo: case pdl::CubicTo: {
        int deg = verb == pdl::QuadTo ? 2 : 3;
        P2 c[4];
        c[0] = cur.empty() ? P(pt - 1) : cur.back();
        if (cur.empty()) cur.push_back(c[0]);
        for (int k = 1; k <= deg; ++k) c[k] = P(pt++);
        add_curve(cur, c, deg, tol);
        break;
      }
      case pdl::Close: {
        P2 start = cur.empty() ? P2{0, 0} : cur.front();
        bool had = !cur.empty();
        flush();
        cur.clear();
        if (had) cur.push_back(start);  // a following LineTo continues from the subpath start
        break;
      }
      default: throw std::runtime_error("bad verb");
    }
  }
  flush();
  if (pt != p.point_start + p.point_count) throw std::runtime_error("path point count mismatch");
  // Row index: edge e can cross sample rows y in [ya, yb) -> pixel rows floor(ya) .. ceil(yb)-1.
  if (!D.empty) {
    D.row0 = std::max(0, int(std::floor(D.by0)));
    D.row1 = std::min(H, int(std::ceil(D.by1)) + 1);
    if (D.row1 < D.row0) D.row1 = D.row0;
    int R = D.row1 - D.row0;
    D.rs.assign(R + 1, 0);
    auto range = [&](const Edge& e, int& a, int& b) {
      a = std::max(D.row0, int(std::floor(e.ya)));
      b = std::min(D.row1, int(std::ceil(e.yb)));
    };
    for (auto& e : D.edges) { int a, b; range(e, a, b); for (int j = a; j < b; ++j) D.rs[j - D.row0 + 1]++; }
    for (int r = 0; r < R; ++r) D.rs[r + 1] += D.rs[r];
    D.ri.resize(D.rs[R]);
    std::vector<uint32_t> fill(D.rs.begin(), D.rs.end() - 1);
    for (uint32_t ei = 0; ei < D.edges.size(); ++ei) {
      int a, b; range(D.edges[ei], a, b);
      for (int j = a; j < b; ++j) D.ri[fill[j - D.row0]++] = ei;
    }
  }
  return D;
}

inline bool fill_in(int w, uint32_t rule) { return rule == 0 ? w != 0 : (w % 2) != 0; }

// Smallest integer i with i + s >= x (s exact dyadic, i + s exact in double).
inline int first_at_or_after(double x, double s) {
  int i = int(std::ceil(x - s));
  while (double(i - 1) + s >= x) --i;
  while (double(i) + s < x) ++i;
  return i;
}

using Xings = std::vector<std::pair<double, int>>;

// Crossings of path D with the horizontal line y (edges whose [ya, yb) contains y), sorted by x.
// Only edges indexed for pixel row j are scanned, so y must lie in [j, j+1).
inline void crossings(const DevPath& D, int j, double y, Xings& xs) {
  xs.clear();
  if (D.empty || j < D.row0 || j >= D.row1) return;
  for (uint32_t q = D.rs[j - D.row0]; q < D.rs[j - D.row0 + 1]; ++q) {
    const Edge& e = D.edges[D.ri[q]];
    if (e.ya <= y && y < e.yb) {
      double x = e.xa == e.xb ? e.xa : e.xa + (y - e.ya) * (e.xb - e.xa) / (e.yb - e.ya);
      xs.push_back({x, e.dir});
    }
  }
  std::sort(xs.begin(), xs.end());
}

// For sample k of pixel row j, call emit(i0, i1) for every maximal pixel range whose sample k lies
// inside the fill. A sample exactly on an edge belongs to the interval on its right (half-open in
// x, and [ya, yb) in y), so abutting fills partition the samples exactly.
template <class F> inline void sample_runs(const DevPath& D, uint32_t rule, int j, int k, Xings& xs, F&& emit) {
  crossings(D, j, j + double(SY[k]), xs);
  if (xs.empty()) return;
  double s = SX[k];
  int w = 0;
  for (size_t n = 0; n + 1 < xs.size(); ++n) {
    w += xs[n].second;
    if (fill_in(w, rule)) {
      int i0 = first_at_or_after(xs[n].first, s), i1 = first_at_or_after(xs[n + 1].first, s);
      if (i1 > i0) emit(i0, i1);
    }
  }
}

// Exact integral of the winding number over each pixel of R (row-major, R.w() * R.h()):
// integral = sum over edges of dir * \int clamp(i+1 - x_edge(y), 0, 1) dy, evaluated piecewise
// after splitting each edge at integer x and y. Equals the area coverage when winding is in {0,1}.
inline void winding_integral(const DevPath& D, const IRect& R, std::vector<double>& out) {
  int w = R.w(), h = R.h();
  std::vector<double> cell(size_t(w) * h, 0.0), carry(size_t(w + 1) * h, 0.0);
  std::vector<P2> pts;
  for (const Edge& e : D.edges) {
    if (e.yb <= R.y0 || e.ya >= R.y1) continue;
    double sl = (e.xb - e.xa) / (e.yb - e.ya);
    auto xat = [&](double y) { return y == e.ya ? e.xa : y == e.yb ? e.xb : e.xa + (y - e.ya) * sl; };
    int ja = std::max(R.y0, int(std::floor(e.ya))), jb = std::min(R.y1, int(std::ceil(e.yb)));
    for (int j = ja; j < jb; ++j) {
      double y0 = std::max(e.ya, double(j)), y1 = std::min(e.yb, double(j + 1));
      if (y1 <= y0) continue;
      double x0 = xat(y0), x1 = xat(y1);
      pts.clear();
      pts.push_back({x0, y0});
      if (x0 != x1) {
        double lo = std::min(x0, x1), hi = std::max(x0, x1);
        int m0 = int(std::floor(lo)) + 1, m1 = int(std::ceil(hi)) - 1;
        if (x0 < x1) for (int m = m0; m <= m1; ++m) pts.push_back({double(m), y0 + (m - x0) * (y1 - y0) / (x1 - x0)});
        else for (int m = m1; m >= m0; --m) pts.push_back({double(m), y0 + (m - x0) * (y1 - y0) / (x1 - x0)});
      }
      pts.push_back({x1, y1});
      size_t row = size_t(j - R.y0);
      for (size_t q = 0; q + 1 < pts.size(); ++q) {
        double dy = (pts[q + 1][1] - pts[q][1]) * e.dir;
        if (dy == 0) continue;
        double xm = 0.5 * (pts[q][0] + pts[q + 1][0]);
        int cx = int(std::floor(xm));
        if (cx < R.x0) carry[row * (w + 1)] += dy;
        else if (cx < R.x1) {
          cell[row * w + (cx - R.x0)] += dy * ((cx + 1) - xm);
          carry[row * (w + 1) + (cx - R.x0 + 1)] += dy;
        }
      }
    }
  }
  out.assign(size_t(w) * h, 0.0);
  for (int r = 0; r < h; ++r) {
    double acc = 0;
    for (int i = 0; i < w; ++i) { acc += carry[size_t(r) * (w + 1) + i]; out[size_t(r) * w + i] = cell[size_t(r) * w + i] + acc; }
  }
}

// ---- exact band geometry (sampling-free) ---------------------------------------------------
// A pixel row is cut into horizontal sub-bands at every edge endpoint and every edge-edge
// crossing, so inside a sub-band the edges are non-crossing straight segments with a fixed left
// to right order and every region between two consecutive edges is a trapezoid of constant
// winding. Areas of trapezoids within pixel columns are closed-form (Gcol), so this is exact up
// to double rounding for any fill rule and any winding.
inline double xat(const Edge& e, double y) {
  if (y == e.ya) return e.xa;
  if (y == e.yb || e.xa == e.xb) return y == e.yb ? e.xb : e.xa;
  return e.xa + (y - e.ya) * (e.xb - e.xa) / (e.yb - e.ya);
}
// \int over the band of clamp(x(y) - i, 0, 1) dy for x linear from u0 + i (top) to u1 + i (bottom).
inline double Phi(double u) { return u <= 0 ? 0 : u < 1 ? 0.5 * u * u : u - 0.5; }
inline double Gcol(double u0, double u1, double h) {
  double du = u1 - u0;
  if (std::fabs(du) < 1e-7) return h * std::clamp(0.5 * (u0 + u1), 0.0, 1.0);
  return h * (Phi(u1) - Phi(u0)) / du;
}
struct BandEdge { double x0, x1; int dir; int item; };
struct EdgeRef { const Edge* e; int item; };

// Calls fn(s0, s1, edges) for every crossing-free sub-band of pixel row j, edges sorted left to right.
template <class F> inline void row_subbands(int j, const std::vector<EdgeRef>& E, F&& fn) {
  std::vector<double> ys{double(j), double(j + 1)};
  for (const EdgeRef& r : E) {
    if (r.e->ya > j && r.e->ya < j + 1) ys.push_back(r.e->ya);
    if (r.e->yb > j && r.e->yb < j + 1) ys.push_back(r.e->yb);
  }
  std::sort(ys.begin(), ys.end());
  ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
  std::vector<int> act, ord;
  std::vector<double> x0, x1, sp;
  std::vector<BandEdge> be;
  for (size_t b = 0; b + 1 < ys.size(); ++b) {
    double y0 = ys[b], y1 = ys[b + 1];
    act.clear();
    for (int k = 0; k < int(E.size()); ++k) if (E[k].e->ya <= y0 && E[k].e->yb >= y1) act.push_back(k);
    if (act.empty()) continue;
    size_t n = act.size();
    x0.resize(n); x1.resize(n);
    for (size_t k = 0; k < n; ++k) { x0[k] = xat(*E[act[k]].e, y0); x1[k] = xat(*E[act[k]].e, y1); }
    ord.resize(n);
    for (size_t k = 0; k < n; ++k) ord[k] = int(k);
    std::sort(ord.begin(), ord.end(), [&](int a, int c) { return x0[a] < x0[c] || (x0[a] == x0[c] && x1[a] < x1[c]); });
    sp.assign({y0, y1});
    bool crossing = false;
    for (size_t k = 1; k < n && !crossing; ++k) crossing = x1[ord[k]] < x1[ord[k - 1]];
    if (crossing)
      for (size_t a = 0; a < n; ++a)
        for (size_t c = a + 1; c < n; ++c) {
          double d0 = x0[a] - x0[c], d1 = x1[a] - x1[c];
          if ((d0 < 0 && d1 > 0) || (d0 > 0 && d1 < 0)) {
            double y = y0 + (y1 - y0) * d0 / (d0 - d1);
            if (y > y0 && y < y1) sp.push_back(y);
          }
        }
    std::sort(sp.begin(), sp.end());
    sp.erase(std::unique(sp.begin(), sp.end()), sp.end());
    for (size_t s = 0; s + 1 < sp.size(); ++s) {
      double s0 = sp[s], s1 = sp[s + 1];
      be.clear();
      for (size_t k = 0; k < n; ++k) {
        const EdgeRef& r = E[act[k]];
        be.push_back({s == 0 ? x0[k] : xat(*r.e, s0), s + 2 == sp.size() ? x1[k] : xat(*r.e, s1), r.e->dir, r.item});
      }
      std::sort(be.begin(), be.end(), [](const BandEdge& a, const BandEdge& c) { return a.x0 + a.x1 < c.x0 + c.x1; });
      fn(s0, s1, be);
    }
  }
}

// Row accumulator of trapezoid areas per pixel column over [x0, x1): area(i) = cell[i] + sum_{i'<=i} diff[i'].
struct RowArea {
  int x0, x1;
  std::vector<double> cell, diff;
  void reset(int a, int b) { x0 = a; x1 = b; cell.assign(b - a, 0.0); diff.assign(b - a + 1, 0.0); }
  // add sign * \int clamp(x(y) - i, 0, 1) dy for every column i (full h left of the edge)
  void add(double sign, double u0, double u1, double h) {
    double lo = std::min(u0, u1), hi = std::max(u0, u1);
    int a = int(std::floor(lo)), b = int(std::floor(hi));
    if (a > x0) { diff[0] += sign * h; diff[std::min(a, x1) - x0] -= sign * h; }
    for (int i = std::max(a, x0); i <= std::min(b, x1 - 1); ++i) cell[i - x0] += sign * Gcol(u0 - i, u1 - i, h);
  }
  void finish(double* out) const {
    double acc = 0;
    for (int i = x0; i < x1; ++i) { acc += diff[i - x0]; out[i - x0] = cell[i - x0] + acc; }
  }
};

// Exact area of {fill_rule(winding) != 0} within each pixel of R (row-major R.w() * R.h()).
inline void exact_fill_area(const DevPath& D, uint32_t rule, const IRect& R, std::vector<double>& out) {
  out.assign(size_t(R.w()) * R.h(), 0.0);
  if (D.empty) return;
  int ja = std::max(R.y0, D.row0), jb = std::min(R.y1, D.row1);
  parallel_for(std::max(0, jb - ja), [&](int jj, int) {
    int j = ja + jj;
    std::vector<EdgeRef> E;
    for (uint32_t q = D.rs[j - D.row0]; q < D.rs[j - D.row0 + 1]; ++q) E.push_back({&D.edges[D.ri[q]], 0});
    RowArea A; A.reset(R.x0, R.x1);
    row_subbands(j, E, [&](double s0, double s1, const std::vector<BandEdge>& be) {
      int w = 0;
      for (size_t k = 0; k + 1 < be.size(); ++k) {
        w += be[k].dir;
        if (fill_in(w, rule)) { A.add(+1, be[k + 1].x0, be[k + 1].x1, s1 - s0); A.add(-1, be[k].x0, be[k].x1, s1 - s0); }
      }
    });
    A.finish(&out[size_t(j - R.y0) * R.w()]);
  });
}

// ---------------------------------------------------------------- paint
struct PaintEv {
  uint32_t kind = 0;
  C4 solid;  // premultiplied, opacity applied
  float opacity = 1;
  M to_grad;  // device -> gradient space
  double g[6] = {0, 0, 0, 0, 0, 0};
  uint32_t spread = 0;
  std::vector<std::pair<double, C4>> stops;  // premultiplied, offsets clamped monotone in [0,1]
  bool transparent() const { return kind == pdl::Solid ? solid.a == 0 && is_zero(solid) : (opacity == 0 || stops.empty()); }

  C4 at_t(double t) const {
    size_t n = stops.size();
    if (n == 0) return {};
    if (spread == 1) { double m = std::fmod(t, 2.0); if (m < 0) m += 2; t = m > 1 ? 2 - m : m; }
    else if (spread == 2) t = t - std::floor(t);
    else t = std::clamp(t, 0.0, 1.0);
    if (t <= stops[0].first) return stops[0].second;
    if (t >= stops[n - 1].first) return stops[n - 1].second;
    size_t k = 1;
    while (stops[k].first <= t) ++k;
    double u = (t - stops[k - 1].first) / (stops[k].first - stops[k - 1].first);
    const C4 &a = stops[k - 1].second, &b = stops[k].second;
    auto L = [&](float x, float y) { return float(x + (y - x) * u); };
    return {L(a.r, b.r), L(a.g, b.g), L(a.b, b.b), L(a.a, b.a)};
  }
  C4 at(double px, double py) const {  // device-space point (a pixel centre)
    if (kind == pdl::Solid) return solid;
    double x, y;
    to_grad.apply(px, py, x, y);
    double t;
    if (kind == pdl::Linear) {
      double dx = g[2] - g[0], dy = g[3] - g[1], L2 = dx * dx + dy * dy;
      t = L2 == 0 ? 1.0 : ((x - g[0]) * dx + (y - g[1]) * dy) / L2;
    } else {  // SVG two-point conical: circles (f, fr) at t=0 -> (c, r) at t=1; largest t with r(t) >= 0
      double cx = g[0], cy = g[1], r = g[2], fx = g[3], fy = g[4], fr = g[5];
      double cdx = cx - fx, cdy = cy - fy, dr = r - fr, pdx = x - fx, pdy = y - fy;
      double A = cdx * cdx + cdy * cdy - dr * dr, B = pdx * cdx + pdy * cdy + fr * dr, C = pdx * pdx + pdy * pdy - fr * fr;
      auto ok = [&](double tt) { return fr + tt * dr >= 0; };
      if (std::fabs(A) < 1e-12 * std::max(1.0, cdx * cdx + cdy * cdy + dr * dr)) {
        if (B == 0) return {};
        t = C / (2 * B);
        if (!ok(t)) return {};
      } else {
        double disc = B * B - A * C;
        if (disc < 0) return {};
        double sq = std::sqrt(disc), t1 = (B + sq) / A, t2 = (B - sq) / A;
        double hi = std::max(t1, t2), lo = std::min(t1, t2);
        if (ok(hi)) t = hi; else if (ok(lo)) t = lo; else return {};
      }
    }
    return scale(at_t(t), opacity);
  }
};

inline PaintEv make_paint(const pdl::DisplayList& dl, uint32_t pi, float opacity, const M& dev) {
  const pdl::Paint& p = dl.paints.at(pi);
  PaintEv e;
  e.kind = p.kind;
  e.opacity = opacity;
  e.solid = scale(premul8(p.rgba), opacity);
  e.to_grad = (dev * toM(p.xform)).inv();  // gradient -> local -> device, inverted
  for (int i = 0; i < 6; ++i) e.g[i] = p.geom[i];
  e.spread = p.spread;
  double last = 0;
  for (uint32_t s = 0; s < p.stop_count; ++s) {
    const pdl::Stop& st = dl.stops.at(p.stop_start + s);
    double o = std::clamp(double(st.offset), 0.0, 1.0);
    if (s > 0) o = std::max(o, last);
    last = o;
    e.stops.push_back({o, premul8(st.rgba)});
  }
  return e;
}

// ---------------------------------------------------------------- scene / frame
struct Item { int draw = -1; int layer = -1; };  // draw: node index; layer: index into Scene::layers
struct LayerT { int node = -1; std::vector<Item> items; };
struct Scene {
  std::vector<LayerT> layers;  // layers[0] = root
  std::vector<int> layer_of_node;  // PUSH node index -> layer index
  explicit Scene(const pdl::DisplayList& dl) {
    layer_of_node.assign(dl.nodes.size(), -1);
    layers.push_back({});
    std::vector<int> st{0};
    for (size_t n = 0; n < dl.nodes.size(); ++n) {
      const auto& nd = dl.nodes[n];
      if (nd.type == pdl::Draw) layers[st.back()].items.push_back({int(n), -1});
      else if (nd.type == pdl::PushLayer) {
        int L = int(layers.size());
        layers.push_back({int(n), {}});
        layers[st.back()].items.push_back({-1, L});
        layer_of_node[n] = L;
        st.push_back(L);
      } else {
        if (st.size() < 2) throw std::runtime_error("unbalanced POP_LAYER");
        st.pop_back();
      }
    }
    if (st.size() != 1) throw std::runtime_error("unbalanced PUSH_LAYER");
  }
};

enum class Mode { Sampled, Exact };

struct Img {  // premultiplied RGBA over rect r; pt: 4 point-sampled RGBA per pixel (MSAA order)
  IRect r;
  std::vector<float> px, pt;
  float* at(int i, int j) { return &px[(size_t(j - r.y0) * r.w() + (i - r.x0)) * 4]; }
  const float* at(int i, int j) const { return &px[(size_t(j - r.y0) * r.w() + (i - r.x0)) * 4]; }
  const float* pat(int i, int j, int m) const { return &pt[((size_t(j - r.y0) * r.w() + (i - r.x0)) * 4 + m) * 4]; }
  float* pat(int i, int j, int m) { return &pt[((size_t(j - r.y0) * r.w() + (i - r.x0)) * 4 + m) * 4]; }
};

struct Frame {
  const pdl::DisplayList& dl;
  const Scene& sc;
  uint32_t f;
  double s;
  int W, H;
  Mode mode;
  std::vector<DevPath> dp;     // per node: DRAW path, or PUSH clip path
  std::vector<PaintEv> pe;     // per DRAW node
  std::vector<IRect> content_bb, out_bb;  // per layer
  double build_s = 0;
  std::vector<std::string> warnings;

  Frame(const pdl::DisplayList& d, const Scene& scene, uint32_t frame, double scl, Mode md)
      : dl(d), sc(scene), f(frame), s(scl), mode(md) {
    if (frame >= dl.frame_count) throw std::runtime_error("frame out of range");
    W = int(std::ceil(dl.width * s - 1e-6));
    H = int(std::ceil(dl.height * s - 1e-6));
    double t0 = now_s();
    size_t N = dl.nodes.size();
    dp.resize(N);
    pe.resize(N);
    // Nodes whose effective opacity is exactly 0 (or that sit inside such a layer) draw nothing:
    // skip them before any work (W-math animates by per-frame group opacity).
    std::vector<uint8_t> skip(N, 0);
    {
      std::vector<bool> st{false};
      for (size_t n = 0; n < N; ++n) {
        const auto& nd = dl.nodes[n];
        bool dead = st.back();
        if (nd.type == pdl::Draw) skip[n] = dead || nd.opacity * dl.group(f, nd.group).opacity == 0.f;
        else if (nd.type == pdl::PushLayer) { skip[n] = dead || layer_opacity(nd) == 0.f; st.push_back(skip[n]); }
        else { skip[n] = dead; st.pop_back(); }
      }
    }
    parallel_for(int(N), [&](int n, int) {
      const auto& nd = dl.nodes[n];
      if (skip[n]) return;
      if (nd.type == pdl::Draw) {
        M dev = device(dl, f, s, nd.group, nd.local);
        dp[n] = build_path(dl, nd.path, dev, H);
        pe[n] = make_paint(dl, nd.paint, nd.opacity * dl.group(f, nd.group).opacity, dev);
      } else if (nd.type == pdl::PushLayer && nd.clip_path != pdl::kNoClip) {
        dp[n] = build_path(dl, nd.clip_path, device(dl, f, s, nd.group, nd.clip_local), H);
      }
    });
    content_bb.resize(sc.layers.size());
    out_bb.resize(sc.layers.size());
    bbox(0);
    build_s = now_s() - t0;
  }
  IRect frame_rect() const { return {0, 0, W, H}; }
  float layer_opacity(const pdl::Node& nd) const { return nd.layer_opacity * dl.group(f, nd.group).opacity; }
  int blur_radius(const pdl::Node& nd) const { return nd.filter == pdl::None ? 0 : int(std::ceil(3.0 * nd.sigma * s)); }

  void bbox(int L) {
    IRect c;
    for (const Item& it : sc.layers[L].items) {
      if (it.draw >= 0) { if (!pe[it.draw].transparent()) c = c | (dp[it.draw].pix() & frame_rect()); }
      else { bbox(it.layer); c = c | out_bb[it.layer]; }
    }
    content_bb[L] = c;
    if (L == 0) { out_bb[0] = frame_rect(); return; }
    const pdl::Node& nd = dl.nodes[sc.layers[L].node];
    if (layer_opacity(nd) == 0.f) { out_bb[L] = {}; return; }
    IRect o = c;
    int r = blur_radius(nd);
    if (nd.filter == pdl::Blur) o = c.dilate(r);
    else if (nd.filter == pdl::DropShadow) o = c | c.dilate(r).shift(nd.dx * s, nd.dy * s);
    if (nd.clip_path != pdl::kNoClip) o = o & dp[sc.layers[L].node].pix();
    out_bb[L] = o & frame_rect();
  }
};

// ---------------------------------------------------------------- content renderers
struct ThreadBuf { std::vector<float> S, P, col; Xings xs; std::vector<double> acc; };

// Render the items of layer L over pixel rect C into a pixel image (and optional point samples),
// with child layers already resolved (child[idx] for item idx; nullptr when it does not reach C).
inline void render_content_sampled(const Frame& F, const LayerT& L, const IRect& C, const std::vector<const Img*>& child,
                                   const C4& init, bool want_pt, Img& out) {
  int w = C.w();
  out.r = C;
  out.px.assign(size_t(w) * C.h() * 4, 0.f);
  if (want_pt) out.pt.assign(size_t(w) * C.h() * 16, 0.f);
  const auto& mk = msaa_of_k();
  std::vector<ThreadBuf> tb(nthreads());
  parallel_for(C.h(), [&](int jj, int tid) {
    int j = C.y0 + jj;
    ThreadBuf& B = tb[tid];
    B.S.resize(size_t(NS) * w * 4);
    for (size_t q = 0; q < size_t(NS) * w; ++q) { float* d = &B.S[q * 4]; d[0] = init.r; d[1] = init.g; d[2] = init.b; d[3] = init.a; }
    if (want_pt) { B.P.resize(size_t(4) * w * 4); for (size_t q = 0; q < size_t(4) * w; ++q) { float* d = &B.P[q * 4]; d[0] = init.r; d[1] = init.g; d[2] = init.b; d[3] = init.a; } }
    for (size_t idx = 0; idx < L.items.size(); ++idx) {
      const Item& it = L.items[idx];
      if (it.draw >= 0) {
        const DevPath& D = F.dp[it.draw];
        const PaintEv& pe = F.pe[it.draw];
        if (D.empty || j < D.row0 || j >= D.row1 || pe.transparent()) continue;
        IRect pr = D.pix() & C;
        if (pr.x1 <= pr.x0) continue;
        bool solid = pe.kind == pdl::Solid;
        if (!solid) {
          B.col.resize(size_t(w) * 4);
          for (int i = pr.x0; i < pr.x1; ++i) { C4 c = pe.at(i + 0.5, j + 0.5); memcpy(&B.col[size_t(i - C.x0) * 4], &c, 16); }
        }
        uint32_t rule = F.dl.nodes[it.draw].fill_rule;
        for (int k = 0; k < NS; ++k) {
          float* row = &B.S[size_t(k) * w * 4];
          int m = want_pt ? mk[k] : -1;
          sample_runs(D, rule, j, k, B.xs, [&](int i0, int i1) {
            i0 = std::max(i0, pr.x0); i1 = std::min(i1, pr.x1);
            for (int i = i0; i < i1; ++i) {
              C4 c; if (solid) c = pe.solid; else memcpy(&c, &B.col[size_t(i - C.x0) * 4], 16);
              over(row + size_t(i - C.x0) * 4, c);
              if (m >= 0) over(&B.P[(size_t(m) * w + (i - C.x0)) * 4], c);
            }
          });
        }
      } else {
        const Img* ci = child[idx];
        if (!ci || j < ci->r.y0 || j >= ci->r.y1) continue;
        int i0 = std::max(C.x0, ci->r.x0), i1 = std::min(C.x1, ci->r.x1);
        for (int i = i0; i < i1; ++i) {
          C4 c; memcpy(&c, ci->at(i, j), 16);
          if (!is_zero(c)) for (int k = 0; k < NS; ++k) over(&B.S[(size_t(k) * w + (i - C.x0)) * 4], c);
          if (want_pt) for (int m = 0; m < 4; ++m) { C4 p; memcpy(&p, ci->pat(i, j, m), 16); over(&B.P[(size_t(m) * w + (i - C.x0)) * 4], p); }
        }
      }
    }
    for (int i = 0; i < w; ++i) {
      double a[4] = {0, 0, 0, 0};
      for (int k = 0; k < NS; ++k) { const float* d = &B.S[(size_t(k) * w + i) * 4]; for (int c = 0; c < 4; ++c) a[c] += d[c]; }
      float* o = out.at(C.x0 + i, j);
      for (int c = 0; c < 4; ++c) o[c] = float(a[c] / NS);
      if (want_pt) for (int m = 0; m < 4; ++m) memcpy(out.pat(C.x0 + i, j, m), &B.P[(size_t(m) * w + i) * 4], 16);
    }
  });
}

// Exact (sampling-free) renderer for any geometry: in each crossing-free sub-band of a pixel row
// (row_subbands, over the edges of every draw of the layer), the cell between two consecutive edges
// has a constant set of covering draws; its colour is composited exactly per pixel column (paint at
// the pixel centre; child layers, being pixel images, cover their whole pixel) and weighted by the
// cell's exact area in that column.
inline void render_content_exact(const Frame& F, const LayerT& L, const IRect& C, const std::vector<const Img*>& child,
                                 const C4& init, Img& out) {
  int w = C.w();
  out.r = C;
  out.px.assign(size_t(w) * C.h() * 4, 0.f);
  parallel_for(C.h(), [&](int jj, int) {
    int j = C.y0 + jj;
    std::vector<EdgeRef> E;
    std::vector<int> layers_here;  // child-layer items present in this row
    for (size_t idx = 0; idx < L.items.size(); ++idx) {
      const Item& it = L.items[idx];
      if (it.draw >= 0) {
        const DevPath& D = F.dp[it.draw];
        if (D.empty || j < D.row0 || j >= D.row1 || F.pe[it.draw].transparent()) continue;
        for (uint32_t q = D.rs[j - D.row0]; q < D.rs[j - D.row0 + 1]; ++q) E.push_back({&D.edges[D.ri[q]], int(idx)});
      } else if (child[idx] && j >= child[idx]->r.y0 && j < child[idx]->r.y1) layers_here.push_back(int(idx));
    }
    auto composite = [&](const std::vector<int>& cover, int i, float* px) {  // cover: draw items, ascending
      px[0] = init.r; px[1] = init.g; px[2] = init.b; px[3] = init.a;
      size_t a = 0, b = 0;
      while (a < cover.size() || b < layers_here.size()) {
        if (b >= layers_here.size() || (a < cover.size() && cover[a] < layers_here[b])) {
          over(px, F.pe[L.items[cover[a++]].draw].at(i + 0.5, j + 0.5));
        } else {
          const Img* ci = child[layers_here[b++]];
          if (i >= ci->r.x0 && i < ci->r.x1) { C4 v; memcpy(&v, ci->at(i, j), 16); over(px, v); }
        }
      }
    };
    // base: the colour of the parts of each pixel no draw covers
    std::vector<float> base(size_t(w) * 4);
    std::vector<double> acc(size_t(w) * 4);
    std::vector<int> none;
    for (int i = C.x0; i < C.x1; ++i) {
      composite(none, i, &base[size_t(i - C.x0) * 4]);
      for (int q = 0; q < 4; ++q) acc[size_t(i - C.x0) * 4 + q] = base[size_t(i - C.x0) * 4 + q];
    }
    std::vector<int> wind(L.items.size(), 0), cover;
    row_subbands(j, E, [&](double s0, double s1, const std::vector<BandEdge>& be) {
      double h = s1 - s0;
      cover.clear();
      for (const BandEdge& e : be) wind[e.item] = 0;
      for (size_t k = 0; k + 1 < be.size(); ++k) {
        int q = be[k].item;
        uint32_t rule = F.dl.nodes[L.items[q].draw].fill_rule;
        bool was = fill_in(wind[q], rule);
        wind[q] += be[k].dir;
        bool is = fill_in(wind[q], rule);
        if (was != is) {
          auto pos = std::lower_bound(cover.begin(), cover.end(), q);
          if (is) cover.insert(pos, q); else cover.erase(pos);
        }
        if (cover.empty()) continue;
        const BandEdge &Le = be[k], &Re = be[k + 1];
        int ia = std::max(C.x0, int(std::floor(std::min(Le.x0, Le.x1)))), ib = std::min(C.x1 - 1, int(std::floor(std::max(Re.x0, Re.x1))));
        for (int i = ia; i <= ib; ++i) {
          double area = Gcol(Re.x0 - i, Re.x1 - i, h) - Gcol(Le.x0 - i, Le.x1 - i, h);
          if (area <= 0) continue;
          float px[4];
          composite(cover, i, px);
          for (int c = 0; c < 4; ++c) acc[size_t(i - C.x0) * 4 + c] += (double(px[c]) - base[size_t(i - C.x0) * 4 + c]) * area;
        }
      }
    });
    for (int i = 0; i < w; ++i) for (int q = 0; q < 4; ++q) out.at(C.x0 + i, j)[q] = float(acc[size_t(i) * 4 + q]);
  });
}

// ---------------------------------------------------------------- filters
// Spec Gaussian: separable, radius ceil(3 sigma), weights exp(-x^2/(2 sigma^2)) normalised,
// transparent outside the image (the image is the frame; callers pass buffers that cover all
// non-zero content within reach, so their edges are equivalent to the frame's).
inline std::vector<double> gauss_kernel(double sigma) {
  int r = int(std::ceil(3 * sigma));
  std::vector<double> k(2 * r + 1);
  double sum = 0;
  for (int x = -r; x <= r; ++x) sum += (k[x + r] = std::exp(-double(x) * x / (2 * sigma * sigma)));
  for (double& v : k) v /= sum;
  return k;
}
// In-place blur of `nc` interleaved channels (stride 4) of a w x h buffer, starting at channel c0.
inline void gauss_blur(std::vector<float>& buf, int w, int h, double sigma, int c0, int nc) {
  if (sigma <= 0) return;
  std::vector<double> k = gauss_kernel(sigma);
  int r = int(k.size() / 2);
  std::vector<float> tmp(buf.size(), 0.f);
  parallel_for(h, [&](int y, int) {
    for (int x = 0; x < w; ++x) for (int c = c0; c < c0 + nc; ++c) {
      double a = 0;
      for (int t = std::max(-r, -x); t <= std::min(r, w - 1 - x); ++t) a += k[t + r] * buf[(size_t(y) * w + x + t) * 4 + c];
      tmp[(size_t(y) * w + x) * 4 + c] = float(a);
    }
  });
  parallel_for(w, [&](int x, int) {
    for (int y = 0; y < h; ++y) for (int c = c0; c < c0 + nc; ++c) {
      double a = 0;
      for (int t = std::max(-r, -y); t <= std::min(r, h - 1 - y); ++t) a += k[t + r] * tmp[(size_t(y + t) * w + x) * 4 + c];
      buf[(size_t(y) * w + x) * 4 + c] = float(a);
    }
  });
}

// ---------------------------------------------------------------- layer pipeline
struct Renderer {
  const Frame& F;
  bool want_pt = false;  // carry point samples at the 4 MSAA positions through layers (--layer)
  std::vector<std::string> notes;

  // Per-pixel clip coverage over R (sampled: fraction of the 256 samples inside; exact mode:
  // exact area, exact_fill_area), plus
  // point inside-ness at the 4 MSAA positions.
  void clip_cov(const DevPath& D, uint32_t rule, const IRect& R, std::vector<float>& cov, std::vector<uint8_t>& pin) {
    int w = R.w();
    cov.assign(size_t(w) * R.h(), 0.f);
    pin.assign(size_t(w) * R.h() * 4, 0);
    const auto& mk = msaa_of_k();
    std::vector<int> cnt_rows(size_t(w) * R.h(), 0);
    parallel_for(R.h(), [&](int jj, int) {
      int j = R.y0 + jj;
      Xings xs;
      for (int k = 0; k < NS; ++k)
        sample_runs(D, rule, j, k, xs, [&](int i0, int i1) {
          i0 = std::max(i0, R.x0); i1 = std::min(i1, R.x1);
          for (int i = i0; i < i1; ++i) {
            cnt_rows[size_t(jj) * w + (i - R.x0)]++;
            if (mk[k] >= 0) pin[(size_t(jj) * w + (i - R.x0)) * 4 + mk[k]] = 1;
          }
        });
    });
    for (size_t q = 0; q < cov.size(); ++q) cov[q] = float(cnt_rows[q]) / NS;
    if (F.mode == Mode::Exact) {  // exact area
      std::vector<double> ea;
      exact_fill_area(D, rule, R, ea);
      for (size_t q = 0; q < cov.size(); ++q) cov[q] = float(std::clamp(ea[q], 0.0, 1.0));
    }
  }

  // Resolve layer L (after filter, clip, opacity) over the needed rect R. Returns nullptr if empty.
  std::unique_ptr<Img> resolve(int L, IRect R) {
    const LayerT& lay = F.sc.layers[L];
    IRect Rout = R & F.out_bb[L];
    if (Rout.empty()) return nullptr;
    const pdl::Node* nd = L == 0 ? nullptr : &F.dl.nodes[lay.node];
    int rad = nd ? F.blur_radius(*nd) : 0;
    double sdx = nd ? nd->dx * F.s : 0, sdy = nd ? nd->dy * F.s : 0;
    IRect C = Rout;
    if (nd && nd->filter == pdl::Blur) C = Rout.dilate(rad);
    else if (nd && nd->filter == pdl::DropShadow) C = Rout | Rout.shift(-sdx, -sdy).dilate(rad + 1);
    C = C & F.frame_rect();
    if (L != 0) C = C & F.content_bb[L];
    if (L == 0) C = Rout;
    std::vector<std::unique_ptr<Img>> own(lay.items.size());
    std::vector<const Img*> child(lay.items.size(), nullptr);
    for (size_t i = 0; i < lay.items.size(); ++i)
      if (lay.items[i].layer >= 0 && !C.empty()) { own[i] = resolve(lay.items[i].layer, C); child[i] = own[i].get(); }
    C4 init = L == 0 ? premul8(F.dl.background) : C4{};
    auto img = std::make_unique<Img>();
    if (C.empty()) {  // no content in reach: transparent
      img->r = Rout; img->px.assign(size_t(Rout.w()) * Rout.h() * 4, 0.f);
      if (want_pt) img->pt.assign(size_t(Rout.w()) * Rout.h() * 16, 0.f);
      return img;
    }
    bool pt = want_pt && L != 0;
    if (F.mode == Mode::Sampled) render_content_sampled(F, lay, C, child, init, pt, *img);
    else { render_content_exact(F, lay, C, child, init, *img); if (pt) img->pt.assign(size_t(C.w()) * C.h() * 16, 0.f); }
    if (L == 0) return img;
    own.clear();

    // filter (pixel domain), then crop to Rout. The filter buffer Bf pads the content (rendered
    // over C) out to every pixel the filter output is read at, inside the frame; outside the
    // frame the filter input and output are transparent.
    Img& c = *img;
    bool filtered = nd->filter != pdl::None && nd->sigma > 0;
    IRect Bf = C;
    if (nd->filter == pdl::Blur) Bf = (C | Rout) & F.frame_rect();
    else if (nd->filter == pdl::DropShadow) Bf = (C | Rout.shift(-sdx, -sdy).dilate(1)) & F.frame_rect();
    std::vector<float> fb;
    if (nd->filter != pdl::None) {
      fb.assign(size_t(Bf.w()) * Bf.h() * 4, 0.f);
      for (int j = C.y0; j < C.y1; ++j) memcpy(&fb[(size_t(j - Bf.y0) * Bf.w() + (C.x0 - Bf.x0)) * 4], c.at(C.x0, j), size_t(C.w()) * 16);
      if (nd->filter == pdl::Blur) gauss_blur(fb, Bf.w(), Bf.h(), nd->sigma * F.s, 0, 4);
      else gauss_blur(fb, Bf.w(), Bf.h(), nd->sigma * F.s, 3, 1);  // shadow: blurred alpha only
    }
    if (nd->filter == pdl::DropShadow) {
      if (sdx != std::floor(sdx) || sdy != std::floor(sdy))
        notes.push_back("drop shadow offset is fractional in pixels: shadow resampled bilinearly");
      filtered = true;
    }
    auto res = std::make_unique<Img>();
    res->r = Rout;
    res->px.assign(size_t(Rout.w()) * Rout.h() * 4, 0.f);
    if (want_pt) res->pt.assign(size_t(Rout.w()) * Rout.h() * 16, 0.f);
    C4 sh = premul8(nd->shadow_rgba);
    auto fb_at = [&](int i, int j) -> const float* {
      if (i < Bf.x0 || i >= Bf.x1 || j < Bf.y0 || j >= Bf.y1) return nullptr;
      return &fb[(size_t(j - Bf.y0) * Bf.w() + (i - Bf.x0)) * 4];
    };
    auto A_at = [&](double x, double y) {  // blurred alpha at integer pixel (x, y)
      const float* p = fb_at(int(x), int(y));
      return p ? double(p[3]) : 0.0;
    };
    for (int j = Rout.y0; j < Rout.y1; ++j)
      for (int i = Rout.x0; i < Rout.x1; ++i) {
        float v[4] = {0, 0, 0, 0};
        bool inC = i >= C.x0 && i < C.x1 && j >= C.y0 && j < C.y1;
        if (nd->filter == pdl::Blur) { if (const float* p = fb_at(i, j)) memcpy(v, p, 16); }
        else if (inC) memcpy(v, c.at(i, j), 16);
        if (nd->filter == pdl::DropShadow) {
          double x = i - sdx, y = j - sdy, fx = std::floor(x), fy = std::floor(y), ux = x - fx, uy = y - fy;
          double a = (1 - ux) * (1 - uy) * A_at(fx, fy) + ux * (1 - uy) * A_at(fx + 1, fy) +
                     (1 - ux) * uy * A_at(fx, fy + 1) + ux * uy * A_at(fx + 1, fy + 1);
          float ia = 1 - v[3];
          C4 s = scale(sh, float(a));
          v[0] += ia * s.r; v[1] += ia * s.g; v[2] += ia * s.b; v[3] += ia * s.a;  // shadow under content
        }
        memcpy(res->at(i, j), v, 16);
        if (want_pt)
          for (int m = 0; m < 4; ++m) {
            if (filtered) memcpy(res->pat(i, j, m), v, 16);  // filter output is pixel-resolution
            else if (inC) memcpy(res->pat(i, j, m), c.pat(i, j, m), 16);
          }
      }
    img.reset();
    // clip
    if (nd->clip_path != pdl::kNoClip) {
      std::vector<float> cov; std::vector<uint8_t> pin;
      clip_cov(F.dp[lay.node], nd->clip_rule, Rout, cov, pin);
      for (int j = Rout.y0; j < Rout.y1; ++j)
        for (int i = Rout.x0; i < Rout.x1; ++i) {
          size_t q = size_t(j - Rout.y0) * Rout.w() + (i - Rout.x0);
          float* v = res->at(i, j); for (int k = 0; k < 4; ++k) v[k] *= cov[q];
          if (want_pt) for (int m = 0; m < 4; ++m) if (!pin[q * 4 + m]) memset(res->pat(i, j, m), 0, 16);
        }
    }
    // opacity
    float op = F.layer_opacity(*nd);
    if (op != 1.f) {
      for (float& v : res->px) v *= op;
      for (float& v : res->pt) v *= op;
    }
    return res;
  }
};

// ---------------------------------------------------------------- output
inline void write_f32(const std::string& path, const std::vector<float>& v) {
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write " + path);
  fwrite(v.data(), 4, v.size(), f);
  fclose(f);
}
inline uint8_t q8(float v) { return uint8_t(std::lround(std::clamp(double(v), 0.0, 1.0) * 255.0)); }
// 8-bit RGBA PNG. `premul` RGBA is un-premultiplied (PNG is straight alpha) before rounding;
// for an opaque frame this equals rounding the premultiplied values.
inline void write_png(const std::string& path, const std::vector<float>& premul, int w, int h) {
  std::vector<uint8_t> raw(size_t(h) * (1 + size_t(w) * 4));
  for (int y = 0; y < h; ++y) {
    uint8_t* r = &raw[size_t(y) * (1 + size_t(w) * 4)];
    r[0] = 0;
    for (int x = 0; x < w; ++x) {
      const float* p = &premul[(size_t(y) * w + x) * 4];
      float a = p[3];
      for (int c = 0; c < 3; ++c) r[1 + x * 4 + c] = q8(a >= 1.f ? p[c] : a > 0 ? p[c] / a : 0.f);
      r[1 + x * 4 + 3] = q8(a);
    }
  }
  uLongf zl = compressBound(raw.size());
  std::vector<uint8_t> z(zl);
  if (compress2(z.data(), &zl, raw.data(), raw.size(), 6) != Z_OK) throw std::runtime_error("zlib");
  z.resize(zl);
  FILE* f = fopen(path.c_str(), "wb");
  if (!f) throw std::runtime_error("cannot write " + path);
  auto be = [](uint32_t v, uint8_t* o) { o[0] = v >> 24; o[1] = v >> 16; o[2] = v >> 8; o[3] = v; };
  auto chunk = [&](const char* t, const uint8_t* d, size_t n) {
    uint8_t hdr[8]; be(uint32_t(n), hdr); memcpy(hdr + 4, t, 4);
    fwrite(hdr, 1, 8, f);
    if (n) fwrite(d, 1, n, f);
    uLong c = crc32(0, hdr + 4, 4); c = crc32(c, d, uInt(n));
    uint8_t cb[4]; be(uint32_t(c), cb); fwrite(cb, 1, 4, f);
  };
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  uint8_t ihdr[13]; be(w, ihdr); be(h, ihdr + 4); ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = ihdr[11] = ihdr[12] = 0;
  chunk("IHDR", ihdr, 13);
  chunk("IDAT", z.data(), z.size());
  chunk("IEND", nullptr, 0);
  fclose(f);
}
inline std::string jstr(const std::string& s) {
  std::string o = "\"";
  for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
  return o + "\"";
}
// Copy an image (rect r) into a full rect `crop`, zero elsewhere.
inline std::vector<float> to_rect(const Img* img, const IRect& crop, int nper = 4, bool pt = false) {
  std::vector<float> o(size_t(crop.w()) * crop.h() * nper, 0.f);
  if (!img) return o;
  IRect r = img->r & crop;
  for (int j = r.y0; j < r.y1; ++j)
    for (int i = r.x0; i < r.x1; ++i) {
      float* d = &o[(size_t(j - crop.y0) * crop.w() + (i - crop.x0)) * nper];
      if (!pt) memcpy(d, img->at(i, j), 16);
      else for (int m = 0; m < 4; ++m) d[m] = img->pat(i, j, m)[3];  // alpha at each MSAA position
    }
  return o;
}

}  // namespace ref
