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
    Cumulus,       // a fair-weather heap: wider than high, on a flat base
    Congestus,     // a mountain of turrets, about as high as wide
    Cumulonimbus,  // a tower that goes through a sheet of ice, which the wind draws out
  };
  Kind kind = Kind::Cumulus;
  float width = 1, height = .45f;     // of the heap or the tower; a storm's sheet goes on beyond
  std::uint32_t seed = 1;             // another one, another cloud of its kind
  std::array<float, 2> wind{1, 0};    // where the wind blows to, level, a unit long
};
/// The box of a cloud at every age, for `named_cloud`: with what its balls reach.
struct CloudBox {
  std::array<float, 3> low{}, high{};
};
struct NamedCloud {
  Cloud cloud;       // with its hash; its base lies at 0, and its middle over the middle of its own space
  float amount = 0;  // Density::amount: its optical depth a metre
};
NamedCloud named_cloud(const CloudWords&);
/// The same cloud at an age: 0, and below, nothing of it (no balls), 1 full grown, as the words alone say it, 2, and above, gone.
/// Its turrets rise out of its base, each in its time, and fray away in the same way; what the noise makes of them goes with them.
NamedCloud named_cloud(const CloudWords&, double age, const CloudBox& of_all_ages);
CloudBox cloud_box(const CloudWords&);

}  // namespace palladion::scene
