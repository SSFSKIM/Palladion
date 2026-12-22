// The picture of a moving frame from two 3D views instead of one for every shutter step: each pixel's light at several
// instants of the shutter is looked up in the view nearest in time, at the place the surface seen there comes from
// (shaders/regions/shutter_lookup.slang; perf/tools/motionblur has the method's study).
//
//   engine.shutter   a list of views that know their motion (y10.moving.v1), one overlay that holds through the shutter
//                    or none; the background and frame size as engine.composite has them; for each view the instant it
//                    was drawn at, and where its part of the shutter begins and ends. The picture it writes is a
//                    different one from engine.composite's, so it has a kind and keys of its own.
#pragma once
#include "palladion/graph/registry.h"

namespace palladion::render::regions {

inline constexpr const char* kShutter = "engine.shutter";
inline constexpr std::uint32_t kShutterViews = 2;

/// Whether the picture's extent is one the lookup takes: its tiles in one dispatch.
constexpr bool shutter_extent(std::uint32_t width, std::uint32_t height) {
  return width && height && std::uint64_t((width + 15) / 16) * ((height + 15) / 16) <= 65535;
}

/// The kind and its implementation, on VulkanCore alone until it has been timed on a Mac. After register_composite,
/// whose picture and overlay forms it uses, and after the views' form.
void register_shutter(graph::Registry&);

}  // namespace palladion::render::regions
