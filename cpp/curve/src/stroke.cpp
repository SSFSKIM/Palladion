#include "palladion/curve/stroke.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <stdexcept>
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
// stops and turns back here (its tangents are opposite); the normals on either side lie on one
// line, so the outline crosses straight through the vertex.
struct Vertex {
  V2 p, in, out;
  bool smooth, cusp;
};
struct Poly {
  std::vector<Vertex> v;
  bool closed = false;
  bool drawn = false;  // a verb other than a move occurred (a lone move draws nothing)
  void begin(V2 at) {
    v.clear();
    closed = drawn = false;
    v.push_back({at, {}, {}, false, false});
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
    v.push_back({q, tin, tout, s, c});
  }
};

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
    size_t first = out.size();
    double at[3];
    int nc = cusps(q, n, at);
    V2 sub[3][4];
    for (int i = 0; i <= nc; ++i) {
      subcurve(q, n, i ? at[i - 1] : 0.0, i < nc ? at[i] : 1.0, sub[i]);
      if (i > 0) sub[i][1] = sub[i][0];
      if (i < nc) sub[i][n - 2] = sub[i][n - 1];
    }
    for (int i = 0; i <= nc; ++i) {
      piece(sub[i], sub[i], n, 0, 1, 0, out);
      out.back().p = sub[i][n - 1];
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
    if (at.size() + size_t(m) > (size_t(1) << 20)) return false;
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
      if (out.size() >= (size_t(1) << 22)) throw std::length_error("stroke: a curve needs more than 2^22 segments");
      out.push_back(b);
      return;
    }
    int m = k >= 1 && k <= kMaxCurveSteps ? int(k) : 1;
    if (out.size() + size_t(m) > (size_t(1) << 22)) throw std::length_error("stroke: a curve needs more than 2^22 segments");
    for (int i = 1; i <= m; ++i) out.push_back(sample(w, n, i == m ? t1 : t0 + (t1 - t0) * (double(i) / m)));
  }

  double tol_, cos_half_, cos_full_;
};

// A closed or open subpath's outline from its centre line. Every contour winds one way: the left
// offset forward, then back along the right one, which is the left offset of the line reversed.
class Outline {
 public:
  Outline(const StrokeStyle& s, double tolerance, Contours& out)
      : r_(s.width * 0.5), tol_(tolerance), join_(s.join), cap_(s.cap),
        limit2_(s.miter_limit < 1 ? 1.0 : double(s.miter_limit) * double(s.miter_limit)), out_(out) {}

  void subpath(Poly& poly) {
    std::vector<Vertex>& v = poly.v;
    first_ = out_.points.size();
    if (v.size() == 1) {
      if (poly.closed && cap_ != Cap::Round) return;  // Cairo: a closed point is a dot or nothing
      return dot_(v[0].p);
    }
    if (poly.closed && v.size() == 2 && turns_back(v[0].in, v[0].out) && turns_back(v[1].in, v[1].out))
      return there_and_back(poly);
    side(Walk<false>(poly));
    if (poly.closed) flush();
    side(Walk<true>(poly));
    flush();
  }

 private:
  // The vertices of a line in order, or in reverse: an open line's from its last to its first, a
  // closed one's with vertex 0 first still.
  template <bool Back>
  struct Walk {
    explicit Walk(const Poly& p) : v(p.v.data()), n(p.v.size()), closed(p.closed) {}
    Vertex operator[](size_t i) const {
      if (!Back) return v[i];
      const Vertex& a = v[closed ? (i ? n - i : 0) : n - 1 - i];
      return {a.p, a.out * -1.0, a.in * -1.0, a.smooth, a.cusp};
    }
    const Vertex* v;
    size_t n;
    bool closed;
  };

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
  void there_and_back(Poly& line) {
    line.closed = false;
    line.v[0].in = {};
    line.v[1].out = {};
    const Cap cap = cap_;
    cap_ = join_ == Join::Round ? Cap::Round : Cap::Butt;
    side(Walk<false>(line));
    side(Walk<true>(line));
    flush();
    cap_ = cap;
  }

