// A description against production's snapshot (D4, D18): byte for byte without a view group;
// with one, after composing, the composed transform and stroke width of each draw in view within
// a bound and everything else byte for byte, step for step with a collapsed side expanded.
//
// The bound (the report's tolerance row), derived. Both sides start from the view group's world
// W_g bit for bit (the header is production's own value) and multiply it by the same n locals
// below the group (n: the nodes from just below the group down to the draw's), in binary64.
// Production multiplies W_g by them one at a time; the description multiplies the n locals first
// (Impl::relative, root-down from the identity, whose product is exact) and W_g by their product
// once. Each side is n matrix products, each component of each an inner product of at most four
// terms, so each is within gamma_4n = 4n u / (1 - 4n u) (u = 2^-53, Higham's form, higher orders
// included) of the exact product relative to the product of the absolute values, and the two are
// within 2 gamma_4n T, T the component of |W_g| |P| (|P| standing for |L_1| ... |L_n|; equal when
// the chain below the group has no cancellation, smaller when it has, so the bound errs toward
// reporting a difference). Each side is then narrowed to float32 once, within 2^-24 of its
// magnitude, so
//   |a - b| <= 2^-23 max(|a|, |b|) + 2 gamma_4n T + 2^-149   (2^-149: float32's subnormal step).
// A stroke's width is products alone: both sides take the group's stroke scale s_g bit for bit,
// then n + 1 rounded products each (production: s_g times the n scales below it, times
// StrokeWidth; the description: the n scales from 1, the first exact, times StrokeWidth, times
// s_g), so 2 gamma_(n+1) relative: T = |s_g x the width below the group| with 2 gamma_(n+1). No
// safety factor is taken. n is any depth (gamma_k is finite for k u < 1); the deepest chain below
// a view group in the corpus and the fixtures is the report's.
#pragma once
#include <cstdint>
#include <span>
#include <string>

#include "palladion/scene/description.h"

namespace palladion::scene::detail {

struct Comparison {
  std::string difference;    // empty: the same
  double largest_ratio = 0;  // the largest |a - b| over the bound, among the values compared under it
  std::uint32_t largest_entity = 0;  // the draw it was met on
  std::uint64_t composed = 0;  // values compared under the bound
};

/// `got` against production's snapshot bytes `want` (one encoding, `steps` shutter steps);
/// `view_depth` by entity, n above (Impl::view_depth).
Comparison compare_with_production(const FrameDescription& got, std::span<const std::uint8_t> want,
                                   std::uint32_t steps, std::span<const std::uint32_t> view_depth);

/// `got` against the description's oracle: equal digests and equal entities, record for record
/// (entities are in no hash). Empty when they agree.
std::string compare_with_oracle(const FrameDescription& got, const FrameDescription& oracle);

}  // namespace palladion::scene::detail
