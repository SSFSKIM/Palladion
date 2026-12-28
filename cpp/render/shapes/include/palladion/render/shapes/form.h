// The form `posed.points.v1`: the points of meshes as they are at a frame's moments, whoever poses them. What its bytes mean
// is layout.h's. Header-only on pld_graph, so that who reads it names it without linking a producer.
//
// And the form `form.boxes.v1`: the box of every form of the meshes of such a product over all of its steps, six floats each, the least
// x, y and z and then the greatest. Of a group the boxes lie as groups.h says (Member::box), whoever says what the forms are.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::shapes {

inline constexpr char kForm[] = "posed.points.v1";

inline constexpr char kBoxesForm[] = "form.boxes.v1";
inline constexpr std::uint32_t kBoxBytes = 24;

inline void ensure_boxes_form(graph::Registry& r) {
  if (r.form(kBoxesForm)) return;
  graph::Component c;
  c.name = "boxes";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  std::string error;
  if (!r.add_form({kBoxesForm, {c}, ""}, &error)) throw std::logic_error("shapes: " + error);
}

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
