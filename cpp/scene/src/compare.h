// A description against production's snapshot (D4, D18): byte for byte without a view group;
// with one, after composing, the composed transform and stroke width of each draw in view within
// a bound and everything else byte for byte, step for step with a collapsed side expanded. The
// bound (the report's tolerance row): |a - b| <= 2^-23 max(|a|, |b|) + 2^-40 T, a and b the two
// float32 values and T the largest magnitude among the terms of the composed binary64 product.
#pragma once
#include <cstdint>
#include <span>
#include <string>

#include "palladion/scene/description.h"

namespace palladion::scene::detail {

struct Comparison {
  std::string difference;    // empty: the same
  double largest_ratio = 0;  // the largest |a - b| over the bound, among the values compared under it
  std::uint64_t composed = 0;  // values compared under the bound
};

/// `got` against production's snapshot bytes `want` (one encoding, `steps` shutter steps).
Comparison compare_with_production(const FrameDescription& got, std::span<const std::uint8_t> want,
                                   std::uint32_t steps);

/// `got` against the description's oracle: equal digests and equal entities, record for record
/// (entities are in no hash). Empty when they agree.
std::string compare_with_oracle(const FrameDescription& got, const FrameDescription& oracle);

}  // namespace palladion::scene::detail
