// The range of a surface's colours where its author states none (package.fbs ColorBy.automatic): one for the whole
// scene, found at build, so that a surface that moves keeps the colour of a height.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

struct ColorRangeBaked {
  std::uint32_t node = 0;
  double low = 0, high = 0;
};

/// The surfaces that ask for a range, by node. Empty for a package with none, which the stage does no work for.
std::vector<std::uint32_t> plan_color_ranges(const schema::ScenePackage& package);

/// Their ranges, on the package with every other bake written: the 2nd and the 98th percentile of the number over
/// at most 33 by 33 samples of the surface (every vertex of a mesh) at at most 61 even instants of the scene, those that
/// show the surface, or all where none does. A few far values, as at a pole, so leave the rest its colours.
std::optional<std::vector<ColorRangeBaked>> bake_color_ranges(const ir::Container& package,
                                                              const std::vector<std::uint32_t>& nodes,
                                                              ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
