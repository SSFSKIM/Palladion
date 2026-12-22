#pragma once
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

// Prepared by the owner only for candidates that need a view. The caller
// supplies the same description and settings to the shared FrameContext.
// The recording borrows no worker scratch, device address or cache entry.
struct FrameData final {
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&,
            const ResourceFn&, loop::ResidentStore&);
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
// A view granted only its reader's box (RecordContext::needed) may resolve the 8x8 tiles that the motion composite
// visits in it, which the frame both read names, and leave the rest of the box unwritten too. The picture is the same.
// PerFrame: on vulkan_core, where the box is at least 1.5 times those tiles. Held at 1200 MHz, L4 at 4K spent 1.5 ms
// on a million pixels of eight views left out and 0.5 ms more on a million resolved from a list, so that lists win from
// about 1.3 times on. Never and Always are for comparisons; Apple stays with the box until it has its own figures.
enum class TileResolve { PerFrame, Never, Always };
inline const char* view_implementation(gpu::DeviceClass cls, CountLinks counts) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  if (counts == CountLinks::Requested) return metal ? "abuf_requested.metal" : "abuf_requested";
  return metal ? "abuf_px_cs.metal" : "abuf_px_cs";
}
// Full-extent producer: cuts within the resolve bound dispatch work,
// not pool storage. Oversized bindings require the separate band chain
// across view and composite; this implementation refuses them by name.
// First in each group: .opaque, eligible only when neither meshes nor
// glyphs can build a list. The general member still accepts every view.
void register_view3d(graph::Registry&, ViewStorage storage = ViewStorage::Stored,
                     CountLinks counts = CountLinks::Granted, TileResolve tiles = TileResolve::PerFrame);

// After register_view3d with the same count policy. Adds .parallel32 to each
// list identity group. The first list member stays serial; select via graph::Chooser.
// Without this call the alternate pipeline is not warmed.
void register_parallel_tail32(graph::Registry&, CountLinks counts = CountLinks::Granted);

}  // namespace palladion::render::view3d
