// A liquid and stiff bodies in one run, each of which moves the other: a cork on a wave, ice in a glass, what a breaking dam carries off.
// Between two of the liquid's steps the bodies go in their own small ones (cpp/sim/src/together/afloat.cpp).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/sim/liquid.h"
#include "palladion/sim/stiff.h"

namespace palladion::sim {

struct Afloat {
  Liquid liquid;                      // in the space of the stiff bodies; its shapes are those beside them, and it has no `floats`
  Stiff stiff;                        // as long a step, and as many
  std::vector<std::uint32_t> floats;  // the bodies that the liquid meets: with the liquid's own shapes 32 at most
};

/// First it is tried which bodies stay where they are put (Stiff::tries), as if there were no liquid; then the story begins. `liquid` and `stiff` are asked
/// by step of the story, the first for the poses of the liquid's own shapes. A sample is three blocks, the liquid's two and the bodies'.
std::unique_ptr<Plan> afloat_plan(Afloat afloat, std::function<LiquidGiven(std::uint32_t)> liquid, std::function<StiffGiven(std::uint32_t)> stiff,
                                  std::vector<StiffOverlap>* overlaps = nullptr);

/// A stiff body's shape as a liquid has it, so many times as large; `cell`: how finely a mesh's distances are kept.
GasShape afloat_shape(const StiffShape& shape, double size, double cell);

}  // namespace palladion::sim
