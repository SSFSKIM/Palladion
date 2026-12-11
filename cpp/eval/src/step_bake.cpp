#include "palladion/eval/step_bake.h"

namespace palladion::eval {

// Inert entry points, so the tests compile and fail on their assertions until the stage lands:
// no StepClip is planned, nothing is baked, nothing is refused.

void set_step_groups_reversed(bool) {}

std::vector<StepClipPlan> plan_steps(const schema::ScenePackage&) { return {}; }

std::optional<std::vector<Bake>> run_step_bakes(const SceneEvaluator&, std::span<const StepClipPlan>,
                                                ir::Diagnostics&, StepBakeStats*) {
  return std::vector<Bake>{};
}

std::optional<std::vector<Bake>> bake_steps(const ir::Container&, unsigned, ir::Diagnostics&, StepBakeStats*) {
  return std::vector<Bake>{};
}

bool check_springs_before_steps(const schema::ScenePackage&, ir::Diagnostics&) { return true; }

}  // namespace palladion::eval
