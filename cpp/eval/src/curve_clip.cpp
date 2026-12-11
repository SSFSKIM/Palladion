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

/// Whether float32, which the snapshot narrows a path's local points to, holds (x, y):
/// below the midpoint between float32's largest value and 2^128, which rounds to infinity.
bool f32(double x, double y) {
  constexpr double kLimit = 0x1.ffffffp127;
  return std::abs(x) < kLimit && std::abs(y) < kLimit;
}

/// How many half extents from the box's centre, on an axis, a world image lies past
/// which its end is far: a segment that needs cutting with both ends far is not drawn
/// (curve_clip.h). A cut solved from an end r half extents out is held to about 2^-52 r
/// units, so the ratio, not the size, sets the bound. A power of two, so r h is exact.
constexpr double kFarRatio = 0x1p48;
bool far(double x, double y, const std::array<double, 2>& half) {
  return !(std::abs(x) <= kFarRatio * half[0] && std::abs(y) <= kFarRatio * half[1]);
}

/// Past 2^1016 half extents an end is beyond what a cut's parameter holds: solved from the
/// nearer end, a parameter is about that end's ratio over this one's, which can then fall
/// into a double's subnormal range, where it loses its bits. Only a box with a half
/// extent under 2^8 can see such an end (an image is under 2^1024); a segment with one is
/// not drawn (curve_clip.h).
constexpr double kExtremeRatio = 0x1p1016;
bool extreme(double x, double y, const std::array<double, 2>& half) {
  return !(std::abs(x) <= kExtremeRatio * half[0] && std::abs(y) <= kExtremeRatio * half[1]);
}

/// The box grown by 2^-10 of its half extents: a segment with a cut whose binary64 world
/// image, taken as the outcodes take it, lies beyond is not written, so every written
/// point lies in it by construction (curve_clip.h: over the ordinary range the largest
/// written image measured is 1 + 8.7e-5 half extents, and nothing there is dropped).
constexpr double kGrown = 1 + 0x1p-10;
bool within_grown(const Affine& m, const std::array<double, 2>& p, const std::array<double, 2>& half) {
  return std::abs(m.x(p[0], p[1])) <= kGrown * half[0] && std::abs(m.y(p[0], p[1])) <= kGrown * half[1];
}

/// Cohen–Sutherland's outcode of a world point: which of the box's four edges it lies
/// beyond, by exact comparisons (1: x < -half, 2: x > half, 4: y < -half, 8: y > half).
/// A coordinate that is not a number is beyond both of its axis's edges: it is never
/// inside, and two such ends share a side.
int outcode(double x, double y, const std::array<double, 2>& half) {
  return (!(x >= -half[0]) ? 1 : 0) | (!(x <= half[0]) ? 2 : 0) | (!(y >= -half[1]) ? 4 : 0) |
         (!(y <= half[1]) ? 8 : 0);
}

/// A double-double, hi + lo (about 106 bits): the arithmetic that places a cut.
struct DD {
  double hi = 0, lo = 0;
};

DD two_sum(double a, double b) {
  const double s = a + b, bb = s - a;
  return {s, (a - (s - bb)) + (b - bb)};
}
DD add(DD a, DD b) {
  const DD s = two_sum(a.hi, b.hi);
  return two_sum(s.hi, s.lo + a.lo + b.lo);
}
DD sub(DD a, DD b) { return add(a, {-b.hi, -b.lo}); }
DD prod(double a, double b) {
  const double p = a * b;
  return {p, std::fma(a, b, -p)};
}
DD mul(DD a, double b) {
  const double p = a.hi * b;
  return two_sum(p, std::fma(a.hi, b, -p) + a.lo * b);
}
DD div(DD a, DD b) {
  const double q1 = a.hi / b.hi;
  const DD r = sub(a, add(mul({b.hi, 0}, q1), mul({b.lo, 0}, q1)));
  return two_sum(q1, r.hi / b.hi);
}
bool less(DD a, DD b) {
  const DD d = sub(a, b);
  return d.hi + d.lo < 0;
}

/// The image of local (x, y) on world axis `axis`, to about 2^-104 of its largest term:
/// each product split exactly by a fused multiply-add.
DD image(const Affine& m, int axis, double x, double y) {
  return axis == 0 ? add(add(prod(m.a, x), prod(m.c, y)), {m.e, 0}) : add(add(prod(m.b, x), prod(m.d, y)), {m.f, 0});
}

