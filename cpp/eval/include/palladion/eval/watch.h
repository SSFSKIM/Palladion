// Every frame of a 3D scene beside the one before it, by its values alone and without drawing anything: how much has moved, and
// at which frames something doesn't go on evenly from the one before.
#pragma once
#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/eval/surface_answers.h"
#include "palladion/ir/container.h"

namespace palladion::eval {

class KeptSentLight;    // sent_light_kept.h
class OpensShaderSays;  // shader_says.h

struct SceneWatch {
  /// By frame: how much has moved since the frame before of all that light meets, about as a share of what is seen of it; 0 where
  /// nothing has. The brightness of lamps and the camera are no part of it.
  std::vector<float> moved;
  /// Ascending: f is one where a thing comes or goes, or where one (the camera, a lamp and how bright it is, a surface, a cutter)
  /// changes by far more from f - 1 to f than it does before and after that: a step of a track or of a formula, a cut. What moves
  /// fast and evenly doesn't jump. A surface whose formula jumps within itself, and a shader's picture, are not looked into; of what a body is made
  /// of, where `says` knows its shader, that it is another.
  std::vector<std::int64_t> jumps;
};
/// Both empty for one frame, or where the scene has no camera. `answers`: of the shaders that surfaces wear; with them what one is asked
/// with, its numbers, tables and images, counts as a part of its surface. `says`: of what bodies are made of, the same. `kept`: where
/// one is looked for and left, so that a scene in which nothing but what stands still is another costs none of its frames. `whole`: with
/// all of the scene worked out at every frame, which gives the same; for tests.
SceneWatch watch_scene(const ir::Container& package, unsigned threads = 0, const OpenSurfaceAnswers& answers = {}, const OpensShaderSays* says = nullptr, KeptSentLight* kept = nullptr, bool whole = false);

/// The jumps that a built package holds (package.fbs, Baked.jumps).
inline std::span<const std::int64_t> jumps(const schema::ScenePackage& package) {
  const auto* held = package.baked() ? package.baked()->jumps() : nullptr;
  return held ? std::span(held->data(), held->size()) : std::span<const std::int64_t>();
}
/// Whether one lies between two frames: what holds at one of them doesn't at the other.
inline bool jumps_between(std::span<const std::int64_t> jumps, std::int64_t a, std::int64_t b) {
  const auto first = std::ranges::upper_bound(jumps, std::min(a, b));
  return first != jumps.end() && *first <= std::max(a, b);
}

}  // namespace palladion::eval
