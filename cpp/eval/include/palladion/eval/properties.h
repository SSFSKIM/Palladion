// The animatable properties (package.fbs PropertyId): each one's component count and
// the value it holds where its node sets none. One row per id, in id order; a
// property appended to the schema fails the static_assert in properties.cpp until it
// has its row. Track resolution and bakes read it (K1.c), and scene evaluation
// (K1.d) reads the same rows.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "palladion/ir/schema.h"

namespace palladion::eval {

struct PropertyInfo {
  schema::PropertyId id;
  std::string_view name;
  std::uint32_t components;
  std::array<double, 4> unset;  // the first `components` entries
};

/// The row of a property, or nothing for an id the schema does not define.
const PropertyInfo* property_info(schema::PropertyId id);
std::span<const PropertyInfo> properties();

/// A Tween's value at progress `r` (outside [0, 1] under an easing that overshoots)
/// from `from` to `to`, `components` entries of each: linear per component, except
/// Rotation, a quaternion, which both ends normalize and which follows the shortest
/// arc between them at a constant angular rate (slerp), at unit length. Scene
/// evaluation and the bakes' predecessor values share this rule.
void tween_value(schema::PropertyId id, std::span<const double> from, std::span<const double> to, double r,
                 std::span<double> out);

/// `q` (x, y, z, w) at unit length; the identity when it has no length or is not finite.
std::array<double, 4> unit_quaternion(std::array<double, 4> q);

/// An additive clip's value on the value beneath it: a sum per component, except
/// Rotation, whose offset is a rotation composed onto the value beneath, base ⊗
/// offset (both at unit length; the offset turns in the node's local frame first),
/// so the identity is the neutral offset. Additive clips apply in track order.
std::array<double, 4> compose_rotations(const std::array<double, 4>& base, const std::array<double, 4>& offset);

}  // namespace palladion::eval