/// A point of the segment a -> b, as a parameter from the end it was solved from: `p`
/// from a where !from_b, from b otherwise (the point a + p (b - a), or b + p (a - b)).
/// Kept from its own end, a parameter of 1e-145 keeps its own 106 bits, which 1 - p
/// would not.
struct Param {
  bool from_b = false;
  DD p;
};

/// Whether x lies before y along a -> b.
bool before(const Param& x, const Param& y) {
  if (x.from_b == y.from_b) return x.from_b ? less(y.p, x.p) : less(x.p, y.p);
  const DD sum = add(x.p, y.p);  // x from a, y from b: x < 1 - y; or the other way round
  return x.from_b ? less({1, 0}, sum) : less(sum, {1, 0});
}

/// The point at `t`: its end plus t.p times (the other end - its end), with that
/// difference exact (a two-sum) and the first product fused with the add, so it lies on
/// the segment to the rounding of a point of its own size.
std::array<double, 2> at(const std::array<double, 2>& a, const std::array<double, 2>& b, const Param& t) {
  const std::array<double, 2>& base = t.from_b ? b : a;
  const std::array<double, 2>& other = t.from_b ? a : b;
  std::array<double, 2> out;
  for (std::size_t k = 0; k < 2; ++k) {
    const DD span = two_sum(other[k], -base[k]);
    out[k] = std::fma(t.p.hi, span.hi, base[k]) + (t.p.lo * span.hi + t.p.hi * span.lo);
  }
  return out;
}

/// The part of the segment a -> b in the box, as the points [t_in, t_out] of its ends
/// along it (Liang–Barsky): each edge's crossing solved once, on the original ends'
/// images in double-double, from the end nearer that edge; the last entering and the
/// first leaving crossing kept. An end whose outcode is 0 is kept as it is, whatever the
/// double-double image says of it. False where they cross and no end is in the box:
/// nothing of the segment lies in it.
bool span_in_box(const Affine& m, const std::array<double, 2>& half, const std::array<double, 2>& a,
                 const std::array<double, 2>& b, int code_a, int code_b, Param& t_in, Param& t_out) {
  const Param start{false, {0, 0}}, end{true, {0, 0}};
  t_in = start, t_out = end;
  for (int k = 0; k < 2; ++k) {
    const DD ia = image(m, k, a[0], a[1]), ib = image(m, k, b[0], b[1]), d = sub(ib, ia);
    const double h = half[std::size_t(k)];
    if (d.hi == 0) {  // parallel to this axis's edges: in the box on this axis wholly, or not at all
      if (!less(ia, {-h, 0}) && !less({h, 0}, ia)) continue;
      if (!code_a) return t_in = t_out = start, true;  // only an end the outcodes put in the box
      if (!code_b) return t_in = t_out = end, true;
      return false;
    }
    // The crossing of the edge at `v`, solved from the end nearer it: that end's image is
    // held to the rounding of its own terms, where the far end's (1e300 out) is held only
    // to 2^-104 of its own.
    auto at_edge = [&](double v) {
      const DD na = sub({v, 0}, ia), nb = sub({v, 0}, ib);
      return std::abs(na.hi) <= std::abs(nb.hi) ? Param{false, div(na, d)} : Param{true, div(nb, {-d.hi, -d.lo})};
    };
    Param enter = at_edge(-h), leave = at_edge(h);
    if (before(leave, enter)) std::swap(enter, leave);
    if (code_a && before(t_in, enter)) t_in = enter;
    if (code_b && before(leave, t_out)) t_out = leave;
  }
  // An end the outcodes put in the box is drawn even where its exact image lies outside
  // (by its image's rounding): the interval is kept to reach it.
  if (!code_a && before(t_out, t_in)) t_out = t_in;
  if (!code_b && before(t_out, t_in)) t_in = t_out;
  return !before(t_out, t_in);
}

}  // namespace

std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size) {
  return curve_clip_half_extents(frame_size, 0);
}

