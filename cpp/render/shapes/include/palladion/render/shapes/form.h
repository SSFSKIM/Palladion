// The form `posed.points.v1`: the points of meshes as they are at a frame's moments, whoever poses them. What its bytes mean
// is layout.h's. Header-only on pld_graph, so that who reads it names it without linking a producer.
//
// The form `form.boxes.v1`: the box of every form of the meshes of such a product over all of its steps, seven floats each, the least
// x, y and z, then the greatest, and then the form's stretch: the greatest factor by which it lengthens a way along the mesh, in any
// triangle at any step, from what the mesh is at rest; 1 of one that is not bent. Of a group the boxes lie as groups.h says (Member::box), whoever says what the forms are.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::shapes {

inline constexpr char kForm[] = "posed.points.v1";

inline constexpr char kBoxesForm[] = "form.boxes.v1";
inline constexpr std::uint32_t kBoxBytes = 28;

// And the form `copy.forms.v1`: the one place that says which form each row's copy has, one 32-bit word for each row of each copied draw
// that has several forms (groups.h, forms_table). The form is in the lower 28 bits. The upper four say how coarse the copy is
// drawn, in the picture and by rays: 0 with all of its mesh's triangles, or by which of the mesh's coarser lists (coarser.h), from 1 on. engine.copy_forms
// leaves them 0; engine.copy_rungs (view3d rungs.h) gives the words of a frame whose picture is known, with both.
inline constexpr char kTableForm[] = "copy.forms.v1";
inline constexpr std::uint32_t kFormBits = 28, kFormMask = (1u << kFormBits) - 1;

inline void ensure_table_form(graph::Registry& r) {
  if (r.form(kTableForm)) return;
  graph::Component c;
  c.name = "forms";
  c.kind = gpu::SlotKind::Bytes;
  c.record_bytes = 4;
  std::string error;
  if (!r.add_form({kTableForm, {c}, ""}, &error)) throw std::logic_error("shapes: " + error);
}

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
