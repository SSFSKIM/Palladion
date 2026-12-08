// Warp (C3 V2, composite AD8): a map of the plane applied to a path's geometry, ahead of
// flattening. The map is a callable; evaluating a clip's expression is the evaluator's.
//
// There is one handle rule, Manim's (VMobject.apply_function, which Homotopy and ApplyWave run at
// each progress and from which ApplyPointwiseFunction, ApplyMatrix and ApplyComplexFunction build
// the target they interpolate to):
// - Anchors are mapped.
// - Handles are carried: each is first pulled to a hundredth of its distance from its anchor
//   (Manim's pre_function_handle_to_anchor_scale_factor, fixed here), mapped with the anchors,
//   and pushed back out a hundredfold. A handle so follows the map's derivative at its anchor,
//   and tangents stay tangent. Under an affine map that is the map applied to the handle, up to
//   the rounding the hundredfold enlarges (warp_test.cpp measures it).
// - Every curve is a cubic in Manim, so lines and quadratics are raised to cubics first (as
//   manim_points raises them), and the line a close draws becomes a curve before the close: a
//   straight edge bends under a map that bends.
// - Subpaths are kept, and so is the count of curves that trim and dash address.
// With `smooth_handles`, the handles of each subpath are then recomputed from its mapped anchors
// by Manim's make_smooth (get_smooth_cubic_bezier_handle_points).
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

// The path warped. Throws std::invalid_argument for a path Spline::of refuses.
PathD warp(const PathD& path, const PointMap& map, bool smooth_handles);
PathD warp_batch(const PathD& path, const BatchMap& map, bool smooth_handles);

// The same on points in Manim's layout (four per cubic, x and y interleaved; shape_key.h): this
// is VMobject.apply_function exactly, and `smooth_handles` finds subpaths as Manim does, by
// curves that start where the last ended. A count of points that is not a multiple of four
// throws std::invalid_argument.
std::vector<double> warp_points(std::span<const double> manim_xy, const PointMap& map, bool smooth_handles);

// VMobject.make_smooth on points in Manim's layout: anchors stay, handles are recomputed so each
// subpath is smooth. Manim smooths a subpath as a closed curve only when its last anchor is
// within 1e-8 + 1e-5 * (the first anchor's coordinate) of the first on each axis, signed: a
// closed subpath that starts at a negative coordinate is smoothed as an open one. That is
// Manim's behaviour and is kept.
void make_smooth(std::vector<double>& manim_xy);

}  // namespace palladion::curve