  void emit(V2 q) { out_.points.push_back({float(q.x), float(q.y)}); }
  // Ends the contour. A vertex that is not finite in float (the outline of a path near float's
  // range) is refused, never written.
  void flush() {
    std::vector<Point>& points = out_.points;
    if (points.size() - first_ < 3) {
      points.resize(first_);
      return;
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
  static bool same_dir(V2 a, V2 b) { return a.x == b.x && a.y == b.y; }

  // The left offset of a line with its joins, every point at a true normal; an open one
  // starts at its start's normal and ends with the cap on its end tangent.
  template <bool Back>
  void side(const Walk<Back> walk) {
    const size_t n = walk.n;
    Vertex a = walk[0];
    if (walk.closed) {
      emit(offset(a.p, a.in));
      vertex(walk[n - 1], a, walk[1]);
      const Vertex first = a;
      for (size_t k = 1; k < n; ++k) {
        const Vertex b = walk[k];
        step(a, b, true);
        if (!same_dir(b.in, b.out)) vertex(a, b, k + 1 < n ? walk[k + 1] : first);
        a = b;
      }
      step(a, first, false);
    } else {
      emit(offset(a.p, a.out));
      for (size_t k = 1; k < n; ++k) {
        const Vertex b = walk[k];
        step(a, b, true);
        if (k + 1 < n && !same_dir(b.in, b.out)) vertex(a, b, walk[k + 1]);
        a = b;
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
  void step(const Vertex& from, const Vertex& to, bool to_end) {
    const V2 a = offset(from.p, from.out), b = offset(to.p, to.in);
    V2 x;
    if (crossing(from.p, a, to.p, b, x) && cross(a - x, b - x) > 0) {
      emit(x);
      emit(b);
      emit(a);
      emit(x);
    }
    if (to_end) emit(b);  // a closed side's last step ends where the side began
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
  void vertex(const Vertex& a, const Vertex& b, const Vertex& c) {
    const V2 u = b.in, v = b.out;
    if (same_dir(u, v)) return;
    // A curve's tangent flipping in place (a cusp found as a stationary sample, or two samples
    // of a straight curve that met in one point): the normals on both sides lie on one line.
    const bool flip = b.smooth && (b.cusp || same_dir(u, v * -1.0));
    const auto straight = [](const Vertex& s, const Vertex& e) {
      const V2 d = unit(e.p - s.p);
      return same_dir(s.out, d) && same_dir(e.in, d);
    };
    const auto length = [](V2 d) { return std::sqrt(dot(d, d)); };
    if (!b.smooth && straight(a, b) && straight(b, c))
      join(b.p, u, length(b.p - a.p), v, length(c.p - b.p), join_);
    else
      transition(b.p, u, v, flip ? Join::Bevel : b.smooth ? Join::Round : join_);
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
  void dot_(V2 p) {
    if (cap_ == Cap::Square) {
      for (V2 q : {V2{-1, -1}, V2{-1, 1}, V2{1, 1}, V2{1, -1}}) emit(p + q * r_);
    } else if (cap_ == Cap::Round) {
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
    V2 m = s * (1.0 / len);
    sub_arc(p, a, m, depth + 1);
    emit(p + m * r_);
    sub_arc(p, m, b, depth + 1);
  }

  double r_, tol_;
  Join join_;
  Cap cap_;
  double limit2_;
  Contours& out_;
  size_t first_ = 0;  // point of the contour being made
};

// What a stroke needs besides its result, kept from one to the next.
struct Scratch {
  Poly poly;
  std::vector<Sample> samples;
  std::vector<double> at;
  std::vector<uint8_t> verbs;
  std::vector<Point> points;
};

// Each subpath that draws, flattened and then outlined.
template <class V>
void outline(std::span<const V> verbs, const Point* pts, const StrokeStyle& style, float tolerance, Scratch& s,
             Contours& out) {
  if (!std::isfinite(style.width) || style.width < 0) throw std::invalid_argument("stroke width must be finite and >= 0");
  if (!(tolerance > 0) || !std::isfinite(tolerance)) throw std::invalid_argument("stroke tolerance must be positive");
  if (style.width == 0) return;
  const CurveFlattener flattener(0.5 * double(style.width), 0.5 * double(tolerance));
  Outline to(style, 0.5 * double(tolerance), out);
  Poly& poly = s.poly;
  Point start{}, cur{};
  V2 t_in{}, t_first{};  // tangent arriving at the last vertex; leaving the first one
  bool has_in = false;
  auto begin = [&](Point p) {
    poly.begin(v2(p));
    start = cur = p;
    has_in = false;
  };
  auto piece = [&](const Point* cp, int n) {  // cp[0] == cur
    const V2 ts = start_tangent(cp, n);
    if (ts.x == 0 && ts.y == 0) return;  // every point coincides: draws nothing
    if (has_in) poly.v.back().smooth = same_tangent(t_in, ts);
    else t_first = ts;
    poly.v.back().out = ts;
    t_in = n > 2 ? end_tangent(cp, n) : ts;
    if (n > 2) {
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
    }
    poly.push(v2(cp[n - 1]), false, t_in, {});
    has_in = true;
    cur = cp[n - 1];
  };
  auto close = [&] {
    if (!(cur == start)) {
      const Point cp[2] = {cur, start};
      piece(cp, 2);
    }
    poly.closed = true;
    if (poly.v.size() > 1) {
      poly.v.pop_back();  // the start again
      poly.v[0].in = t_in;
      poly.v[0].smooth = has_in && same_tangent(t_in, t_first);
    }
  };
  bool begun = false, after_close = false;
  auto end = [&] {
    if (begun && poly.drawn) to.subpath(poly);
  };
  for (V v : verbs) {
    if (Verb(v) == Verb::Move) {
      end();
      begin(*pts++);
      begun = true;
      after_close = false;
      continue;
    }
    if (after_close) {  // SVG: drawing after a close starts a new subpath at the start point
      end();
      begin(start);
      after_close = false;
    }
    poly.drawn = true;
    if (Verb(v) == Verb::Close) {
      close();
      after_close = true;
      continue;
    }
    const int n = int(Verb(v)) + 1;
    Point cp[4] = {cur};
    for (int k = 1; k < n; ++k) cp[k] = *pts++;
    piece(cp, n);
  }
  end();
}
static_assert(int(Verb::Line) == 1 && int(Verb::Quad) == 2 && int(Verb::Cubic) == 3);  // points of each

Path lines(const Contours& c) {
  Path out;
  size_t i = 0;
  for (uint32_t end : c.ends) {
    out.move_to(c.points[i++]);
    while (i < end) out.line_to(c.points[i++]);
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
                    const StrokeStyle& style, float tolerance, Scratch& s, Contours& out) {
  size_t n = 0, copied = 0;  // verbs of the path as it is stroked, once it differs
  bool same = true;
  drawn_subpaths(verbs, [&](const SubpathClosure& c) {
    if (!closes(n++, c)) return;
    const bool met = from[c.last] == from[c.first];
    const bool snap = !(met && (apart_only || c.controls == 0)) && near(from[c.last], from[c.first]);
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
      for (size_t k = c.last - c.controls; k < c.last; ++k)
        if (near(from[k], from[c.first])) s.points[k] = from[c.first];
    }
    if (!c.has_close) s.verbs.push_back(uint8_t(Verb::Close));
  });
  if (same) return outline(verbs, from.data(), style, tolerance, s, out);
  for (; copied < verbs.size(); ++copied) s.verbs.push_back(uint8_t(verbs[copied]));
  outline(std::span<const uint8_t>(s.verbs), s.points.data(), style, tolerance, s, out);
}

template <class V>
void stroke_marked(std::span<const V> verbs, std::span<const Point> points, std::span<const uint32_t> closed, float closing,
                   const StrokeStyle& style, float tolerance, Scratch& s, Contours& out) {
  if (!(closing >= 0)) throw std::invalid_argument("stroke_outline: negative closing distance");
  const auto closes = [&](size_t n, const SubpathClosure&) {
    if (n / 32 >= closed.size()) throw std::invalid_argument("stroke_outline: a subpath has no closed bit");
    return bool(closed[n / 32] >> (n % 32) & 1);
  };
  const auto near = [&](Point a, Point b) {
    return std::fabs(double(a.x) - double(b.x)) <= closing && std::fabs(double(a.y) - double(b.y)) <= closing;
  };
  stroke_closing(verbs, points, closes, near, false, style, tolerance, s, out);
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
  stroke_closing(std::span(verbs), std::span(device.points()), joined, one_step, true, style, tolerance, scratch, out);
  return lines(out);
}

Path stroke_outline(const Path& path, std::span<const uint32_t> closed, float closing, const StrokeStyle& style,
                    float tolerance) {
  Scratch scratch;
  Contours out;
  stroke_marked(std::span(path.verbs()), std::span(path.points()), closed, closing, style, tolerance, scratch, out);
  return lines(out);
}

struct Stroker::Impl {
  Scratch scratch;
  std::vector<Point> points;
  Contours out;
};
Stroker::Stroker() : impl_(std::make_unique<Impl>()) {}
Stroker::~Stroker() = default;

const Contours& Stroker::outline(std::span<const uint8_t> verbs, std::span<const std::array<float, 2>> points,
                                 const std::array<float, 4>& linear, std::span<const uint32_t> closed, float closing,
                                 const StrokeStyle& style, float tolerance) {
  if (!is_path(verbs, points.size())) throw std::invalid_argument("stroke_outline: invalid path");
  auto& s = *impl_;
  s.points.resize(points.size());
  bool finite = true;
  for (size_t i = 0; i < points.size(); ++i) {
    const auto [x, y] = points[i];
    const Point p{linear[0] * x + linear[2] * y, linear[1] * x + linear[3] * y};
    finite = finite && std::isfinite(x) && std::isfinite(y) && std::isfinite(p.x) && std::isfinite(p.y);
    s.points[i] = p;
  }
  if (!finite) throw std::invalid_argument("stroke_outline: invalid point");
  s.out.points.clear();
  s.out.ends.clear();
  stroke_marked(verbs, std::span<const Point>(s.points), closed, closing, style, tolerance, s.scratch, s.out);
  return s.out;
}

Path stroke(const Path& path, const StrokeStyle& style, float tolerance) {
  Scratch scratch;
  Contours out;
  outline(std::span(path.verbs()), path.points().data(), style, tolerance, scratch, out);
  return lines(out);
}

}  // namespace palladion::curve
