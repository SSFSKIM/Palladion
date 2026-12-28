#include "palladion/curve/stroke.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "palladion/curve/flatten.h"

namespace palladion::curve {
namespace {

// Double precision throughout: IEEE operations and sqrt only, so every host strokes alike.
struct V2 {
  double x = 0, y = 0;
};
V2 operator+(V2 a, V2 b) { return {a.x + b.x, a.y + b.y}; }
V2 operator-(V2 a, V2 b) { return {a.x - b.x, a.y - b.y}; }
V2 operator*(V2 a, double s) { return {a.x * s, a.y * s}; }
double dot(V2 a, V2 b) { return a.x * b.x + a.y * b.y; }
double cross(V2 a, V2 b) { return a.x * b.y - a.y * b.x; }
V2 rot_ccw(V2 a) { return {-a.y, a.x}; }  // the left normal of a direction
V2 rot_cw(V2 a) { return {a.y, -a.x}; }
V2 v2(Point p) { return {p.x, p.y}; }

// A vertex of a subpath flattened in its own units. in, out: the true unit tangents of the path
// arriving at and leaving it (equal inside a curve but at a cusp; a line's direction along it);
// offsets, caps and joins are built on them, never on chords. smooth: the join here is round
// whatever the style (inside a curve, or where two pieces meet with one tangent). cusp: the curve
// stops and turns back here (its tangents are opposite): the whole disc around the vertex is the
// stroke's, as it is that of every curve near this one, which turns there within a tiny stretch.
struct Vertex {
  V2 p, in, out;
  bool smooth, cusp;
  // The line comes here on a curve whose offsets are one quadratic each, with these control points
  // on its left and its right (Fitter).
  bool bent = false;
  Point control[2] = {};
  // Or on one of Contours::curves, this less one.
  uint32_t curve = 0;
  // Or on as many cubics, one going on from another without a join: their ends are Scratch::joints from `first` on, the last
  // of them this vertex.
  uint32_t run = 0, first = 0;
};
// Between two cubics of a run: where, half the width along the normal on the left, and as Vertex::curve what leads here.
struct Joint {
  Point at, off;
  uint32_t curve;
};
// A vertex of a line whose width varies: half the width there, and how fast that grows with the
// distance, arriving and leaving.
struct WideVertex : Vertex {
  double r = 0, k_in = 0, k_out = 0;
  V2 way_in, way_out;  // its tangents, where `in` and `out` are its sides' directions (Outline)
};
template <class X>
struct PolyOf {
  std::vector<X> v;
  bool closed = false;
  bool drawn = false;  // a verb other than a move occurred (a lone move draws nothing)
  void add(const Vertex& of) { static_cast<Vertex&>(v.emplace_back()) = of; }
  void begin(V2 at) {
    v.clear();
    closed = drawn = false;
    add({at, {}, {}, false, false});
  }
  // A repeated point merges into the previous vertex: it keeps that vertex's arriving tangent
  // and takes the new one's leaving tangent.
  void push(V2 q, bool s, V2 tin, V2 tout, bool c = false) {
    Vertex& last = v.back();
    if (last.p.x == q.x && last.p.y == q.y) {
      last.smooth = last.smooth && s;
      last.cusp = last.cusp || c;
      last.out = tout;
      return;
    }
    add({q, tin, tout, s, c});
  }
};
using Poly = PolyOf<Vertex>;
using WidePoly = PolyOf<WideVertex>;
// A side that leans more than this is as good as gone: the circle at one end has the others in it.
constexpr double kMostLean = 0.998;

V2 unit(V2 a) { return a * (1.0 / std::sqrt(dot(a, a))); }

bool same_tangent(V2 a, V2 b) {  // unit tangents
  return dot(a, b) > 0 && std::fabs(cross(a, b)) <= 1e-4;
}

// Unit tangents of a piece at its start and end, from its control points (cp[0] is the start).
V2 start_tangent(const Point* cp, int n) {
  for (int k = 1; k < n; ++k)
    if (!(cp[k] == cp[0])) return unit(v2(cp[k]) - v2(cp[0]));
  return {};
}
V2 end_tangent(const Point* cp, int n) {
  for (int k = n - 2; k >= 0; --k)
    if (!(cp[k] == cp[n - 1])) return unit(v2(cp[n - 1]) - v2(cp[k]));
  return {};
}

// A point of a flattened curve with the curve's true unit tangents there (its one-sided ones at
// a stationary point); `tangent` false where the curve has none (it is a single point).
struct Sample {
  V2 p, t_in, t_out;
  bool cusp = false, tangent = true;
  double at = 0;  // its parameter, where flatten() made it
};

// Flattening for a stroke. The centreline chords stay within `tol` (the uniform-step bound of
// curve_steps, in double), and each piece is first split (de Casteljau at 1/2) until its tangent
// turns by at most theta, where r (1 - cos(theta / 2)) <= tol. The outline joins the points
// B + r N at the samples, N the true normal: between two samples the true offset B(t) + r N(t)
// lies within the centreline's chord error plus r (1 - cos(theta / 2)) of that chord, so within
// 2 tol. The tangent of a piece lies in the cone of its control vectors (the hodograph's control
// points), so the turn is bounded by the angles between consecutive ones: theta for a
// quadratic's one pair, theta / 2 for each of a cubic's two. Only IEEE operations and sqrt, so
// every host flattens alike.
class CurveFlattener {
 public:
  CurveFlattener(double r, double tol) : tol_(tol) {
    double c = r > tol ? 1 - tol / r : 0;  // cos(theta / 2)
    cos_half_ = c;
    cos_full_ = 2 * c * c - 1;
  }
  // Most curves have no cusp and no turn that halving can't resolve; of one this appends the
  // parameters of the samples before its end to `at`, puts the curve they are to be taken on in
  // `on`, and is true. The same decisions as flatten() makes, roots taken only near a tie.
  bool parameters(const Point* cp, int n, V2* on, std::vector<double>& at) const {
    V2 q[4];
    for (int k = 0; k < n; ++k) q[k] = v2(cp[k]);
    double cusp[3];
    if (!(n == 4 && never_stops(q)) && cusps(q, n, cusp)) return false;
    subcurve(q, n, 0, 1, on);
    if (!halve(on, n, 0, 1, 0, at)) return false;
    at.pop_back();
    return true;
  }
  // The same of the piece q of a cubic, which is that cubic from t0 to t1: its samples before t1 are to be taken on the cubic.
  bool parameters(const V2* q, double t0, double t1, std::vector<double>& at) const {
    if (!halve(q, 4, t0, t1, 0, at)) return false;
    at.pop_back();
    return true;
  }
  // Whether the curve stops on its way: at a cusp, or where it goes back along a line.
  static bool stops(const Point* cp, int n) {
    V2 q[4];
    for (int k = 0; k < n; ++k) q[k] = v2(cp[k]);
    double at[3];
    return !(n == 4 && never_stops(q)) && cusps(q, n, at);
  }
  static Sample sample(const V2* q, int n, double t) {
    const double u = 1 - t;
    Sample s;
    V2 d;
    if (n == 3) {
      s.p = q[0] * (u * u) + q[1] * (2 * u * t) + q[2] * (t * t);
      d = (q[1] - q[0]) * u + (q[2] - q[1]) * t;
    } else {
      s.p = q[0] * (u * u * u) + q[1] * (3 * u * u * t) + q[2] * (3 * u * t * t) + q[3] * (t * t * t);
      d = (q[1] - q[0]) * (u * u) + (q[2] - q[1]) * (2 * u * t) + (q[3] - q[2]) * (t * t);
    }
    if (dot(d, d) > 0) s.t_in = s.t_out = unit(d);
    else stationary(q, n, t, s);
    return s;
  }
  // Control points on one line (exactly: differences and products of float coordinates are
  // exact in double): the curve runs along that line and its tangent only flips, at a
  // stationary point, without turning through the directions between. Its tangents are
  // snapped to the line, so a flip is exactly opposite and the outline crosses there
  // straight; a turn through other directions is swept round (Outline::vertex).
  // Whether it is so, and the line's direction.
  static bool straight(const Point* cp, int n, V2& u) {
    const V2 from = v2(cp[0]);
    V2 l{};
    for (int k = 1; k < n && l.x == 0 && l.y == 0; ++k) l = v2(cp[k]) - from;
    for (int k = 1; k < n; ++k)
      if (cross(l, v2(cp[k]) - from) != 0) return false;
    u = unit(l);
    return true;
  }
  static void snap(Sample& a, V2 u) {
    a.t_in = dot(a.t_in, u) >= 0 ? u : u * -1.0;
    a.t_out = dot(a.t_out, u) >= 0 ? u : u * -1.0;
  }

  // Appends the samples after cp[0] of the curve; the last one is at cp[n - 1] exactly. Pieces
  // are split by their own control points, but every sample and tangent is evaluated on the
  // whole curve at its parameter: a piece split down near a cusp can round its control points
  // together, the whole curve's derivatives cannot.
  //
  // An interior cusp (see cusps()) splits the curve: each side is flattened as a curve of its
  // own whose derivative vanishes at the cusp (its control point there moved onto the cusp, a
  // change within the inputs' float rounding), so it has the one-sided tangent there and no
  // spurious turn; the cusp's vertex arrives on one side's tangent and leaves on the other's,
  // and the outline crosses it straight.
  void flatten(const Point* cp, int n, std::vector<Sample>& out) const {
    V2 q[4];
    for (int k = 0; k < n; ++k) q[k] = v2(cp[k]);
    const size_t first = out.size();
    double at[3];
    int nc = cusps(q, n, at);
    V2 sub[3][4];
    for (int i = 0; i <= nc; ++i) {
      subcurve(q, n, i ? at[i - 1] : 0.0, i < nc ? at[i] : 1.0, sub[i]);
      if (i > 0) sub[i][1] = sub[i][0];
      if (i < nc) sub[i][n - 2] = sub[i][n - 1];
    }
    for (int i = 0; i <= nc; ++i) {
      const size_t before = out.size();
      piece(sub[i], sub[i], n, 0, 1, 0, out);
      out.back().p = sub[i][n - 1];
      const double t0 = i ? at[i - 1] : 0.0, t1 = i < nc ? at[i] : 1.0;
      for (size_t k = before; k < out.size(); ++k) out[k].at = t0 + (t1 - t0) * out[k].at;
      if (i < nc) {  // the cusp
        Sample& c = out.back();
        Sample after = sample(sub[i + 1], n, 0);
        if (c.tangent && after.tangent) {
          c.t_out = after.t_out;
          c.cusp = true;
        }
      }
    }
    out.back().p = q[n - 1];
    if (V2 u; straight(cp, n, u))
      for (size_t i = first; i < out.size(); ++i) snap(out[i], u);
  }

