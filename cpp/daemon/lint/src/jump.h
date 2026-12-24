// Where an element stands somewhere else in the next frame and no motion leads there (JUMPS): it is
// at rest, or moves a little, on both sides of one large step. No still shows it.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

#include "elements.h"
#include "ink.h"
#include "palladion/eval/scene.h"

namespace palladion::daemon::lint {

/// The least step that is one, in the scene's units: a fortieth of the frame's height.
inline double least_jump(const Box& frame) { return frame.height() / 40; }

/// What moved as one, from frame `at` - 1 to `at`.
struct Jump {
  std::int64_t at;
  std::vector<std::uint32_t> nodes;  // ascending; a text's letters are its text
  double far;                        // units
};

/// Called with every frame's evaluated scene, some more than once, from several threads.
using EveryFrame = std::function<void(std::int64_t frame, const eval::EvaluatedScene&)>;

/// By frame. Elements half opaque or more and in the frame on both sides, that keep their size. Not
/// what the camera moves, nor a number that gains a digit, nor what moves on far away: a particle
/// that leaves a box on one side and enters on the other.
std::vector<Jump> jumps(const Elements& elements, const schema::Composition& composition,
                        const eval::SceneEvaluator& evaluator, const Box& frame, const EveryFrame& also = {});

}  // namespace palladion::daemon::lint
