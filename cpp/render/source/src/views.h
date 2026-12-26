// The views that a frame's overlay shows (scene::ViewUse), for one size of the output. Each is a frame of its own, drawn in
// the pixels it is shown at: the part of it that is seen, on the frame's own grid where it stands upright and still, so that a
// pixel of the frame is one of its. Under a shutter that it moves or grows in it is drawn once, as it is in the shutter's
// middle, and read from there at each step.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/render/regions/context.h"
#include "palladion/scene/description.h"

namespace palladion::render::source {

struct PlacedViews {
  std::shared_ptr<const scene::FrameDescription> frame;  // the same, but that its uses say where they are read
  struct Shown {
    std::shared_ptr<const scene::FrameDescription> seen;  // the part of the view's frame that is drawn
    std::uint32_t width = 0, height = 0;
  };
  std::vector<Shown> shown;  // by ViewUse::index
};
/// Nothing shown and the frame itself for one without views. Throws std::invalid_argument for what isn't drawn.
PlacedViews place_views(std::shared_ptr<const scene::FrameDescription> frame, std::uint32_t width, std::uint32_t height);

/// The frame as a picture of a part of it: `size` of its units about `middle`, y up from its own middle.
std::shared_ptr<const scene::FrameDescription> part_of(const scene::FrameDescription& frame, const scene::Vec2& middle, const scene::Vec2& size);

/// A flat picture's context beside one of a frame in 3D: drawn by that one's settings, its shutter too, in its own size.
std::shared_ptr<const regions::FrameContext> through_shutter(const std::shared_ptr<const regions::FrameContext>& flat, const schema::PresetSettingsT& settings);

}  // namespace palladion::render::source
