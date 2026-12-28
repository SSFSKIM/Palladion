// The ray layout of a copied draw. The builder and the readers of a cut-out must agree, even in different
// subsets of the scene (the lamps', the sky's and the eye's). Decide from the draw, not from who asks.
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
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
    moves.push_back(v.fields || !v.leaves.empty() || (v.of == Of::Stored && w.tables->table(v.table)->sampled(v.column)) ||
                    std::ranges::any_of(v.uses, [&](const auto& u) { return moves[u.value]; }));
  }
  const auto& p = *w.ask->placing;
  for (const auto k : {p.place, p.turn, p.size})
    if (k != eval::kNone && moves[k]) return true;
  return false;
}

inline const eval::Placing::Selection* selection(const scene::Copied& c) {
  const auto& selected = c.places->ask->placing->selected;
  return selected.empty() ? nullptr : &selected.at(c.child);
}

// Count the whole table, including all meshes of each child, before splitting it among the rays' readers.
// A constant choice costs only the rows that show this child. A sampled or computed one reserves every
// row for every possible child: the topology of a refit cannot change when one comes or goes.
inline std::vector<bool> fields(const scene::Scene3& scene) {
  struct Budget {
    std::uint64_t triangles = 0, bytes = 0;
    std::vector<std::uint32_t> draws;
  };
  std::map<const eval::RowTable*, Budget> budgets;
  for (const auto& [run, first] : scene.runs)
    for (std::uint32_t i = 0; run->copied && i < run->draws.size(); ++i) {
      const auto& d = run->draws[i];
      if (!d.copied || d.kind == scene::Draw3::Kind::Kernel) continue;
      const auto& c = *d.copied;
      const auto& w = *c.places;
      if (w.steps > 32 || c.below.size() != 1 || !d.cut_by.empty() || !d.marks.empty()) continue;
      const bool mesh = d.kind == scene::Draw3::Kind::Mesh;
      // Different rungs have different topology. Keep them on the per-row instance path, as well as
      // two moving poses of a rigid field: those can interpolate the whole product of the transforms.
      if (scene::coarsens(d)) continue;
      if (!mesh && (!posed(d) || !rests(*d.shape))) continue;
      const auto steps = mesh ? 1u : steps_of(*d.shape);
      if (steps == 1 && d.model.size() == 2) continue;
      if (w.steps > 1 && steps > 1 && w.steps != steps) continue;
      const auto& table = *w.tables->table(w.ask->table);
      const auto* selected = selection(c);
      const std::uint64_t rows = selected ? selected->rows.size() : table.rows();
      const std::uint64_t triangles = mesh ? c.triangles : d.shape->triangles;
      const std::uint64_t vertices = mesh ? c.vertices : d.shape->vertices;
      const std::uint64_t forms = mesh ? 1 : scene::forms_of(*d.shape);
      if (!rows || table.rows() < 32 || !vertices || !triangles || triangles > 256 || (rows > 256 * forms && triangles > 32)) continue;
      // L40S, 60k copies of 12 triangles, 1080p, eight steps: own bends 325 -> 31 ms, 256 forms
      // 62 -> 33. A single still mesh stayed at 10.3 ms, but its joined bottom took 50 MB. Limit
      // replication without refits to small fields (about 4 MB of bottom-level structure).
      if (mesh && w.steps == 1 && rows * triangles > 65536) continue;
      // Posed cut-outs use their UV area and the stored row scale. Plain meshes need the actual edges.
      if (std::ranges::any_of(d.maps, [&](const auto& m) { return scene::lets_light(d, m); })) {
        const auto k = w.ask->placing->size;
        if (mesh || (k != eval::kNone && w.ask->plan.values[k].of != eval::RowPlan::Value::Of::Stored)) continue;
      }
      if (travels(w)) continue;
      auto& b = budgets[&table];
      b.triangles += rows * triangles;
      if (b.triangles > (1u << 20) || b.bytes > (128u << 20)) continue;
      // Indices, transforms, masks and (where selected) both the resident and layout row lists;
      // the aligned positions at rest and at each refit. Device-specific AS and scratch are charged by the graph.
      const std::uint64_t poses = mesh && w.steps == 1 ? 1 : 1 + std::min(8u, std::max(w.steps, steps));
      const std::uint64_t positions = (rows * vertices * 12 + 15) / 16 * 16;
      b.bytes += rows * ((w.steps == 1 ? 48 : 52) + (selected ? 8 : 0) + triangles * 12) + poses * positions;
      b.draws.push_back(first + i);
    }
  std::vector<bool> out(scene.draw_count);
  for (const auto& [table, b] : budgets)
    if (b.triangles >= 4096 && b.triangles <= (1u << 20) && b.bytes <= (128u << 20))
      for (const auto i : b.draws) out[i] = true;
  return out;
}

}  // namespace palladion::render::shapes
