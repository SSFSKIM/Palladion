// A scene at one instant, for whoever finds the light that comes to its places there and keeps it for other frames (light_keys.h): the
// frame's 3D alone, with all that it shows, since everything about a place gives that light its colour. Of 2D, cards, air and finish it
// has nothing, so a frame that differs in those alone has the same.
#pragma once
#include <cstdint>
#include <memory>

#include "palladion/eval/scene.h"
#include "palladion/scene/description.h"
#include "palladion/scene/light_keys.h"

namespace palladion::scene {

class OpenedScene;

struct LightScene {
  /// Of one step; and its Around, if the frame has one, as if all of it stood still, without views from other times.
  std::shared_ptr<const FrameDescription> seen;
  Vec3d origin{};  // its own, in the world
};

/// The light scenes of an opened scene, each described once for all who ask while it is kept. Any thread.
class LightScenes {
 public:
  /// `shutter`: the job's. A scene is of the middle of a frame's, or of its start where it is sharp.
  LightScenes(std::shared_ptr<const OpenedScene> scene, const eval::Shutter& shutter, const LightKeyRules& rules = {});
  ~LightScenes();
  /// The scene's under that shutter, one object for all who hold it at the same time: who names a film's frames, and who draws them.
  static std::shared_ptr<const LightScenes> of(const std::shared_ptr<const OpenedScene>& scene, const eval::Shutter& shutter);

  const LightKeys& keys() const;
  /// By which frame the keys of one are asked for (LightKeys::of): of frames that are one picture the first in the scene, whatever a job
  /// begins with.
  std::int64_t asked(std::int64_t frame) const;
  /// What a frame takes from other instants, by what they show and not by their numbers: the two that it stands between, and how far. With
  /// what the frame shows itself it names its picture. So an edit elsewhere leaves it, and one in a key that it reads doesn't.
  ir::Hash name(std::int64_t frame) const;
  /// Of any frame of the scene, a key or not; null where it can't be described.
  std::shared_ptr<const LightScene> at(std::int64_t frame) const;
  /// How many were described so far.
  std::uint64_t made() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> i_;
};

}  // namespace palladion::scene
