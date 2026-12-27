// A frame's surfaces that asked for triangles by the picture, given them: from the frame's description, which says where the
// camera is and what the formulas read, and the height of its picture. What comes out follows from these alone, whoever asks and
// whatever was drawn before.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>

#include "palladion/ir/hash.h"
#include "palladion/scene/description.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::patches {

/// The bytes of a resource, or none.
using Resources = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

struct Choice {
  std::uint32_t height = 0;  // of the picture, in pixels; 0: nothing is chosen
  double smallest = 4;       // pixels: no cell is narrower (grid.h, Rule)
  /// Whose frame it is, and which. Then a surface that rests while the camera goes by has one cut over some frames, good for all
  /// of their cameras, and its points and what rays meet of it are made once. Which frames those are, and the cut, follow from
  /// the scene and the frame's number. Without a scene each frame has its own.
  const scene::OpenedScene* scene = nullptr;
  std::int64_t frame = 0;
};

/// The frame itself where nothing in it asked. A surface whose formula can't be bounded (too long, or not a kernel of the
/// resources) keeps its even grid. May be called from several threads: the bounds of a formula that several frames take are
/// worked out once and kept, a few dozen of them.
std::shared_ptr<const scene::FrameDescription> by_the_picture(std::shared_ptr<const scene::FrameDescription> frame, const Resources& resources, const Choice& choice);

/// Whether anything in it asked.
bool asks(const scene::Scene3& s);

}  // namespace palladion::render::patches
