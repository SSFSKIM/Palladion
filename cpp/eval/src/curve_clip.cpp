// The clip of a plotted curve to a box about the view (C3 V7, M2): curve_clip.h.
#include "palladion/eval/curve_clip.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace palladion::eval {
namespace {

namespace S = palladion::schema;

constexpr double kBoxFrames = 0x1p7;  // half the box, in frames

/// The world x and y of local (x, y) through the 2D affine of `m`.
struct Affine {
  double a, b, c, d, e, f;  // x' = a x + c y + e, y' = b x + d y + f
  explicit Affine(const Mat4& m) : a(m[0]), b(m[1]), c(m[4]), d(m[5]), e(m[12]), f(m[13]) {}
  double x(double px, double py) const { return a * px + c * py + e; }
  double y(double px, double py) const { return b * px + d * py + f; }
};

bool inside(double x, double y, const std::array<double, 2>& half) {
  return x >= -half[0] && x <= half[0] && y >= -half[1] && y <= half[1];
}

bool finite(double x, double y) { return std::isfinite(x) && std::isfinite(y); }

/// Cohen–Sutherland's outcode of a world point: which of the box's four edges it lies
/// beyond, by exact comparisons (1: x < -half, 2: x > half, 4: y < -half, 8: y > half).
int outcode(double x, double y, const std::array<double, 2>& half) {
  return (x < -half[0] ? 1 : x > half[0] ? 2 : 0) | (y < -half[1] ? 4 : y > half[1] ? 8 : 0);
}

/// The local point where the segment from local `a` (world `wa`) to local `b` (world
/// `wb`) meets the world line `w[axis] = value`, `a` being the end nearer the crossing.
///
/// Why it is formed so: a chord can be far longer than the box (a pole's ends lie
/// 1e8 to 1e20 units out), and then the crossing's parameter along it differs from
/// its neighbour's, or from 1/2, by less than a double resolves: the two cuts of a
/// chord across the whole box would round to one point. So the parameter from the
/// nearer end is carried as an unevaluated sum hi + lo (the numerator's rounding
/// error by a two-sum, the quotient's by a fused multiply-add), b - a too is carried
/// exactly (a two-sum), and the point is a + hi (b - a) + the rest, its first product
/// fused with the add. The cut then lies on the chord to the rounding of a point near
/// the box; only where along it is set by the chord's world ends, as exact as their
/// doubles. binary64 throughout, in a fixed order, with no inverse of the matrix.
std::array<double, 2> cut(const double a[2], const double wa[2], const double b[2], const double wb[2], int axis,
                          double value) {
  // value - wa[axis] exactly, as n + n_err (Knuth's two-sum).
  const double u = value, w = -wa[axis];
  const double n = u + w;
  const double wv = n - u;
  const double n_err = (u - (n - wv)) + (w - wv);
  const double d = wb[axis] - wa[axis];
  const double hi = n / d;
  if (!(hi > 0)) return {a[0], a[1]};  // the edge is at a (or the quotient rounded past it)
  if (!(hi < 1)) return {b[0], b[1]};
  const double lo = (std::fma(-hi, d, n) + n_err) / d;
  std::array<double, 2> out;
  for (int k = 0; k < 2; ++k) {
    // b - a exactly, as span + span_err.
    const double su = b[k], sw = -a[k];
    const double span = su + sw;
    const double sv = span - su;
    const double span_err = (su - (span - sv)) + (sw - sv);
    out[std::size_t(k)] = std::fma(hi, span, a[k]) + (lo * span + hi * span_err);
  }
  return out;
}

/// One end of a segment being clipped: its local point, its world image, its outcode,
/// and whether it is a cut (not the segment's own end).
struct End {
  std::array<double, 2> p, w;
  int code = 0;
  bool cut = false;
};

/// The cut of the segment from `o` (beyond the edge `bit`) to `i` (not beyond it) on that
/// edge: a point on the segment whose world image lies on the edge or short of it.
std::array<double, 2> place(const Affine& m, const End& o, const End& i, int bit, const std::array<double, 2>& half) {
  const int axis = bit < 4 ? 0 : 1;
  const double value = (bit == 1 || bit == 4) ? -half[std::size_t(axis)] : half[std::size_t(axis)];
  auto world = [&](const std::array<double, 2>& c) { return axis == 0 ? m.x(c[0], c[1]) : m.y(c[0], c[1]); };
  auto beyond = [&](double w) { return value < 0 ? w < value : w > value; };
  // Solved from the end nearer the edge along this axis.
  std::array<double, 2> c = std::abs(value - o.w[std::size_t(axis)]) <= std::abs(i.w[std::size_t(axis)] - value)
                                ? cut(o.p.data(), o.w.data(), i.p.data(), i.w.data(), axis, value)
                                : cut(i.p.data(), i.w.data(), o.p.data(), o.w.data(), axis, value);
  // Where along the segment it falls is set by the ends' world images, rounded to their
  // doubles: one step more, solved from the cut itself toward the end across the edge
  // from it, puts it on the edge to the rounding of the matrix product.
  double w = world(c);
  if (w != value) {
    const double wc[2] = {m.x(c[0], c[1]), m.y(c[0], c[1])};
    c = beyond(w) ? cut(c.data(), wc, i.p.data(), i.w.data(), axis, value)
                  : cut(c.data(), wc, o.p.data(), o.w.data(), axis, value);
    w = world(c);
  }
  // Local doubles coarser than the edge there (a curve far from its node's origin): the
  // next double toward the inside end, a few times at most; then the inside end itself.
  for (int k = 0; k < 4 && beyond(w); ++k) {
    c = {std::nextafter(c[0], i.p[0]), std::nextafter(c[1], i.p[1])};
    w = world(c);
  }
  return beyond(w) ? i.p : c;
}

/// Cohen–Sutherland on world images: every decision (both in, both beyond one edge,
/// which edge an end is cut on) is an exact comparison of world coordinates; arithmetic
/// only places a cut, on an edge that separates the two ends. False when nothing of
/// the segment lies in the box.
bool clip_segment(const Affine& m, const std::array<double, 2>& half, End& e0, End& e1) {
  for (int step = 0; step < 8; ++step) {
    if (!(e0.code | e1.code)) return true;
    if (e0.code & e1.code) return false;
    End& o = e0.code ? e0 : e1;
    const End& i = e0.code ? e1 : e0;
    const int bit = o.code & -o.code;  // its first edge beyond, which `i` is not beyond
    o.p = place(m, o, i, bit, half);
    o.w = {m.x(o.p[0], o.p[1]), m.y(o.p[0], o.p[1])};
    o.code = outcode(o.w[0], o.w[1], half);
    o.cut = true;
  }
  return false;  // not reached: each step leaves its end on its edge's inside
}

}  // namespace

