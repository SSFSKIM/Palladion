// How a mesh's posed points lie in a product of the form posed.points.v1: a step after another, and at each, per vertex,
// first its place and its normal as six floats, as every mesh is read, and after those of all vertices the number that the
// colour follows, where it follows one, and then of a bent one that a shader asks where a point is at rest that place, three
// floats a vertex. The triangles are the mesh's own, and lie beside it (faces.h).
//
// Of a mesh that is copied and has several forms, one for each copy or for some of them (scene::Shape::forms), all that is said here
// is of one form, and form k of it lies `k * bytes()` after the first. A mesh that has one form is laid out as it would be alone.
#pragma once
#include <cstdint>

namespace palladion::render::shapes {

inline constexpr char kKind[] = "engine.shapes";  // who writes them of samples
inline constexpr char kBoxesKind[] = "engine.form_boxes";  // and the box of each form (form.h)
inline constexpr char kTableKind[] = "engine.copy_forms";  // and which form each row's copy has (form.h)
inline constexpr char kRungKind[] = "engine.copy_rungs";    // and with it how coarse it is drawn (view3d rungs.h)

struct PosedLayout {
  std::uint32_t steps = 0;     // the mesh's own; 0: there is none
  std::uint32_t vertices = 0;  // at each
  bool valued = false;
  bool rested = false;

  static constexpr std::uint64_t kVertex = 24;
  constexpr std::uint64_t step_bytes() const { return (vertices * (kVertex + (valued ? 4 : 0) + (rested ? 12 : 0)) + 15) / 16 * 16; }
  constexpr std::uint64_t vertices_at(std::uint32_t step) const { return step * step_bytes(); }
  constexpr std::uint32_t values_at() const { return valued ? 6 * vertices : 0; }  // in words from a step's vertices
  constexpr std::uint32_t rest_at() const { return rested ? (valued ? 7 : 6) * vertices : 0; }  // likewise
  constexpr std::uint64_t bytes() const { return steps * step_bytes(); }
  bool operator==(const PosedLayout&) const = default;
};

}  // namespace palladion::render::shapes
