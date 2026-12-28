// How values went over the film, as a field over its seconds (package.fbs Followed): worked out by the build from whatever
// moves them, so that a shader can ask what was a while ago.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

struct FollowedBaked {
  std::uint32_t node = 0;                          // the SampledField
  std::uint32_t places = 0;                        // along its first axis, the seconds
  std::vector<std::vector<std::uint8_t>> columns;  // a ColumnData for each
};

/// The fields whose numbers aren't worked out yet, by node. Empty for a package with none, which the stage does no work for.
std::vector<std::uint32_t> plan_followed(const schema::ScenePackage& package);

/// Those of `nodes` that can be worked out of `package` as it is so far: what they follow reaches no bake that is still to
/// come, nor, with `before_layout`, a place that the layout gives.
std::optional<std::vector<FollowedBaked>> bake_followed(const ir::Container& package, std::span<const std::uint32_t> nodes,
                                                        bool before_layout, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
