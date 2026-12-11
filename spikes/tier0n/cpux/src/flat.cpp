#include "flat.h"

#include "denorm.h"  // G2's two denormal rules (spikes/tier0n/g2/src/denorm.h)

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>


namespace tier0n::CPUX_NS::fl {
using namespace palladion::curve;

double steps(const Point* q, int npts, float tolerance) {
  // Chord error over a parameter step h is at most max|B''| h^2 / 8: for a quadratic
  // B'' = 2 (p0 - 2 p1 + p2); for a cubic |B''| <= 6 max(|p0 - 2 p1 + p2|, |p1 - 2 p2 + p3|).
  for (int i = 0; i < npts; ++i)
    if (!std::isfinite(q[i].x) || !std::isfinite(q[i].y)) return std::numeric_limits<double>::quiet_NaN();
  float v;
  if (npts == 3) {
    float dx = q[0].x - 2 * q[1].x + q[2].x, dy = q[0].y - 2 * q[1].y + q[2].y;
    v = std::sqrt(std::sqrt(dx * dx + dy * dy) * 0.25f / tolerance);
  } else {
    float ax = q[0].x - 2 * q[1].x + q[2].x, ay = q[0].y - 2 * q[1].y + q[2].y;
    float bx = q[1].x - 2 * q[2].x + q[3].x, by = q[1].y - 2 * q[2].y + q[3].y;
    float m = std::sqrt(std::max(ax * ax + ay * ay, bx * bx + by * by));
    v = std::sqrt(m * 0.75f / tolerance);
  }
  return std::max(1.0, std::ceil(double(v)));  // may be infinite: the caller splits the curve
}

namespace detail {
namespace {

constexpr size_t kMaxCurveSegments = size_t(1) << 22;
// Halvings of a curve before it is refused. A float's range spans 2^256, and each halving shrinks a
// piece's second differences by 4, so finite control points anywhere in it reach kMaxCurveSteps
// (or leave the view) well within this.
constexpr int kMaxDepth = 160;

Point eval(const Point* q, int npts, float t) {
  float mt = 1 - t;
  if (npts == 3) {
    float a = mt * mt, b = 2 * mt * t, c = t * t;
    return {a * q[0].x + b * q[1].x + c * q[2].x, a * q[0].y + b * q[1].y + c * q[2].y};
  }
  float a = mt * mt * mt, b = 3 * mt * mt * t, c = 3 * mt * t * t, d = t * t * t;
  return {a * q[0].x + b * q[1].x + c * q[2].x + d * q[3].x, a * q[0].y + b * q[1].y + c * q[2].y + d * q[3].y};
}

bool less(Point a, Point b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }
// Halves first, so points near float's limit do not overflow; for normal floats this equals
// 0.5 * (a + b) exactly (halving is exact, and the sum is rounded once either way).
Point mid(Point a, Point b) { return {0.5f * a.x + 0.5f * b.x, 0.5f * a.y + 0.5f * b.y}; }

bool outside(const Point* q, int npts, const Bounds& v) {
  bool l = true, r = true, t = true, b = true;
  for (int i = 0; i < npts; ++i) {
    l &= q[i].x < v.x0;
    r &= q[i].x > v.x1;
    t &= q[i].y < v.y0;
    b &= q[i].y > v.y1;
  }
  return l || r || t || b;
}

// Appends the points after q[0] of the canonical curve q.
void emit(const Point* q, int npts, float tol, const Bounds* view, int depth, std::vector<Point>& out) {
  if (view && outside(q, npts, *view)) {
    out.push_back(q[npts - 1]);
    return;
  }
  double n = steps(q, npts, tol);
  if (!(n == n)) throw std::range_error("curve: non-finite control points");
  if (depth >= kMaxDepth) throw std::range_error("curve: subdivision deeper than 160 halvings");
  if (n <= kMaxCurveSteps) {
    if (out.size() + size_t(n) > kMaxCurveSegments)
      throw std::length_error("curve: more than 2^22 segments within the tolerance");
    int k = int(n);
    for (int i = 1; i < k; ++i) out.push_back(eval(q, npts, float(i) / float(k)));
    out.push_back(q[npts - 1]);  // the curve's own endpoint, never evaluated
    return;
  }
  // de Casteljau at t = 1/2
  Point a[4], b[4];
  if (npts == 3) {
    Point m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), c = mid(m01, m12);
    a[0] = q[0], a[1] = m01, a[2] = c;
    b[0] = c, b[1] = m12, b[2] = q[2];
  } else {
    Point m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), m23 = mid(q[2], q[3]);
    Point m012 = mid(m01, m12), m123 = mid(m12, m23), c = mid(m012, m123);
    a[0] = q[0], a[1] = m01, a[2] = m012, a[3] = c;
    b[0] = c, b[1] = m123, b[2] = m23, b[3] = q[3];
  }
  emit(a, npts, tol, view, depth + 1, out);
  emit(b, npts, tol, view, depth + 1, out);
}

}  // namespace

