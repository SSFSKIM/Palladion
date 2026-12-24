// A package's scene at one instant, taken from the package and the evaluator alone. What this renderer does not draw is
// found here and named.
#pragma once
#include <cstdint>
#include <map>
#include <optional>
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
  /// Of the formula surfaces: how far their triangles lie from them at the most, in pixels; and how many there are.
  double departure = 0;
  std::size_t formulas = 0;
};

struct Choices {
  double fill_reach = 1.2;  // metres
  double fill_lean = 0.5;   // the light definition's g; engines before c5/fill-way have 0
  bool fill_whole = false;  // Fill::whole
  bool grid = false;        // a formula as the triangles its u_samples by v_samples make, not as itself
  int finer = 1;            // a formula's triangles this many times closer together than they need be
  // What the frame is drawn at: how fine a formula's triangles must be.
  int width = 0, height = 0;
  int threads = 1;
};

/// Reads the instants of a frame, and gives them the shapes they have in common.
class Reader {
 public:
  /// All three outlive it.
  Reader(const ir::Container& package, const eval::SceneEvaluator& evaluator, const Choices& choices);
  ~Reader();
  /// With `opening`, what the engine holds over a frame's shutter is as it was then: the exposure, and the surfaces'
  /// materials and opacities.
  Reading at(std::int64_t flicks, std::optional<std::int64_t> opening = {});

 private:
  struct Kept;
  const ir::Container& package_;
  const eval::SceneEvaluator& evaluator_;
  const Choices& choices_;
  std::unique_ptr<Kept> kept_;
};

/// The names `undrawn` can hold that a frame may be drawn without (pld-exact-frame --leave-out), each with what it is.
const std::map<std::string, std::string>& may_leave_out();

}  // namespace palladion::reference::scene