std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size) {
  const bool ok = frame_size[0] > 0 && std::isfinite(frame_size[0]) && frame_size[1] > 0 && std::isfinite(frame_size[1]);
  const double w = ok ? frame_size[0] : 8.0 * 16 / 9, h = ok ? frame_size[1] : 8.0;
  return {kBoxFrames * w, kBoxFrames * h};
}

std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half) {
  if (!path || !path->complete || local_bounds.empty()) return path;
  const Affine m(world);
  // Wholly inside, in constant time (a static plot in view, every frame): an affine map
  // takes the box of the points into the parallelogram of its corners' images, which
  // holds every image.
  bool all_in = true;
  for (double x : {local_bounds.min[0], local_bounds.max[0]})
    for (double y : {local_bounds.min[1], local_bounds.max[1]}) all_in = all_in && inside(m.x(x, y), m.y(x, y), half);
  if (all_in) return path;
  for (std::uint8_t v : path->verbs)  // open polylines only: anything else passes as it is
    if (v != std::uint8_t(S::PathVerb::MoveTo) && v != std::uint8_t(S::PathVerb::LineTo)) return path;

  auto out = std::make_shared<EvaluatedPath>();
  const auto& pts = path->points;
  bool pen = false;  // the last point written ends the run being drawn
  auto put = [&](S::PathVerb verb, double x, double y) {
    out->verbs.push_back(std::uint8_t(verb));
    out->points.push_back(x);
    out->points.push_back(y);
  };
  for (std::size_t i = 0; i < path->verbs.size(); ++i) {
    const double x1 = pts[2 * i], y1 = pts[2 * i + 1];
    if (path->verbs[i] != std::uint8_t(S::PathVerb::LineTo) || i == 0) {
      // A run's first point: kept alone only where it stays alone and inside.
      pen = false;
      const bool alone = i + 1 == path->verbs.size() || path->verbs[i + 1] != std::uint8_t(S::PathVerb::LineTo);
      if (alone && inside(m.x(x1, y1), m.y(x1, y1), half)) put(S::PathVerb::MoveTo, x1, y1);
      continue;
    }
    const double x0 = pts[2 * i - 2], y0 = pts[2 * i - 1];
    if (!finite(x0, y0) || !finite(x1, y1)) {
      // As the snapshot narrows it: no segment touches a point that is not finite, and
      // the run starts again at the next one.
      pen = false;
      continue;
    }
    End e0{{x0, y0}, {m.x(x0, y0), m.y(x0, y0)}}, e1{{x1, y1}, {m.x(x1, y1), m.y(x1, y1)}};
    if (!finite(e0.w[0], e0.w[1]) || !finite(e1.w[0], e1.w[1])) {  // beyond binary64 through the matrix
      pen = false;
      continue;
    }
    e0.code = outcode(e0.w[0], e0.w[1], half);
    e1.code = outcode(e1.w[0], e1.w[1], half);
    if (!clip_segment(m, half, e0, e1)) {
      pen = false;
      continue;
    }
    if (!pen || e0.cut) put(S::PathVerb::MoveTo, e0.p[0], e0.p[1]);
    put(S::PathVerb::LineTo, e1.p[0], e1.p[1]);
    pen = !e1.cut;
  }
  return out;
}

}  // namespace palladion::eval
