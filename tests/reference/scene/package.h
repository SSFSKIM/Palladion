// A package's scene at one instant, taken from the package and the evaluator alone. What this renderer does not draw is
// found here and named.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "world.h"

namespace palladion::reference::scene {

struct Reading {
  World world;
  /// The kinds of content that show at the instant and are not drawn, and the nodes of each.
  std::map<std::string, std::vector<std::string>> undrawn;
};

struct Choices {
  double fill_reach = 1.2;  // metres
  double fill_lean = 0;     // the light definition's g
};

Reading read(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t flicks, const Choices& choices);

/// The names `undrawn` can hold that a frame may be drawn without (pld-exact-frame --leave-out), each with what it is.
const std::map<std::string, std::string>& may_leave_out();

}  // namespace palladion::reference::scene
