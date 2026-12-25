// Names on things that the camera sees (package.fbs Names): what a package may state of them, and the bake that plans
// them over the whole time in which they are needed (cpp/names) and writes the samples of their Planned StepClips.
#pragma once
#include <vector>

#include "palladion/eval/bake.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Composition.names and the Planned StepClips: every node named is there, a value that the build writes has a Tracker of
/// its own whose Value has one Planned clip, and no Planned clip stands anywhere else (NAMES_INVALID).
bool check_names(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// The samples of every Planned StepClip, by (track, clip), on the package with every other bake that moves anything
/// written. Nothing for a package without names. A camera, a place's node or a place's Tracker that follows one of the
/// values written here is refused (BAKE_INPUT_UNAVAILABLE).
std::optional<std::vector<Bake>> bake_names(const ir::Container& package, unsigned threads, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
