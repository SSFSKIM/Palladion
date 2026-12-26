// Two shapes made into one list of verbs and two arrays of points that fit it, which mix point by point (C3 AD8): what
// the build captures of a change of shape (eval/outline_capture.h).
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
#include <array>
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
  /// How many of the curves each pair of curves is, in order; empty where every pair is one.
  std::vector<std::uint32_t> pieces;
  /// The stroke's width at each point of either side, where one was given any; else empty.
  std::vector<double> source_widths, target_widths;
  friend bool operator==(const Aligned&, const Aligned&) = default;
};

// `source` and `target` in Manim's layout, their pieces where their curves were cut into shorter ones (package.fbs
// PathVerbs.pieces): how many of a side's curves, in order, each curve its author drew became, equal parts of its
// parameter; empty: every curve is the author's.
//
// The rules pair the curves the authors drew. A pair of which either was cut is then cut under Manim's rule into the
// fewest equal parts of its parameter that hold both sides' cuts, so that a proportion of the result counts pairs and
// runs evenly along each. The topology rule cuts by length wherever either side has an anchor or a cut. Without pieces
// the points are the rules' own, bit for bit.
//
// A count of points that is not a multiple of four throws std::invalid_argument, and so does a coordinate that is not
// finite under the Topology rule (Manim's rule carries what it is given, as Manim does), more than 8192 contours in
// either under the Topology rule, whose cost grows with the product of the two counts, and pieces that do not add up to
// the side's curves or run over the end of a subpath.
//
// A contour of the result is closed when both its sides end on their start, within Manim's
// tolerance for equal points (atol 1e-6 and rtol 1e-5 on each axis); a null side does. A curve
// after a contour's first is drawn from the end of the one before, as every renderer draws it,
// so the start Manim's layout repeats there is not in the result.
//
// `source_widths`, `target_widths`: the stroke's width at each of a side's points, as a share of the stroke's (package.fbs
// PathVerbs.widths), or nothing where it is even, which is 1 at each. They pair nothing: what cuts a curve cuts its widths
// by the same weights, and what comes out of a point, or goes into one, keeps the widths it has where it is a shape.
//
// `about`: how far out points lie, by which the tolerance grows, is measured from there: where the scene's origin is in the
// coordinates the sides are given in, which may be those of something far out itself.
Aligned align(std::span<const double> source, std::span<const double> target, MorphRule rule,
              std::span<const std::uint32_t> source_pieces = {}, std::span<const std::uint32_t> target_pieces = {},
              std::span<const double> source_widths = {}, std::span<const double> target_widths = {},
              std::array<double, 2> about = {});

// Manim's layout of a path drawn under aligned verbs (a mixture of the two sides, C3 AD15): a
// curve per Cubic, from the pen, a Move setting the pen and a Close dropped. It is the inverse of
// the result's layout above, so the points of a change of shape come back as Manim's transformed
// object holds them, padding included: Manim's object holds no closing curve, where
// manim_points (shape_key.h), reading an SVG path, adds one to a contour whose ends differ. A
// Line or a Quad (a trim of the drawn path can expose a closing edge as a line) is raised to a
// cubic as manim_points raises it. A segment before any Move, an unknown verb, or points that do
// not match the verbs throws std::invalid_argument. `widths`: as manim_points's.
std::vector<double> aligned_manim_points(const PathD& path, std::vector<double>* widths = nullptr);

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
