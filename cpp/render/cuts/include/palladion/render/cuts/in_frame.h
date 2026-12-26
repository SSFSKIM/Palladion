// A frame's cut faces as draws of its own (package.fbs Cutter): what draws a frame, asks rays of it or lights it then
// reads them as it reads any mesh. A face stands where its cutter stands, and is made once for all the frames, and all the
// steps of one, in which the cutter lies alike in the same bodies.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>

#include "palladion/ir/hash.h"
#include "palladion/scene/description.h"

namespace palladion::render::cuts {

using ResourceFn = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;
/// The points of a formula's surface at a step of its values: three numbers for each of its samples, u's one after another.
/// None: nobody can say them.
using PointsFn = std::function<std::vector<float>(const scene::Kernel&, std::size_t step)>;
/// A body given by a formula has its points worked out here, too: at most so many samples.
inline constexpr std::uint32_t kMostSamples = 200 * 200;

/// What faces are made from and the faces themselves, by content alone: for all frames of any package. Bounded; the same
/// faces with or without what it holds. Any thread.
class Faced final {
 public:
  Faced();
  ~Faced();
  struct Frame {
    std::shared_ptr<const scene::FrameDescription> description;
    ResourceFn resources;  // the faces' meshes too, and the skins that their shaders ask (scene::Draw3::skin)
  };
  /// The frame with a run of the faces after its own, in its key views (scene::Around) too; itself where it has none.
  /// `height`: in pixels, for how fine a curved face has to be. Throws std::invalid_argument on a body that cannot be cut.
  Frame of(std::shared_ptr<const scene::FrameDescription>, ResourceFn, std::uint32_t height, const PointsFn& = {});
  std::size_t bytes() const;  // held now

 private:
  struct Impl;
  const std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::cuts