 private:
  // The interior parameters where the derivative vanishes. They depend on the derivative alone,
  // that is on the control points' differences (exact in double for float inputs), so a curve
  // and its translate have the same ones.
  //  - A quadratic's B'(t) is proportional to h0 (1 - t) + h1 t, h0 and h1 its legs: it vanishes
  //    exactly when the legs are collinear and opposite (an exact predicate), at
  //    t = |h0|^2 / (|h0|^2 - h0.h1).
  //  - A cubic's is proportional to H(t) = A t^2 + B t + C, and a cusp is a common root of H's
  //    components. Candidates are each component's roots and the vertex of its parabola (where
  //    a near-double root lies); one is a cusp where |H| is within 2^-46 of the largest leg,
  //    the rounding of computing the root and H in double, scaled to the derivative's own size.
  // A curve that only nearly stops turns through the directions between and is swept
  // (piece()). At most two, sorted.
  static int cusps(const V2* q, int n, double* at) {
    V2 h0 = q[1] - q[0], h1 = q[2] - q[1], h2 = n == 4 ? q[3] - q[2] : V2{};
    if (n == 3) {
      double l0 = dot(h0, h0), k = dot(h0, h1);
      if (!(cross(h0, h1) == 0 && k < 0 && l0 > 0)) return 0;
      at[0] = l0 / (l0 - k);
      return at[0] > 0 && at[0] < 1 ? 1 : 0;
    }
    V2 a = h0 - h1 * 2.0 + h2, b = (h1 - h0) * 2.0, c = h0;
    double reach = 0;
    for (V2 h : {h0, h1, h2}) reach = std::max(reach, std::sqrt(dot(h, h)));
    const double tol = 0x1p-46 * reach;
    if (!(reach > 0)) return 0;
    double cand[6];
    int nc = 0;
    for (int d = 0; d < 2; ++d) {
      double A = d ? a.y : a.x, B = d ? b.y : b.x, C = d ? c.y : c.x;
      if (A == 0) {
        if (B != 0) cand[nc++] = -C / B;
        continue;
      }
      cand[nc++] = -B / (2 * A);
      double disc = B * B - 4 * A * C;
      if (disc >= 0) {  // the root of larger magnitude first, then the other from the product
        double r = -0.5 * (B + std::copysign(std::sqrt(disc), B));
        cand[nc++] = r / A;
        if (r != 0) cand[nc++] = C / r;
      }
    }
    auto size = [&](double t) {
      V2 h = (a * t + b) * t + c;
      return std::sqrt(dot(h, h));
    };
    std::sort(cand, cand + nc);
    int m = 0;
    for (int i = 0; i < nc; ++i) {
      double t = cand[i];
      if (!(t > 1e-9 && t < 1 - 1e-9) || !(size(t) <= tol)) continue;
      if (m && t - at[m - 1] < 1e-6) {  // the same cusp from the other component
        if (size(t) < size(at[m - 1])) at[m - 1] = t;
        continue;
      }
      if (m == 2) return m;
      at[m++] = t;
    }
    return m;
  }
  // The derivative of a cubic lies in the hull of its legs. Where they all point to one side of a
  // line, by far more than cusps() asks and than rounding, it has none.
  static bool never_stops(const V2* q) {
    const V2 h0 = q[1] - q[0], h1 = q[2] - q[1], h2 = q[3] - q[2], d = q[3] - q[0];
    auto l1 = [](V2 a) { return std::fabs(a.x) + std::fabs(a.y); };
    const double least = 0x1p-20 * l1(d) * (l1(h0) + l1(h1) + l1(h2));
    return dot(h0, d) > least && dot(h1, d) > least && dot(h2, d) > least;
  }
  // piece()'s walk for `parameters`, the end's own last; false where that takes more than halving.
  bool halve(const V2* q, int n, double t0, double t1, int depth, std::vector<double>& at) const {
    if (at.size() >= (size_t(1) << 20)) return false;  // flatten() says when it is too many
    const bool turning = turns_too_far(q, n);
    double k = 1;
    if (!turning) {
      // steps() gives one while its root is at most one.
      const V2 a = q[0] - q[1] * 2.0 + q[2], b = n == 4 ? q[1] - q[2] * 2.0 + q[3] : V2{};
      const double bend = n == 4 ? std::max(dot(a, a), dot(b, b)) * 0.5625 : dot(a, a) * 0.0625;
      if (bend < tol_ * tol_ * (1 - 0x1p-40)) {
        at.push_back(t1);
        return true;
      }
      k = steps(q, n);
    }
    if (turning || !(k <= kMaxCurveSteps)) {
      if (depth >= 40) return false;
      V2 a[4], b[4];
      halves(q, n, a, b);
      const double tm = 0.5 * (t0 + t1);
      return halve(a, n, t0, tm, depth + 1, at) && halve(b, n, tm, t1, depth + 1, at);
    }
    const int m = k >= 1 ? int(k) : 1;
    for (int i = 1; i <= m; ++i) at.push_back(i == m ? t1 : t0 + (t1 - t0) * (double(i) / m));
    return true;
  }
  static void halves(const V2* q, int n, V2* a, V2* b) {
    auto mid = [](V2 u, V2 w) { return (u + w) * 0.5; };
    if (n == 3) {
      V2 m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), c = mid(m01, m12);
      a[0] = q[0], a[1] = m01, a[2] = c;
      b[0] = c, b[1] = m12, b[2] = q[2];
    } else {
      V2 m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), m23 = mid(q[2], q[3]);
      V2 m012 = mid(m01, m12), m123 = mid(m12, m23), c = mid(m012, m123);
      a[0] = q[0], a[1] = m01, a[2] = m012, a[3] = c;
      b[0] = c, b[1] = m123, b[2] = m23, b[3] = q[3];
    }
  }
  // The control points of the curve q over [t0, t1] (de Casteljau, twice).
  static void subcurve(const V2* q, int n, double t0, double t1, V2* out) {
    V2 l[4], r[4];
    split(q, n, t1, l, r);
    if (t0 <= 0) {
      std::copy(l, l + n, out);
      return;
    }
    split(l, n, t0 / t1, r, out);
  }
  static void split(const V2* q, int n, double t, V2* left, V2* right) {
    V2 w[4];
    std::copy(q, q + n, w);
    for (int level = n - 1; level >= 0; --level) {
      left[n - 1 - level] = w[0];
      right[level] = w[level];
      for (int k = 0; k < level; ++k) w[k] = w[k] + (w[k + 1] - w[k]) * t;
    }
  }
  bool turns_too_far(const V2* q, int n) const {
    V2 v[3];
    int m = 0;
    for (int k = 1; k < n; ++k) {
      V2 d = q[k] - q[k - 1];
      if (d.x != 0 || d.y != 0) v[m++] = d;
    }
    double c = n == 3 ? cos_full_ : cos_half_;
    for (int k = 0; k + 1 < m; ++k) {
      const double along = dot(v[k], v[k + 1]), a = dot(v[k], v[k]), b = dot(v[k + 1], v[k + 1]);
      if (c > 0) {  // by squares, unless they are within rounding of a tie
        if (along <= 0) return true;
        const double l = along * along, r = c * c * a * b;
        if (l > r * (1 + 0x1p-40)) continue;
        if (l < r * (1 - 0x1p-40)) return true;
      }
      if (along < c * std::sqrt(a) * std::sqrt(b)) return true;
    }
    return false;
  }
  double steps(const V2* q, int n) const {  // as curve_steps
    V2 a = q[0] - q[1] * 2.0 + q[2];
    if (n == 3) return std::ceil(std::sqrt(std::sqrt(dot(a, a)) * 0.25 / tol_));
    V2 b = q[1] - q[2] * 2.0 + q[3];
    return std::ceil(std::sqrt(std::sqrt(std::max(dot(a, a), dot(b, b))) * 0.75 / tol_));
  }
  // The tangents at a parameter t where the derivative vanishes, the one-sided
  // limits: B'(t + h) ~ B'' h, so the curve arrives along -B'' and leaves along +B'' (a cusp);
  // if B'' vanishes too (a cubic only), B'(t + h) ~ B''' h^2 / 2 and both are +B'''. A curve
  // with none of them is a point and has no tangent; nothing is normalised at zero length.
  static void stationary(const V2* q, int n, double t, Sample& s) {
    const V2 dd = n == 3 ? q[0] - q[1] * 2.0 + q[2]
                         : (q[0] - q[1] * 2.0 + q[2]) * (1 - t) + (q[1] - q[2] * 2.0 + q[3]) * t;
    const V2 ddd = n == 4 ? q[3] - q[2] * 3.0 + q[1] * 3.0 - q[0] : V2{};
    if (dot(dd, dd) > 0) {
      s.t_out = unit(dd);
      s.t_in = s.t_out * -1.0;
      s.cusp = true;
    } else if (dot(ddd, ddd) > 0) {
      s.t_in = s.t_out = unit(ddd);
    } else {
      s.tangent = false;
    }
  }
  // q: the piece's control points, over [t0, t1] of the whole curve w.
  void piece(const V2* w, const V2* q, int n, double t0, double t1, int depth, std::vector<Sample>& out) const {
    double k = steps(q, n);
    bool turning = turns_too_far(q, n);
    if (depth < 40 && (turning || !(k <= kMaxCurveSteps))) {
      V2 a[4], b[4];
      halves(q, n, a, b);
      double tm = 0.5 * (t0 + t1);
      piece(w, a, n, t0, tm, depth + 1, out);
      piece(w, b, n, tm, t1, depth + 1, out);
      return;
    }
    if (turning) {
      // Still turning too far at the depth bound: a near-cusp or a bend tighter than double
      // resolves, within 2^-40 of the curve's parameter. It is taken as a turn in place: one
      // sample arriving on the piece's start tangent and leaving on its end tangent, which the
      // outline joins round, the region its normals sweep about the point.
      Sample a = sample(w, n, t0), b = sample(w, n, t1);
      if (a.tangent && b.tangent) b.t_in = a.t_out;
      b.at = t1;
      if (out.size() >= (size_t(1) << 22)) throw std::length_error("stroke: a curve needs more than 2^22 segments");
      out.push_back(b);
      return;
    }
    int m = k >= 1 && k <= kMaxCurveSteps ? int(k) : 1;
    if (out.size() + size_t(m) > (size_t(1) << 22)) throw std::length_error("stroke: a curve needs more than 2^22 segments");
    for (int i = 1; i <= m; ++i) {
      const double t = i == m ? t1 : t0 + (t1 - t0) * (double(i) / m);
      out.push_back(sample(w, n, t));
      out.back().at = t;
    }
  }

  double tol_, cos_half_, cos_full_;
};

// How far an outline's quadratics may miss, of the tolerance; flattening them adds up to all of it.
constexpr double kCurveTolerance = 0.2;

// Offsets of a curve as quadratics, for an outline whose curves are drawn as curves. A flattened
// offset takes a line every few pixels; a quadratic that has both its ends and its tangents there
// comes as near over a stretch several times as long, for its error falls with the fourth power
// of the length.
//
// A curve is cut at its inflections and between them into equal steps of its parameter, as many as
// hold the offset's middle, by the true normal there, within `tol` of the quadratic. Not for a
// curve that is straight, stops, or turns nearly as tight as `r`: what the inner side sweeps
// there takes the lines of CurveFlattener. IEEE operations and sqrt only, and the same ones
// whatever the processor's lanes.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpsabi"  // every function that takes lanes is inlined
#define PLD_INLINE __attribute__((always_inline))
typedef double D4 __attribute__((vector_size(32)));
typedef int64_t L4 __attribute__((vector_size(32)));
struct Fit {
  static constexpr int kMost = 64;
  struct Node {
    V2 p, t;  // the unit tangent
  };
  // p0 + ((a t + b) t + c) t, and its derivative's direction (da t + db) t + dc.
  struct Curve {
    V2 p0, a, b, c, da, db, dc;
    Node at(double t) const {
      return {p0 + ((a * t + b) * t + c) * t, unit((da * t + db) * t + dc)};
    }
  } curve;
  double r;
  Node first, last;
  double t0, dt;
  double bends;  // 1 or -1: the way it turns between them
  int m;
  // Of each step its end and tangent there, and the control points of its left and right offsets.
  double px[kMost + 3], py[kMost + 3], tx[kMost + 3], ty[kMost + 3], c[2][2][kMost + 3];
  int64_t line[kMost + 3];  // its tangents are too near each other for a control point
};
struct D42 {
  D4 x, y;
};

