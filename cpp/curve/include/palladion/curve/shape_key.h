// The shape key (C3 V2, composite AD8): Manim's TransformMatchingShapes key, the one C++
// implementation of it (C1's condition). K9's `measure` calls it for each glyph with the item's
// transform under the linear part of the base transform the request names; Python computes the
// same key for the control points it holds (the canonical form below).
//
// Canonical form, for points P_0..P_{n-1} in Manim's layout (four control points per curve, x and
// y; z is zero in 2D and plays no part), every step IEEE float64 in this order:
//   1. c = (min + max) / 2 per axis over the anchors (points 4k and 4k + 3), and every point
//      becomes P + (-c)  (Mobject.center over VMobject's anchors).
//   2. h = max(y) - min(y) over all points and k = 1.0 / h. If h != 0 and k is finite: c2 = the
//      anchors' centre again as in 1, and every point becomes (k * (P - c2)) + c2 (set(height=1)
//      about the centre). Otherwise the points stay as step 1 left them: a shape of zero height
//      (a horizontal line) is not scaled, as Manim's rescale_to_fit returns at zero length, and
//      neither is one so flat that 1 / h overflows, where Manim's own points turn to NaN.
//   3. q = rint(1000 * v) + 0.0 for each coordinate v (round half to even, as numpy.round(points,
//      3) decides, kept as a float64 so no range is excluded; + 0.0 turns -0 into 0, as Manim's
//      key does).
//   4. The key is SHA-256 of the q as float64 little-endian, x then y per point, in point order.
// Every input coordinate is finite, and so is every point step 1 centres (std::invalid_argument
// otherwise: coordinates near float64's limit whose centre overflows), so no NaN reaches the
// bytes; a value step 2 overflows is +-inf, whose encoding is unique. An empty point list hashes
// the empty string.
//
// A path's Manim points (manim_points) are what Manim's SVG import builds for it: a line is a
// cubic with handles (2s + e) / 3 and (s + 2e) / 3, a quadratic is raised to a cubic with handles
// (s + 2c) / 3 and (2c + e) / 3, and a close adds a line to the subpath's start when the current
// point is more than 1e-4 from it.
#pragma once
#include <array>
#include <span>
#include <string>
#include <vector>

#include "palladion/curve/spline.h"

namespace palladion::curve {

using ShapeKey = std::array<std::uint8_t, 32>;

// `pieces`, where the path's curves were cut into shorter ones: its (spline.h Spline::of), and on return those of the
// curves returned: a curve a close adds is one more, by itself. `widths`: for a path that carries a stroke's width at each
// point (Number::Width, and no other), theirs at each point returned, appended.
std::vector<double> manim_points(const PathD& path, std::vector<std::uint32_t>* pieces = nullptr,
                                 std::vector<double>* widths = nullptr);
// Points in Manim's layout, x and y interleaved; a count of points that is not a multiple of
// four throws std::invalid_argument.
ShapeKey shape_key(std::span<const double> manim_xy);
// The key of `outline` drawn under `transform` (its Manim points, transformed, then keyed).
ShapeKey shape_key(const PathD& outline, const AffineD& transform);
std::string to_hex(const ShapeKey& key);

// SHA-256 (FIPS 180-4), for the key.
std::array<std::uint8_t, 32> sha256(std::span<const std::uint8_t> bytes);

}  // namespace palladion::curve
