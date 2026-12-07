#include "palladion/curve/flatten.h"

#include <algorithm>
#include <cmath>

#include "flatten_internal.h"

namespace palladion::curve {

void Bounds::add(float x, float y) {
  x0 = std::min(x0, x);
  x1 = std::max(x1, x);
  y0 = std::min(y0, y);
  y1 = std::max(y1, y);
}

int curve_steps(const Point* q, int npts, float tolerance) {
  // Chord error over a parameter step h is at most max|B''| h^2 / 8: for a quadratic
  // B'' = 2 (p0 - 2 p1 + p2); for a cubic |B''| <= 6 max(|p0 - 2 p1 + p2|, |p1 - 2 p2 + p3|).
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
  if (!(v <= float(kMaxCurveSteps))) return kMaxCurveSteps;  // also NaN
  return std::max(1, int(std::ceil(v)));
}

namespace detail {

static Point eval(const Point* q, int npts, float t) {
  float mt = 1 - t;
  if (npts == 3) {
    float a = mt * mt, b = 2 * mt * t, c = t * t;
    return {a * q[0].x + b * q[1].x + c * q[2].x, a * q[0].y + b * q[1].y + c * q[2].y};
  }
  float a = mt * mt * mt, b = 3 * mt * mt * t, c = 3 * mt * t * t, d = t * t * t;
  return {a * q[0].x + b * q[1].x + c * q[2].x + d * q[3].x, a * q[0].y + b * q[1].y + c * q[2].y + d * q[3].y};
}

static bool less(Point a, Point b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }

int flatten_curve(const Point* cp, int npts, float tolerance, Point* out) {
  // Canonical orientation: the control points in their lexicographically smaller order.
  bool rev = false;
  for (int i = 0; i < npts; ++i) {
    Point f = cp[i], r = cp[npts - 1 - i];
    if (less(r, f)) { rev = true; break; }
    if (less(f, r)) break;
  }
  Point q[4];
  for (int i = 0; i < npts; ++i) q[i] = cp[rev ? npts - 1 - i : i];
  int n = curve_steps(q, npts, tolerance);
  // Endpoints are the curve's own, never evaluated, so adjacent pieces meet exactly.
  Point first = q[0], last = q[npts - 1];
  for (int i = 0; i <= n; ++i) {
    Point p = i == 0 ? first : i == n ? last : eval(q, npts, float(i) / float(n));
    out[rev ? n - i : i] = p;
  }
  return n;
}

}  // namespace detail

void flatten(const Path& path, const Affine& m, float tolerance, std::vector<Segment>& out, Bounds* bounds) {
  const auto& verbs = path.verbs();
  const Point* pts = path.points().data();
  Point start, cur;
  bool open = false;
  Bounds bb;
  Point buf[kMaxCurveSteps + 1];
  auto line = [&](Point p) {
    if (!(p == cur)) out.push_back({cur.x, cur.y, p.x, p.y});
    cur = p;
  };
  for (Verb v : verbs) {
    switch (v) {
      case Verb::Move:
        if (open) line(start);
        start = cur = m.apply(*pts++);
        bb.add(start.x, start.y);
        open = false;
        break;
      case Verb::Line: {
        Point p = m.apply(*pts++);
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
          cp[k] = m.apply(*pts++);
          bb.add(cp[k].x, cp[k].y);
        }
        int n = detail::flatten_curve(cp, np, tolerance, buf);
        for (int i = 1; i <= n; ++i) line(buf[i]);
        cur = cp[np - 1];
        open = true;
        break;
      }
      case Verb::Close:
        if (open) line(start);
        cur = start;
        open = false;
        break;
    }
  }
  if (open) line(start);
  if (bounds) {
    if (!bb.empty()) {
      bounds->add(bb.x0, bb.y0);
      bounds->add(bb.x1, bb.y1);
    }
  }
}

}  // namespace palladion::curve
