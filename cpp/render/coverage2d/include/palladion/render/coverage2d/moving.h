// engine.overlay2d.moving: a flat drawing that moves while the shutter is open, drawn for the whole shutter at once. Each pixel looks at
// the times that it finds for itself (bin_layout.h, "Sweeps"), and the node gives one overlay, on the view's background and so opaque,
// which is the mean of the shutter's light already: who composites it has a still frame. The other way is a step of engine.overlay2d at
// each of a few even times, which is faster where a page of small letters goes by, and shows the steps on hard edges.
//
// So far on Vulkan, for a frame of the overlay alone: without 3D, layers in the world, views, entity ids and shaders of the package that
// paint. What paints a draw and changes meanwhile (a gradient, a picture, a fade) is as at the middle of each eighth of the shutter.
#pragma once
#include <memory>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/coverage2d/sweep.h"

namespace palladion::render::coverage2d {

inline constexpr char kMovingKind[] = "engine.overlay2d.moving";
inline constexpr char kMoving[] = "coverage2d.moving";

// The node's capacities, one for each of bin::kRooms.
inline constexpr std::array<const char*, bin::kRooms.size()> kMovingRooms{"moving_near", "moving_looks", "moving_drawn_looks", "moving_segments", "moving_pieces", "moving_covers", "moving_chords"};

struct Moving {
  ir::Hash hash;  // of what it shows
  bin::Swept swept;
  std::vector<scene::OverlayPart> parts;  // what it is laid out from

  // Of a frame that is described at every step of its shutter. Null: nothing moves. One without `swept` says why the steps draw it.
  static std::shared_ptr<Moving> of(const scene::FrameDescription& frame, int width, int height, const CpuResources& resources,
                                    bin::PathStore* paths = nullptr, SoftStore* soft = nullptr);
};
// Whether an overlay changes over the shutter.
bool overlay_moves(const scene::FrameDescription& frame);

// The kind with its one member, of the group kGroup. Adds no preset line.
void register_moving2d(graph::Registry& r);

}  // namespace palladion::render::coverage2d
