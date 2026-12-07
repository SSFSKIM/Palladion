#include "palladion/curve/stroke.h"

#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "flatten_internal.h"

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

// A subpath flattened in its own units. smooth[i]: the join at vertex i is round whatever the
// style (inside a curve, or where two pieces meet with one tangent). t_in[i], t_out[i]: the
// true unit tangents arriving at and leaving vertex i where a verb ends or begins there (zero
// inside a curve); caps and verb joins are built on them, not on the chords, and a round
// transition joins each chord to its tangent.
struct Poly {
  std::vector<V2> p, t_in, t_out;
  std::vector<uint8_t> smooth;
  bool closed = false;
  bool drawn = false;  // a verb other than a move occurred (a lone move draws nothing)
  void push(V2 q, bool s) {
    if (!p.empty() && p.back().x == q.x && p.back().y == q.y) {
      smooth.back() = smooth.back() && s;
      return;
    }
    p.push_back(q);
    smooth.push_back(s);
    t_in.push_back({});
    t_out.push_back({});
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

std::vector<Poly> polylines(const Path& path, float tolerance) {
  std::vector<Poly> out;
  const Point* pts = path.points().data();
  Point start{}, cur{};
  V2 t_in{}, t_first{};  // tangent arriving at the last vertex; leaving the first one
  bool has_in = false;
  std::vector<Point> buf;
  Poly* poly = nullptr;
  auto begin = [&](Point p) {
    out.emplace_back();
    poly = &out.back();
    poly->push(v2(p), false);
    start = cur = p;
    has_in = false;
  };
  auto piece = [&](const Point* cp, int n) {  // cp[0] == cur
    V2 ts = start_tangent(cp, n);
    if (ts.x == 0 && ts.y == 0) return;  // every point coincides: draws nothing
    if (has_in) poly->smooth.back() = same_tangent(t_in, ts);
    else t_first = ts;
    poly->t_out.back() = ts;
    if (n == 2) {
      poly->push(v2(cp[1]), false);
    } else {
      detail::flatten_curve(cp, n, tolerance, nullptr, buf);
      for (size_t i = 1; i + 1 < buf.size(); ++i) poly->push(v2(buf[i]), true);
      poly->push(v2(cp[n - 1]), false);
    }
    t_in = end_tangent(cp, n);
    poly->t_in.back() = t_in;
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
    if (poly.p.size() == 1) return dot_(poly.p[0], out);
    Poly rev = reversed(poly);
    side(poly);
    if (poly.closed) flush(out);
    side(rev);
    flush(out);
  }

 private:
  static Poly reversed(const Poly& a) {
    Poly b;
    b.closed = a.closed;
    size_t n = a.p.size();
    for (size_t i = 0; i < n; ++i) {
      // Reversing an open line reverses its vertices; a closed loop keeps vertex 0 first.
      size_t k = a.closed ? (n - i) % n : n - 1 - i;
      b.p.push_back(a.p[k]);
      b.smooth.push_back(a.smooth[k]);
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
  void flush(Path& out) {
    if (pts_.size() >= 3) {
      out.move_to({float(pts_[0].x), float(pts_[0].y)});
      for (size_t i = 1; i < pts_.size(); ++i) out.line_to({float(pts_[i].x), float(pts_[i].y)});
      out.close();
    }
    pts_.clear();
  }

  // The left offset of a polyline with its joins; an open one starts on its true start tangent
  // and ends with the cap on its true end tangent.
  void side(const Poly& poly) {
    size_t n = poly.p.size(), m = poly.closed ? n : n - 1;
    if (!poly.closed) {
      V2 t = poly.t_out[0], d = direction(poly, 0);
      emit(poly.p[0] + rot_ccw(t) * r_);
      if (cross(t, d) > 0 && cap_corner(poly.p[0], t, d)) emit(cap_corner_);
      else transition(poly.p[0], t, d, Join::Round);
    }
    for (size_t j = poly.closed ? 0 : 1; j < (poly.closed ? m : n - 1); ++j) {
      size_t in = (j + m - 1) % m;
      V2 d0 = direction(poly, in), d1 = direction(poly, j);
      emit(poly.p[j] + rot_ccw(d0) * r_);
      if (poly.smooth[j]) {
        join(poly.p[j], d0, length(poly, in), d1, length(poly, j), Join::Round);
      } else if (same_dir(d0, poly.t_in[j]) && same_dir(d1, poly.t_out[j])) {
        join(poly.p[j], d0, length(poly, in), d1, length(poly, j), join_);  // lines meet here
      } else {  // a curve ends or begins here: chord, true tangent, style, true tangent, chord
        transition(poly.p[j], d0, poly.t_in[j], Join::Round);
        transition(poly.p[j], poly.t_in[j], poly.t_out[j], join_);
        transition(poly.p[j], poly.t_out[j], d1, Join::Round);
      }
    }
    if (!poly.closed) {
      V2 d = direction(poly, n - 2), t = poly.t_in[n - 1];
      if (cross(d, t) > 0 && cap_corner(poly.p[n - 1], t, d)) {
        emit(cap_corner_);
      } else {
        emit(poly.p[n - 1] + rot_ccw(d) * r_);
        transition(poly.p[n - 1], d, t, Join::Round);
      }
      cap(poly.p[n - 1], t);
    }
  }
  static bool same_dir(V2 a, V2 b) { return a.x == b.x && a.y == b.y; }

  // On the inner side of an open end, where the end chord (direction d) turns away from the true
  // end tangent t, the chord's offset meets the cap line {p + u n(t)} at u = r / cos: the outline
  // turns there, so nothing pokes past the cap (a route through p would, by about r sin). The
  // corner lies r (1 / cos - 1) outside the true stroke, at most the flattening tolerance times
  // r / (radius of curvature) for a chord within it; past 60 degrees the route through p is used.
  bool cap_corner(V2 p, V2 t, V2 d) {
    double k = dot(t, d);
    if (k < 0.5) return false;
    cap_corner_ = p + rot_ccw(t) * (r_ / k);
    return true;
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
  V2 cap_corner_;
  std::vector<V2> pts_;
};

}  // namespace

Path stroke(const Path& path, const StrokeStyle& style, float tolerance) {
  if (!std::isfinite(style.width) || style.width < 0) throw std::invalid_argument("stroke width must be finite and >= 0");
  if (!(tolerance > 0) || !std::isfinite(tolerance)) throw std::invalid_argument("stroke tolerance must be positive");
  Path out;
  if (style.width == 0) return out;
  Outline o(style, 0.5 * double(tolerance));
  for (const Poly& poly : polylines(path, 0.5f * tolerance))
    if (poly.drawn) o.subpath(poly, out);
  return out;
}

}  // namespace palladion::curve