// Fills `f`'s steps. The square of the most that an offset of one misses at its middle, or less
// than 0 where one turns too much for that measure, or nearly as tight as the offset.
PLD_INLINE inline double steps_lanes(Fit& f) {
  const auto dot4 = [](const D42& a, const D42& b) PLD_INLINE { return a.x * b.x + a.y * b.y; };
  const auto cross4 = [](const D42& a, const D42& b) PLD_INLINE { return a.x * b.y - a.y * b.x; };
  const auto sub = [](const D42& a, const D42& b) PLD_INLINE { return D42{a.x - b.x, a.y - b.y}; };
  const D4 none{};
  L4 good = none == none;
  const auto node = [&](D4 t, D42& p, D42& u) PLD_INLINE {
    const auto& k = f.curve;
    p = {k.p0.x + ((k.a.x * t + k.b.x) * t + k.c.x) * t, k.p0.y + ((k.a.y * t + k.b.y) * t + k.c.y) * t};
    const D42 d{(k.da.x * t + k.db.x) * t + k.dc.x, (k.da.y * t + k.db.y) * t + k.dc.y};
    const D4 l = dot4(d, d), over = 1.0 / __builtin_elementwise_sqrt(l);
    u = {d.x * over, d.y * over};
    good &= l > 0;
  };
  D42 p0{none + f.first.p.x, none + f.first.p.y}, u0{none + f.first.t.x, none + f.first.t.y};
  D4 worst = none;
  for (int i = 0; i < f.m; i += 4) {
    const D4 k = double(i) + D4{1, 2, 3, 4};
    D42 b, v, m, w;
    node(f.t0 + f.dt * k, b, v);
    node(f.t0 + f.dt * (k - .5), m, w);
    const L4 end = k >= double(f.m), used = k <= double(f.m);
    b = {end ? none + f.last.p.x : b.x, end ? none + f.last.p.y : b.y};
    v = {end ? none + f.last.t.x : v.x, end ? none + f.last.t.y : v.y};
    const D42 a{__builtin_shufflevector(p0.x, b.x, 3, 4, 5, 6), __builtin_shufflevector(p0.y, b.y, 3, 4, 5, 6)};
    const D42 u{__builtin_shufflevector(u0.x, v.x, 3, 4, 5, 6), __builtin_shufflevector(u0.y, v.y, 3, 4, 5, 6)};
    p0 = b, u0 = v;
    const D42 to = sub(m, a), on = sub(b, m);
    const D4 lto = dot4(to, to), lon = dot4(on, on), turn = cross4(u, v);
    const L4 line = __builtin_elementwise_abs(turn) < 0x1p-30;
    const D4 over = 1.0 / (line ? none + 1.0 : turn);
    // Turning the other way, but for rounding, it has gone all but round.
    good &= (dot4(u, v) >= .5) & (dot4(u, w) >= .5) & (lto > 0) & (lon > 0) &
            (cross4(u, w) * f.bends >= -0x1p-44) & (cross4(w, v) * f.bends >= -0x1p-44);
    D4 miss = none;
    for (int side = 0; side < 2; ++side) {
      const double r = side ? -f.r : f.r;
      const D42 A{a.x - u.y * r, a.y + u.x * r}, M{m.x - w.y * r, m.y + w.x * r}, B{b.x - v.y * r, b.y + v.x * r};
      const D42 d = sub(B, A);
      const D4 along = cross4(d, v) * over, back = cross4(u, d) * over;
      const D42 C{line ? .5 * (A.x + B.x) : A.x + u.x * along, line ? .5 * (A.y + B.y) : A.y + u.y * along};
      const D42 off{M.x - .25 * (A.x + 2 * C.x + B.x), M.y - .25 * (A.y + 2 * C.y + B.y)};
      const D4 l = dot4(d, d), at = dot4(off, d) / l;
      const D42 rest{off.x - (A.x - 2 * C.x + B.x) * (at * at), off.y - (A.y - 2 * C.y + B.y) * (at * at)};
      const D4 e = cross4(rest, d), e2 = e * e / l;
      good &= (dot4(sub(M, A), to) >= .25 * lto) & (dot4(sub(B, M), on) >= .25 * lon) &
              (line | ((along > 0) & (back > 0))) & (__builtin_elementwise_abs(at) <= .25);
      miss = e2 > miss ? e2 : miss;
      std::memcpy(f.c[side][0] + i, &C.x, sizeof(D4));
      std::memcpy(f.c[side][1] + i, &C.y, sizeof(D4));
    }
    std::memcpy(f.px + i, &b.x, sizeof(D4));
    std::memcpy(f.py + i, &b.y, sizeof(D4));
    std::memcpy(f.tx + i, &v.x, sizeof(D4));
    std::memcpy(f.ty + i, &v.y, sizeof(D4));
    std::memcpy(f.line + i, &line, sizeof(L4));
    good |= ~used;
    if (!(good[0] & good[1] & good[2] & good[3])) return -1;
    worst = (used & (miss > worst)) ? miss : worst;
  }
  return std::max(std::max(worst[0], worst[1]), std::max(worst[2], worst[3]));
}
double steps_plain(Fit& f) { return steps_lanes(f); }
#if defined(__x86_64__)
__attribute__((target("avx2"))) double steps_avx2(Fit& f) { return steps_lanes(f); }
#endif
#undef PLD_INLINE
#pragma GCC diagnostic pop

class Fitter {
 public:
  Fitter(double r, double tol) : tol_(tol) {
    f_.r = r;
#if defined(__x86_64__)
    static const bool found = __builtin_cpu_supports("avx2");
    if (found) steps_ = steps_avx2;
#endif
  }
  // Appends the curve's vertices after cp[0] to `to`, whether it could: `start` and `end` are its
  // tangents there.
  bool fit(const Point* cp, int n, V2 start, V2 end, Poly& to) {
    if (V2 along; CurveFlattener::straight(cp, n, along)) return false;
    const V2 h0 = v2(cp[1]) - v2(cp[0]), h1 = v2(cp[2]) - v2(cp[1]), h2 = n == 4 ? v2(cp[3]) - v2(cp[2]) : V2{};
    auto& c = f_.curve;
    c.p0 = v2(cp[0]);
    double cut[4] = {0, 1, 1, 1}, ab = 0, ac = 0;
    int cuts = 1;
    if (n == 3) {  // the derivative's half
      c.da = {}, c.db = h1 - h0, c.dc = h0;
      c.a = {}, c.b = c.db, c.c = h0 * 2.0;
    } else {  // its third
      c.da = h0 - h1 * 2.0 + h2, c.db = (h1 - h0) * 2.0, c.dc = h0;
      c.a = c.da, c.b = c.db * 1.5, c.c = h0 * 3.0;
      // Where the curvature's sign, that of -((ab t + 2 ac) t + bc), changes.
      ab = cross(c.da, c.db), ac = cross(c.da, c.dc);
      const double bc = cross(c.db, c.dc), disc = ac * ac - ab * bc;
      double root[2];
      int roots = 0;
      if (disc > 0) {
        const double k = -(ac + std::copysign(std::sqrt(disc), ac));
        if (ab != 0) root[roots++] = k / ab;
        if (k != 0) root[roots++] = bc / k;
      }
      if (roots == 2 && root[1] < root[0]) std::swap(root[0], root[1]);
      cuts = 0;
      for (int i = 0; i < roots; ++i)
        if (root[i] > cut[cuts] + 1e-6 && root[i] < 1 - 1e-6) cut[++cuts] = root[i];
      cut[++cuts] = 1;
    }
    const size_t before = to.v.size();
    f_.first = {c.p0, start};
    for (int i = 0; i < cuts; ++i) {
      const double middle = .5 * (cut[i] + cut[i + 1]);
      f_.bends = (ab * middle + 2 * ac) * middle + cross(c.db, c.dc) < 0 ? 1 : -1;
      f_.last = i + 1 == cuts ? Fit::Node{v2(cp[n - 1]), end} : c.at(cut[i + 1]);
      if (!stretch(cut[i], cut[i + 1], i > 0 || i + 1 < cuts)) {
        to.v.resize(before);
        return false;
      }
      for (int k = 0; k < f_.m; ++k) {
        const V2 t{f_.tx[k], f_.ty[k]};
        Vertex& v = to.v.emplace_back(Vertex{{f_.px[k], f_.py[k]}, t, t, true, false, !f_.line[k], {}});
        for (int side : {0, 1}) v.control[side] = {float(f_.c[side][0][k]), float(f_.c[side][1][k])};
      }
      f_.first = f_.last;
    }
    return true;
  }

 private:
  // The steps of the part between two parameters, which bends one way; `inflects`: from or to an
  // inflection.
  bool stretch(double t0, double t1, bool inflects) {
    // The quadratic over an arc of length l that turns by w misses it by l w^3 / 128. `miss`: of one
    // step for it all; of m steps each has the m^4th part.
    const V2 way = f_.last.p - f_.first.p, turn = f_.last.t - f_.first.t;
    const double w2 = dot(turn, turn), w = std::sqrt(w2), l = std::sqrt(dot(way, way)) + f_.r * w;
    double miss = l * w * w2 * (1 / 128.);
    f_.t0 = t0;
    int m = 1;
    // Next to an inflection a curve is a cubic parabola, missed by 0.0173 l w, and by the m^3rd part.
    if (inflects)
      while (m < Fit::kMost && double(m) * m * m * tol_ < .019 * l * w) ++m;
    for (int tries = 0; tries < 6 && m <= Fit::kMost; ++tries) {
      const double steps = std::ceil(1.05 * std::sqrt(std::sqrt(miss / tol_)));
      if (!(steps <= Fit::kMost)) return false;
      f_.m = m = std::max(m, int(steps));
      f_.dt = (t1 - t0) / m;
      const double worst = steps_(f_);
      if (worst >= 0 && worst <= tol_ * tol_) return true;
      if (!(worst >= 0)) m *= 2, miss = 0;  // it turns too much within a step
      else miss = std::sqrt(worst) * (double(m) * m) * (double(m) * m), ++m;
    }
    return false;
  }

  double tol_;
  double (*steps_)(Fit&) = steps_plain;
  Fit f_;
};

// The curves of a line whose width varies, as vertices: those of CurveFlattener, and between them as
// many more as hold both sides within the tolerance.
class WideFlattener {
 public:
  // The curve's vertices after cp[0] to `to`, and the leaving slope of the one before. `half`: half
  // the width at each of its control points.
  static void curve(const Point* cp, int n, const double* half, double tol, std::vector<double>& at, std::vector<Sample>& samples,
                    WidePoly& to) {
    WideFlattener f(cp, n, half, tol, to);
    samples.clear();
    if (n == 2) {
      f.k_ = f.slope(0, true);
      to.v.back().k_out = f.k_;
      f.put(f.q_[1], f.along_, f.along_, false, false, 1, f.k_, 0);
      return;
    }
    const CurveFlattener flattener(std::max({half[0], half[1], half[2], n == 4 ? half[3] : 0}), tol);
    V2 on[4];
    at.clear();
    if (flattener.parameters(cp, n, on, at)) {
      for (double t : at) samples.push_back(CurveFlattener::sample(f.q_, n, t)), samples.back().at = t;
    } else {
      flattener.flatten(cp, n, samples);
      samples.pop_back();
    }
    to.v.back().k_out = f.slope(0, true);
    End a = f.end(0, to.v.back().p, to.v.back().out, true);
    for (Sample& s : samples) {
      if (!s.tangent) continue;
      if (f.line_) CurveFlattener::snap(s, f.along_);
      f.between(a, f.end(s.at, s.p, s.t_in, false), 0);
      f.put(s.p, s.t_in, s.t_out, true, s.cusp, s.at, f.slope(s.at, false), f.slope(s.at, true));
      a = f.end(s.at, s.p, s.t_out, true);
    }
    const V2 last = end_tangent(cp, n);
    f.between(a, f.end(1, f.q_[n - 1], last, false), 0);
    f.put(f.q_[n - 1], last, {}, false, false, 1, f.slope(1, false), 0);
  }

