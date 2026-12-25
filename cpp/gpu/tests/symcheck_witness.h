// The symbolic checker's witnesses (sync_model.h over what the layer records): a scenario with no finding on the
// unmutated device and one on the device a Mutation makes (gpu.h). symcheck_test.cpp's SymCheckWitness cases run them;
// the in-list and earlier-list ones (run) are also linked into the GPU battery, which runs the same case in its own
// process before it names the witness as an arm's carrier (battery/mutations_test.cpp; the plan's L40S row).
#pragma once

#include "symcheck_harness.h"

#include <string>

namespace palladion::gpu::symwitness {

using Scenario = void (*)(symharness::Harness&);
// The scenario on `c` unmutated, then under `m`, every optional access run: empty when the unmutated run has no
// finding and the mutated one has at least one (of `kind`, a sync_model Violation kind, when not -1); else what failed.
std::string judge(const symharness::Config& c, Mutation m, Scenario scenario, int kind = -1);

// The witness of the in-list, the earlier-list or the queue's memory's mutation, on Vulkan's lowering and Metal's (SymCheckWitness.InList and
// SymCheckWitness.EarlierList and SymCheckWitness.QueueMemory are exactly this): empty when it stands, else what failed. Any other mutation is refused.
std::string run(Mutation m);

}  // namespace palladion::gpu::symwitness
