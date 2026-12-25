// engine.meter: a frame's light before a look, and how far away what is seen stands, for who measures a frame
// (cpp/daemon/jobs' measure). It is added in the place of the finish (graph::FinishBy), so the frame's output kind is the
// one that any picture has: a pixel's three samples of engine.out.rgba8 hold two numbers of twelve bits, which unpack()
// takes back. No frame that is shown has the node.
//
// Inputs: the view and the overlay as the frame's composite reads them (graph::Seen), and the distances in that view, which
// engine.meter.distance finds, a node of the meter's own that draws the solid surfaces once more; or, of a frame without 3D,
// the composed picture, which has no distances. The light is display-linear with white at 1, of the drawing that lies over it
// too, without the scene's exposure.
#pragma once
#include <cmath>
#include <cstdint>
#include <optional>

#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"

namespace palladion::render::view3d {

inline constexpr char kMeter[] = "engine.meter";

/// After register_view3d and the composite, and the output kinds with graph::register_engine_forms.
void register_meter(graph::Registry&);
/// The node, of `seen`, or of `light` where there is none.
graph::NodeRef add_meter(graph::GraphBuilder& b, graph::NodeRef light, const std::optional<graph::Seen>& seen);

/// What it says of a pixel.
struct Metered {
  float light = 0;     // its luminance, from 2^-16 on, to 1/256 of a stop
  /// In metres along the camera's axis, to 0.3%, of the nearest solid surface; 0 where there is none, or a drawing fixed to the
  /// frame covers it. What is not in it: whatever lets light through, a thing that fades in or out too, and flat drawings,
  /// texts and lines that stand in the scene. Over those `light` is theirs too, and the distance is that of the solid thing
  /// behind them, or 0.
  float distance = 0;
};
/// Of the first three bytes of a pixel of engine.out.rgba8.
inline Metered unpack(const std::uint8_t* rgb) {
  const std::uint32_t light = std::uint32_t(rgb[0]) << 4 | rgb[1] >> 4, away = (rgb[1] & 15u) << 8 | rgb[2];
  return {light ? std::exp2(float(light - 1) / 128 - 16) : 0, away ? std::exp2(float(away - 1) / 170 - 8) : 0};
}

}  // namespace palladion::render::view3d
