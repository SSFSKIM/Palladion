// Simulations (package.fbs Bake, Wind, Pin): what a package may state of them. What a run is made of and how it is worked out:
// cpp/sim, which knows no package, and cpp/daemon/jobs, which reads one for it.
#pragma once
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// Every Bake names nodes that are there and are what it takes them for, by numbers that can be; each thing that it gives is given
/// by it alone, stands on its step, and holds nothing back that it needs itself (BAKE_INVALID). What its resources hold is seen
/// where a run is made of them.
bool check_bakes(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
