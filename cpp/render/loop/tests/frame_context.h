// The frame context the loop's tests give a position: a real regions::FrameContext over a small description, whose one
// overlay draw's entity is the position, so a producer's call can tell whose frame it was handed.
#pragma once
#include <cstdint>
#include <memory>
#include <utility>

#include "palladion/render/regions/context.h"

namespace palladion::render::loop::test {

inline std::shared_ptr<const regions::FrameContext> frame_context(std::uint32_t pos) {
  scene::Draw2 draw;
  draw.entity = pos;
  scene::DescriptionBuilder b;
  b.overlay_step({std::move(draw)});
  schema::PresetSettingsT s;
  s.output_width = s.output_height = 64;
  s.samples_3d = 4;
  s.shutter_steps = 1;
  return std::make_shared<const regions::FrameContext>(b.finish(), s);
}

inline std::uint32_t position_of(const regions::FrameContext& c) {
  return c.description->overlay.front()->draws.front()->entity;
}

}  // namespace palladion::render::loop::test
