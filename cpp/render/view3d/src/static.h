#pragma once

#include <cstring>
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d::trial {

inline constexpr char source[] = "trial.static";
inline constexpr char paired[] = "trial.paired";
inline constexpr char form[] = "trial.static.records";
void register_pair(graph::Registry&, ViewStorage);

// Intra-frame only. Mesh, face mode, glyph geometry, paint, entity and
// sample pattern are common in PreparedView. Compare every step, not
// just the two endpoints. Current direct lighting has no scene queries.
// Opaque visibility is deliberately absent from the retained records.
inline bool fixed(const PreparedView& v, std::size_t i) {
  for (std::size_t k = 1; k < v.steps3d; ++k) {
    if (std::memcmp(&v.steps.front(), &v.steps[k], sizeof(StepUniforms)) ||
        std::memcmp(&v.records[i], &v.records[k * v.record_count + i], sizeof(DrawRecord))) return false;
  }
  return true;
}

inline bool cards(const PreparedView& v) {
  // Keep the card batch whole; include depth planes and inverse maps.
  for (auto i = v.meshes.size(); i < v.record_count; ++i)
    if (!fixed(v, i)) return false;
  return true;
}

}  // namespace palladion::render::view3d::trial
