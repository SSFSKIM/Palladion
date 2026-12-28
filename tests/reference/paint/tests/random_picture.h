// Small pictures that nobody chose: seeded, with what is likely to go wrong in them often enough
// (points on the pixel grid, handles on their anchors, lines out and back, stops at one place).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "palladion/reference/picture.h"

namespace palladion::reference::testing {

// Under a sanitizer a picture takes some ten times as long, and a few of them reach the same code.
#if defined(__SANITIZE_ADDRESS__)
inline constexpr int kShare = 10;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
inline constexpr int kShare = 10;
#else
inline constexpr int kShare = 1;
#endif
#else
inline constexpr int kShare = 1;
#endif

/// The most that `n` values, by threes of a pixel, may lie from the means of 16 batches of points, in those means' own
/// errors: Student's t with 15 degrees of freedom has 1.07, the root of 15 / 13, and four deviations of what chance makes of that with so few.
inline double most_spread(long n) { return std::max(1.25, std::sqrt(1.15 + 7.4 * std::sqrt(3.0 / double(std::max(n, 1L))))); }

struct Wants {
  bool strokes = true, gradients = true, groups = true, blurs = false, images = false, nets = false, lit = false, edges = false, based = false, cast = false, widths = false, tilts = false, streaks = false, torn = false;
};
Picture random_picture(std::uint64_t seed, const Wants& wants);

}  // namespace palladion::reference::testing
