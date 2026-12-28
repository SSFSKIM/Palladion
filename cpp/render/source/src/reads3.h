// What the 3D of a description reads beside its meshes and images, its views from other times (scene::Around) too.
#pragma once
#include <algorithm>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/render/regions/context.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/shapes.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/description.h"

namespace palladion::render::source {

/// The tables of its copies.
inline std::vector<std::shared_ptr<const eval::RowWork>> tables_of(const scene::FrameDescription& d) {
  auto works = d.scene3 ? rows::works_of(*d.scene3) : std::vector<std::shared_ptr<const eval::RowWork>>{};
  if (d.around)
    for (const scene::KeyView& k : d.around->keys)
      for (const auto& w : rows::works_of(*k.seen->scene3))
        if (std::ranges::none_of(works, [&](const auto& x) { return x->hash == w->hash; })) works.push_back(w);
  return works;
}

/// What a cut leaves of a body at a view's time: a mesh that the description itself need not have.
inline std::optional<loop::ResidentRequest> other_faces(const scene::FrameDescription& d, const regions::ResourceFn& resources) {
  if (!d.around) return std::nullopt;
  std::vector<ir::Hash> own, others;
  const auto faces = [](const scene::Scene3& in, std::vector<ir::Hash>& to) {
    if (!in.cutters.empty() && in.runs.back().run->draws[0].fleeting) to.insert(to.end(), in.runs.back().run->meshes.begin(), in.runs.back().run->meshes.end());
  };
  faces(*d.scene3, own);
  for (const scene::KeyView& k : d.around->keys) faces(*k.seen->scene3, others);
  std::ranges::sort(others);
  others.erase(std::ranges::unique(others).begin(), others.end());
  std::erase_if(others, [&](const ir::Hash& m) { return std::ranges::binary_search(own, m); });
  if (others.empty()) return std::nullopt;
  return view3d::mesh_request(std::move(others), resources);
}

/// Whether it has a mesh whose points are data over time; then what those are read from: `rest`, for rays the first sample
/// of each too. Throws shapes::Residents::of's.
inline bool has_shapes(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->runs, [](const auto& p) { return p.run->sampled; });
}
inline std::shared_ptr<const shapes::Residents> shapes_of(const scene::FrameDescription& d, loop::ResidentStore& store, const regions::ResourceFn& resources,
                                                          std::shared_ptr<const ir::Blobs> blobs, bool rest) {
  std::vector<const scene::Scene3*> scenes{d.scene3.get()};
  if (d.around)
    for (const scene::KeyView& k : d.around->keys) scenes.push_back(k.seen->scene3.get());
  return shapes::Residents::of(store, scenes, resources, std::move(blobs), rest);
}

}  // namespace palladion::render::source
