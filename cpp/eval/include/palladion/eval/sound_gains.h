// How loud a scene's sounds are where a value of the scene says it (package.fbs SoundClip.gain_of): worked out once, by the
// build, so that whoever mixes them evaluates nothing.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

inline constexpr double kMostGainDb = 40, kSilenceDb = -100;  // of a sound; at the latter and below nothing is heard

struct SoundGainBaked {
  std::uint32_t sound = 0;
  std::int64_t first = 0;       // a frame of the scene
  std::vector<float> factors;   // at the start of each frame from there on, while it may be heard; at least one
};

/// The sounds with a `gain_of`, ascending. Empty for a package with none, which the stage does no work for.
std::vector<std::uint32_t> plan_sound_gains(const schema::ScenePackage& package);

/// Their factors, on the package with every bake that moves anything. Of the scene only those values are evaluated, with what
/// they wait for. Nothing, with SOUND_INVALID, where one isn't a number, or is over kMostGainDb.
std::optional<std::vector<SoundGainBaked>> bake_sound_gains(const ir::Container& package, const std::vector<std::uint32_t>& sounds,
                                                            ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
