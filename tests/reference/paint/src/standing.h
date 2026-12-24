// How a package's layers stand before its camera at an instant: Node.world by the page's arithmetic
// (docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The arithmetic"), from evaluated values alone.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/reference/picture.h"

namespace palladion::reference::standing {

using Affine = std::array<double, 6>;  // x' = a x + c y + e, y' = b x + d y + f
using V3 = std::array<double, 3>;

/// The camera at an instant, with the view group's transform on top of its pose.
struct Eye {
  V3 at{}, right{}, up{}, ahead{};
  double lens = 0;              // K: the frame's units for one across at one ahead
  double plane = 20;            // F: the frame's units are true so far ahead of the pose
  P2 shift;                     // of the lens
  Affine frame{1, 0, 0, 1, 0, 0};
  double stroke = 1;            // the StrokeScale of the view group and what is above it
  double zoom = 1;
  P2 turn{1, 0};                // the cosine and sine of the frame's
  P2 across() const;            // the eye's own place in the pose's axes
  double forward() const { return plane * (1 - 1 / zoom); }
};
struct Seen {
  Affine map{1, 0, 0, 1, 0, 0};  // from the layout to the frame
  double stroke = 1;             // what multiplies the width of a stroke
  double z = 0;                  // how far ahead of the eye its anchor is; of a layer in the world
};
/// Where a layer in the world stands, for the order.
struct Place {
  double z = 0;
  V3 ahead{};        // its layout's camera's
  double along = 0;  // of its plane, along that
};
/// The indices of `places`, which are in paint order, from the back to the front.
std::vector<std::size_t> back_to_front(const std::vector<Place>& places);

class Layers {
 public:
  /// `scene`: the evaluated instant at which the ways that the nodes stand are chosen.
  Layers(const ir::Container& package, const eval::SceneEvaluator& evaluator, const eval::EvaluatedScene& scene);
  bool any_in_world() const;
  enum class Way { Plain, Flat, World };  // Flat: flat or fixed, and not where the view group's transform puts it
  Way way(std::uint32_t node) const;
  bool smeared(std::uint32_t node) const;
  /// Of a node that isn't plain. Nothing where it is on the eye or behind it.
  std::optional<Seen> seen(std::uint32_t node, const eval::EvaluatedScene& at) const;
  /// As it was laid out; the scene is only asked for the node's Distance.
  Seen laid(std::uint32_t node) const;
  Place place(std::uint32_t node, double z, const eval::EvaluatedScene& at) const;
  /// The disc's diameter in the frame's units, and what the lens leaves of the opacity, z ahead of the eye.
  double disc(double z, const eval::EvaluatedScene& at) const;
  double fade(double z) const;

  // The page's formulas, for tests.
  struct Layout {
    schema::Stands stands = schema::Stands::World;
    bool as_seen = false;
    P2 anchor;
    Eye eye;
    double distance = 0;
    Seen seen;  // L
  };
  static std::optional<Seen> seen_by(const Layout& l, const Eye& now, double distance);

 private:
  Eye eye(const eval::EvaluatedScene& at, bool world) const;
  const Layout& layout(std::uint32_t node, std::uint32_t entry) const;
  std::string name(std::uint32_t node) const { return "node " + std::to_string(node); }
  const ir::Container& package_;
  const eval::SceneEvaluator& evaluator_;
  const schema::Composition& c_;
  std::int64_t camera_ = -1;
  std::map<std::uint32_t, std::uint32_t> entry_;  // by node with entries: 0 none, k the entry k - 1
  mutable std::map<std::int64_t, std::shared_ptr<const eval::EvaluatedScene>> moments_;
  mutable std::map<std::pair<std::uint32_t, std::uint32_t>, Layout> laid_;
};

}  // namespace palladion::reference::standing
