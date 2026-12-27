// Whether the slots of a recording that have bytes in common may (gpu.h, "Slots that share memory"), judged from the
// graph's uses, the places record gave and the dependencies it will record: nothing of the placement's own (src/lives.h),
// so that a fault there shows here.
#pragma once

#include "../src/core.h"

#include <functional>
#include <string>

namespace palladion::gpu::trace {

struct SharingVerdict {
    uint64_t pairs = 0;  // of slots with bytes in common
    std::string fault;   // the first found; empty: none
};

// Of two frame-local slots with bytes in common:
//  - every pass that uses the one comes before every pass that uses the other;
//  - each use of the later one waits, stage by stage, for each use of the earlier one, unless both only read: a dependency
//    stands between them whose first half names the one and whose second half reaches the other;
//  - on Vulkan the later one, a texture, begins in a dependency of its first pass (Derivation::begins).
// That a slot's first use is a Write is rule 3's to say (pass_graph.h), on every device; that a kernel writes what it says,
// no device that runs none can (DeviceOptions::fillLives shows it). `bytes`: what a texture takes.
SharingVerdict judgeSharing(const detail::Placed&, const std::function<uint64_t(const TextureDesc&)>& bytes);

}  // namespace palladion::gpu::trace
