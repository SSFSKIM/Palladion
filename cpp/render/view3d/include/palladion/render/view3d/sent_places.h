// What engine.sent_grid (sent_grid.h) makes its grid from: a scene's places and what its surfaces send on there, of the light of one step.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr std::uint32_t kSentKnots = 64, kSentSide = 1024;

struct SentPlaces {
  // The knots, by axis, as sent_light.slang's AroundLight has them; `middle` view-relative.
  std::array<float, 3> middle{}, finer{}, first{}, knots{};
  float most = 0;                          // the largest of the numbers, unexposed: what `light` is over
  std::vector<std::array<float, 4>> at;    // from the middle; 1 over the square of how far a place counts
  std::vector<std::array<float, 16>> light;  // four numbers a colour, then the fifth of each, and 0; where `apart`, all of them again without what comes straight of glows
  bool apart = false;                      // whether some of it does (ir::SentAround::straight)
  ir::Hash hash;                           // of what the card is given: all but `middle` and `most`

  /// Of the light of step `light`, or past the steps of their mean, as a view's parameter says it (lit.h); without places where the scene
  /// has none. The places are taken to ir::sent_step, or where a frame counts from would show in their last digits.
  static SentPlaces of(const scene::Scene3&, std::uint32_t light);
};
/// Whether a scene has such places: every node that lights its surfaces then reads the grid, as the last of its port `around`.
inline bool sends(const scene::Scene3& s) { return !s.sent.places.empty(); }

}  // namespace palladion::render::view3d
