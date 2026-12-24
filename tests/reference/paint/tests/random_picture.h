// Small pictures that nobody chose: seeded, with what is likely to go wrong in them often enough
// (points on the pixel grid, handles on their anchors, lines out and back, stops at one place).
#pragma once
#include <cstdint>

#include "palladion/reference/picture.h"

namespace palladion::reference::testing {

struct Wants {
  bool strokes = true, gradients = true, groups = true, blurs = false, images = false;
};
Picture random_picture(std::uint64_t seed, const Wants& wants);

}  // namespace palladion::reference::testing