void flatten_curve(const Point* cp, int npts, float tolerance, const Bounds* view, std::vector<Point>& out) {
  // Canonical orientation: the control points in their lexicographically smaller order.
  bool rev = false;
  for (int i = 0; i < npts; ++i) {
    Point f = cp[i], r = cp[npts - 1 - i];
    // G2's rule 2: the direction compares coordinates below 2^-100 px in magnitude as 0
    f = {tier0n::g2::tiny_to_zero(f.x), tier0n::g2::tiny_to_zero(f.y)};
    r = {tier0n::g2::tiny_to_zero(r.x), tier0n::g2::tiny_to_zero(r.y)};
    if (less(r, f)) {
      rev = true;
      break;
    }
    if (less(f, r)) break;
  }
  Point q[4];
  for (int i = 0; i < npts; ++i) q[i] = cp[rev ? npts - 1 - i : i];
  out.clear();
  out.push_back(q[0]);
  emit(q, npts, tolerance, view, 0, out);
  if (rev) std::reverse(out.begin(), out.end());
}

}  // namespace detail

Affine flushed(const Affine& m) {  // G2's rule 1: denormal inputs read as a zero of the same sign
  Affine o = m;
  o.a = tier0n::g2::flush_denormal(m.a), o.b = tier0n::g2::flush_denormal(m.b), o.c = tier0n::g2::flush_denormal(m.c);
  o.d = tier0n::g2::flush_denormal(m.d), o.e = tier0n::g2::flush_denormal(m.e), o.f = tier0n::g2::flush_denormal(m.f);
  return o;
}
Point flushed(Point p) { return {tier0n::g2::flush_denormal(p.x), tier0n::g2::flush_denormal(p.y)}; }

void flatten(const Path& path, const Affine& m0, float tolerance, std::vector<Segment>& out, const FlattenOptions& opt,
             std::vector<Point>& buf) {
  const Affine m = flushed(m0);
  const Point* pts = path.points().data();
  Point start, cur;
  bool open = false, counted = false;
  Bounds bb;
  auto line = [&](Point p) {
    if (!(p == cur)) {
      if (!counted && opt.contours) opt.contours->push_back(uint32_t(out.size()));
      counted = true;
      out.push_back({cur.x, cur.y, p.x, p.y});
    }
    cur = p;
  };
  auto begin = [&](Point p) {
    start = cur = p;
    open = counted = false;
  };
  for (Verb v : path.verbs()) {
    switch (v) {
      case Verb::Move:
        if (open) line(start);
        begin(m.apply(flushed(*pts++)));
        bb.add(start.x, start.y);
        break;
      case Verb::Line: {
        Point p = m.apply(flushed(*pts++));
        bb.add(p.x, p.y);
        line(p);
        open = true;
        break;
      }
      case Verb::Quad:
      case Verb::Cubic: {
        int np = v == Verb::Quad ? 3 : 4;
        Point cp[4];
        cp[0] = cur;
        for (int k = 1; k < np; ++k) {
          cp[k] = m.apply(flushed(*pts++));
          bb.add(cp[k].x, cp[k].y);
        }
        detail::flatten_curve(cp, np, tolerance, opt.view, buf);
        for (size_t i = 1; i < buf.size(); ++i) line(buf[i]);
        cur = cp[np - 1];
        open = true;
        break;
      }
      case Verb::Close:
        if (open) line(start);
        begin(start);  // drawing after a close starts a new subpath at the same point
        break;
    }
  }
  if (open) line(start);
  if (opt.bounds && !bb.empty()) {
    opt.bounds->add(bb.x0, bb.y0);
    opt.bounds->add(bb.x1, bb.y1);
  }
}

}  // namespace tier0n::CPUX_NS::fl
