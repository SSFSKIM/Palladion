// How a package's layers stand before its camera at an instant: Node.world by the page's arithmetic
// (docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "The arithmetic"), from evaluated values alone.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "homography.h"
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
  /// Laid out as it was seen on a plane: the layout goes through this first, and `stroke` is that of its own units.
  std::optional<Nine> beyond{};
};
/// Quaternions x, y, z, w. A plane's turns it from a card upright before its layout's camera, in that camera's own axes:
/// to the right, up, and back towards the eye.
using Turn = std::array<double, 4>;
enum class Drawn { Upright, AsSeen, InPlan };
/// What an entry on a plane was laid out with.
struct PlaneLayout {
  Eye eye;
  P2 anchor;            // in the layout
  Nine seen{1, 0, 0, 0, 1, 0, 0, 0, 1};  // L: from the layout to the frame, there and then
  double distance = 0;  // its Distance there
  Turn turn{0, 0, 0, 1};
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
  bool fixed(std::uint32_t node) const;  // to the frame
  bool smeared(std::uint32_t node) const;
  /// Of a node that isn't plain. Nothing where it is on the eye or behind it.
  std::optional<Seen> seen(std::uint32_t node, const eval::EvaluatedScene& at) const;
  /// As it was laid out; the scene is only asked for the node's Distance.
  Seen laid(std::uint32_t node) const;
  Place place(std::uint32_t node, double z, const eval::EvaluatedScene& at) const;
  /// Of a layer in the world: whether it is on a plane; and the node whose plane that is, or on whose plane it stands:
  /// the last one down of those on which it lies or stands. Nothing of one that stands by itself, or on what is on no plane now.
  bool on_plane(std::uint32_t node) const;
  std::optional<std::uint32_t> ground(std::uint32_t node) const;
  /// Of one that lies on another, that one.
  std::optional<std::uint32_t> lies_on(std::uint32_t node) const;
  /// Of one on a plane: its layout to the plane's own coordinates, for good (nothing where it was laid out from its edge),
  /// and those to the frame's units, the third number being the distance ahead of the eye. Of one that lies on another,
  /// the plane is that one's.
  std::optional<Nine> onto_plane(std::uint32_t node) const;
  Nine plane_seen(std::uint32_t node, const eval::EvaluatedScene& at) const;
  /// What makes a disc of a point on a plane: its diameter in the frame's units is lens |1 / focus - 1 / z|, held to `most`;
  /// and the distances between which it fades.
  struct Lens {
    double lens = 0, focus = 1, most = 0;
    std::array<double, 2> fades{};
  };
  Lens lens(const eval::EvaluatedScene& at) const;
  /// The disc's diameter in the frame's units, and what the lens leaves of the opacity, z ahead of the eye.
  double disc(double z, const eval::EvaluatedScene& at) const;
  double fade(double z) const;
  /// Of half the camera's angle across the height of the picture.
  double half_tan(const eval::EvaluatedScene& at) const { return 0.5 * c_.frame_size()->y() / eye(at, true).lens; }

  // The page's formulas, for tests.
  struct Layout {
    schema::Stands stands = schema::Stands::World;
    bool as_seen = false;
    P2 anchor;
    Eye eye;
    double distance = 0;
    Seen seen;  // L
    std::int64_t moment = 0;  // when it was laid out
    Drawn drawn = Drawn::Upright;
    Turn turn{0, 0, 0, 1};
  };
  static std::optional<Seen> seen_by(const Layout& l, const Eye& now, double distance);

 private:
  Eye eye(const eval::EvaluatedScene& at, bool world) const;
  const schema::WorldLayer& record(std::uint32_t node, std::uint32_t entry) const { return *c_.nodes()->Get(node)->world()->Get(entry); }
  // By which of its entries a node stands: 0 none, k the entry k - 1. Now, whether it shows or not; and at an instant.
  using Choice = std::function<std::uint32_t(std::uint32_t)>;
  std::uint32_t now(std::uint32_t node) const;
  std::uint32_t chosen(std::uint32_t node, const eval::EvaluatedScene& at) const;
  Choice choice_at(const eval::EvaluatedScene& at) const;
  // The node and the entry on whose plane one is that is on one, its own if it lies on no other's.
  std::pair<std::uint32_t, std::uint32_t> plane_of(std::uint32_t node, std::uint32_t entry, const Choice& choice) const;
  // Of an entry on a plane, by the grounds that `choice` says.
  std::optional<Nine> onto_plane(std::uint32_t node, std::uint32_t entry, const Choice& choice) const;
  Nine plane_seen(std::uint32_t node, std::uint32_t entry, const Eye& eye, const eval::EvaluatedScene& at) const;
  const eval::EvaluatedScene& moment(std::int64_t t) const;
  const Layout& layout(std::uint32_t node, std::uint32_t entry) const;
  std::string name(std::uint32_t node) const { return "node " + std::to_string(node); }
  const ir::Container& package_;
  const eval::SceneEvaluator& evaluator_;
  const schema::Composition& c_;
  std::int64_t camera_ = -1;
  std::map<std::uint32_t, std::uint32_t> entry_;  // by node with entries: 0 none, k the entry k - 1
  std::map<std::uint32_t, std::uint32_t> hidden_;  // the same of those that don't show, on which others may lie or stand
  mutable std::map<std::int64_t, std::shared_ptr<const eval::EvaluatedScene>> moments_;
  mutable std::map<std::pair<std::uint32_t, std::uint32_t>, Layout> laid_;
};

}  // namespace palladion::reference::standing
