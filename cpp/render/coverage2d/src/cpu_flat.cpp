#include "cpu_flat.h"

#include "denorm.h"
#include "palladion/render/coverage2d/stroke_sides.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>


namespace palladion::render::coverage2d::cpu::fl {
using namespace palladion::curve;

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

// The end of chord i of k. A chord between two points of a curve lies on its inner side, so chords between points of it
// alone would leave a shape's edge too far in, everywhere. The inner ends are therefore moved out against the curve's
// second difference, by what makes the area between the curve and the chords beside them nothing: two thirds of how far a
// chord is from its curve and more, as the first and the last point stay; of two or three chords all of it, and a rest
// remains. The weights of the control points stay positive, so that the end lies in their hull, and a chord is a sum of
// their differences with weights that are positive too (bin.cpp's bounds stand on both).
Point chord_end(const Point* q, int npts, int i, int k) {
  const float t = float(i) / float(k), n = float(k);
  const Point p = eval(q, npts, t);
  const float c = 1.f / (k < 4 ? (4.f * n) * n : (6.f * n) * (n - 1.f));
  const Point a{(q[0].x - 2.f * q[1].x) + q[2].x, (q[0].y - 2.f * q[1].y) + q[2].y};
  if (npts == 3) return {p.x - c * a.x, p.y - c * a.y};
  const Point b{(q[1].x - 2.f * q[2].x) + q[3].x, (q[1].y - 2.f * q[2].y) + q[3].y};
  const float w = 3.f * c, s = 1.f - t;
  return {p.x - w * (s * a.x + t * b.x), p.y - w * (s * a.y + t * b.y)};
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
  double n = curve_steps(q, npts, tol);
  if (!(n == n)) throw std::range_error("curve: non-finite control points");
  if (depth >= kMaxDepth) throw std::range_error("curve: subdivision deeper than 160 halvings");
  if (n <= kMaxCurveSteps) {
    if (out.size() + size_t(n) > kMaxCurveSegments)
      throw std::length_error("curve: more than 2^22 segments within the tolerance");
    int k = int(n);
    for (int i = 1; i < k; ++i) out.push_back(chord_end(q, npts, i, k));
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
    f = {tiny_to_zero(f.x), tiny_to_zero(f.y)};
    r = {tiny_to_zero(r.x), tiny_to_zero(r.y)};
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

// G2's rule 1: denormal inputs read as a zero of the same sign
Point flushed(Point p) { return {flush_denormal(p.x), flush_denormal(p.y)}; }
LastMap flushed(const LastMap& m) {
  return {flush_denormal(m.a), flush_denormal(m.b), flush_denormal(m.c), flush_denormal(m.d),
          flushed(m.about), flushed(m.at)};
}

namespace {
void flatten_path(const scene::Path32& path, const Outline* stroke, const LastMap& m0, float tolerance, std::vector<Segment>& out,
                  const Bounds& view, std::vector<Point>& buf) {
  const LastMap m = flushed(m0);
  size_t side = 0;  // the next of the stroke's
  const auto cut = [&](const curve::Contours::Side& s, auto&& line) {
    const auto& c = stroke->curves[s.curve];
    sides::SidesCurve whole;
    Point at = whole.from = m.apply(flushed(c.p[s.back ? 3 : 0]));
    for (size_t k = 1; k < 4; ++k) {
      const Point to = m.apply(flushed(c.p[s.back ? 3 - k : k]));
      whole.leg[k - 1] = {to.x - at.x, to.y - at.y}, at = to;
    }
    const sides::SidesCurve q = sides::sides_part(whole, c.depth, s.back ? (1u << c.depth) - 1 - c.index : c.index);
    const float r = flush_denormal(stroke->half) * sides::sides_scale(m.a, m.b);
    if (sides::sides_away(q, r, view.x0, view.y0, view.x1, view.y1)) return;
    buf.resize(c.chords - 1);
    sides::sides_ends(q, r, c.chords, buf.data());
    for (const Point& p : buf) line(p);
  };
  size_t next = 0;
  auto read = [&] {
    const auto& p = path.points.at(next++);
    return m.apply(flushed(Point{p[0], p[1]}));
  };
  Point start, cur;
  bool open = false;
  auto line = [&](Point p) {
    if (!(p == cur)) out.push_back({cur.x, cur.y, p.x, p.y});
    cur = p;
  };
  for (uint8_t v : path.verbs) {
    switch (Verb(v)) {
      case Verb::Move:
        if (open) line(start);
        start = cur = read();
        open = false;
        break;
      case Verb::Line:
        if (stroke && side < stroke->sides.size() && stroke->sides[side].end == next) cut(stroke->sides[side++], line);
        line(read());
        open = true;
        break;
      case Verb::Quad:
      case Verb::Cubic: {
        int np = Verb(v) == Verb::Quad ? 3 : 4;
        Point cp[4];
        cp[0] = cur;
        for (int k = 1; k < np; ++k) cp[k] = read();
        detail::flatten_curve(cp, np, tolerance, &view, buf);
        for (size_t i = 1; i < buf.size(); ++i) line(buf[i]);
        cur = cp[np - 1];
        open = true;
        break;
      }
      case Verb::Close:
        if (open) line(start);
        open = false;
        break;
      default: throw std::invalid_argument("coverage2d: unknown verb");
    }
  }
  if (open) line(start);
  if (next != path.points.size()) throw std::invalid_argument("coverage2d: extra points");
}
}  // namespace

void flatten(const scene::Path32& path, const LastMap& m, float tolerance, std::vector<Segment>& out, const Bounds& view,
             std::vector<Point>& buf) {
  flatten_path(path, nullptr, m, tolerance, out, view, buf);
}
void flatten(const Outline& stroke, const LastMap& m, float tolerance, std::vector<Segment>& out, const Bounds& view,
             std::vector<Point>& buf) {
  flatten_path(stroke.path, &stroke, m, tolerance, out, view, buf);
}

}  // namespace palladion::render::coverage2d::cpu::fl
