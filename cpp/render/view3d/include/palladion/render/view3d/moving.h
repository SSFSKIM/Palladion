// The 3D view at one instant of the shutter, with where each surface it shows is going: what a shutter of a few views
// is looked up in (regions/shutter.h). Opaque surfaces only.
//
//   engine.view3d.moving   as engine.view3d, whose first three parameters it has: the step that is drawn; and the steps
//                          at the two ends of the part of the shutter that the view stands for, with the scale of the way
//                          between them (above 1 where the later end lies past the last step).
//   y10.moving.v1          ow, s   as y10.v1 has them
//                          motion  RG16Float  px over that part of the shutter, of the pixel's nearest sample
//                          near    R32Float   that sample's depth, reversed; -1 where nothing is drawn
#pragma once
#include <cstdint>

#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr const char* kMovingView = "engine.view3d.moving";
inline constexpr const char* kMoving = "y10.moving.v1";
// A draw's number is a normal half (moving_draw.slang's kMovingDraws).
inline constexpr std::uint32_t kMovingDraws = 30720;

/// Whether the node draws the frame: nothing translucent and no card, and no surface that changes its shape during the
/// shutter. A builder asks it of the description, and the frame keeps its plain steps where it is false.
bool moving_view_draws(const scene::FrameDescription&);

/// The kind, its form and its implementation. On VulkanCore alone, until it has been timed on a Mac.
void register_moving_view(graph::Registry&);

}  // namespace palladion::render::view3d
