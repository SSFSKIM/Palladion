// Small pictures that nobody chose: seeded, with what is likely to go wrong in them often enough
// (points on the pixel grid, handles on their anchors, lines out and back, stops at one place).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "palladion/reference/picture.h"

namespace palladion::reference::testing {

/// The most that `n` values, by threes of a pixel, may lie from the means of 16 batches of points, in those means' own
/// errors: Student's t with 15 degrees of freedom has 1.07, the root of 15 / 13, and four deviations of what chance makes of that with so few.
inline double most_spread(long n) { return std::max(1.25, std::sqrt(1.15 + 7.4 * std::sqrt(3.0 / double(std::max(n, 1L))))); }

struct Wants {
  bool strokes = true, gradients = true, groups = true, blurs = false, images = false;
};
Picture random_picture(std::uint64_t seed, const Wants& wants);

}  // namespace palladion::reference::testing
