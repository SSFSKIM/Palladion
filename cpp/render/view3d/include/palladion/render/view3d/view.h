#pragma once
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

enum class MeshFetch { Pull, Indexed };

// Prepared by the owner only for candidates that need a view. The caller
// supplies the same description and settings to the shared FrameContext.
// The recording borrows no worker scratch, device address or cache entry.
struct FrameData final {
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&,
            const ResourceFn&, loop::ResidentStore&, const gpu::DeviceLimits* indexed = nullptr);
  const MeshFetch fetch;
  const std::shared_ptr<const scene::FrameDescription> source;
  const std::uint32_t width, height, steps;
  const PreparedView view3d;
  const ResidentMesh& mesh(std::size_t i) const { return meshes_.at(i); }

 private:
  std::vector<ResidentMesh> meshes_;
};

// Optional bounds for restricted composition. Same draws, every shutter step.
regions::Footprint footprint(std::shared_ptr<const FrameData>);

// A recyclable product still stores every component. N3 decides whether
// the actual reader set permits reuse and reports declined groups.
enum class ViewStorage { Stored, Recyclable };
enum class CountLinks { Granted, Requested };
inline const char* view_implementation(gpu::DeviceClass cls, CountLinks counts,
                                       MeshFetch fetch = MeshFetch::Pull) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  if (fetch == MeshFetch::Indexed) {
    if (counts == CountLinks::Requested) return metal ? "abuf_indexed_requested.metal" : "abuf_indexed_requested";
    return metal ? "abuf_indexed.metal" : "abuf_indexed";
  }
  if (counts == CountLinks::Requested) return metal ? "abuf_requested.metal" : "abuf_requested";
  return metal ? "abuf_px_cs.metal" : "abuf_px_cs";
}
// Full-extent producer: cuts within the resolve bound dispatch work,
// not pool storage. Oversized bindings require the separate band chain
// across view and composite; this implementation refuses them by name.
void register_view3d(graph::Registry&, ViewStorage storage = ViewStorage::Stored,
                     CountLinks counts = CountLinks::Granted, MeshFetch fetch = MeshFetch::Pull);

}  // namespace palladion::render::view3d
