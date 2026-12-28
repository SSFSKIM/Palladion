// The ray layout of a copied draw. The builder and the readers of a cut-out must agree, even in different
// subsets of the scene (the lamps', the sky's and the eye's). Decide from the draw, not from who asks.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "palladion/render/shapes/groups.h"

namespace palladion::render::shapes {

// A single step of a flight may have one matrix too: follow its place through formula columns all the way
// back to the table. Changing the choice of child or hiding a copy isn't travel.
inline bool travels(const eval::RowWork& w) {
  const auto& plan = w.ask->plan;
  std::vector<bool> moves;
  for (const auto& v : plan.values) {
    using Of = eval::RowPlan::Value::Of;
    moves.push_back(!v.leaves.empty() || (v.of == Of::Stored && w.tables->table(v.table)->sampled(v.column)) ||
                    std::ranges::any_of(v.uses, [&](const auto& u) { return moves[u.value]; }));
  }
  const auto& p = *w.ask->placing;
  for (const auto k : {p.place, p.turn, p.size})
    if (k != eval::kNone && moves[k]) return true;
  return false;
}

inline bool field(const scene::Draw3& d) {
  if (!d.copied || d.kind == scene::Draw3::Kind::Kernel) return false;
  const auto& c = *d.copied;
  const auto& w = *c.places;
  if (w.steps > 32 || c.below.size() != 1 || !d.cut_by.empty() || !d.marks.empty()) return false;
  const bool mesh = d.kind == scene::Draw3::Kind::Mesh;
  if (!mesh && (!posed(d) || !rests(*d.shape))) return false;
  if (!mesh && w.steps > 1 && steps_of(*d.shape) > 1 && w.steps != steps_of(*d.shape)) return false;
  const std::uint64_t rows = w.tables->table(w.ask->table)->rows(), triangles = mesh ? c.triangles : d.shape->triangles;
  const std::uint64_t forms = mesh ? 1 : scene::forms_of(*d.shape);
  if (rows < 32 || triangles > 256 || rows * triangles < 4096 || (rows > 256 * forms && triangles > 32)) return false;
  // Bound the additional arrays, including all eight moments: indices once, a transform per row,
  // and the positions for the build at rest and each refit. Device-specific structure sizes are charged by the graph.
  const std::uint64_t vertices = mesh ? c.vertices : d.shape->vertices;
  const std::uint64_t poses = mesh && w.steps == 1 ? 1 : 1 + std::min(8u, std::max(w.steps, mesh ? 1u : steps_of(*d.shape)));
  if (!vertices || rows * triangles > (1u << 20)) return false;
  const std::uint64_t layout = rows * ((w.steps == 1 ? 48 : 52) + triangles * 12);
  const std::uint64_t positions = (rows * vertices * 12 + 15) / 16 * 16;
  if (layout + poses * positions > (128u << 20)) return false;
  // The image filter needs a copy's scale at the hit. On a posed surface its area comes with the shape;
  // the row's size column, if any, has to be readable as it lies. Plain meshes ask about the two edges instead.
  if (std::ranges::any_of(d.maps, [&](const auto& m) { return scene::lets_light(d, m); })) {
    const auto k = w.ask->placing->size;
    if (mesh || (k != eval::kNone && w.ask->plan.values[k].of != eval::RowPlan::Value::Of::Stored)) return false;
  }
  return !travels(w);
}

}  // namespace palladion::render::shapes
