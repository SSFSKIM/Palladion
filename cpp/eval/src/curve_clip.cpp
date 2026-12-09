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
/// A coordinate that is not a number is beyond both of its axis's edges: it is never
/// inside, and two such ends share a side.
int outcode(double x, double y, const std::array<double, 2>& half) {
  return (!(x >= -half[0]) ? 1 : 0) | (!(x <= half[0]) ? 2 : 0) | (!(y >= -half[1]) ? 4 : 0) |
         (!(y <= half[1]) ? 8 : 0);
}

/// The spacing of doubles at x: the step to the next double away from zero.
double spacing(double x) {
  const double a = std::abs(x);
  return std::nextafter(a, std::numeric_limits<double>::infinity()) - a;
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

/// The cut, on the edge `bit`, of the segment whose end `o` lies beyond that edge and
/// whose end `i` does not: a point of the segment whose world image lies on the edge or
/// short of it. `E` and `F` are the segment's original ends on o's and on i's side (o
/// and i are those ends, or cuts an earlier round made of them). E lies beyond the edge
/// as o does (o lies between E and the crossing), and F does not (the two would share
/// the bit, and the segment was dropped).
std::array<double, 2> place(const Affine& m, const End& o, const End& i, const End& E, const End& F, int bit,
                            const std::array<double, 2>& half) {
  const int axis = bit < 4 ? 0 : 1;
  const double value = (bit == 1 || bit == 4) ? -half[std::size_t(axis)] : half[std::size_t(axis)];
  auto world = [&](const std::array<double, 2>& c) { return axis == 0 ? m.x(c[0], c[1]) : m.y(c[0], c[1]); };
  auto beyond = [&](double w) { return value < 0 ? w < value : w > value; };
  // Solved on the original segment, from its end nearer the edge along this axis: a cut
  // made of an earlier cut would carry that cut's rounding, which is the rounding of a
  // point where it was made (on a grazing edge, far from the box).
  std::array<double, 2> c = std::abs(value - E.w[std::size_t(axis)]) <= std::abs(F.w[std::size_t(axis)] - value)
                                ? cut(E.p.data(), E.w.data(), F.p.data(), F.w.data(), axis, value)
                                : cut(F.p.data(), F.w.data(), E.p.data(), E.w.data(), axis, value);
  // Where along the segment it falls is set by the ends' world images, rounded to their
  // doubles: one step more, solved from the cut itself toward the original end across
  // the edge from it, puts it on the edge to the rounding of the matrix product.
  const double w = world(c);
  if (w != value) {
    const double wc[2] = {m.x(c[0], c[1]), m.y(c[0], c[1])};
    c = beyond(w) ? cut(c.data(), wc, F.p.data(), F.w.data(), axis, value)
                  : cut(c.data(), wc, E.p.data(), E.w.data(), axis, value);
  }
  // The crossing lies between o and i. Where the solve puts it outside that span (a
  // chord so nearly along the edge that its ends' rounding moves the crossing anywhere
  // along it), the repair below starts from o and walks toward i instead.
  const std::size_t j = std::abs(i.p[0] - o.p[0]) >= std::abs(i.p[1] - o.p[1]) ? 0 : 1;
  if (!(c[j] >= std::min(o.p[j], i.p[j]) && c[j] <= std::max(o.p[j], i.p[j]))) c = o.p;
  // A point of the chord between o and i lies beyond no edge that both lie short of, so
  // the cut may lie beyond only the edges o still is (bar this one) or i is. Where its
  // image is beyond more (this edge, or, near a corner, the other axis's edge by the
  // rounding of its local doubles), the rounds would undo each other's cuts; it is
  // repaired instead.
  const int allowed = (o.code & ~bit) | i.code;
  auto bad = [&](const std::array<double, 2>& q) {
    return beyond(world(q)) || (outcode(m.x(q[0], q[1]), m.y(q[0], q[1]), half) & ~allowed) != 0;
  };
  if (!bad(c)) return c;
  // Its image lies beyond by the rounding of its local doubles through the matrix (local
  // doubles coarser than the edge there: a curve far from its node's origin, or a shear
  // that a step of both coordinates leaves unmoved). The repair moves along the chord
  // toward `i`: by a step in the parameter, c + s (i - c), that starts at about one
  // double of c and doubles while the image is still beyond. The image of a point of the
  // chord is affine in s, and i's own image (s = 1, from which i's code was taken) lies
  // beyond none of those edges, so a step crosses them; the first that does is at most
  // twice the crossing's, so it passes an edge by no more than c lay beyond it, or by the
  // first step's image. `i` is the segment's other end, or the cut an earlier round made
  // of it; either way it is not beyond this edge (an end beyond the same edge shares the
  // bit, and the segment was dropped), so the same holds where `i` lies outside the box
  // across another edge: the other cut, or the far end, is where the repair heads.
  const double span[2] = {i.p[0] - c[0], i.p[1] - c[1]};  // finite: c and i lie on the segment
  const double reach = std::max(std::abs(span[0]), std::abs(span[1]));
  double s = std::max(std::max(spacing(c[0]), spacing(c[1])) / reach, std::numeric_limits<double>::denorm_min());
  for (; s < 1; s *= 2) {
    const std::array<double, 2> q = {std::fma(s, span[0], c[0]), std::fma(s, span[1], c[1])};
    if (!bad(q)) return q;
  }
  return i.p;  // the doubling reached the end: s >= 1 is i itself
}

/// Cohen–Sutherland on world images: every decision (both in, both beyond one edge,
/// which edge an end is cut on) is an exact comparison of world coordinates; arithmetic
/// only places a cut, on an edge that separates the two ends. False when nothing of
/// the segment lies in the box. Each round puts one end short of one edge it lay beyond,
/// and beyond no edge that neither end lay beyond (`place`); the sweep's segments settle
/// in four rounds at most (curve_clip_test). A segment still unsettled after kRounds
/// would be treated as lying outside: nothing of it written, the run starting again
/// after it.
constexpr int kRounds = 8;

bool clip_segment(const Affine& m, const std::array<double, 2>& half, End& e0, End& e1, int& rounds) {
  const End a = e0, b = e1;  // the original ends: every cut is solved on them
  for (rounds = 0; rounds < kRounds; ++rounds) {
    if (!(e0.code | e1.code)) return true;
    if (e0.code & e1.code) return false;
    End& o = e0.code ? e0 : e1;
    const End& i = e0.code ? e1 : e0;
    const int bit = o.code & -o.code;  // its first edge beyond, which `i` is not beyond
    o.p = e0.code ? place(m, o, i, a, b, bit, half) : place(m, o, i, b, a, bit, half);
    o.w = {m.x(o.p[0], o.p[1]), m.y(o.p[0], o.p[1])};
    o.code = outcode(o.w[0], o.w[1], half);
    o.cut = true;
  }
  return !(e0.code | e1.code);  // the cap: a segment still outside is dropped
}

}  // namespace

std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size) {
  const bool ok = frame_size[0] > 0 && std::isfinite(frame_size[0]) && frame_size[1] > 0 && std::isfinite(frame_size[1]);
  const double w = ok ? frame_size[0] : 8.0 * 16 / 9, h = ok ? frame_size[1] : 8.0;
  return {kBoxFrames * w, kBoxFrames * h};
}

std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half, CurveClipStats* stats) {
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
    if (!finite(e0.w[0], e0.w[1]) || !finite(e1.w[0], e1.w[1]) || !finite(x1 - x0, y1 - y0)) {
      // Beyond binary64 through the matrix, or ends farther apart than a double holds:
      // no point of it can be placed, so it is dropped as an end that is not finite is.
      pen = false;
      continue;
    }
    e0.code = outcode(e0.w[0], e0.w[1], half);
    e1.code = outcode(e1.w[0], e1.w[1], half);
    int rounds = 0;
    const bool kept = clip_segment(m, half, e0, e1, rounds);
    if (stats) stats->max_rounds = std::max(stats->max_rounds, rounds);
    if (!kept) {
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
