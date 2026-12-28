// The effects of a package's own shaders on the whole frame (Composition.effects), for the finish: by the section "An author's effects on
// the whole picture" of docs/doperpowers/specs/2026-12-24-2d-picture-definition.md.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "finish.h"
#include "package.h"

namespace palladion::reference::scene {

struct EffectsAt {
  Effects made;                     // none: nothing is done to this frame
  std::vector<std::string> names;   // of those that are, in their order
  Reading::Shaders shaders;
};
/// Those that show at `opens`, the frame's own instant, whose values count for the whole shutter, on a frame of so many pixels.
EffectsAt effects_of(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t opens, int width, int height, int threads);
/// How many pixels away a filter reads: `reach` as it is stated, of a pixel's side `step` in the frame's units.
int pixels_of_reach(double reach, bool in_pixels, double step);

}  // namespace palladion::reference::scene
