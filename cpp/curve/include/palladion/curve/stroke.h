// Stroke expansion: a stroked path becomes the outline of its stroke, filled with the non-zero
// rule (C1 K5; strokes reach Tier 0 as fills, FD9).
//
// The centre line is flattened within half the tolerance, and finer where needed so that the
// normal turns little enough between points for the offset at half the width to stay within the
// other half; every outline point of a curve lies on a true normal, and caps and joins are built
// on the true tangents. Arcs of round joins and caps are within half the tolerance. An open
// subpath's outline is one contour (left side, end cap, right side back, start cap), a closed
// one's two (each side as a loop). Every part winds the same way, so the non-zero fill of the
// outline is the union of the regions its normals sweep, the joins and the caps wherever they
// overlap; where a curve turns tighter than the half width, the region beyond the centre of
// curvature is wound the same way too. An inner join between lines is cut at the intersection of
// the two offset lines when it lies on both, and routed through the vertex otherwise. Vertices
// where two pieces meet with one tangent take a round join whatever the style says.
#pragma once
#include "palladion/curve/path.h"

namespace palladion::curve {

enum class Cap : uint8_t { Butt, Square, Round };
enum class Join : uint8_t { Miter, Round, Bevel };

struct StrokeStyle {
  float width = 1;
  Cap cap = Cap::Butt;
  Join join = Join::Miter;
  // SVG's: a miter join whose length over the width exceeds the limit is bevelled; below 1 is 1.
  float miter_limit = 4;
};

// The outline of `path` stroked with `style`, in the path's own units, made of lines only and
// within `tolerance` of the exact stroke. A subpath whose points all coincide draws a dot with
// round caps and an axis-aligned square with square caps, nothing with butt caps. Throws
// std::invalid_argument for a negative or non-finite width or a tolerance that is not positive,
// std::length_error for a curve that needs more than 2^22 segments, std::range_error for an
// outline that leaves float's range; every vertex it returns is finite.
Path stroke(const Path& path, const StrokeStyle& style, float tolerance);

}  // namespace palladion::curve
