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
  /// A discrete property (C3 AD13): a step clip's samples of it are held for the whole
  /// frame, never interpolated. Visible, Choice, Order and WorldChoice.
  bool discrete = false;
};

/// Whether a property is a turn, a quaternion: at unit length whatever gives it, mixed along the arc, added by composing.
constexpr bool is_turn(schema::PropertyId id) { return id == schema::PropertyId::Rotation || id == schema::PropertyId::PlaneTurn; }

/// The row of a property, or nothing for an id the schema does not define.
const PropertyInfo* property_info(schema::PropertyId id);
std::span<const PropertyInfo> properties();

/// A Tween's value at progress `r` (outside [0, 1] under an easing that overshoots)
/// from `from` to `to`, `components` entries of each: linear per component, except
/// a turn (is_turn), a quaternion, which both ends normalize and which follows the shortest
/// arc between them at a constant angular rate (slerp), at unit length. Scene
/// evaluation and the bakes' predecessor values share this rule.
void tween_value(schema::PropertyId id, std::span<const double> from, std::span<const double> to, double r,
                 std::span<double> out);

/// The cosine and sine of a node's Angle, as its local transform takes them: one compiled
/// function (properties.cpp), so that every caller, scene evaluation and the range evaluator
/// (range.cpp) alike, gets the same two doubles for a turn. They are std::cos's and std::sin's
/// as two separate calls, never fused into one sincos (whose last bit differs on Apple's libm),
/// so a turn also agrees with an expression's sin and cos of the same angle (expr_ops.cpp).
struct Turn {
  double cos = 1, sin = 0;
};
Turn turn_of(double angle);

/// The linear part of a node's transform, R * Rz(angle) * K * S (package.fbs PropertyId), by row and then column:
/// `rotation` a unit quaternion, K the unit upper triangular map of `skew` (xy, xz, yz), which is in the product only
/// where one of the three is not 0. Scene evaluation and the layout stage call it; the range evaluator mirrors it over
/// intervals (range.cpp local_transform).
using Linear = std::array<std::array<double, 3>, 3>;
Linear linear_part(const std::array<double, 4>& rotation, double angle, const std::array<double, 4>& skew,
                   const std::array<double, 4>& scale);

/// `q` (x, y, z, w) at unit length; the identity when it has no length or is not finite.
std::array<double, 4> unit_quaternion(std::array<double, 4> q);

/// An additive clip's value on the value beneath it: a sum per component, except
/// Rotation, whose offset is a rotation composed onto the value beneath, base ⊗
/// offset (both at unit length; the offset turns in the node's local frame first),
/// so the identity is the neutral offset. Additive clips apply in track order.
std::array<double, 4> compose_rotations(const std::array<double, 4>& base, const std::array<double, 4>& offset);

}  // namespace palladion::eval
