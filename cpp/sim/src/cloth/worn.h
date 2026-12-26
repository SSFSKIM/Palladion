// What is drawn of a cloth where that is a finer mesh than the one that is worked out, or one with a thickness.
#pragma once
#include "palladion/sim/cloth.h"
#include "palladion/sim/solver.h"

namespace palladion::sim::cloth {

/// The sample of what is drawn (ClothWorn) as the cloth lies in `sample`, one of its own; `faces` are the cloth's.
Block worn_by(const ClothWorn& worn, const std::vector<std::array<std::uint32_t, 3>>& faces, const Block& sample);

}  // namespace palladion::sim::cloth
