// Trim, dash and warp applied to a node's realized control points (C3 V2, AD8).
// Owner: C3's V2. Stubs that refuse until V2 fills them.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "palladion/eval/scene.h"

namespace palladion::eval {

/// The validation stage: refuses each trim, dash and warp member not evaluated yet.
bool check_path_ops(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// What a Path2D declares of trim and dash, read once.
struct PathOpsPrep {
  bool any = false;
};
/// `tracked`: TrimStart, TrimEnd or DashOffset has a track on `node`.
bool prepare_path_ops(const schema::Path2D& path, const schema::Node& node, bool tracked, PathOpsPrep& out,
                      const std::string& node_name, std::int32_t node_index, ir::Diagnostics& diagnostics);
/// The path to draw, from `source` (local units, verbs kept) and `node`'s TrimStart,
/// TrimEnd and DashOffset; empty verbs draw nothing.
std::shared_ptr<const EvaluatedPath> apply_path_ops(const PathOpsPrep& ops, const EvaluatedPath& source,
                                                    const EvaluatedNode& node);
/// A PathData resource as an EvaluatedPath.
EvaluatedPath evaluated_path(const schema::PathData& data);

/// A warp's map at one shutter step: a point in embedding coordinates to its image.
using WarpMap = std::function<std::array<double, 2>(double x, double y)>;
/// `start` captured at the clip's start in local units, `start_to_embedding` the
/// node's transform into its embedding's coordinates then; local-unit geometry out.
EvaluatedPath apply_warp(const EvaluatedPath& start, const Mat4& start_to_embedding, const WarpMap& map,
                         bool smooth_handles);

}  // namespace palladion::eval
