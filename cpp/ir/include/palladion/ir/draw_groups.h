// What a step's groups of draws (snapshot.fbs DrawGroup, scene/description.h's twin) come to, for either form.
#pragma once
#include <cstddef>

#include "palladion/ir/schema.h"

namespace palladion::ir {

/// Whether a group's draws meet nothing but one another before it is laid down. A clip alone does not do that.
constexpr bool isolates(bool isolate, float opacity, schema::BlendMode blend, schema::MaskKind mask) {
  return isolate || opacity < 1 || blend != schema::BlendMode::Normal || mask != schema::MaskKind::None;
}

/// Whether something of a step of `draws` draws blends otherwise than normally with what the step lies on: a draw in no
/// isolated group, or such a group itself. `mode(i)`: draw i's blend mode. `each`: calls its argument with every group
/// in paint order, an outer one first, as (first, last, isolates, blend).
template <class Mode, class Each>
bool blends_with_ground(std::size_t draws, Mode&& mode, Each&& each) {
  std::size_t apart = 0, at = 0;  // the draws below `apart` lie in an isolated group already seen
  bool out = false;
  const auto until = [&](std::size_t end) {
    for (; at < end && !out; ++at) out = at >= apart && mode(at) != schema::BlendMode::Normal;
  };
  each([&](std::size_t first, std::size_t last, bool isolated, schema::BlendMode blend) {
    until(first);
    if (first < apart || !isolated || last <= first) return;
    out = out || blend != schema::BlendMode::Normal;
    apart = last;
  });
  until(draws);
  return out;
}

/// The same of what lies on light, over which Plus is drawn as Normal is.
template <class Mode, class Each>
bool blends_with_light(std::size_t draws, Mode&& mode, Each&& each) {
  const auto held = [](schema::BlendMode m) { return m == schema::BlendMode::Plus ? schema::BlendMode::Normal : m; };
  return blends_with_ground(draws, [&](std::size_t i) { return held(mode(i)); }, [&](const auto& take) {
    each([&](std::size_t first, std::size_t last, bool isolated, schema::BlendMode blend) { take(first, last, isolated, held(blend)); });
  });
}

}  // namespace palladion::ir
