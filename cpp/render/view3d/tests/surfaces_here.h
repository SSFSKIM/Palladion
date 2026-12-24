// Whether a device has what finds a view's surfaces (engine.surfaces), which lamps' shadows and the light from all round
// are asked for: its tests have nothing to run where no form of the kind is registered for the device's class.
#pragma once
#include <algorithm>
#include <string>

#include "palladion/gpu/gpu.h"
#include "palladion/graph/registry.h"
#include "palladion/graph/today.h"
#include "palladion/render/view3d/surfaces.h"

namespace palladion::render::view3d::test {

/// Why not, or "" where it has.
inline std::string surfaces_refusal(const gpu::Device& d) {
  graph::Registry r;
  graph::register_today_kinds(r);
  register_surfaces_kind(r), register_surfaces(r);
  const bool here = std::ranges::any_of(r.implementations(), [&](const auto& i) { return i->kind == kSurfaces && std::ranges::find(i->classes, d.deviceClass()) != i->classes.end(); });
  return here ? "" : std::string("no form of ") + kSurfaces + " is registered on " + gpu::className(d.deviceClass());
}

}  // namespace palladion::render::view3d::test
