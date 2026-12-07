// Morph alignment (C3 V2, composite AD8): two shapes' control points made into arrays of equal
// length that interpolate point by point. The build's morph stage bakes the two arrays; the
// evaluator interpolates them by a progress and draws the result.
//
// Points are in Manim's layout throughout (shape_key.h): four control points per cubic, x and y
// interleaved, a subpath being a run of curves each starting where the last ended.
//
// Two rules stand behind align():
// - Manim: VMobject.align_points of Manim Community 0.20.1, with its arithmetic. Subpaths are
//   paired by their order; the shorter of a pair has its curves subdivided, evenly by index,
//   until both hold as many; a subpath with no partner meets a null subpath, every point of it
//   the last point of the other shape's last subpath. Two shapes that already hold as many
//   points are returned as they are, whatever their subpaths (Manim's shortcut).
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

struct Aligned {
  std::vector<double> source, target;  // equal sizes
  friend bool operator==(const Aligned&, const Aligned&) = default;
};

// `source` and `target` in Manim's layout. A count of points that is not a multiple of four
// throws std::invalid_argument, and so does a coordinate that is not finite under the Topology
// rule (Manim's rule carries what it is given, as Manim does).
Aligned align(std::span<const double> source, std::span<const double> target, MorphRule rule);

// The aligned points at progress t along Manim's straight path: (1 - t) * source + t * target
// for each coordinate, which is the source at 0 and the target at 1 exactly.
std::vector<double> morph_points(const Aligned& aligned, double t);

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
// 1e-5 on each axis. A morph is drawn through it at every progress, so contours that the
// alignment keeps apart stay separate subpaths and one that collapses to a point stays in.
PathD path_of_manim_points(std::span<const double> manim_xy);

}  // namespace palladion::curve
