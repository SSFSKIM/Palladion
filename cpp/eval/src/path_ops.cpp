#include "palladion/eval/path_ops.h"

#include "palladion/eval/validate.h"

namespace palladion::eval {

bool check_path_ops(const schema::ScenePackage& package, ir::Diagnostics& diagnostics) {
  return refuse_path_ops_members(package, diagnostics);
}
bool prepare_path_ops(const schema::Path2D&, const schema::Node&, bool, PathOpsPrep& out, const std::string&,
                      std::int32_t, ir::Diagnostics&) {
  out = {};  // check_path_ops refused any trim or dash
  return true;
}
std::shared_ptr<const EvaluatedPath> apply_path_ops(const PathOpsPrep&, const EvaluatedPath&, const EvaluatedNode&) {
  return nullptr;
}
EvaluatedPath evaluated_path(const schema::PathData&) { return {}; }
EvaluatedPath apply_warp(const EvaluatedPath&, const Mat4&, const WarpMap&, bool) { return {}; }

}  // namespace palladion::eval
