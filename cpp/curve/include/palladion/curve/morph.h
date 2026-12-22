// Morph alignment (C3 V2, composite AD8): two shapes made into one list of verbs and two arrays
// of points that fit it, which interpolate point by point. The build's morph stage bakes the
// three; the evaluator interpolates the points by a progress and draws them under the verbs.
//
// The shapes come in Manim's layout (shape_key.h): four control points per cubic, x and y
// interleaved, a subpath being a run of curves each starting where the last ended. The result is
// in a path's layout (spline.h): a Move at each contour's start, a Cubic per curve, a Close on a
// closed contour. Its contours are stated, not read back from the points, so two of them never
// become one subpath because their points come to coincide on the way.
//
// Two rules stand behind align():
// - Manim: VMobject.align_points of Manim Community 0.20.1, with its arithmetic. Subpaths are
//   paired by their order; the shorter of a pair has its curves subdivided, evenly by index,
//   until both hold as many; a subpath with no partner meets a null subpath, every point of it
//   the last point of the other shape's last subpath. Each pair is a contour of the result. Two
//   shapes that already hold as many points are taken curve for curve as they are (Manim's
//   shortcut), and a contour starts wherever a subpath of either does.
// - Topology: the opt-in rule for shapes of different topology (the bar taken from C2), which
//   keeps contours from crossing while they morph; morph.cpp states it.
//
// Everything is IEEE float64 arithmetic and square roots, without contraction (root I3).
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/curve/spline.h"

namespace palladion::curve {

enum class MorphRule : std::uint8_t { Manim = 0, Topology = 1 };

// What Manim's renderer would read differently (Camera.set_cairo_context_path reads the
// subpaths back from the interpolated points at every progress, and closes one whose ends are
// then equal): two contours whose points coincide on the way stay two here; a null subpath is
// its own contour at the end where it is a point, not more curves of the subpath before it; and
// a contour is closed throughout or not at all.
struct Aligned {
  std::vector<std::uint8_t> verbs;     // Verb values: Move, Cubic..., and Close on a closed contour
  std::vector<double> source, target;  // x, y per point as the verbs take them; equal sizes
  friend bool operator==(const Aligned&, const Aligned&) = default;
};

// `source` and `target` in Manim's layout. A count of points that is not a multiple of four
// throws std::invalid_argument, and so does a coordinate that is not finite under the Topology
// rule (Manim's rule carries what it is given, as Manim does), and more than 8192 contours in either
// under the Topology rule, whose cost grows with the product of the two counts.
//
// A contour of the result is closed when both its sides end on their start, within Manim's
// tolerance for equal points (atol 1e-6 and rtol 1e-5 on each axis); a null side does. A curve
// after a contour's first is drawn from the end of the one before, as every renderer draws it,
// so the start Manim's layout repeats there is not in the result.
Aligned align(std::span<const double> source, std::span<const double> target, MorphRule rule);

// The aligned points at progress t along Manim's straight path: (1 - t) * source + t * target
// for each coordinate, which is the source at 0 and the target at 1 exactly. With the aligned
// verbs they are the path at t.
std::vector<double> morph_points(const Aligned& aligned, double t);

// Manim's layout of a path drawn under aligned verbs (a morph's at some progress, C3 AD15): a
// curve per Cubic, from the pen, a Move setting the pen and a Close dropped. It is the inverse of
// the result's layout above, so a morph's points at a progress come back as Manim's transformed
// object holds them, padding included: Manim's object holds no closing curve, where
// manim_points (shape_key.h), reading an SVG path, adds one to a contour whose ends differ. A
// Line or a Quad (a trim of the drawn path can expose a closing edge as a line) is raised to a
// cubic as manim_points raises it. A segment before any Move, an unknown verb, or points that do
// not match the verbs throws std::invalid_argument.
std::vector<double> aligned_manim_points(const PathD& path);

// The turn a -> b -> c of three points (x, y each): +1 counter-clockwise, -1 clockwise, 0 when
// they lie on one line. The sign is that of the determinant in real arithmetic: a floating-point
// filter decides where it can, and otherwise the points are scaled by a power of two to unit
// size and the determinant is summed exactly from error-free products. That is exact whenever
// every coordinate that is not zero is within a factor of 2^480 of the largest in magnitude,
// wherever in the range of doubles they lie; a product of two coordinates smaller than that
// beside the largest can fall below the doubles and be lost. Coordinates that are not finite
// give 0.
int orientation(const double* a, const double* b, const double* c);

// The path Manim's renderer draws for points in its layout (Camera.set_cairo_context_path): a
// move wherever a curve does not start at the previous curve's end, a cubic per curve, and a
// close on a subpath whose first and last points are equal; equal is within atol 1e-6 and rtol
// 1e-5 on each axis. It is how a shape that is not morphing is read; a morph is drawn under its
// aligned verbs.
PathD path_of_manim_points(std::span<const double> manim_xy);

}  // namespace palladion::curve
