// A redraw slot's placement (C3's redraw floor; package.fbs PathAlt, common.fbs Affine2d): the one
// definition of a placed point, which the evaluator (scene.cpp) and the frame description's carry
// (cpp/scene) both call, so that a placed entry is the same bits wherever it is made.
//
// Placement, defined once here: an alternate whose place is bit-identical to the identity
// {1, +0, +0, 1, +0, +0} (identity_place) has its PathData's points as they are, and is drawn and read
// as that PathData, by its hash, exactly as the same PathData on a PathResource node. Any other place
// gives each point the Affine2d [a b c d e f] applied in double, each operation rounded separately:
// x' = (a x + c y) + e, y' = (b x + d y) + f (place_points). No multiply-add is fused (the build
// compiles with -ffp-contract=off, cmake/Palladion.cmake), and the placement is never folded into or
// composed with the node's transform, which applies after it as to any Path2D's points. It moves points
// and nothing else: verbs are copied, and fill, stroke width, joins and caps apply after it.
// (The formula itself at the identity gives the same values, and the same bits except that a -0.0
// coordinate comes out +0.0: which is why the identity is the PathData's points, not the formula's.)
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// An Affine2d's six terms [a b c d e f].
using Place = std::array<double, 6>;

/// The terms of `m`, in its order.
Place place_of(const schema::Affine2d& m);
/// Whether `m` is the identity bit for bit: {1, +0, +0, 1, +0, +0}.
bool identity_place(const Place& m);
/// Writes each point of `in` (x, y interleaved) through the formula of `m` to `out`, which has `in`'s
/// size and may be `in` itself: the formula alone, the identity included (placed_path is placement).
void place_points(std::span<const double> in, const Place& m, std::span<double> out);
/// `data` placed by `m`, as placement is defined above: its verbs, and its points as they are at the
/// identity place, else through place_points.
EvaluatedPath placed_path(const schema::PathData& data, const Place& m);

/// A redraw slot's selection (package.fbs PathChoice) for Choice `value` over `n` alternates: k - 1,
/// the index of alternates[k - 1], where `value` is an integer k with 1 <= k <= n; nothing for any
/// other value (0, a fraction, NaN, out of range), the empty choice. O(1); it reads no world.
inline std::optional<std::uint32_t> slot_choice(double value, std::size_t n) {
  if (!(value >= 1 && value <= double(n)) || value != std::floor(value)) return std::nullopt;
  return std::uint32_t(value - 1);
}

}  // namespace palladion::eval
