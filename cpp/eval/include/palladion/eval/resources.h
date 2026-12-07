// Typed checks of the resources a node's geometry names (PathData, SampledFunction,
// MeshData): one rule shared by the build's validation stage, which refuses a
// malformed payload before it writes the .pldn, and by scene evaluation.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// What is wrong with the bytes as the named type, or empty when they are well formed:
/// a verified FlatBuffer whose counts agree (a path's verbs with its points; a
/// sampled function's dims, samples and finite domain; a mesh's counts and indices).
std::string path_data_problem(std::span<const std::uint8_t> bytes);
std::string sampled_function_problem(std::span<const std::uint8_t> bytes);
std::string mesh_data_problem(std::span<const std::uint8_t> bytes);

/// Every resource a Path2D or Surface source of `package` names, by those rules;
/// adds PACKAGE_INVALID naming the node for each one that fails. `resource(i)` is
/// resource i's bytes, for i below `count`.
bool check_geometry_resources(const schema::ScenePackage& package, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource,
                              ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