 private:
  struct End {
    double t;
    V2 left, right;  // the sides' points there
  };
  WideFlattener(const Point* cp, int n, const double* half, double tol, WidePoly& to) : to_(to), tol_(tol), n_(n) {
    for (int i = 0; i < n; ++i) q_[i] = v2(cp[i]), r_[i] = half[i];
    line_ = CurveFlattener::straight(cp, n, along_);
    for (int i = 1; i < n; ++i) reach_ = std::max(reach_, std::sqrt(dot(q_[i] - q_[i - 1], q_[i] - q_[i - 1])));
  }
  template <class T>
  T value(const T* c, double t) const {
    const double u = 1 - t;
    if (n_ == 2) return c[0] * u + c[1] * t;
    if (n_ == 3) return c[0] * (u * u) + c[1] * (2 * u * t) + c[2] * (t * t);
    return c[0] * (u * u * u) + c[1] * (3 * u * u * t) + c[2] * (3 * u * t * t) + c[3] * (t * t * t);
  }
  // The derivative over the degree.
  template <class T>
  T change(const T* c, double t) const {
    const double u = 1 - t;
    if (n_ == 2) return c[1] - c[0];
    if (n_ == 3) return (c[1] - c[0]) * u + (c[2] - c[1]) * t;
    return (c[1] - c[0]) * (u * u) + (c[2] - c[1]) * (2 * u * t) + (c[3] - c[2]) * (t * t);
  }
  // How fast the half width grows with the distance at t; where the curve stops, over a short way
  // after it (`leaving`) or before.
  double slope(double t, bool leaving) const {
    const V2 d = change(q_, t);
    double way = std::sqrt(dot(d, d)), grows = change(r_, t);
    if (!(way > 1e-6 * reach_)) {
      const double to = std::clamp(t + (leaving ? 1e-3 : -1e-3), 0.0, 1.0);
      const V2 e = value(q_, to) - value(q_, t);
      way = std::sqrt(dot(e, e));
      grows = (value(r_, to) - value(r_, t)) * (leaving ? 1 : -1);
    }
    if (grows == 0) return 0;
    return std::clamp(grows / way, -kMostLean, kMostLean);
  }
  End end(double t, V2 p, V2 along, bool leaving) const {
    const double r = std::max(value(r_, t), 0.0), k = slope(t, leaving), c = std::sqrt(1 - k * k);
    const V2 back = p - along * (r * k), out = rot_ccw(along) * (r * c);
    return {t, back + out, back - out};
  }
  // More vertices between two, while a side's middle, or at first its quarters, lies off its chord.
  void between(const End& a, const End& b, int depth) {
    const double t = 0.5 * (a.t + b.t);
    if (depth >= 16 || !(t > a.t && t < b.t)) return;
    const End m = inside(t);
    bool off = misses(a, m, b);
    if (!off && depth == 0) off = misses(a, inside(0.5 * (a.t + t)), b) || misses(a, inside(0.5 * (t + b.t)), b);
    if (!off) return;
    between(a, m, depth + 1);
    const V2 d = change(q_, t);
    if (const double l = std::sqrt(dot(d, d)); l > 1e-6 * reach_) {
      V2 u = d * (1 / l);
      if (line_) u = dot(u, along_) >= 0 ? along_ : along_ * -1.0;
      const double k = slope(t, true);
      put(value(q_, t), u, u, true, false, t, k, k);
    }
    between(m, b, depth + 1);
  }
  End inside(double t) const {
    const V2 d = change(q_, t);
    const double l = std::sqrt(dot(d, d));
    return end(t, value(q_, t), l > 0 ? d * (1 / l) : V2{}, true);
  }
  bool misses(const End& a, const End& m, const End& b) const {
    const auto off = [&](V2 from, V2 p, V2 to) {
      const V2 d = to - from, e = p - from;
      const double l = dot(d, d);
      if (!(l > 0)) return dot(e, e) > tol_ * tol_;
      const double x = std::clamp(dot(e, d) / l, 0.0, 1.0);
      const V2 rest = e - d * x;
      return dot(rest, rest) > tol_ * tol_;
    };
    return off(a.left, m.left, b.left) || off(a.right, m.right, b.right);
  }
  void put(V2 p, V2 in, V2 out, bool smooth, bool cusp, double t, double k_in, double k_out) {
    if (to_.v.size() >= (size_t(1) << 22)) throw std::length_error("stroke: a curve needs more than 2^22 segments");
    const size_t had = to_.v.size();
    to_.push(p, smooth, in, out, cusp);
    WideVertex& v = to_.v.back();
    if (to_.v.size() > had) v.k_in = k_in, v.r = 0;
    v.r = std::max(v.r, value(r_, t));
    v.k_out = k_out;
  }

  WidePoly& to_;
  double tol_, k_ = 0, reach_ = 0, r_[4] = {};
  V2 q_[4], along_{};
  int n_;
  bool line_ = false;
};

// A closed or open subpath's outline from its centre line. Every contour winds one way: the left
// offset forward, then back along the right one, which is the left offset of the line reversed.
template <class X>
class Outline {
  static constexpr bool kWide = std::is_same_v<X, WideVertex>;

 public:
  // `curved`: 0, or how far a quadratic of an arc may miss it.
  Outline(const StrokeStyle& s, double tolerance, double curved, const std::vector<Joint>& joints, Contours& out)
      : r_(s.width * 0.5), tol_(tolerance), curved_(curved), join_(s.join), cap_(s.cap),
        limit2_(s.miter_limit < 1 ? 1.0 : double(s.miter_limit) * double(s.miter_limit)), joints_(joints), out_(out) {}

  void subpath(PolyOf<X>& poly) {
    std::vector<X>& v = poly.v;
    first_ = out_.points.size();
    if constexpr (kWide) {
      r_ = v[0].r;
      // A flat end cuts the leaning sides where they pass the end.
      if (!poly.closed && v.size() > 1 && cap_ != Cap::Round)
        for (const bool last : {false, true}) {
          X& e = last ? v.back() : v.front();
          double& k = last ? e.k_in : e.k_out;
          e.r /= std::max(std::sqrt(1 - k * k), 0.5);
          k = 0;
        }
    }
    if (v.size() == 1) {
      if (poly.closed && cap_ != Cap::Round) return;  // Cairo: a closed point is a dot or nothing
      return dot_(v[0].p, cap_);
    }
    if (!kWide && poly.closed && v.size() == 2 && !v[0].bent && !v[1].bent && !v[0].curve && !v[1].curve && !v[0].run && !v[1].run && turns_back(v[0].in, v[0].out) && turns_back(v[1].in, v[1].out))
      return there_and_back(poly);
    side(Walk<false>(poly));
    if (poly.closed) flush();
    side(Walk<true>(poly));
    flush();
    if constexpr (kWide) engulfing(poly);
  }

 private:
  // The vertices of a line in order, or in reverse: an open line's from its last to its first, a
  // closed one's with vertex 0 first still.
  template <bool Back>
  struct Walk {
    explicit Walk(const PolyOf<X>& p) : v(p.v.data()), n(p.v.size()), closed(p.closed) {}
    X operator[](size_t i) const {
      if constexpr (kWide) {  // with the directions of its left side in place of its own
        X a = Back ? v[closed ? (i ? n - i : 0) : n - 1 - i] : v[i];
        if (Back) {
          std::swap(a.in, a.out), std::swap(a.k_in, a.k_out);
          a.in = a.in * -1.0, a.out = a.out * -1.0, a.k_in = -a.k_in, a.k_out = -a.k_out;
        }
        a.way_in = a.in, a.way_out = a.out;
        a.in = leaning(a.in, a.k_in), a.out = leaning(a.out, a.k_out);
        return a;
      } else {
        if (!Back) return v[i];
        const size_t k = closed ? (i ? n - i : 0) : n - 1 - i, after = k + 1 < n ? k + 1 : 0;
        const Vertex& a = v[k];
        const Vertex& step = v[after];  // from there to `a`, backwards
        const bool has = closed || after;
        return {a.p, a.out * -1.0, a.in * -1.0, a.smooth, a.cusp, step.bent && has, {step.control[1], {}}, has ? step.curve : 0, has ? step.run : 0, step.first};
      }
    }
    const X* v;
    size_t n;
    bool closed;
  };

  // The direction of the left side of a line along t whose half width grows by k with the distance.
  static V2 leaning(V2 t, double k) { return k == 0 ? t : t * std::sqrt(1 - k * k) + rot_ccw(t) * k; }

  // Where a line widens faster than it goes on, one circle holds all before it and has no side to
  // lean on: the largest of such a stretch, at its end, is drawn whole. So where it narrows as fast.
  void engulfing(const PolyOf<X>& line) {
    const std::vector<X>& v = line.v;
    const auto held = [&](size_t i) {  // 1, -1: its circle holds those before it, after it
      const X& a = v[i];
      return a.k_in >= kMostLean || a.k_out >= kMostLean ? 1 : a.k_in <= -kMostLean || a.k_out <= -kMostLean ? -1 : 0;
    };
    const size_t n = v.size(), ends = line.closed || cap_ == Cap::Round ? 0 : 1;
    for (size_t i = ends; i + ends < n; ++i) {
      const int h = held(i);
      const int before = i || line.closed ? held(i ? i - 1 : n - 1) : 0, after = i + 1 < n || line.closed ? held(i + 1 < n ? i + 1 : 0) : 0;
      if (!((h > 0 && after <= 0) || (h <= 0 && before > 0) || (h < 0 && before >= 0) || (h >= 0 && after < 0))) continue;
      r_ = v[i].r;
      dot_(v[i].p, Cap::Round);
    }
  }

  // Whether the turn from tangent u to v at a vertex is a half turn whose join is a flat end within
  // the tolerance: reversing, tilted from exact reversal by at most what moves the end's offset
  // points by tol_ (a straight curve's handles rounded to float32 tilt it a little), and with no
  // miter that the limit lets through (a curve bent within the tolerance, taken in one step and
  // closed by its chord, can turn back by less than a half turn, and Cairo's spline faces then
  // give it a miter spike).
  bool turns_back(V2 u, V2 v) const {
    const double k = dot(u, v);
    return k < 0 && r_ * std::fabs(cross(u, v)) <= tol_ && (join_ != Join::Miter || (1 + k) * limit2_ < 2);
  }

