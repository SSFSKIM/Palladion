// What a scene's light is found from at one instant, for whoever keeps how much of it arrives from one frame to another
// (light_keys.h): the frame's 3D alone, by what rays and shadows meet of it. A frame that shows the same places in other
// colours, under brighter lamps or other 2D, has the same.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/scene/description.h"
#include "palladion/scene/light_keys.h"

namespace palladion::scene {

class OpenedScene;

struct LightScene {
  /// Of one step: the camera, a pinhole; the scene-referred surfaces, opaque in full but for what they let through, each with
  /// its entity; the lamps that throw shadows, each white and of strength 1, with its entity; and the Around, if the frame has
  /// one. No sky, fill, card, air, 2D or finish.
  std::shared_ptr<const FrameDescription> seen;
  Vec3d origin{};  // its own, in the world
};

/// The light scenes of an opened scene, each described once for all who ask while it is kept. Any thread.
class LightScenes {
 public:
  /// `shutter`: the job's. A scene is of the middle of a frame's, or of its start where it is sharp.
  LightScenes(std::shared_ptr<const OpenedScene> scene, const eval::Shutter& shutter, const LightKeyRules& rules = {});
  ~LightScenes();

  const LightKeys& keys() const;
  /// Of any frame of the scene, a key or not; null where it can't be described. A lamp that gives no light at that instant is
  /// in it where it changes in any way as near as a coarsest pair of keys reaches, since a frame there may be in its light.
  std::shared_ptr<const LightScene> at(std::int64_t frame) const;
  /// How many were described so far.
  std::uint64_t made() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> i_;
};

}  // namespace palladion::scene
