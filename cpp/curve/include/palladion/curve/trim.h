// Trim (C3 V2, composite AD8): the visible range [a, b] of a path, ahead of flattening.
//
// Proportion mode is Manim's VMobject.pointwise_become_partial: a and b are proportions of the
// path's curves (spline.h). ArcLength mode cuts the same way at fractions of the path's arc
// length. Fill and stroke both apply to the result, as they do to Manim's partial paths.
#pragma once
#include <optional>

#include "palladion/curve/spline.h"

namespace palladion::curve {

enum class TrimMode : std::uint8_t { Proportion = 0, ArcLength = 1 };

// A part of a spline, from <= to.
struct Span {
  CurvePos from, to;
};

// Lexicographic order of positions: by curve, then parameter.
bool operator<(const CurvePos& x, const CurvePos& y);

// Where `a` of the path lies: a proportion of curves, or a fraction of `lengths.total()`.
// `lengths` is read in ArcLength mode only. Requires at least one curve.
CurvePos position(const Spline& spline, const ArcLengths* lengths, double a, TrimMode mode);

// The span [a, b] names, or nothing when the trim is empty (b < a, or either is NaN). Requires
// at least one curve.
std::optional<Span> trim_span(const Spline& spline, const ArcLengths* lengths, double a, double b, TrimMode mode);

// The trimmed path: the path itself when a <= 0 and b >= 1 or it has no curve, as Manim's
// partial path is; empty when b < a or either is NaN. With a == b it is the one degenerate curve
// Manim's partial path holds, which a round cap draws as a dot.
PathD trim(const PathD& path, double a, double b, TrimMode mode);

}  // namespace palladion::curve