  // A closed subpath whose centre line is two vertices at each of which it turns back
  // (turns_back): out along one segment and back over the same ground. Its two sides as loops would each cover the whole line, winding it twice; Cairo
  // strokes it as one line whose ends are the joins of a half turn, which no miter limit lets
  // through: flat at the end point for Miter and Bevel, a half disc for Round. That is the open
  // line's one contour with those ends as its caps, from the open line's own vertices and true
  // tangents (a straight curve's from its control points), so it is the open stroke of the same
  // segment under Butt or Round caps exactly.
  void there_and_back(PolyOf<X>& line) {
    line.closed = false;
    const Cap cap = cap_;
    cap_ = join_ == Join::Round ? Cap::Round : Cap::Butt;
    side(Walk<false>(line));
    side(Walk<true>(line));
    flush();
    cap_ = cap;
  }

  void emit(V2 q, bool control = false) {
    out_.points.push_back({float(q.x), float(q.y)});
    out_.controls.push_back(control);
  }
  // Ends the contour. A vertex that is not finite in float (the outline of a path near float's
  // range) is refused, never written.
  void flush() {
    std::vector<Point>& points = out_.points;
    if (points.size() - first_ < 3 && (out_.sides.empty() || out_.sides.back().end < first_)) {
      points.resize(first_);
      out_.controls.resize(first_);
      return;
    }
    if (out_.controls.back()) {  // a quadratic back to the start
      points.push_back(Point(points[first_]));
      out_.controls.push_back(0);
    }
    constexpr uint32_t kExponent = 0x7f800000;
    uint32_t bad = 0;  // no early exit, so the loop vectorizes
    for (size_t i = first_; i < points.size(); ++i)
      bad |= uint32_t((std::bit_cast<uint32_t>(points[i].x) & kExponent) == kExponent) |
             uint32_t((std::bit_cast<uint32_t>(points[i].y) & kExponent) == kExponent);
    if (bad) throw std::range_error("stroke: the outline leaves float's range");
    first_ = points.size();
    out_.ends.push_back(uint32_t(first_));
  }

  V2 offset(V2 p, V2 t) const { return p + rot_ccw(t) * r_; }
  V2 foot(const X& at, V2 t) const {
    if constexpr (kWide) return at.p + rot_ccw(t) * at.r;
    else return offset(at.p, t);
  }
  void here(const X& at) {
    if constexpr (kWide) r_ = at.r;
  }
  static bool same_dir(V2 a, V2 b) { return a.x == b.x && a.y == b.y; }

  // The left offset of a line with its joins, every point at a true normal; an open one
  // starts at its start's normal and ends with the cap on its end tangent.
  template <bool Back>
  void side(const Walk<Back> walk) {
    const size_t n = walk.n;
    X a = walk[0];
    if (walk.closed) {
      emit(foot(a, a.in));
      vertex(walk[n - 1], a, walk[1], Back);
      const X first = a;
      for (size_t k = 1; k < n; ++k) {
        const X b = walk[k];
        step(a, b, true, Back);
        if (!same_dir(b.in, b.out)) vertex(a, b, k + 1 < n ? walk[k + 1] : first, Back);
        a = b;
      }
      step(a, first, false, Back);
    } else {
      emit(foot(a, a.out));
      for (size_t k = 1; k < n; ++k) {
        const X b = walk[k];
        step(a, b, true, Back);
        if (k + 1 < n && !same_dir(b.in, b.out)) vertex(a, b, walk[k + 1], Back);
        a = b;
      }
      here(a);
      if constexpr (kWide) {
        if (cap_ == Cap::Round) {  // past the end from one leaning side to the other
          const V2 way = (Back ? walk.v[0].out * -1.0 : walk.v[n - 1].in), n0 = rot_ccw(a.in);
          arc(a.p, n0, way);
          emit(a.p + way * r_);
          return arc(a.p, way, way * (2 * dot(n0, way)) - n0);
        }
      }
      cap(a.p, a.in);
    }
  }

  // From the offset at the start of a step (at its first vertex, already emitted) to that at its
  // end. Each step stands for the region its two half normals sweep. Where they cross
  // at X (the inner side, turning tighter than r), that region is two triangles, one at the
  // centre line and one beyond X. A lone a -> b winds the far one (X, a, b) backwards when it
  // turns counter-clockwise from a to b, the way every other part of the outline winds being
  // clockwise (y up); then the walk a, X, b, a, X, b winds it as the rest. The test is on the
  // triangle itself, not the tangents, so a crossing that rounding puts near the feet is judged
  // by the geometry actually emitted.
  void step(const X& from, const X& to, bool to_end, bool back) {
    const V2 a = foot(from, from.out), b = foot(to, to.in);
    if (to.run) return along(joints_.data() + to.first, to.run, b, back);
    if (to.curve) {
      emit(b);  // also where the side began: a side ends in the point after the one it starts from
      out_.sides.push_back({uint32_t(out_.points.size() - 1), to.curve - 1, back});
      return;
    }
    V2 x;
    if (to.bent) emit(v2(to.control[0]), true);
    else if (crossing(from.p, a, to.p, b, x) && cross(a - x, b - x) > 0) {
      emit(x);
      emit(b);
      emit(a);
      emit(x);
    }
    if (to_end) emit(b);  // a closed side's last step ends where the side began
  }
  // The left side along a run of cubics, to b, as a line or a side for each.
  void along(const Joint* j, uint32_t n, V2 b, bool back) {
    const size_t at = out_.points.size();
    out_.points.resize(at + n), out_.controls.resize(at + n);
    Point* p = out_.points.data() + at;
    if (back) for (uint32_t k = 0; k + 1 < n; ++k) p[k] = {j[n - 2 - k].at.x - j[n - 2 - k].off.x, j[n - 2 - k].at.y - j[n - 2 - k].off.y};
    else for (uint32_t k = 0; k + 1 < n; ++k) p[k] = {j[k].at.x + j[k].off.x, j[k].at.y + j[k].off.y};
    p[n - 1] = {float(b.x), float(b.y)};
    for (uint32_t k = 0; k < n; ++k)
      if (const uint32_t c = j[back ? n - 1 - k : k].curve) out_.sides.push_back({uint32_t(at + k), c - 1, back});
  }
  // Whether segments p-a and q-b cross at a point x inside both.
  static bool crossing(V2 p, V2 a, V2 q, V2 b, V2& x) {
    const V2 u = a - p, v = b - q, w = q - p;
    const double d = cross(u, v), s = cross(w, v), t = cross(w, u), most = std::fabs(d);
    // Of numerators no smaller than d, or against its sign, the quotients can't be within.
    if (!(std::fabs(s) < most && std::fabs(t) < most && s * d >= 0 && t * d >= 0)) return false;
    const double at = s / d, other = t / d;
    if (!(at > 0 && at < 1 && other > 0 && other < 1)) return false;
    x = p + u * at;
    return true;
  }

  // The join at vertex b, between the steps from a and to c (after the offset of its arriving
  // tangent; ends at that of its leaving one). Between two straight steps, whose true tangents are
  // their direction, it may be cut short (join()); elsewhere it turns on the
  // true tangents, round inside a curve.
  void vertex(const X& a, const X& b, const X& c, bool back) {
    here(b);
    const V2 u = b.in, v = b.out;
    if (same_dir(u, v)) return;
    // A curve's tangent flipping in place (a cusp found as a stationary sample, or two samples
    // of a straight curve that met in one point): the normals on both sides lie on one line. One side
    // goes round the whole disc, the other straight across.
    const bool flip = b.smooth && (b.cusp || same_dir(u, v * -1.0));
    if (flip && !back) return round_and_on(b.p, rot_ccw(u), rot_ccw(v));
    const auto straight = [](const Vertex& s, const Vertex& e) {
      if (e.curve || e.run) return false;  // it may leave and come back along its own chord
      const V2 d = unit(e.p - s.p);
      return same_dir(s.out, d) && same_dir(e.in, d);
    };
    const auto length = [](V2 d) { return std::sqrt(dot(d, d)); };
    if constexpr (kWide) {
      // The side turns by the line's own turn and by how much more it leans, together up to a whole
      // turn, of which their directions alone leave open which way it was.
      const double turn = cross(b.way_in, b.way_out), more = b.k_out * std::sqrt(1 - b.k_in * b.k_in) - b.k_in * std::sqrt(1 - b.k_out * b.k_out);
      const bool outer = turn < 0 || (turn == 0 && more < 0);
      if (outer && more < 0 && cross(u, v) > 0 && !flip) return past_half(b.p, rot_ccw(u), rot_ccw(v), b.smooth || join_ == Join::Round);
      if (turn > 0 && more > 0 && cross(u, v) < 0) {
        emit(b.p);
        return emit(b.p + rot_ccw(v) * r_);
      }
    }
    if (!b.smooth && straight(a, b) && straight(b, c))
      join(b.p, u, length(b.p - a.p), v, length(c.p - b.p), join_);
    else
      transition(b.p, u, v, flip ? Join::Bevel : b.smooth ? Join::Round : join_);
  }

  // Once around the vertex at p from normal nu, and on to nv the way that passes its front.
  void round_and_on(V2 p, V2 nu, V2 nv) {
    arc(p, nu, nu * -1.0);
    emit(p - nu * r_);
    arc(p, nu * -1.0, nu);
    emit(p + nu * r_);
    if (cross(nu, nv) > 0) return past_half(p, nu, nv, true);
    arc(p, nu, nv);
    emit(p + nv * r_);
  }

  // The outer side of a join that turns by more than half a turn, from normal nu to nv.
  void past_half(V2 p, V2 nu, V2 nv, bool round) {
    if (round) {
      arc(p, nu, nu * -1.0);
      emit(p - nu * r_);
      arc(p, nu * -1.0, nv);
    }
    emit(p + nv * r_);
  }

  // The join at p from direction d0 to d1 between two segments of the given lengths, after the
  // offset point of d0; ends at the offset point of d1.
  void join(V2 p, V2 d0, double len0, V2 d1, double len1, Join j) {
    double c = cross(d0, d1), k = dot(d0, d1);
    if (c > 0) {
      double t = r_ * (1 - k) / c;
      // Cut at the offsets' intersection when it lies on the first half of the outgoing offset
      // and the second half of the incoming one, so neighbouring cuts never cross.
      if (t <= 0.5 * len0 && t <= 0.5 * len1) {
        out_.points.pop_back();
        out_.controls.pop_back();
        return emit(p + rot_ccw(d1) * r_ + d1 * t);
      }
    }
    transition(p, d0, d1, j);
  }

  // From the offset point of direction u at p (already emitted) to that of v: through p when
  // turning toward this side (the inner side), else around the outside in the join's shape.
  void transition(V2 p, V2 u, V2 v, Join j) {
    V2 nu = rot_ccw(u), nv = rot_ccw(v);
    double c = cross(u, v), k = dot(u, v);
    if (c == 0 && k > 0) return;
    if (c > 0) {
      emit(p);
    } else if (j == Join::Round) {
      arc(p, nu, nv);
    } else if (j == Join::Miter && (1 + k) * limit2_ >= 2) {
      emit(p + (nu + nv) * (r_ / (1 + k)));
    }
    emit(p + nv * r_);
  }

  void cap(V2 p, V2 d) {  // from the left offset at the end p (direction d) to the right one
    V2 n = rot_ccw(d);
    if (cap_ == Cap::Square) {
      emit(p + n * r_ + d * r_);
      emit(p - n * r_ + d * r_);
    } else if (cap_ == Cap::Round) {
      arc(p, n, n * -1.0);
    }
  }

