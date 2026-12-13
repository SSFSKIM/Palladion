// A scene that owns a subset of the nodes (scene_impl.h StepScene), checked against the full
// evaluation: subset_scene_test.cpp, and every package of static_path_test.cpp through it.
#pragma once
#include <cstdint>
#include <string>

#include "palladion/eval/scene.h"

namespace palladion::eval::test {

/// Every step that can vary (Impl::static_plan.maybe) run at `t` in a scene that owns only
/// those steps' nodes, each a copy of its node in `base` (the scene evaluated in full at another
/// instant), over `base` itself: the first node (read through the subset scene) or read that
/// differs, by its bits, from the full evaluation at `t`; empty when none does.
std::string subset_difference(const SceneEvaluator& e, const EvaluatedScene& base, std::int64_t t);

/// subset_difference over every frame of `e` and two past its end, at 2 shutter steps, from
/// the scene at frame 0 and at the last frame (EXPECTs, named `name`).
void expect_subset_as_full(const std::string& name, const SceneEvaluator& e);

}  // namespace palladion::eval::test
