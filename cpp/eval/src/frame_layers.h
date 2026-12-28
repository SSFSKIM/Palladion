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
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lens.h"
#include "palladion/eval/world_layers.h"
#include "scene_impl.h"

namespace palladion::eval {

/// The scenes that a frame's layers are read from, for whoever keeps them from frame to frame: in each, what Impl::layer_run makes
/// is as it is at its instant.
class LayerScenes {
 public:
  virtual ~LayerScenes() = default;
  /// Those that `at` gave are read no more: before a frame, and after it.
  virtual void release() = 0;
  /// The one at `t`, as it is until then.
  virtual const StepScene& at(std::int64_t t) = 0;
};

class FrameLayers {
 public:
  /// `whole`: the scene is evaluated in full at every instant, for whoever checks that a part of it is enough. `kept`: its scenes
  /// are read, else each is made for this frame.
  FrameLayers(const SceneEvaluator::Impl& e, std::int64_t frame, const Shutter& shutter, bool whole = false, LayerScenes* kept = nullptr);
  ~FrameLayers() {
    if (kept_) kept_->release();
  }
  FrameLayers(const FrameLayers&) = delete;
  FrameLayers& operator=(const FrameLayers&) = delete;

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

  /// A layer on a plane (planes()), or a drawing that lies unevenly on a card.
  struct Plane {
    std::uint32_t node = 0;
    /// At each of moments(): what takes a point (x, y, 0, 1) of the drawing into the world, the last number being the third
    /// of its map onto the plane.
    std::vector<Mat4> map;
    /// The drawing under this, where the node is stretched unevenly, else as its node has it; and what multiplies the widths
    /// of its strokes there.
    std::optional<std::array<double, 6>> stretch;
    double width = 1;
    float opacity = 1, brightness = 1;
    std::uint32_t rank = 0;
    /// Its plane, by the rank of the first ground in it, shown or not: its own ground, or another in the same plane at each of
    /// moments(), to one part in 10^6 of how far off they are.
    std::uint32_t ground = 0;
  };

  /// The pictures of the frame's world, from back to front (snapshot.fbs SeenLayer, but for what they show).
  struct Picture {
    std::uint32_t node = 0;
    std::vector<LayerMap> seen;
    LayerMap laid;  // its layout's, or that of the first of the layouts that each began as the one before was seen
    float z = 0, blur = 0, opacity = 1, brightness = 1;
    /// In a frame with a layer on a plane: its place among all the layers in paint order, from 1, but nothing before
    /// what it lies on, whether that shows or not; and the plane that it stands on, as Plane::ground names it; 0 where it
    /// stands by itself.
    std::uint32_t rank = 0, ground = 0;
    std::array<float, 2> ends{};  // there also `z` as the shutter opens and as it closes
    /// Where it stands on no plane but began as one on a plane was seen (LaidOut::leans): how its drawing lies on the card,
    /// which faces the camera at each of moments(); `ground` is 0. Then it has no `seen`, and `opacity` doesn't hold how it
    /// fades before the lens.
    std::optional<Plane> leans;
  };
  std::vector<Picture> pictures();

  /// What shines on the frame's world (package.fbs WorldLight), in linear sRGB and the world's units and axes; nothing in a scene without.
  struct Lamps {
    std::array<double, 3> fill{1, 1, 1};
    struct One {
      bool far = false;
      Vec3d at{};  // of a far one a unit in the direction in which it stands
      std::array<double, 3> colour{};
      double reach = 0;  // 0: none
      double radius = 0;  // of a far one the tangent of half the angle that it is wide
      bool shadows = true;
    };
    std::vector<One> lamps;
  };
  std::optional<Lamps> lamps();
  /// The plane that a layer which faces the camera has for light: that on which it was laid down, with where its node's own places lie there.
  LaidPlane laid(std::uint32_t node);
  /// The layers that stand in the world and that no picture shows, since the camera has passed them or is about to; and how much of light
  /// a layer stops, whatever the camera sees of it.
  std::vector<std::uint32_t> passed(const std::vector<Picture>& pictures);
  float stops(std::uint32_t node);
  /// What multiplies the widths of the strokes of a layer that faces the camera, in its node's own units.
  float laid_stroke(std::uint32_t node);

  /// The layers on planes, by `rank`. Such a frame, or one with a layer that Picture::leans, is seen by eyes() at each of
  /// moments(), which are the shutter's where one of these is smeared, else the middle alone.
  bool any_plane() const { return planes_; }
  const std::vector<std::int64_t>& moments() const { return moments_; }
  std::vector<Plane> planes();
  struct Seer {
    Mat4 pose{};  // x right, y up, z back
    double fov = 0, near = 0, far = 0;
    Lens lens;  // its aperture and its focus are the middle's at every moment
  };
  std::vector<Seer> eyes();