std::array<double, 2> curve_clip_half_extents(const std::array<double, 2>& frame_size, double reach) {
  // A frame size the snapshot writes as a finite float32, as f32 decides it; a reach no
  // larger than the largest the writer can emit (a width and a miter limit of float32's
  // largest). So no half extent exceeds about 2^256 (curve_clip.h).
  const bool ok = frame_size[0] > 0 && f32(frame_size[0], frame_size[1]) && frame_size[1] > 0;
  const double w = ok ? frame_size[0] : 8.0 * 16 / 9, h = ok ? frame_size[1] : 8.0;
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  constexpr double kMaxReach = kFloatMax / 2 * kFloatMax;
  if (!(reach > 0)) return {kBoxFrames * w, kBoxFrames * h};  // NaN included
  const double r = std::min(reach, kMaxReach);
  return {std::max(kBoxFrames * w, w / 2 + r), std::max(kBoxFrames * h, h / 2 + r)};
}

std::shared_ptr<const EvaluatedPath> clip_curve(const std::shared_ptr<const EvaluatedPath>& path,
                                                const Bounds& local_bounds, const Mat4& world,
                                                const std::array<double, 2>& half, std::size_t* grown_box_drops) {
  if (!path || !path->complete || local_bounds.empty()) return path;
  const Affine m(world);
  // Wholly inside, in constant time (a static plot in view, every frame): an affine map
  // takes the box of the points into the parallelogram of its corners' images, which
  // holds every image.
  // Its points float32 holds, as the snapshot narrows them.
  bool all_in = f32(local_bounds.min[0], local_bounds.min[1]) && f32(local_bounds.max[0], local_bounds.max[1]);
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
      if (alone && inside(m.x(x1, y1), m.y(x1, y1), half) && f32(x1, y1)) put(S::PathVerb::MoveTo, x1, y1);
      continue;
    }
    const double x0 = pts[2 * i - 2], y0 = pts[2 * i - 1];
    if (!finite(x0, y0) || !finite(x1, y1)) {
      // As the snapshot narrows it: no segment touches a point that is not finite, and
      // the run starts again at the next one.
      pen = false;
      continue;
    }
    if (!finite(m.x(x0, y0), m.y(x0, y0)) || !finite(m.x(x1, y1), m.y(x1, y1)) || !finite(x1 - x0, y1 - y0)) {
      // Beyond binary64 through the matrix, or ends farther apart than a double holds:
      // no point of it can be placed, so it is dropped as an end that is not finite is.
      pen = false;
      continue;
    }
    const int c0 = outcode(m.x(x0, y0), m.y(x0, y0), half), c1 = outcode(m.x(x1, y1), m.y(x1, y1), half);
    if ((c0 & c1) || (far(m.x(x0, y0), m.y(x0, y0), half) && far(m.x(x1, y1), m.y(x1, y1), half)) ||
        extreme(m.x(x0, y0), m.y(x0, y0), half) || extreme(m.x(x1, y1), m.y(x1, y1), half)) {
      // Both beyond one edge: nothing of it is in the box. Both ends far: a cut solved
      // from an end that far is held only to 2^-104 of its size, which can exceed the
      // bound, so it is not placed. An end extreme: a cut's parameter would lose bits.
      pen = false;
      continue;
    }
    const std::array<double, 2> a{x0, y0}, b{x1, y1};
    Param t_in, t_out;
    if ((c0 | c1) && !span_in_box(m, half, a, b, c0, c1, t_in, t_out)) {
      pen = false;
      continue;
    }
    const std::array<double, 2> p0 = c0 ? at(a, b, t_in) : a, p1 = c1 ? at(a, b, t_out) : b;
    if (!f32(p0[0], p0[1]) || !f32(p1[0], p1[1])) {
      // A point float32 cannot hold (a node whose local coordinates are enormous under a
      // tiny scale): the snapshot would leave the segment out, so it is not written.
      pen = false;
      continue;
    }
    if ((c0 && !within_grown(m, p0, half)) || (c1 && !within_grown(m, p1, half))) {
      // A cut whose image the arithmetic put beyond the grown box (where an image's terms
      // cancel, the decision on rounded images or the combination's error relative to the
      // local ends, through the matrix): not written, and the run ends here.
      if (grown_box_drops) ++*grown_box_drops;
      pen = false;
      continue;
    }
    if (!pen || c0) put(S::PathVerb::MoveTo, p0[0], p0[1]);
    put(S::PathVerb::LineTo, p1[0], p1[1]);
    pen = !c1;
  }
  return out;
}

EvaluatedPath view_cut(const EvaluatedPath& path, const Mat4&, const std::array<double, 2>&, ViewCut, ViewCutStats*) {
  return path;  // K5.d: not written yet (the failing tests come first)
}

}  // namespace palladion::eval
