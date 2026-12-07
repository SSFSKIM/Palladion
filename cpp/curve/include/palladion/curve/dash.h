// Dashing (C3 V2, composite AD8): a path cut into dashes ahead of flattening. The pattern is laid
// along the whole path; a trim then cuts what the dashes leave (trim.h).
//
// Two patterns:
// - Manim's DashedVMobject: `count` dashes, `ratio` of the length dashed, `offset` in periods.
//   An open path starts and ends with a dash; a closed one (its first and last points equal, as
//   Manim's is_closed has it) has as many voids as dashes, and a dash across its start is one
//   piece. With `equal_lengths` dashes are placed by arc length (exact, where Manim estimates it
//   from ten chords per curve), else by proportion of curves.
// - A general pattern of lengths in the path's units (C2's, as SVG's stroke-dasharray): on, off,
//   on, ... repeated (an odd count is repeated twice), started anew on each subpath at `offset`
//   into the pattern; a zero-length dash is a dot (drawn by round or square caps), at a contour's
//   ends too, and a closed contour painted across its start is one dash through it. A pattern
//   whose lengths sum to zero leaves the path whole.
#pragma once
#include <optional>
#include <span>
#include <vector>

#include "palladion/curve/trim.h"

namespace palladion::curve {

struct ManimDash {
  std::uint32_t count = 15;
  double ratio = 0.5;
  double offset = 0;
  bool equal_lengths = true;
};

struct DashPattern {
  std::vector<double> lengths;  // each finite and >= 0
  double offset = 0;
};

// One dash: its parts are drawn as one piece (two parts only across a closed path's start).
struct Dash {
  std::vector<Span> parts;
};

// Manim's is_closed: the path's first and last points (a trailing move's included) are equal
// within numpy.allclose(first, last, atol=1e-6).
bool is_closed(const Spline& spline);

// The dashes of a spline with at least one curve. `lengths` is read with equal_lengths (Manim)
// and always for a general pattern. A non-finite offset is 0. Throws std::invalid_argument for a
// non-finite ratio or a negative or non-finite length, std::length_error past 2^20 dashes.
std::vector<Dash> manim_dashes(const Spline& spline, const ArcLengths* lengths, const ManimDash& dash);
std::vector<Dash> pattern_dashes(const Spline& spline, const ArcLengths& lengths, const DashPattern& pattern);

// The dashes cut by `trim` (the whole path when null; an empty trim draws nothing and is the
// caller's to skip), appended to `out` as subpaths; a dash's parts stay one subpath where the cut
// leaves their joint.
void draw_dashes(const Spline& spline, std::span<const Dash> dashes, const Span* trim, PathD& out);

// Convenience: the dashed path.
PathD dash(const PathD& path, const ManimDash& dash);
PathD dash(const PathD& path, const DashPattern& pattern);

}  // namespace palladion::curve