  // A dot winds as every other contour of the outline (clockwise with y up, as a segment's
  // left offset forward and right offset back does), so it never cancels an overlapping stroke.
  void dot_(V2 p, Cap cap) {
    if (cap == Cap::Square) {
      for (V2 q : {V2{-1, -1}, V2{-1, 1}, V2{1, 1}, V2{1, -1}}) emit(p + q * r_);
    } else if (cap == Cap::Round) {
      V2 u[4] = {{1, 0}, {0, -1}, {-1, 0}, {0, 1}};
      for (int i = 0; i < 4; ++i) {
        emit(p + u[i] * r_);
        sub_arc(p, u[i], u[(i + 1) % 4], 0);
      }
    }
    flush();
  }

  // Interior points of the arc from unit vector a to unit vector b around p, turning the short
  // way, clockwise when they are opposite (the way that passes the end of a segment from its
  // left offset to its right one).
  void arc(V2 p, V2 a, V2 b) {
    if (dot(a, b) < 0) {
      V2 m = cross(a, b) > 0 ? rot_ccw(a) : rot_cw(a);
      sub_arc(p, a, m, 0);
      emit(p + m * r_);
      sub_arc(p, m, b, 0);
      return;
    }
    sub_arc(p, a, b, 0);
  }
  void sub_arc(V2 p, V2 a, V2 b, int depth) {
    V2 s = a + b;
    double len = std::sqrt(dot(s, s));
    if (r_ * (1 - 0.5 * len) <= tol_ || depth >= 16) return;  // the chord's sagitta is within tolerance
    if (curved_ > 0) {
      const double h = 0.5 * len;  // the quadratic's middle lies at r (h + 1/h) / 2
      if (r_ * (1 - h) * (1 - h) <= 2 * h * curved_) return emit(p + s * (0.5 * r_ / (h * h)), true);
    }
    V2 m = s * (1.0 / len);
    sub_arc(p, a, m, depth + 1);
    emit(p + m * r_);
    sub_arc(p, m, b, depth + 1);
  }

  double r_, tol_, curved_;
  Join join_;
  Cap cap_;
  double limit2_;
  const std::vector<Joint>& joints_;
  Contours& out_;
  size_t first_ = 0;  // point of the contour being made
};

// What an outline is made of beside lines.
enum class With { Lines, Quads, Sides };

constexpr uint32_t kMostChords = 4000;  // of a side, for coverage2d_bin.slang's records
// Times the tolerance, how long a piece may be: whoever cuts it does so in binary32 from one of its ends, and what is in view far
// into a zoom would be lost beside a longer one.
constexpr float kFarthest = 0x1p19f;

// The pieces of a curve whose sides can be cut in equal steps of the parameter (Contours::curves).
//
// In n steps the middle of a chord lies off the centre line by .75 D / n^2 at most, D the largest second difference of the
// control points. Where all legs go along the way from end to end, the least of them h far, the tangent turns by at most
// 2 D / (h n) within a step, which takes half the width r off its arc by r D^2 / (2 h^2 n^2) at most. The two together are
// no more than the tolerance; the inner ends lie off the side by two thirds of that, so that its area is right.
class Sides {
 public:
  Sides(double r, double tol) : r_(r), tol_(tol) {}
  struct Piece {
    V2 p[4];
    double t0, t1;    // of the cubic. Its tangent there says how the piece goes: next to a hairpin the points tell too little
    uint32_t chords;  // 1: a line; 0: cut it as CurveFlattener does
  };
  // The cubic's pieces, in order, to `to`.
  void cut(const V2* q, std::vector<Piece>& to, double t0 = 0, double t1 = 1, int depth = 0) const {
    const V2 h[3] = {q[1] - q[0], q[2] - q[1], q[3] - q[2]}, way = q[3] - q[0];
    const double l = std::sqrt(dot(way, way)), least = std::min({dot(h[0], way), dot(h[1], way), dot(h[2], way)}) / l;
    Piece out{{q[0], q[1], q[2], q[3]}, t0, t1, 0};
    int most = 6;
    if (least > 0x1p-12 * tol_) {  // false where l is 0
      const V2 a = h[1] - h[0], b = h[2] - h[1];
      const double d = std::sqrt(std::max(dot(a, a), dot(b, b))), turn = d / least;
      if (turn <= 2) {
        const double steps = std::ceil(std::sqrt((.75 * d + .5 * r_ * turn * turn) / tol_));
        const bool tight = r_ * turn > 1.35 * least;  // it may turn within .9 of its radius
        if (steps <= 1 && tight) return to.push_back(out);
        if (steps <= 1) out.chords = 1;
        else if (l > kFarthest * tol_ && depth < 14) most = 14;
        else if (!tight && steps < kMostChords) out.chords = uint32_t(steps);
        else if (tight) most = 3;
      }
    }
    if (out.chords || depth >= most) return to.push_back(out);
    const auto mid = [](V2 u, V2 v) { return (u + v) * .5; };
    const V2 a = mid(q[0], q[1]), b = mid(q[1], q[2]), c = mid(q[2], q[3]), ab = mid(a, b), bc = mid(b, c), m = mid(ab, bc);
    const V2 left[4] = {q[0], a, ab, m}, right[4] = {m, bc, c, q[3]};
    cut(left, to, t0, .5 * (t0 + t1), depth + 1);
    cut(right, to, .5 * (t0 + t1), t1, depth + 1);
  }

 private:
  double r_, tol_;
};

// The same of cubics one after another, eight at once and in binary32, for those that are cut as they are: how many chords
// each takes (0: Sides::cut is to say), its tangent where it ends, and whether it goes on from the one before without a join.
// One that may turn tighter than half the width is left to the other too, however short, since its inner side goes back
// (Outline::step). A plotted curve is nearly all of these.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpsabi"  // every function that takes lanes is inlined
class Cubics {
 public:
  // Of n cubics, the first of them from from[0] over from[1] and from[2] to from[3], and the next from there.
  void take(const Point* from, size_t n, float r, float tol) {
    const size_t all = (n + 7) / 8;
    if (lanes_.size() < all) lanes_.resize(all);
    run()(from, n, r, tol, lanes_.data());
  }
  uint32_t chords(size_t i) const { return uint32_t(lanes_[i / 8].chords[i % 8]); }
  bool joined(size_t i) const { return lanes_[i / 8].joined[i % 8]; }  // i > 0
  Point end(size_t i) const { return {lanes_[i / 8].end[0][i % 8], lanes_[i / 8].end[1][i % 8]}; }

 private:
  typedef float F __attribute__((vector_size(32)));
  typedef int32_t I __attribute__((vector_size(32)));
  struct alignas(32) Lanes {
    float end[2][8];
    int32_t chords[8], joined[8];
  };
  using Run = void (*)(const Point*, size_t, float, float, Lanes*);
  __attribute__((always_inline)) static inline void lanes(const Point* from, size_t n, float r, float tol, Lanes* to) {
    const auto min = [](F a, F b) __attribute__((always_inline)) { return b < a ? b : a; };
    const auto root = [](F a) __attribute__((always_inline)) { return __builtin_elementwise_sqrt(a); };
    float before[2] = {0, 0};
    for (size_t at = 0; at < n; at += 8, ++to) {
      alignas(32) Point q[4][8];
      for (size_t i = 0; i < 8; ++i) std::memcpy(static_cast<void*>(q[0] + i), from + 3 * std::min(at + i, n - 1), 8);
      for (size_t k = 1; k < 4; ++k)
        for (size_t i = 0; i < 8; ++i) std::memcpy(static_cast<void*>(q[k] + i), from + 3 * std::min(at + i, n - 1) + k, 8);
      F x[4], y[4];
      for (size_t k = 0; k < 4; ++k) {
        F a, b;
        std::memcpy(&a, q[k], sizeof a), std::memcpy(&b, q[k] + 4, sizeof b);
        x[k] = __builtin_shufflevector(a, b, 0, 2, 4, 6, 8, 10, 12, 14), y[k] = __builtin_shufflevector(a, b, 1, 3, 5, 7, 9, 11, 13, 15);
      }
      F hx[3], hy[3];
      for (size_t k = 0; k < 3; ++k) hx[k] = x[k + 1] - x[k], hy[k] = y[k + 1] - y[k];
      const F wx = x[3] - x[0], wy = y[3] - y[0], ll = wx * wx + wy * wy, l = root(ll);
      const F g = min(min(hx[0] * wx + hy[0] * wy, hx[1] * wx + hy[1] * wy), hx[2] * wx + hy[2] * wy);  // the least leg along the way, times l
      const F ax = hx[1] - hx[0], ay = hy[1] - hy[0], bx = hx[2] - hx[1], by = hy[2] - hy[1], aa = ax * ax + ay * ay, bb = bx * bx + by * by;
      const F d = root(aa < bb ? bb : aa);
      const I easy = (g > 0x1p-12f * tol * l) & (d * l <= 2 * g);
      const F turn = d * l / (easy ? g : g * 0 + 1), steps = root((.75f * d + .5f * r * turn * turn) / tol);
      const I whole = __builtin_convertvector(steps < float(kMostChords) ? steps : steps * 0, I);
      const I up = whole - (__builtin_convertvector(whole, F) < steps);  // its ceiling
      const I wide = (r * d * ll <= 1.35f * g * g) & (steps < float(kMostChords));  // it doesn't turn within .9 of its radius
      const I chords = easy & wide & (l <= kFarthest * tol) & (steps <= 1 ? up * 0 + 1 : up);
      std::memcpy(to->chords, &chords, sizeof chords);
      const F s = 1 / root(hx[0] * hx[0] + hy[0] * hy[0]), e = 1 / root(hx[2] * hx[2] + hy[2] * hy[2]);
      const F sx = hx[0] * s, sy = hy[0] * s, ex = hx[2] * e, ey = hy[2] * e;
      std::memcpy(to->end[0], &ex, 32), std::memcpy(to->end[1], &ey, 32);
      F px = __builtin_shufflevector(ex, ex, 0, 0, 1, 2, 3, 4, 5, 6), py = __builtin_shufflevector(ey, ey, 0, 0, 1, 2, 3, 4, 5, 6);
      px[0] = before[0], py[0] = before[1], before[0] = ex[7], before[1] = ey[7];
      const F across = px * sy - py * sx, way = px * sx + py * sy;
      const I joined = (way > 0.f) & (r * __builtin_elementwise_abs(across) <= .25f * tol);  // as as_one below
      std::memcpy(to->joined, &joined, sizeof joined);
    }
  }
  static void plain(const Point* from, size_t n, float r, float tol, Lanes* to) { lanes(from, n, r, tol, to); }
#if defined(__x86_64__)
  __attribute__((target("avx2"))) static void avx2(const Point* from, size_t n, float r, float tol, Lanes* to) { lanes(from, n, r, tol, to); }
#endif
  static Run run() {
#if defined(__x86_64__)
    static const bool found = __builtin_cpu_supports("avx2");
    if (found) return avx2;
#endif
    return plain;
  }
  std::vector<Lanes> lanes_;
};
#pragma GCC diagnostic pop

// What a stroke needs besides its result, kept from one to the next.
struct Scratch {
  Poly poly;
  WidePoly wide;
  std::vector<Sample> samples;
  std::vector<double> at;
  std::vector<Sides::Piece> pieces;
  Cubics cubics;
  std::vector<Joint> joints;
  std::vector<uint8_t> verbs;
  std::vector<Point> points;
};

