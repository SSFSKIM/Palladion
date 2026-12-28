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
  /// Ascending: f is one where the whole picture is seen or lit otherwise from here on: the camera, a lamp or a sky changes by far more
  /// from f - 1 to f than it does before and after that, by a cut, a switch, a step of a track or of a formula. What moves fast and evenly
  /// doesn't jump, nor does one that begins to. And one where what is seen large, as a square with
  /// .15 of the picture's height for a side or more, can't have come by moving: more than half of a body is there at once, or no longer, or
  /// the middle of its box is farther off than half the box's diagonal, and far farther than it goes beside that. It is taken where its node
  /// has it, a rigged one where its bones do. Another look is no jump, nor another shape or turn as long as its box stays about there; and
  /// the copies that rows place are not looked at.
  std::vector<std::int64_t> jumps;
};
/// Both empty for one frame, or where the scene has no camera. `answers`: of the shaders that surfaces wear; with them what one is asked
/// with, its numbers, tables and images, counts as a part of its surface. `says`: of what bodies are made of, the same. `kept`: where
/// one is looked for and left, so that a scene in which nothing but what stands still is another costs none of its frames. `cuts`: the
/// jumps alone, by the camera, the lights, what they go by and where the bodies stand, which is soon done; none of a scene whose nodes have a time of their own.
/// `whole`: with all of the scene worked out at every frame, which gives the same; for tests.
SceneWatch watch_scene(const ir::Container& package, unsigned threads = 0, const OpenSurfaceAnswers& answers = {}, const OpensShaderSays* says = nullptr, KeptSentLight* kept = nullptr, bool cuts = false, bool whole = false);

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
