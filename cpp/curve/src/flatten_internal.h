// Shared by flatten.cpp and stroke.cpp.
#pragma once
#include <vector>

#include "palladion/curve/flatten.h"

namespace palladion::curve::detail {

// The points of a flattened curve (its start first, its end last) in the curve's own direction,
// computed in its canonical orientation. Replaces `out`. Throws as flatten() does.
void flatten_curve(const Point* cp, int npts, float tolerance, const Bounds* view, std::vector<Point>& out);

}  // namespace palladion::curve::detail
