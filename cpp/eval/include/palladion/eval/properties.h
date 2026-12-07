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

}  // namespace palladion::eval
