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

/// Where a segment starting at world coordinate `w0` and moving by `d` enters and
/// leaves the slab |w| <= h, as parameters along it; false when it lies outside.
bool slab(double w0, double d, double h, double& enter, double& leave) {
  if (d == 0) {
    enter = -std::numeric_limits<double>::infinity();
    leave = std::numeric_limits<double>::infinity();
    return w0 >= -h && w0 <= h;
  }
  const double a = (-h - w0) / d, b = (h - w0) / d;
  enter = d > 0 ? a : b;
  leave = d > 0 ? b : a;
  return true;
}

/// The local point where the segment from local `a` (world `wa`) to local `b` (world
/// `wb`) meets the world line `w[axis] = value`, `a` being the end nearer the crossing.
///
/// Why it is formed so: a chord can be far longer than the box (a pole's ends lie
/// 1e8 to 1e20 units out), and then the crossing's parameter along it differs from
/// its neighbour's, or from 1/2, by less than a double resolves: the two cuts of a
/// chord across the whole box would round to one point. So the parameter from the
/// nearer end is carried as an unevaluated sum hi + lo (the numerator's rounding
/// error by a two-sum, the quotient's by a fused multiply-add), and the point is
/// a + hi (b - a) + lo (b - a), its first product fused with the add: the cut is then
/// as exact as the chord's own world coordinates, binary64 throughout and in a fixed
/// order, with no inverse of the matrix.
std::array<double, 2> cut(const double a[2], const double wa[2], const double b[2], const double wb[2], int axis,
                          double value) {
  // value - wa[axis] exactly, as n + n_err (Knuth's two-sum).
  const double u = value, w = -wa[axis];
  const double n = u + w;
  const double wv = n - u;
  const double n_err = (u - (n - wv)) + (w - wv);
  const double d = wb[axis] - wa[axis];
  const double hi = n / d;
  const double lo = (std::fma(-hi, d, n) + n_err) / d;
  std::array<double, 2> out;
  for (int k = 0; k < 2; ++k) {
    const double span = b[k] - a[k];
    out[std::size_t(k)] = std::fma(hi, span, a[k]) + lo * span;
  }
  return out;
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
  for (std::uint8_t v : path->verbs)  // open polylines only: anything else passes as it is
    if (v != std::uint8_t(S::PathVerb::MoveTo) && v != std::uint8_t(S::PathVerb::LineTo)) return path;
  const Affine m(world);
  // Wholly inside: an affine map takes the box of the points into the parallelogram of
  // its corners' images, which holds every image.
  bool all_in = true;
  for (double x : {local_bounds.min[0], local_bounds.max[0]})
    for (double y : {local_bounds.min[1], local_bounds.max[1]}) all_in = all_in && inside(m.x(x, y), m.y(x, y), half);
  if (all_in) return path;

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
    const double p0[2] = {x0, y0}, p1[2] = {x1, y1};
    const double w0[2] = {m.x(x0, y0), m.y(x0, y0)}, w1[2] = {m.x(x1, y1), m.y(x1, y1)};
    if (!finite(w0[0], w0[1]) || !finite(w1[0], w1[1])) {  // beyond binary64 through the matrix
      pen = false;
      continue;
    }
    const double d[2] = {w1[0] - w0[0], w1[1] - w0[1]};
    double enter[2], leave[2];
    // Liang–Barsky: the part of the segment in both slabs.
    if (!slab(w0[0], d[0], half[0], enter[0], leave[0]) || !slab(w0[1], d[1], half[1], enter[1], leave[1])) {
      pen = false;
      continue;
    }
    const double lo = std::max({0.0, enter[0], enter[1]}), hi = std::min({1.0, leave[0], leave[1]});
    if (!(lo <= hi)) {
      pen = false;
      continue;
    }
    // The cut where the segment crosses the edge whose parameter is `s` (`at` holds each
    // axis's), solved from the end nearer it. Near a corner two parameters can round
    // alike, the later one not the larger: a cut that lands off the box along the other
    // axis was made on the wrong edge, and the other axis's edge is taken.
    auto crossing = [&](double s, const double at[2], bool entering) {
      auto on_edge = [&](int axis) {
        const bool high = (d[axis] > 0) != entering;
        const double value = high ? half[std::size_t(axis)] : -half[std::size_t(axis)];
        return s <= 0.5 ? cut(p0, w0, p1, w1, axis, value) : cut(p1, w1, p0, w0, axis, value);
      };
      const int axis = at[0] == s ? 0 : 1, other = 1 - axis;
      std::array<double, 2> c = on_edge(axis);
      const double w = other == 0 ? m.x(c[0], c[1]) : m.y(c[0], c[1]);
      if (d[other] != 0 && !(std::abs(w) <= half[std::size_t(other)] * (1 + 0x1p-20))) c = on_edge(other);
      return c;
    };
    if (!pen || lo > 0) {
      if (lo > 0) {
        const auto c = crossing(lo, enter, true);
        put(S::PathVerb::MoveTo, c[0], c[1]);
      } else {
        put(S::PathVerb::MoveTo, x0, y0);
      }
    }
    if (hi < 1) {
      const auto c = crossing(hi, leave, false);
      put(S::PathVerb::LineTo, c[0], c[1]);
      pen = false;
    } else {
      put(S::PathVerb::LineTo, x1, y1);
      pen = true;
    }
  }
  return out;
}

}  // namespace palladion::eval
