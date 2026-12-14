// Both ends of the Y5 port may register first. Neither needs the other's
// implementation or shader library, but the physical layout must agree.
#pragma once
#include <stdexcept>
#include <string>

#include "palladion/graph/registry.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render::regions {

inline void ensure_overlay_form(graph::Registry& r) {
  graph::Component overlay;
  overlay.name = "overlay";
  overlay.kind = gpu::SlotKind::Bytes;
  overlay.record_bytes = 16;
  const graph::Form form{kOverlay, {overlay}, "roundHalf"};
  if (const auto* existing = r.form(kOverlay)) {
    if (*existing != form) throw std::logic_error(std::string(kOverlay) + ": incompatible overlay form");
    return;
  }
  std::string error;
  if (!r.add_form(form, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::regions
