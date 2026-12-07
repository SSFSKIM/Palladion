// Warp (C3 V2, composite AD8): a map of the plane applied to a path's control points, ahead of
// flattening. The map is a callable; evaluating a clip's expression is the evaluator's.
//
// Three ways to carry a curve's handles, because Manim's own pointwise animations do not map
// them as they map anchors:
// - Mapped: every control point goes through the map, and verbs are kept as they are. This is
//   what the method Mobject.apply_matrix does, and it is exact for an affine map.
// - Carried: Manim's VMobject.apply_function, which Homotopy and ApplyWave run at each progress
//   and from which ApplyPointwiseFunction, ApplyMatrix and ApplyComplexFunction build the target
//   they then interpolate to. Each handle is first pulled to a hundredth of its distance from
//   its anchor, the points are mapped, and the handle is pushed back out a hundredfold, so a
//   handle follows the map's derivative at its anchor and tangents stay tangent. Every curve is
//   a cubic in Manim, so a line or a quadratic is raised to one (as manim_points does) and a
//   line that a close draws becomes a curve before the close: a straight edge bends under a map
//   that bends. Subpaths, and the count of curves trim and dash address, are kept.
// - Smooth: Carried, then Manim's make_smooth: the handles of each subpath are recomputed from
//   its mapped anchors (get_smooth_cubic_bezier_handle_points).
//
// Everything is IEEE float64 arithmetic, without contraction (root I3), given a map that is.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "palladion/curve/spline.h"

namespace palladion::curve {

using PointMap = std::function<std::array<double, 2>(double x, double y)>;
// The same map over many points at once, x and y interleaved, in place: what an evaluator that
// runs an expression over arrays supplies.
using BatchMap = std::function<void(std::span<double> xy)>;

enum class WarpHandles : std::uint8_t { Mapped = 0, Carried = 1, Smooth = 2 };

// The path warped. Throws std::invalid_argument for a path Spline::of refuses.
PathD warp(const PathD& path, const PointMap& map, WarpHandles handles);
PathD warp_batch(const PathD& path, const BatchMap& map, WarpHandles handles);

// The same on points in Manim's layout (four per cubic, x and y interleaved; shape_key.h), where
// Carried is VMobject.apply_function exactly and Smooth finds subpaths as Manim does, by curves
// that start where the last ended. A count of points that is not a multiple of four throws
// std::invalid_argument.
std::vector<double> warp_points(std::span<const double> manim_xy, const PointMap& map, WarpHandles handles);

// VMobject.make_smooth on points in Manim's layout: anchors stay, handles are recomputed so each
// subpath is smooth. Manim smooths a subpath as a closed curve only when its last anchor is
// within 1e-8 + 1e-5 * (the first anchor's coordinate) of the first on each axis, signed: a
// closed subpath that starts at a negative coordinate is smoothed as an open one. That is
// Manim's behaviour and is kept.
void make_smooth(std::vector<double>& manim_xy);

}  // namespace palladion::curve
