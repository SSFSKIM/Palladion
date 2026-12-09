// The clip of a plotted curve to a box about the view (C3 V7, M2): curve_clip.h.
#include "palladion/eval/curve_clip.h"

#include <cmath>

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

/// Liang–Barsky: narrows [lo, hi] to the parameters of p0 + s (p1 - p0) on the side
/// `p s <= q` of one boundary; false when nothing is left (or a value is NaN).
bool narrow(double p, double q, double& lo, double& hi) {
  if (p == 0) return q >= 0;
  const double r = q / p;
  if (p < 0) {
    if (!(r <= hi)) return false;
    if (r > lo) lo = r;
  } else {
    if (!(r >= lo)) return false;
    if (r < hi) hi = r;
  }
  return true;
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
    const double wx0 = m.x(x0, y0), wy0 = m.y(x0, y0), wx1 = m.x(x1, y1), wy1 = m.y(x1, y1);
    const double dx = wx1 - wx0, dy = wy1 - wy0;
    double lo = 0, hi = 1;
    const bool kept = narrow(-dx, wx0 + half[0], lo, hi) && narrow(dx, half[0] - wx0, lo, hi) &&
                      narrow(-dy, wy0 + half[1], lo, hi) && narrow(dy, half[1] - wy0, lo, hi);
    if (!kept) {
      pen = false;
      continue;
    }
    if (!pen || lo > 0) {
      if (lo > 0)
        put(S::PathVerb::MoveTo, x0 + lo * (x1 - x0), y0 + lo * (y1 - y0));
      else
        put(S::PathVerb::MoveTo, x0, y0);
    }
    if (hi < 1) {
      put(S::PathVerb::LineTo, x0 + hi * (x1 - x0), y0 + hi * (y1 - y0));
      pen = false;
    } else {
      put(S::PathVerb::LineTo, x1, y1);
      pen = true;
    }
  }
  return out;
}

}  // namespace palladion::eval
