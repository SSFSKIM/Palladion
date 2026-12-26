// Places in the bodies of a scene, for the build, which tries what a body is made of (palladion.shader's IMatter) at them.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "palladion/ir/container.h"

namespace palladion::eval {

class SceneEvaluator;
struct EvaluatedScene;

struct BodyPlace {
  float at[3], depth;  // in the body at rest, in metres (shaders.h, RestPlace), and how far below its skin
};
/// `count` places that Surface node `first` has something at in `now`, each on its skin or, with `inside`, in the body that it bounds,
/// itself or with those that name it, near the skin and deep. They lie on the triangles that are drawn, or among them. None where nothing
/// of it is a number; and none inside of what has no inside, or more triangles than `most`.
std::vector<BodyPlace> body_places(const ir::Container& package, const SceneEvaluator& scene, const EvaluatedScene& now, std::uint32_t first, bool inside,
                                   std::size_t count, std::size_t most);
/// Whether these are others at other times.
bool body_varies(const SceneEvaluator& scene, std::uint32_t first);

}  // namespace palladion::eval
