// A cloth and stiff bodies in one run, each of which moves the other: a cloth under what falls on it, over what rolls away, pulled out
// from under cups. Both go in the same small steps, and what one gives the other gets (cpp/sim/src/together/together.cpp).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/sim/cloth.h"
#include "palladion/sim/stiff.h"

namespace palladion::sim {

struct Together {
  Cloth cloth;               // in the space of the stiff bodies, and its bodies are those beside them: a figure's skin
  Stiff stiff;               // as long a step, and as many
  std::vector<char> meets;   // of each stiff body, whether the cloth meets it; empty: all
};

/// First it is tried which bodies stay where they are put (Stiff::tries), then the cloth comes to rest among them as they stand there
/// (Cloth::settle), and then the story begins. `cloth` is asked by step from the first of its settling on, `stiff` by step of the story.
/// A sample is two blocks, the cloth's and the bodies'.
std::unique_ptr<Plan> together_plan(Together together, std::function<ClothGiven(std::uint32_t)> cloth, std::function<StiffGiven(std::uint32_t)> stiff,
                                    std::function<ClothPoints(std::uint32_t body, const ir::Hash& name)> points = {}, std::vector<StiffOverlap>* overlaps = nullptr);

}  // namespace palladion::sim
