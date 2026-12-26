// The range of a surface's colours where its author states none (package.fbs ColorBy.automatic): one for the whole
// scene, found at build, so that a surface that moves keeps the colour of a height.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

class SceneEvaluator;

struct ColorRangeBaked {
  std::uint32_t node = 0;
  double low = 0, high = 0;
};

/// The surfaces that ask for a range, by node. Empty for a package with none, which the stage does no work for.
std::vector<std::uint32_t> plan_color_ranges(const schema::ScenePackage& package);

/// Their ranges, on the package with every other bake written: between them lies the number on 94% of the surface's area,
/// with as much beyond either end, over at most 33 by 33 samples of it (every vertex of a mesh, each alike) at at most 31
/// instants, even over the frames that show the surface, or over the scene where none does. Far values on
/// little area so leave the rest its colours. Where one number has all but that, the range is from the least to the
/// greatest; where the whole of it is within rounding of one number, for the size of the surface, both ends are that.
std::optional<std::vector<ColorRangeBaked>> bake_color_ranges(const ir::Container& package,
                                                              const std::vector<std::uint32_t>& nodes,
                                                              ir::Diagnostics& diagnostics);

/// The box round a Surface node's own points, the least of each coordinate and then the greatest: every vertex of a mesh, and of a
/// formula 33 by 33 samples at at most 9 instants of the scene. None where it has no point that is a number.
std::optional<std::array<double, 6>> surface_extent(const ir::Container& package, const SceneEvaluator& scene, std::uint32_t node);
/// Where that lies in the body at rest (shaders.h AtRest): once, or at each of those instants where the body's sizes follow a value.
std::vector<std::array<double, 12>> at_rest_in(const SceneEvaluator& scene, std::uint32_t node);

}  // namespace palladion::eval
