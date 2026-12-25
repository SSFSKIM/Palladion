// Clouds from a few words: a kind, a size and a seed say what it is made of (scene::Cloud), so that nobody has to place balls.
#pragma once
#include <array>
#include <cstdint>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// The mean cosine of a droplet's throw (cloud.slang, kThrown).
inline constexpr double kCloudForward = .84087;

struct CloudWords {
  enum class Kind : std::uint8_t {
    Fair,      // a fair-weather heap: wider than high, on a flat base
    Towering,  // a mountain of turrets, about as high as wide
    Storm,     // a tower that goes through a sheet of ice, which the wind draws out
  };
  Kind kind = Kind::Fair;
  float width = 1, height = .45f;     // of the heap or the tower; a storm's sheet goes on beyond
  std::uint32_t seed = 1;             // another one, another cloud of its kind
  std::array<float, 2> wind{1, 0};    // where the wind blows to, level, a unit long
};
struct NamedCloud {
  Cloud cloud;       // with its hash; its base lies at 0, and its middle over the middle of its own space
  float amount = 0;  // Density::amount: its optical depth a metre
};
NamedCloud named_cloud(const CloudWords&);

}  // namespace palladion::scene
