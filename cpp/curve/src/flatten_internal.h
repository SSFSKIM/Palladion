// Shared by flatten.cpp and stroke.cpp.
#pragma once
#include "palladion/curve/path.h"

namespace palladion::curve {

inline constexpr int kMaxCurveSteps = 4096;

namespace detail {
// Writes the n + 1 points of a flattened curve (n = curve_steps, at most kMaxCurveSteps) in the
// curve's own direction, computed in its canonical orientation; returns n.
int flatten_curve(const Point* cp, int npts, float tolerance, Point* out);
}  // namespace detail

}  // namespace palladion::curve
