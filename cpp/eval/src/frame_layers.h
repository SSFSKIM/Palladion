// How the layers of one frame stand (package.fbs Node.world), found from the scene at the few instants that it takes of
// the camera and of the layers' nodes: what a snapshot's Realizer and C12 N1's writer both write a frame's world from, and
// its flat drawings that move in a way of their own.
//
// A frame that shows a layer in the world is taken at one instant, the middle of an open shutter, all but the maps of the
// layers that it smears (docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md). Whether it is such a frame,
// and by which entry a layer stands, is said by its first instant, for the whole of it.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/world_layers.h"
#include "scene_impl.h"

namespace palladion::eval {

class FrameLayers {
 public:
  /// `whole`: the scene is evaluated in full at every instant, for whoever checks that a part of it is enough.
  FrameLayers(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter, bool whole = false);

  /// The instants at which the frame's overlay, and every content, is evaluated: the shutter's, or the one of a frame with
  /// a layer in the world.
  const std::vector<std::int64_t>& times() const { return times_; }
  /// The instant at which it reads what it has once: the shutter's opening, or that one.
  std::int64_t opens() const { return world_ ? middle_ : opens_; }
  /// Whether something stands apart, so that the overlay's walk has nodes to leave out.
  bool any() const { return any_; }
  /// Whether a layer that is shown stands in the world.
  bool world() const { return world_; }
  /// Whether node i's draws, with all below it, are none that the overlay's walk writes: a layer that stands in the world,
  /// or flat but not as the view group places it.
  bool apart(std::uint32_t i) const { return any_ && e_.nodes[i].layered && stands_[layer(i)] != Way::Plain; }

  /// Whether a draw of entity `entity` is fixed to the frame there: by what the finish names (package.fbs FrameFinish.over), or
  /// because it is of a layer whose entry in force says so. Asked in a scene with a finish.
  bool fixed(std::uint32_t entity) const {
    if (e_.fixed(entity)) return true;
    const std::uint32_t l = any_ && entity < e_.fixes_entity.size() ? e_.fixes_entity[entity] : 0;
    return l > 0 && choice_[l - 1] > 0 && e_.layers[l - 1].entries[choice_[l - 1] - 1].stands == schema::Stands::Fixed;
  }

  /// A layer that is flat in a way of its own at instant `t` of times(): what takes its node's space to the frame; what
  /// multiplies its strokes' widths but for its own StrokeScale; what multiplies its alphas and its light. Nothing for one
  /// in the world, and for one that is hidden.
  struct Flat {
    std::array<double, 6> map{};
    double stroke = 1, opacity = 1, brightness = 1;
  };
  std::optional<Flat> flat(std::uint32_t node, std::int64_t t);

  /// The pictures of the frame's world, from back to front (snapshot.fbs SeenLayer, but for what they show).
  struct Picture {
    std::uint32_t node = 0;
    std::vector<LayerMap> seen;
    LayerMap laid;  // its layout's, or that of the first of the layouts that each began as the one before was seen
    float z = 0, blur = 0, opacity = 1, brightness = 1;
  };
  std::vector<Picture> pictures();

  /// Why the frame cannot be shown, once flat() and pictures() were asked for all: of a node each, by name.
  const std::vector<std::pair<std::uint32_t, std::string>>& faults() const { return faults_; }

 private:
  enum class Way : std::uint8_t { Plain, Flat, World };
  std::uint32_t layer(std::uint32_t node) const { return std::uint32_t(e_.clip_graph->layer_of(node)); }
  const EvaluatedScene& at(std::int64_t t);
  const std::optional<SeeingCamera>& camera(std::int64_t t);
  void fault(std::uint32_t node, std::string what);
  /// The map of layer l at `t` by its entry in force, and how far off it is.
  std::optional<SeenAt> seen(std::uint32_t l, std::int64_t t);
  /// The one move, in the layer's own space, that takes all of what layer l shows from where it stands in the middle of the shutter to
  /// where it stands at `t`: a group's, which is written on each of its parts. The identity where they part.
  std::array<double, 6> together(std::uint32_t l, std::int64_t t);

  const SceneEvaluator::Impl& e_;
  const bool whole_;
  bool any_ = false, world_ = false;
  std::vector<Way> stands_;            // by layer
  std::vector<std::uint32_t> choice_;  // by layer: 0, or its entry, counted from 1
  std::vector<std::int64_t> times_;
  std::int64_t opens_ = 0, middle_ = 0, closes_ = 0;
  struct Instant {
    std::int64_t t = 0;
    std::shared_ptr<const EvaluatedScene> scene;
    std::optional<std::optional<SeeingCamera>> camera;
  };
  std::vector<Instant> instants_;
  std::vector<std::pair<std::uint32_t, std::string>> faults_;
};

/// Every instant that a frame may read of the scene, whatever stands in it.
std::vector<std::int64_t> frame_instants(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter);
/// The last instant that frame `frame` may read of the scene.
std::int64_t last_instant(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter);

/// What is wrong with the size of the 2D camera's frame where `scale` is its view group's (H over the frame's height), or
/// nothing. A size that follows a value may come to 0 or below, which no build knows.
std::string frame_size_fault(const SceneEvaluator::Impl& e, double scale);
/// The diagnostic of a frame refused for it, which is then its only one.
void frame_size_refused(const SceneEvaluator::Impl& e, std::int64_t frame, const std::string& what, ir::Diagnostics& diagnostics);

/// The diagnostics of a frame that its layers refuse; `blends`: a flat drawing blends otherwise than by Normal and Plus
/// with a world behind it.
void layer_faults(std::int64_t frame, const std::vector<std::pair<std::uint32_t, std::string>>& faults, bool blends, ir::Diagnostics& diagnostics);

}  // namespace palladion::eval