// Each subpath that draws, flattened and then outlined.
template <class V, class X>
void outline_as(std::span<const V> verbs, const Point* pts, const StrokeStyle& style, float tolerance, With with,
                PolyOf<X>& poly, Scratch& s, Contours& out) {
  constexpr bool kWide = std::is_same_v<X, WideVertex>;
  if (!std::isfinite(style.width) || style.width < 0) throw std::invalid_argument("stroke width must be finite and >= 0");
  if (!(tolerance > 0) || !std::isfinite(tolerance)) throw std::invalid_argument("stroke tolerance must be positive");
  if (style.width == 0) return;
  const CurveFlattener flattener(0.5 * double(style.width), 0.5 * double(tolerance));
  const double curved = with != With::Lines ? kCurveTolerance * double(tolerance) : 0;
  const Sides sides(0.5 * double(style.width), double(tolerance));
  if (with == With::Sides) out.half = 0.5f * style.width;
  Fitter fitter(0.5 * double(style.width), curved);
  s.joints.clear();
  Outline<X> to(style, 0.5 * double(tolerance), curved, s.joints, out);
  Point start{}, cur{};
  const float* widths = style.widths.data();  // of the points from here on
  double r_start = 0, r_cur = 0;
  const auto half = [&](float share) { return 0.5 * double(style.width) * double(share); };
  V2 t_in{}, t_first{};  // tangent arriving at the last vertex; leaving the first one
  bool has_in = false;
  // Between sides, two directions that lie no quarter of the tolerance apart at half the width are one: the pieces of a
  // plotted curve then have no joins.
  const auto as_one = [&](V2 u, V2 v) {
    return with == With::Sides && !kWide && dot(u, v) > 0 && std::fabs(cross(u, v)) * .5 * double(style.width) <= .25 * double(tolerance);
  };
  auto begin = [&](Point p) {
    poly.begin(v2(p));
    start = cur = p;
    has_in = false;
    if constexpr (kWide) poly.v.back().r = r_cur;
  };
  auto piece = [&](const Point* cp, int n, const double* r) {  // cp[0] == cur; r: half the widths there
    const V2 ts = start_tangent(cp, n);
    if (ts.x == 0 && ts.y == 0) return;  // every point coincides: draws nothing
    if (has_in) poly.v.back().smooth = same_tangent(t_in, ts);
    else t_first = ts;
    poly.v.back().out = has_in && as_one(t_in, ts) ? t_in : ts;
    t_in = n > 2 ? end_tangent(cp, n) : ts;
    if constexpr (kWide) {
      WideFlattener::curve(cp, n, r, 0.5 * double(tolerance), s.at, s.samples, poly);
      has_in = true;
      cur = cp[n - 1], r_cur = r[n - 1];
      return;
    } else {
    // The points of a curve before its end.
    const auto lines = [&](const Point* cp, int n) {
      V2 on[4], along;
      s.at.clear();
      if (flattener.parameters(cp, n, on, s.at)) {
        const bool line = CurveFlattener::straight(cp, n, along);
        for (double t : s.at) {
          Sample a = CurveFlattener::sample(on, n, t);
          if (line) CurveFlattener::snap(a, along);
          if (a.tangent) poly.push(a.p, true, a.t_in, a.t_out, a.cusp);
        }
      } else {
        s.samples.clear();
        flattener.flatten(cp, n, s.samples);
        for (size_t i = 0; i + 1 < s.samples.size(); ++i)
          if (const Sample& a = s.samples[i]; a.tangent) poly.push(a.p, true, a.t_in, a.t_out, a.cusp);
      }
    };
    bool bent = false;
    if (V2 along; n > 2 && with == With::Sides && !CurveFlattener::stops(cp, n)) {
      if (!CurveFlattener::straight(cp, n, along)) {
        const auto third = [&](int a, int b) { return v2(cp[a]) + (v2(cp[b]) - v2(cp[a])) * (2. / 3); };
        const V2 cubic[4] = {v2(cp[0]), n == 3 ? third(0, 1) : v2(cp[1]), n == 3 ? third(2, 1) : v2(cp[2]), v2(cp[n - 1])};
        const auto point = [](V2 p) { return Point{float(p.x), float(p.y)}; };
        s.pieces.clear();
        sides.cut(cubic, s.pieces);
        s.at.clear();
        bent = std::ranges::all_of(s.pieces, [&](const Sides::Piece& p) { return p.chords || flattener.parameters(p.p, p.t0, p.t1, s.at); });
        auto at = s.at.begin();
        const auto sampled = [&](double t) {
          if (const Sample a = CurveFlattener::sample(cubic, 4, t); a.tangent) poly.push(a.p, true, a.t_in, a.t_out, a.cusp);
        };
        if (bent) for (const Sides::Piece& p : s.pieces) {
          for (; !p.chords && at != s.at.end() && *at < p.t1; ++at) sampled(*at);
          const bool last = &p == &s.pieces.back();
          if (p.chords < 2) {
            if (last) poly.push(v2(cp[n - 1]), true, t_in, t_in);
            else sampled(p.t1);
            continue;
          }
          const V2 t = last ? t_in : CurveFlattener::sample(cubic, 4, p.t1).t_in;
          poly.v.push_back(Vertex{p.p[3], t, t, true, false, false, {}, uint32_t(out.curves.size() + 1)});
          auto& made = out.curves.emplace_back(Contours::Curve{{point(p.p[0]), point(p.p[1]), point(p.p[2]), point(p.p[3])}, p.chords});
          double far = 0;
          for (const V2 q : p.p) far = std::max({far, std::fabs(q.x), std::fabs(q.y)});
          if (far > 0x1p16 * double(tolerance))  // nearer, the rounding is less than any eye can tell
            for (size_t k = 0; k < 4; ++k) {
              made.rest[k] = point(p.p[k] - v2(made.p[k]));
              out.rests = out.rests || made.rest[k].x != 0 || made.rest[k].y != 0;
            }
        }
        else lines(cp, n);
      }
    } else if (n > 2) {
      bent = with != With::Lines && fitter.fit(cp, n, ts, t_in, poly);
      if (!bent) lines(cp, n);
    }
    if (bent) poly.v.back().smooth = false;
    else poly.push(v2(cp[n - 1]), false, t_in, {});
    has_in = true;
    cur = cp[n - 1];
    }
  };
  auto close = [&] {
    if (!(cur == start)) {
      const Point cp[2] = {cur, start};
      const double r[2] = {r_cur, r_start};
      piece(cp, 2, r);
    }
    if constexpr (kWide)
      if (std::fabs(r_cur - r_start) > 1e-3 * std::max(r_cur, r_start)) return;  // its width jumps there
    poly.closed = true;
    if (poly.v.size() > 1) {
      double last_slope = 0;
      if constexpr (kWide) last_slope = poly.v.back().k_in;
      poly.v[0].bent = poly.v.back().bent;
      std::ranges::copy(poly.v.back().control, poly.v[0].control);
      poly.v[0].curve = poly.v.back().curve, poly.v[0].run = poly.v.back().run, poly.v[0].first = poly.v.back().first;
      poly.v.pop_back();  // the start again
      poly.v[0].in = as_one(t_in, t_first) ? t_first : t_in;
      if constexpr (kWide) poly.v[0].k_in = last_slope;
      poly.v[0].smooth = has_in && same_tangent(t_in, t_first);
    }
  };
  // The cubics from pts[-1] on that go on from one another without a join, the i-th of those in Scratch::cubics and what
  // follows; how many. A contour's first piece is none, so that a closed one has two vertices.
  const auto run = [&](size_t i, size_t n) -> size_t {
    if (poly.v.size() < 2 || !s.cubics.chords(i)) return 0;
    size_t m = 1;
    while (i + m < n && s.cubics.chords(i + m) && s.cubics.joined(i + m)) ++m;
    if (m < 2) return 0;
    const float r = .5f * style.width;
    const size_t first = s.joints.size(), curves = out.curves.size();
    s.joints.resize(first + m), out.curves.resize(curves + m);
    Joint* j = s.joints.data() + first;
    Contours::Curve* c = out.curves.data() + curves;
    uint32_t made = uint32_t(curves);
    for (size_t k = 0; k < m; ++k) {
      const Point* q = pts - 1 + 3 * k;
      const Point t = s.cubics.end(i + k);
      const uint32_t chords = s.cubics.chords(i + k);
      *c = {{q[0], q[1], q[2], q[3]}, chords};
      c += chords > 1, made += chords > 1;  // of one chord it is a line
      j[k] = {q[3], {-t.y * r, t.x * r}, chords > 1 ? made : 0};
    }
    out.curves.resize(made);
    const V2 ts = start_tangent(pts - 1, 4);
    poly.v.back().smooth = same_tangent(t_in, ts);
    poly.v.back().out = as_one(t_in, ts) ? t_in : ts;
    cur = pts[3 * m - 1];
    t_in = end_tangent(pts + 3 * m - 4, 4);
    Vertex v{v2(cur), t_in, t_in, false, false};
    v.run = uint32_t(m), v.first = uint32_t(first);
    poly.add(v);
    return m;
  };
  bool begun = false, after_close = false;
  auto end = [&] {
    if (begun && poly.drawn) to.subpath(poly);
  };
  size_t known = 0, last = 0;  // the cubics [known, last) of the verbs are in Scratch::cubics
  for (size_t i = 0; i < verbs.size(); ++i) {
    const V v = verbs[i];
    if (Verb(v) == Verb::Move) {
      end();
      if constexpr (kWide) r_start = r_cur = half(*widths++);
      begin(*pts++);
      begun = true;
      after_close = false;
      continue;
    }
    if (after_close) {  // SVG: drawing after a close starts a new subpath at the start point
      end();
      r_cur = r_start;
      begin(start);
      after_close = false;
    }
    poly.drawn = true;
    if (Verb(v) == Verb::Close) {
      close();
      after_close = true;
      continue;
    }
    if constexpr (!kWide)
      if (with == With::Sides && Verb(v) == Verb::Cubic) {
        if (i >= last) {
          for (known = last = i; last < verbs.size() && Verb(verbs[last]) == Verb::Cubic; ++last) {}
          if (last - known > 4) s.cubics.take(pts - 1, last - known, .5f * style.width, tolerance);
        }
        if (last - known > 4)
          if (const size_t m = run(i - known, last - known)) {
            i += m - 1, pts += 3 * m;
            continue;
          }
      }
    const int n = int(Verb(v)) + 1;
    Point cp[4] = {cur};
    double r[4] = {r_cur};
    for (int k = 1; k < n; ++k) cp[k] = *pts++;
    if constexpr (kWide)
      for (int k = 1; k < n; ++k) r[k] = half(*widths++);
    piece(cp, n, r);
  }
  end();
}
template <class V>
void outline(std::span<const V> verbs, size_t points, const Point* pts, const StrokeStyle& style, float tolerance, With with,
             Scratch& s, Contours& out) {
  if (style.widths.empty()) return outline_as<V, Vertex>(verbs, pts, style, tolerance, with, s.poly, s, out);
  if (style.widths.size() != points) throw std::invalid_argument("stroke: a width for each of the path's points, or none");
  for (float w : style.widths)
    if (!std::isfinite(w) || w < 0) throw std::invalid_argument("stroke: a width at a point must be finite and >= 0");
  outline_as<V, WideVertex>(verbs, pts, style, tolerance, With::Lines, s.wide, s, out);
}
static_assert(int(Verb::Line) == 1 && int(Verb::Quad) == 2 && int(Verb::Cubic) == 3);  // points of each

Path path_of(const Contours& c) {
  Path out;
  size_t i = 0;
  for (uint32_t end : c.ends) {
    out.move_to(c.points[i++]);
    for (; i < end; ++i) {
      if (!c.controls[i]) out.line_to(c.points[i]);
      else out.quad_to(c.points[i], c.points[i + 1]), ++i;
    }
    out.close();
  }
  return out;
}

}  // namespace