  /// Why the frame cannot be shown, once flat(), pictures() and planes() were asked for all: of a node each, by name.
  const std::vector<std::pair<std::uint32_t, std::string>>& faults() const { return faults_; }

 private:
  enum class Way : std::uint8_t { Plain, Flat, World, Plane };
  std::uint32_t layer(std::uint32_t node) const { return std::uint32_t(e_.clip_graph->layer_of(node)); }
  const StepScene& at(std::int64_t t);
  const std::optional<SeeingCamera>& camera(std::int64_t t);
  void fault(std::uint32_t node, std::string what);
  /// The map of layer l at `t` by its entry in force, and how far off it is; of one that LaidOut::leans also the whole map,
  /// of which `map` is what is close about its anchor.
  struct Placed : SeenAt {
    std::optional<Homography> whole;
  };
  std::optional<Placed> seen(std::uint32_t l, std::int64_t t);
  /// Whether its entry in force began as one on a plane was seen, or as one that did, and stands on none.
  bool leans(std::uint32_t l) const;
  /// How a drawing is taken whose map is no even one: Plane::stretch and width, and the stretch undone. Nothing where it is
  /// none, said where that is a fault.
  struct Drawing {
    std::optional<std::array<double, 6>> stretch;
    double width = 1;
    std::array<double, 6> back{1, 0, 0, 1, 0, 0};
  };
  std::optional<Drawing> drawing(std::uint32_t l, double width);
  /// Plane::map from the places at each moment, or at the middle for one that is sharp.
  std::vector<Mat4> over_the_shutter(bool sharp, const std::function<std::optional<Mat4>(std::int64_t)>& map_at);
  /// Where the copies of `node`, a Copies of 2D nodes, stand at `t`, and which of its children each shows.
  CopiedRows copied(std::uint32_t node, std::int64_t t);
  /// The one move, in the layer's own space, that takes all of what layer l shows from where it stands in the middle of the shutter to
  /// where it stands at `t`: a group's, which is written on each of its parts. The identity where they part.
  std::array<double, 6> together(std::uint32_t l, std::int64_t t);

  const SceneEvaluator::Impl& e_;
  const bool whole_;
  LayerScenes* const kept_;
  /// What stands between the node and the view group, its own transform included, and what multiplies its strokes there but
  /// for its own StrokeScale.
  struct Own {
    std::array<double, 6> map{};
    double stroke = 1;
  };
  Own own(std::uint32_t node, const StepScene& sc) const;
  /// What node `node` is painted beside, by its order in the middle of the shutter; null: its own place.
  const Ordered::Entry* beside(std::uint32_t node);
  /// The layers in the world that are shown, in paint order.
  std::vector<std::uint32_t> shown();
  /// The layer whose plane layer l is on, by the entries in force; and whether that one is smeared.
  std::optional<std::uint32_t> ground_of(std::uint32_t l) const;
  /// The same of what a shown layer in the world lies or stands on; nothing of one that stands by itself, or on a thing that
  /// is on no plane now.
  std::optional<std::uint32_t> ground_under(std::uint32_t l) const;
  bool smeared(std::uint32_t l) const;
  /// Plane::ground of what lies or stands on ground g, once ranks_ are known; 0 where the ground is not there.
  std::uint32_t plane_of(std::uint32_t g);
  /// Where the eye at `t` sees a point (x, y, z, w) as that of the middle of the shutter does; nothing without a camera.
  std::optional<std::array<double, 4>> as_in_the_middle(const std::array<double, 4>& at, std::int64_t t);
  bool lens_is_finite();

  bool any_ = false, world_ = false, planes_ = false;
  std::vector<Way> stands_;            // by layer
  std::vector<std::uint32_t> choice_;  // by layer: 0, or its entry, counted from 1
  std::vector<std::int64_t> times_, moments_;
  std::vector<std::uint32_t> ranks_;  // by layer: its place in paint order (Picture::rank), once pictures() or planes() was asked
  std::vector<std::uint32_t> planes_of_;  // by layer, a ground: plane_of, once asked for
  std::int64_t opens_ = 0, middle_ = 0, closes_ = 0;
  struct Instant {
    std::int64_t t = 0;
    std::shared_ptr<const EvaluatedScene> made;  // null where `scene` is one of kept_
    std::shared_ptr<const StepScene> scene;
    std::optional<std::optional<SeeingCamera>> camera;
  };
  std::vector<Instant> instants_;
  std::map<std::pair<std::uint32_t, std::int64_t>, RowColumns::Kept> rows_;  // copied's, by the node and the instant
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
