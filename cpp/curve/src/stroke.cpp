#include "palladion/curve/stroke.h"

#include <algorithm>
#include <array>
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

// A subpath flattened in its own units. t_in[i], t_out[i]: the true unit tangents of the path
// arriving at and leaving vertex i (equal inside a curve but at a cusp; a line's direction
// along it); offsets, caps and joins are built on them, never on chords. smooth[i]: the join at
// vertex i is round whatever the style (inside a curve, or where two pieces meet with one
// tangent). cusp[i]: the curve stops and turns back at vertex i (its tangents are opposite); the
// normals on either side lie on one line, so the outline crosses straight through the vertex.
struct Poly {
  std::vector<V2> p, t_in, t_out;
  std::vector<uint8_t> smooth, cusp;
  bool closed = false;
  bool drawn = false;  // a verb other than a move occurred (a lone move draws nothing)
  // A repeated point merges into the previous vertex: it keeps that vertex's arriving tangent
  // and takes the new one's leaving tangent.
  void push(V2 q, bool s, V2 tin, V2 tout, bool c = false) {
    if (!p.empty() && p.back().x == q.x && p.back().y == q.y) {
      smooth.back() = smooth.back() && s;
      cusp.back() = cusp.back() || c;
      t_out.back() = tout;
      return;
    }
    p.push_back(q);
    smooth.push_back(s);
    cusp.push_back(c);
    t_in.push_back(tin);
    t_out.push_back(tout);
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
    // Control points on one line (exactly: differences and products of float coordinates are
    // exact in double): the curve runs along that line and its tangent only flips, at a
    // stationary point, without turning through the directions between. Its tangents are
    // snapped to the line, so a flip is exactly opposite and the outline crosses there
    // straight; a turn through other directions is swept round (Outline::vertex).
    V2 l{};
    for (int k = 1; k < n && l.x == 0 && l.y == 0; ++k) l = q[k] - q[0];
    bool line = true;
    for (int k = 1; k < n; ++k) line = line && cross(l, q[k] - q[0]) == 0;
    if (line) {
      V2 u = unit(l), v = u * -1.0;
      for (size_t i = first; i < out.size(); ++i) {
        Sample& a = out[i];
        a.t_in = dot(a.t_in, u) >= 0 ? u : v;
        a.t_out = dot(a.t_out, u) >= 0 ? u : v;
      }
    }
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
    for (int k = 0; k + 1 < m; ++k)
      if (dot(v[k], v[k + 1]) < c * std::sqrt(dot(v[k], v[k])) * std::sqrt(dot(v[k + 1], v[k + 1]))) return true;
    return false;
  }
  double steps(const V2* q, int n) const {  // as curve_steps
    V2 a = q[0] - q[1] * 2.0 + q[2];
    if (n == 3) return std::ceil(std::sqrt(std::sqrt(dot(a, a)) * 0.25 / tol_));
    V2 b = q[1] - q[2] * 2.0 + q[3];
    return std::ceil(std::sqrt(std::sqrt(std::max(dot(a, a), dot(b, b))) * 0.75 / tol_));
  }
  // The tangents at parameter t: the derivative's direction. Where it vanishes, the one-sided
  // limits: B'(t + h) ~ B'' h, so the curve arrives along -B'' and leaves along +B'' (a cusp);
  // if B'' vanishes too (a cubic only), B'(t + h) ~ B''' h^2 / 2 and both are +B'''. A curve
  // with none of them is a point and has no tangent; nothing is normalised at zero length.
  static Sample sample(const V2* q, int n, double t) {
    double u = 1 - t;
    Sample s;
    V2 d, dd;
    if (n == 3) {
      s.p = q[0] * (u * u) + q[1] * (2 * u * t) + q[2] * (t * t);
      d = (q[1] - q[0]) * u + (q[2] - q[1]) * t;
      dd = q[0] - q[1] * 2.0 + q[2];
    } else {
      s.p = q[0] * (u * u * u) + q[1] * (3 * u * u * t) + q[2] * (3 * u * t * t) + q[3] * (t * t * t);
      d = (q[1] - q[0]) * (u * u) + (q[2] - q[1]) * (2 * u * t) + (q[3] - q[2]) * (t * t);
      dd = (q[0] - q[1] * 2.0 + q[2]) * u + (q[1] - q[2] * 2.0 + q[3]) * t;
    }
    V2 ddd = n == 4 ? q[3] - q[2] * 3.0 + q[1] * 3.0 - q[0] : V2{};
    if (dot(d, d) > 0) {
      s.t_in = s.t_out = unit(d);
    } else if (dot(dd, dd) > 0) {
      s.t_out = unit(dd);
      s.t_in = s.t_out * -1.0;
      s.cusp = true;
    } else if (dot(ddd, ddd) > 0) {
      s.t_in = s.t_out = unit(ddd);
    } else {
      s.tangent = false;
    }
    return s;
  }
  // q: the piece's control points, over [t0, t1] of the whole curve w.
  void piece(const V2* w, const V2* q, int n, double t0, double t1, int depth, std::vector<Sample>& out) const {
    double k = steps(q, n);
    bool turning = turns_too_far(q, n);
    if (depth < 40 && (turning || !(k <= kMaxCurveSteps))) {
      V2 a[4], b[4];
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

std::vector<Poly> polylines(const Path& path, const CurveFlattener& flattener) {
  std::vector<Poly> out;
  const Point* pts = path.points().data();
  Point start{}, cur{};
  V2 t_in{}, t_first{};  // tangent arriving at the last vertex; leaving the first one
  bool has_in = false;
  std::vector<Sample> buf;
  Poly* poly = nullptr;
  auto begin = [&](Point p) {
    out.emplace_back();
    poly = &out.back();
    poly->push(v2(p), false, {}, {});
    start = cur = p;
    has_in = false;
  };
  auto piece = [&](const Point* cp, int n) {  // cp[0] == cur
    V2 ts = start_tangent(cp, n);
    if (ts.x == 0 && ts.y == 0) return;  // every point coincides: draws nothing
    if (has_in) poly->smooth.back() = same_tangent(t_in, ts);
    else t_first = ts;
    poly->t_out.back() = ts;
    t_in = end_tangent(cp, n);
    if (n > 2) {
      buf.clear();
      flattener.flatten(cp, n, buf);
      for (size_t i = 0; i + 1 < buf.size(); ++i)
        if (buf[i].tangent) poly->push(buf[i].p, true, buf[i].t_in, buf[i].t_out, buf[i].cusp);
    }
    poly->push(v2(cp[n - 1]), false, t_in, {});
    has_in = true;
    cur = cp[n - 1];
  };
  auto close = [&] {
    if (!(cur == start)) {
      Point cp[2] = {cur, start};
      piece(cp, 2);
    }
    poly->closed = true;
    if (poly->p.size() > 1) {
      poly->p.pop_back();  // the start again
      poly->smooth.pop_back();
      poly->cusp.pop_back();
      poly->t_out.pop_back();
      poly->t_in.pop_back();
      poly->t_in[0] = t_in;
      poly->smooth[0] = has_in && same_tangent(t_in, t_first);
    }
  };
  bool after_close = false;
  for (Verb v : path.verbs()) {
    if (v == Verb::Move) {
      begin(*pts++);
      after_close = false;
      continue;
    }
    if (after_close) {  // SVG: drawing after a close starts a new subpath at the start point
      begin(start);
      after_close = false;
    }
    poly->drawn = true;
    switch (v) {
      case Verb::Line:
      case Verb::Quad:
      case Verb::Cubic: {
        int n = verb_points(v) + 1;
        Point cp[4] = {cur};
        for (int k = 1; k < n; ++k) cp[k] = *pts++;
        piece(cp, n);
        break;
      }
      case Verb::Close:
        close();
        after_close = true;
        break;
      case Verb::Move: break;
    }
  }
  return out;
}

class Outline {
 public:
  Outline(const StrokeStyle& s, double tolerance)
      : r_(s.width * 0.5), tol_(tolerance), join_(s.join), cap_(s.cap),
        limit2_(s.miter_limit < 1 ? 1.0 : double(s.miter_limit) * double(s.miter_limit)) {}

  // Every contour winds one way: the left offset forward, then back along the right one, which is
  // the left offset of the reversed polyline.
  void subpath(const Poly& poly, Path& out) {
    if (poly.p.size() == 1) {
      if (poly.closed && cap_ != Cap::Round) return;  // Cairo: a closed point is a dot or nothing
      return dot_(poly.p[0], out);
    }
    if (poly.closed && poly.p.size() == 2 && turns_back(poly.t_in[0], poly.t_out[0]) &&
        turns_back(poly.t_in[1], poly.t_out[1]))
      return there_and_back(poly, out);
    Poly rev = reversed(poly);
    side(poly);
    if (poly.closed) flush(out);
    side(rev);
    flush(out);
  }

 private:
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
  void there_and_back(const Poly& poly, Path& out) {
    Poly line = poly;
    line.closed = false;
    line.t_in[0] = {};
    line.t_out[1] = {};
    const Cap cap = cap_;
    cap_ = join_ == Join::Round ? Cap::Round : Cap::Butt;
    Poly rev = reversed(line);
    side(line);
    side(rev);
    flush(out);
    cap_ = cap;
  }

  static Poly reversed(const Poly& a) {
    Poly b;
    b.closed = a.closed;
    size_t n = a.p.size();
    for (size_t i = 0; i < n; ++i) {
      // Reversing an open line reverses its vertices; a closed loop keeps vertex 0 first.
      size_t k = a.closed ? (n - i) % n : n - 1 - i;
      b.p.push_back(a.p[k]);
      b.smooth.push_back(a.smooth[k]);
      b.cusp.push_back(a.cusp[k]);
      b.t_in.push_back(a.t_out[k] * -1.0);
      b.t_out.push_back(a.t_in[k] * -1.0);
    }
    return b;
  }
  static V2 direction(const Poly& poly, size_t i) {  // unit direction of segment i
    size_t n = poly.p.size();
    return unit(poly.p[(i + 1) % n] - poly.p[i]);
  }
  static double length(const Poly& poly, size_t i) {
    V2 d = poly.p[(i + 1) % poly.p.size()] - poly.p[i];
    return std::sqrt(dot(d, d));
  }

  void emit(V2 q) { pts_.push_back(q); }
  // Ends the contour. A vertex that is not finite in float (the outline of a path near float's
  // range) is refused, never written.
  void flush(Path& out) {
    if (pts_.size() >= 3) {
      for (V2 q : pts_)
        if (!std::isfinite(float(q.x)) || !std::isfinite(float(q.y)))
          throw std::range_error("stroke: the outline leaves float's range");
      out.move_to({float(pts_[0].x), float(pts_[0].y)});
      for (size_t i = 1; i < pts_.size(); ++i) out.line_to({float(pts_[i].x), float(pts_[i].y)});
      out.close();
    }
    pts_.clear();
  }

  V2 offset(V2 p, V2 t) const { return p + rot_ccw(t) * r_; }
  static bool same_dir(V2 a, V2 b) { return a.x == b.x && a.y == b.y; }
  // Whether step s (vertex s to the next) is straight: its true tangents are its direction.
  static bool straight(const Poly& poly, size_t s) {
    V2 d = direction(poly, s);
    return same_dir(poly.t_out[s], d) && same_dir(poly.t_in[(s + 1) % poly.p.size()], d);
  }

  // The left offset of a polyline with its joins, every point at a true normal; an open one
  // starts at its start's normal and ends with the cap on its end tangent.
  void side(const Poly& poly) {
    size_t n = poly.p.size(), m = poly.closed ? n : n - 1;
    if (poly.closed) {
      emit(offset(poly.p[0], poly.t_in[0]));
      vertex(poly, 0, m);
    } else {
      emit(offset(poly.p[0], poly.t_out[0]));
    }
    for (size_t s = 0; s < m; ++s) {
      size_t k = (s + 1) % n;
      step(poly, s, k, !(poly.closed && k == 0));
      if (k != 0 && (poly.closed || k != n - 1)) vertex(poly, k, m);
    }
    if (!poly.closed) cap(poly.p[n - 1], poly.t_in[n - 1]);
  }

  // From the offset at the start of step s (vertex s, already emitted) to that at its end
  // (vertex k). Each step stands for the region its two half normals sweep. Where they cross
  // at X (the inner side, turning tighter than r), that region is two triangles, one at the
  // centre line and one beyond X. A lone a -> b winds the far one (X, a, b) backwards when it
  // turns counter-clockwise from a to b, the way every other part of the outline winds being
  // clockwise (y up); then the walk a, X, b, a, X, b winds it as the rest. The test is on the
  // triangle itself, not the tangents, so a crossing that rounding puts near the feet is judged
  // by the geometry actually emitted.
  void step(const Poly& poly, size_t s, size_t k, bool to_end) {
    V2 p = poly.p[s], q = poly.p[k];
    V2 a = offset(p, poly.t_out[s]), b = offset(q, poly.t_in[k]);
    V2 x;
    if (crossing(p, a, q, b, x) && cross(a - x, b - x) > 0) {
      emit(x);
      emit(b);
      emit(a);
      emit(x);
    }
    if (to_end) emit(b);  // a closed side's last step ends where the side began
  }
  // Whether segments p-a and q-b cross at a point x inside both.
  static bool crossing(V2 p, V2 a, V2 q, V2 b, V2& x) {
    V2 u = a - p, v = b - q;
    double d = cross(u, v);
    if (d == 0) return false;
    double s = cross(q - p, v) / d, t = cross(q - p, u) / d;
    if (!(s > 0 && s < 1 && t > 0 && t < 1)) return false;
    x = p + u * s;
    return true;
  }

  // The join at vertex k (after the offset of its arriving tangent; ends at that of its leaving
  // one). Between two straight steps it may be cut short (join()); elsewhere it turns on the
  // true tangents, round inside a curve.
  void vertex(const Poly& poly, size_t k, size_t m) {
    V2 u = poly.t_in[k], v = poly.t_out[k];
    if (same_dir(u, v)) return;
    // A curve's tangent flipping in place (a cusp found as a stationary sample, or two samples
    // of a straight curve that met in one point): the normals on both sides lie on one line.
    bool flip = poly.smooth[k] && (poly.cusp[k] || same_dir(u, v * -1.0));
    size_t in = (k + m - 1) % m;
    if (!poly.smooth[k] && straight(poly, in) && straight(poly, k))
      join(poly.p[k], u, length(poly, in), v, length(poly, k), join_);
    else
      transition(poly.p[k], u, v, flip ? Join::Bevel : poly.smooth[k] ? Join::Round : join_);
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
        pts_.pop_back();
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
  void dot_(V2 p, Path& out) {
    if (cap_ == Cap::Square) {
      for (V2 q : {V2{-1, -1}, V2{-1, 1}, V2{1, 1}, V2{1, -1}}) emit(p + q * r_);
    } else if (cap_ == Cap::Round) {
      V2 u[4] = {{1, 0}, {0, -1}, {-1, 0}, {0, 1}};
      for (int i = 0; i < 4; ++i) {
        emit(p + u[i] * r_);
        sub_arc(p, u[i], u[(i + 1) % 4], 0);
      }
    }
    flush(out);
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
  std::vector<V2> pts_;
};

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
  static constexpr size_t kPoints[] = {1, 1, 2, 3, 0};
  size_t need = 0;
  bool known = verbs.empty() || verbs.front() == uint8_t(Verb::Move);
  for (uint8_t v : verbs) {
    known &= v <= uint8_t(Verb::Close);
    need += kPoints[v & 3] * (v < 4);
  }
  if (!known || need != points.size()) throw std::invalid_argument("closed_subpaths: invalid path");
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

// The stroke of `path` with every subpath that `closes` joined: a Close is added where it has none,
// and a last point that is `near` its first becomes it exactly, with the last curve's control points
// as near. `apart_only`: a last point already on its first leaves those control points alone.
template <class Near>
Path stroke_closing(const Path& path, const std::vector<SubpathClosure>& subpaths, Near&& near, bool apart_only,
                    const StrokeStyle& style, float tolerance) {
  const std::vector<Verb>& verbs = path.verbs();
  const std::vector<Point>& from = path.points();
  struct Closing {
    SubpathClosure at;
    bool snap;
  };
  std::vector<Closing> closings;
  for (const SubpathClosure& c : subpaths) {
    if (!c.closes) continue;
    const bool met = from[c.last] == from[c.first];
    const bool snap = !(met && (apart_only || c.controls == 0)) && near(from[c.last], from[c.first]);
    if (c.has_close && !snap) continue;  // already as it would be made
    closings.push_back({c, snap});
  }
  if (closings.empty()) return stroke(path, style, tolerance);

  std::vector<Point> points = from;
  std::vector<Verb> out;
  out.reserve(verbs.size() + closings.size());
  size_t next = 0;
  for (size_t i = 0; i < verbs.size(); ++i) {
    out.push_back(verbs[i]);
    for (; next < closings.size() && closings[next].at.after_verb == i; ++next) {
      const auto& [c, snap] = closings[next];
      if (snap) {
        // The last point onto the first, and with it each control point of the last curve that is
        // as near, so the curve arrives along the tangent Cairo sees and not along one from a
        // handle the move left behind.
        points[c.last] = from[c.first];
        for (size_t k = c.last - c.controls; k < c.last; ++k)
          if (near(from[k], from[c.first])) points[k] = from[c.first];
      }
      if (!c.has_close) out.push_back(Verb::Close);
    }
  }
  return stroke(Path::from(out, points), style, tolerance);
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
  return stroke_closing(device, stroker_closures(local, to_scene), one_step, true, style, tolerance);
}

Path stroke_outline(const Path& path, std::span<const uint32_t> closed, float closing, const StrokeStyle& style,
                    float tolerance) {
  if (!(closing >= 0)) throw std::invalid_argument("stroke_outline: negative closing distance");
  std::vector<SubpathClosure> subpaths;
  drawn_subpaths(std::span(path.verbs()), [&](SubpathClosure s) {
    const size_t n = subpaths.size();
    if (n / 32 >= closed.size()) throw std::invalid_argument("stroke_outline: a subpath has no closed bit");
    s.closes = closed[n / 32] >> (n % 32) & 1;
    subpaths.push_back(s);
  });
  auto near = [&](Point a, Point b) {
    return std::fabs(double(a.x) - double(b.x)) <= closing && std::fabs(double(a.y) - double(b.y)) <= closing;
  };
  return stroke_closing(path, subpaths, near, false, style, tolerance);
}

Path stroke(const Path& path, const StrokeStyle& style, float tolerance) {
  if (!std::isfinite(style.width) || style.width < 0) throw std::invalid_argument("stroke width must be finite and >= 0");
  if (!(tolerance > 0) || !std::isfinite(tolerance)) throw std::invalid_argument("stroke tolerance must be positive");
  Path out;
  if (style.width == 0) return out;
  Outline o(style, 0.5 * double(tolerance));
  for (const Poly& poly : polylines(path, CurveFlattener(0.5 * double(style.width), 0.5 * double(tolerance))))
    if (poly.drawn) o.subpath(poly, out);
  return out;
}

}  // namespace palladion::curve
