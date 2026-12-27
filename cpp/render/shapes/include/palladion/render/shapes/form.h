// The form `posed.points.v1`: the points of meshes as they are at a frame's moments, whoever poses them. What its bytes mean
// is layout.h's. Header-only on pld_graph, so that who reads it names it without linking a producer.
#pragma once
#include <stdexcept>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::shapes {

inline constexpr char kForm[] = "posed.points.v1";

/// Registers the form where the registry has none.
inline void ensure_form(graph::Registry& r) {
  if (r.form(kForm)) return;
  graph::Component c;
  c.name = "points";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  std::string error;
  if (!r.add_form({kForm, {c}, ""}, &error)) throw std::logic_error("shapes: " + error);
}

}  // namespace palladion::render::shapes
