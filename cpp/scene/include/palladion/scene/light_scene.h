// What a scene's light is found from at one instant, for whoever keeps how much of it arrives from one frame to another
// (light_keys.h): the frame's 3D alone, by what rays and shadows meet of it. A frame that shows the same places in other
// colours, under brighter lamps or other 2D, has the same.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/scene/description.h"
#include "palladion/scene/light_keys.h"

namespace palladion::scene {

class OpenedScene;

/// What of the light a key instant is asked for, by which its scene has more or less of what the frame shows.
enum class LightOf : std::uint8_t {
  Shares,    // how much of each lamp and of the light from all round arrives: LightScene says what is left out
  Arriving,  // the light that comes to a place other than from its lamps, whose colour everything about it gives: nothing is, but what isn't 3D
};

struct LightScene {
  /// Of one step: the camera, a pinhole; the scene-referred surfaces, opaque in full but for what they let through, each with
  /// its entity; the lamps that throw shadows, each white and of strength 1, with its entity; and the Around, if the frame has
  /// one, as if all of it stood still, without views from other times. No sky, fill, card, air, 2D or finish.
  std::shared_ptr<const FrameDescription> seen;
  Vec3d origin{};  // its own, in the world
};

/// What is on its way between two frames' instants, of the surfaces and lamps by which a light's arrival changes. Two key
/// frames that agree on a place tell nothing of what lay in between, if something may have gone through its light meanwhile
/// and been out of it at both. How far that could be is a proof over the whole span (eval/over.h); a picture is none.
struct Strays {
  struct One {
    std::uint32_t node = 0;    // its place in Composition.nodes
    std::uint32_t entity = 0;  // Draw3::entity, Lamp::entity
    bool lamp = false;
    /// At every instant between: how far from the nearer of its places at the two ends any point of it is, at most, in the scene's lengths.
    /// Of a lamp it is what lies one length before it, so that a turn counts; of one far away that alone.
    /// Of what changes its shape it is the length of the box that holds it at three instants, and `why` says so. Infinite where it is
    /// not known or the thing isn't there all along, for the reason `why`.
    double astray = 0;
    eval::Bounds box;  // of all that it goes through, in the world; empty where not known
    std::string why;
  };
  std::vector<One> all;  // who goes the farthest, first; what rests all along is left out
  double most() const { return all.empty() ? 0 : all.front().astray; }
};

/// The light scenes of an opened scene, each described once for all who ask while it is kept. Any thread.
class LightScenes {
 public:
  /// `shutter`: the job's. A scene is of the middle of a frame's, or of its start where it is sharp.
  LightScenes(std::shared_ptr<const OpenedScene> scene, const eval::Shutter& shutter, const LightKeyRules& rules = {}, LightOf what = LightOf::Shares);
  ~LightScenes();
  /// The scene's under that shutter, one object for all who hold it at the same time: who names a film's frames, and who draws them.
  static std::shared_ptr<const LightScenes> of(const std::shared_ptr<const OpenedScene>& scene, const eval::Shutter& shutter, LightOf what = LightOf::Shares);

  LightOf what() const;
  const LightKeys& keys() const;
  /// By which frame the keys of one are asked for (LightKeys::of): of frames that are one picture the first in the scene, whatever a job
  /// begins with.
  std::int64_t asked(std::int64_t frame) const;
  /// What a frame takes from other instants, by what they show and not by their numbers: the key instants that it reads at every level, how far it
  /// stands between them, what those are lit from themselves, and what goes by between two of them. With what the frame shows
  /// itself it names its picture. So an edit elsewhere leaves it, and one in a key that it reads doesn't.
  ir::Hash name(std::int64_t frame) const;
  /// Of any frame of the scene, a key or not; null where it can't be described. A lamp that gives no light at that instant is
  /// in it where it changes in any way as near as a coarsest pair of keys reaches, since a frame there may be in its light.
  std::shared_ptr<const LightScene> at(std::int64_t frame) const;
  /// Of the two frames' instants and all between them, `from` before `to`; worked out once for all who ask while it is kept.
  std::shared_ptr<const Strays> between(std::int64_t from, std::int64_t to) const;
  /// How many were described so far.
  std::uint64_t made() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> i_;
};

}  // namespace palladion::scene