bool manim_points_equal_2d(double x0, double y0, double x1, double y1) {
  // Manim: `if abs(p0[0] - p1[0]) > atol + rtol * abs(p1[0]): return False`, then the same for y
  // with <=. Kept as written, so a NaN in x passes x's test exactly as it does in Manim.
  const double rtol = 1.0e-5, atol = 1e-6;
  if (std::fabs(x0 - x1) > atol + rtol * std::fabs(x1)) return false;
  return std::fabs(y0 - y1) <= atol + rtol * std::fabs(y1);
}

namespace {

// Every subpath that draws something, in order, to `found` as SubpathClosure without `closes`.
template <class V, class Found>
void drawn_subpaths(std::span<const V> verbs, Found&& found) {
  static constexpr size_t kPoints[] = {1, 1, 2, 3, 0};  // verb_points, inline
  size_t first = 0, last = 0, controls = 0, pt = 0;
  bool drawn = false;
  auto end_subpath = [&](size_t verb_index, bool has_close) {
    if (drawn) found(SubpathClosure{first, last, controls, verb_index, has_close, false});
    drawn = false;
  };
  for (size_t i = 0; i < verbs.size(); ++i) {
    switch (Verb(verbs[i])) {
      case Verb::Move:
        if (i) end_subpath(i - 1, false);
        first = pt++;
        break;
      case Verb::Close:
        end_subpath(i, true);  // a drawing verb after it starts a new subpath at `first`
        break;
      default:
        pt += kPoints[size_t(verbs[i])];
        last = pt - 1;
        controls = kPoints[size_t(verbs[i])] - 1;
        drawn = true;
        break;
    }
  }
  if (!verbs.empty()) end_subpath(verbs.size() - 1, false);
}

bool is_path(std::span<const uint8_t> verbs, size_t points) {
  static constexpr size_t kPoints[] = {1, 1, 2, 3, 0};
  size_t need = 0;
  bool known = verbs.empty() || verbs.front() == uint8_t(Verb::Move);
  for (uint8_t v : verbs) {
    known &= v <= uint8_t(Verb::Close);
    need += kPoints[v & 3] * (v < 4);
  }
  return known && need == points;
}

// The closure test, in double, so it sees the float32 points exactly.
bool closes(double fx, double fy, double lx, double ly, const Affine& m) {
  const double a = m.a, b = m.b, c = m.c, d = m.d, e = m.e, f = m.f;
  return manim_points_equal_2d(a * fx + c * fy + e, b * fx + d * fy + f, a * lx + c * ly + e, b * lx + d * ly + f);
}

}  // namespace

std::vector<SubpathClosure> stroker_closures(const Path& local, const Affine& to_scene) {
  const std::vector<Point>& lp = local.points();
  std::vector<SubpathClosure> out;
  drawn_subpaths(std::span(local.verbs()), [&](SubpathClosure s) {
    s.closes = closes(lp[s.first].x, lp[s.first].y, lp[s.last].x, lp[s.last].y, to_scene);
    out.push_back(s);
  });
  return out;
}

void closed_subpaths(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                     const Affine& to_scene, std::vector<uint32_t>& closed) {
  if (!is_path(verbs, points.size())) throw std::invalid_argument("closed_subpaths: invalid path");
  closed.clear();
  size_t n = 0;
  drawn_subpaths(verbs, [&](const SubpathClosure& s) {
    if (n % 32 == 0) closed.push_back(0);
    const auto &f = points[s.first], &l = points[s.last];
    closed.back() |= uint32_t(closes(f[0], f[1], l[0], l[1], to_scene)) << (n % 32);
    ++n;
  });
}

namespace {

// The stroke of a path with every subpath that `closes` joined: a Close is added where it has none,
// and a last point that is `near` its first becomes it exactly, with the last curve's control points
// as near. `apart_only`: a last point already on its first leaves those control points alone.
// `closes(n)`: of the n-th subpath that draws something. Appends to `out`.
template <class V, class Closes, class Near>
void stroke_closing(std::span<const V> verbs, std::span<const Point> from, Closes&& closes, Near&& near, bool apart_only,
                    const StrokeStyle& style, float tolerance, With with, Scratch& s, Contours& out) {
  size_t n = 0, copied = 0;  // verbs of the path as it is stroked, once it differs
  bool same = true;
  drawn_subpaths(verbs, [&](const SubpathClosure& c) {
    if (!closes(n++, c)) return;
    const bool met = from[c.last] == from[c.first];
    // One whose points are all that near its first has no length: a dot or nothing (C9's page), not the miters of a
    // figure too small to see.
    bool whole = true, moved = false;
    for (size_t k = c.first + 1; whole && k <= c.last; ++k) {
      whole = near(from[k], from[c.first]);
      moved |= !(from[k] == from[c.first]);
    }
    whole &= moved;
    const bool snap = whole || (!(met && (apart_only || c.controls == 0)) && near(from[c.last], from[c.first]));
    if (c.has_close && !snap) return;  // already as it would be made
    if (same) {
      s.verbs.clear();
      s.points.assign(from.begin(), from.end());
      same = false;
    }
    for (; copied <= c.after_verb; ++copied) s.verbs.push_back(uint8_t(verbs[copied]));
    if (snap) {
      // The last point onto the first, and with it each control point of the last curve that is
      // as near, so the curve arrives along the tangent Cairo sees and not along one from a
      // handle the move left behind.
      s.points[c.last] = from[c.first];
      for (size_t k = whole ? c.first + 1 : c.last - c.controls; k < c.last; ++k)
        if (near(from[k], from[c.first])) s.points[k] = from[c.first];
    }
    if (!c.has_close) s.verbs.push_back(uint8_t(Verb::Close));
  });
  if (same) return outline(verbs, from.size(), from.data(), style, tolerance, with, s, out);
  for (; copied < verbs.size(); ++copied) s.verbs.push_back(uint8_t(verbs[copied]));
  outline(std::span<const uint8_t>(s.verbs), s.points.size(), s.points.data(), style, tolerance, with, s, out);
}

template <class V>
void stroke_marked(std::span<const V> verbs, std::span<const Point> points, std::span<const uint32_t> closed, float closing,
                   const StrokeStyle& style, float tolerance, With with, Scratch& s, Contours& out) {
  if (!(closing >= 0)) throw std::invalid_argument("stroke_outline: negative closing distance");
  const auto closes = [&](size_t n, const SubpathClosure&) {
    if (n / 32 >= closed.size()) throw std::invalid_argument("stroke_outline: a subpath has no closed bit");
    return bool(closed[n / 32] >> (n % 32) & 1);
  };
  const auto near = [&](Point a, Point b) {
    return std::fabs(double(a.x) - double(b.x)) <= closing && std::fabs(double(a.y) - double(b.y)) <= closing;
  };
  stroke_closing(verbs, points, closes, near, false, style, tolerance, with, s, out);
}

}  // namespace

Path stroke_draw(const Path& local, const Affine& to_scene, const Path& device, const StrokeStyle& style,
                 float tolerance) {
  const std::vector<Verb>& verbs = local.verbs();
  if (device.verbs() != verbs || device.points().size() != local.points().size())
    throw std::invalid_argument("stroke_draw: the device path's verbs or points differ from the local path's");
  // Whether a seam is joined is decided in scene units (stroker_closures) and never depends on the output
  // size. How a joined seam closes does, here and only here, as Manim rendered at the same size:
  // Cairo stores device points in 24.8 fixed point, so two ends on one 1/256-pixel step are one
  // point to it and its close draws no segment, and here the last point becomes the first; ends
  // farther apart keep their places and the close draws the line between them, as Cairo's does.
  // Not a nicety: a closing line a hundredth of a pixel long, in a direction rounding chose, can
  // bevel a mitred corner visibly. Ends that pass the test within the frame are at most about
  // 0.01 px apart at 1080p and 0.02 px at 4K (1e-6 + 1e-5 * 7.1 units), a few steps; Manim's own
  // near-misses (about 1e-15 units) straddle a step boundary almost never.
  // Rounded to nearest, ties to even, as Cairo's _cairo_fixed_from_double rounds (the default
  // rounding mode, which nothing in the engine changes).
  auto one_step = [](Point a, Point b) {
    return std::nearbyint(double(a.x) * 256) == std::nearbyint(double(b.x) * 256) &&
           std::nearbyint(double(a.y) * 256) == std::nearbyint(double(b.y) * 256);
  };
  Scratch scratch;
  Contours out;
  const std::vector<Point>& lp = local.points();
  const auto joined = [&](size_t, const SubpathClosure& s) {
    return closes(lp[s.first].x, lp[s.first].y, lp[s.last].x, lp[s.last].y, to_scene);
  };
  stroke_closing(std::span(verbs), std::span(device.points()), joined, one_step, true, style, tolerance, With::Lines, scratch, out);
  return path_of(out);
}

Path stroke_outline(const Path& path, std::span<const uint32_t> closed, float closing, const StrokeStyle& style,
                    float tolerance, bool curves) {
  Scratch scratch;
  Contours out;
  stroke_marked(std::span(path.verbs()), std::span(path.points()), closed, closing, style, tolerance, curves ? With::Quads : With::Lines, scratch, out);
  return path_of(out);
}

struct Stroker::Impl {
  Scratch scratch;
  std::vector<Point> points;
  Contours out;
  const Contours& make(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points, const std::array<float, 4>& linear,
                       std::span<const uint32_t> closed, float closing, const StrokeStyle&, float tolerance, With);
};
Stroker::Stroker() : impl_(std::make_unique<Impl>()) {}
Stroker::~Stroker() = default;

const Contours& Stroker::Impl::make(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> from,
                                    const std::array<float, 4>& linear, std::span<const uint32_t> closed, float closing,
                                    const StrokeStyle& style, float tolerance, With with) {
  if (!is_path(verbs, from.size())) throw std::invalid_argument("stroke_outline: invalid path");
  points.resize(from.size());
  bool finite = true;
  for (size_t i = 0; i < from.size(); ++i) {
    const auto [x, y] = from[i];
    const Point p{linear[0] * x + linear[2] * y, linear[1] * x + linear[3] * y};
    finite = finite && std::isfinite(x) && std::isfinite(y) && std::isfinite(p.x) && std::isfinite(p.y);
    points[i] = p;
  }
  if (!finite) throw std::invalid_argument("stroke_outline: invalid point");
  out.points.clear(), out.controls.clear(), out.ends.clear(), out.sides.clear(), out.curves.clear(), out.rests = false;
  out.half = 0;
  stroke_marked(verbs, std::span<const Point>(points), closed, closing, style, tolerance, with, scratch, out);
  return out;
}
const Contours& Stroker::outline(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                                 const std::array<float, 4>& linear, std::span<const uint32_t> closed, float closing,
                                 const StrokeStyle& style, float tolerance) {
  return impl_->make(verbs, points, linear, closed, closing, style, tolerance, With::Quads);
}
const Contours& Stroker::sides(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                               const std::array<float, 4>& linear, std::span<const uint32_t> closed, float closing,
                               const StrokeStyle& style, float tolerance) {
  return impl_->make(verbs, points, linear, closed, closing, style, tolerance, With::Sides);
}

Path stroke(const Path& path, const StrokeStyle& style, float tolerance) {
  Scratch scratch;
  Contours out;
  outline(std::span(path.verbs()), path.points().size(), path.points().data(), style, tolerance, With::Lines, scratch, out);
  return path_of(out);
}

}  // namespace palladion::curve
