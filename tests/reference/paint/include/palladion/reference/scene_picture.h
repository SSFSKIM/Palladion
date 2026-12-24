// A package's 2D at an instant as a picture (picture.h): from the evaluator's values (SceneEvaluator::evaluate)
// and the package's own tables, and by the definition page. What the page or this code doesn't cover is refused
// by name (Refused).
#pragma once
#include <cstdint>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/reference/picture.h"

namespace palladion::reference {

/// `scene` is `evaluator`'s of `package` at the instant. Refuses 3D: that isn't this part's.
Picture picture_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene,
                   int width, int height);

}  // namespace palladion::reference
