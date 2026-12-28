// Clouds from the rows of a table (package.fbs CloudOf): a ball of mist for each, which has a life of its own.
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// The mean cosine of a droplet's throw (cloud.slang, kThrown).
inline constexpr double kCloudForward = .84087;

/// A cloud's rows as they are at an instant, with what it is like all over.
struct Puffs {
  struct Puff {
    Cloud::Ball ball;  // at the age 1; `moved`: how far it has come by its row
    std::array<float, 4> life{-1, 1, std::numeric_limits<float>::max(), std::numeric_limits<float>::infinity()};  // CloudOf.life; as here: as its row says at every age
    std::array<float, 3> rises{}, spreads{};
    float drawn = 1;
    bool operator==(const Puff&) const = default;
  };
  std::vector<Puff> all;
  float heads = 0, edge = 0, ragged = 0;
  bool base = false;
  std::array<float, 2> wind{1, 0};
  std::array<float, 3> seed{};
  bool operator==(const Puffs&) const = default;
};
/// Where all of a cloud ever is.
struct CloudBox {
  std::array<float, 3> low{}, high{};
};
/// The cloud of these at an age: a part of it is born, rises more and more slowly and frays away, each in its time, and at 1 all of them
/// are as their rows say. Its hash is there. With a box its cells lie in that, whatever is there now.
Cloud cloud_of(const Puffs&, double age = 1, const CloudBox* always = nullptr);
/// A gas of these samples: `now` holds all that it may fill at the moment, and `always` all that it ever fills. Its hash is there.
Cloud gas_of(const Cloud::Gas&, const CloudBox& now, const CloudBox& always);
/// What it is in at any age, with what its balls reach.
CloudBox cloud_box(const Puffs&);

}  // namespace palladion::scene
