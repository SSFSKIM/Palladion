#pragma once
#include <string>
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
  // Draw i's mesh; for a surface given as a formula, one with no entry.
  const ResidentMesh& mesh(std::size_t i) const { return meshes_.at(i); }
  std::uint32_t index_count(std::uint32_t draw) const {
    const auto* s = view3d.surface(draw);
    return s ? s->indices() : mesh(draw).index_count;
  }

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
// How lists of 9 to 32 links are ordered: a list to a group and its four samples one after another (tail.slang), or four
// lists to a group, each sorted once for the samples that see one order (tail_fours.slang). The bytes are the same. The
// list member that carries the group's own name uses the device's sort. The second is not yet timed on Apple.
enum class TailSort { Serial, Parallel };
inline TailSort device_tail_sort(gpu::DeviceClass cls) {
  return cls == gpu::DeviceClass::VulkanCore ? TailSort::Parallel : TailSort::Serial;
}
inline std::string tail_implementation(gpu::DeviceClass cls, CountLinks counts, TailSort sort) {
  std::string id = view_implementation(cls, counts);
  if (sort != device_tail_sort(cls)) id += sort == TailSort::Parallel ? ".parallel32" : ".serial32";
  return id;
}
// Full-extent producer: cuts within the resolve bound dispatch work,
// not pool storage. Oversized bindings require the separate band chain
// across view and composite; this implementation refuses them by name.
// First in each group: .opaque, eligible only when neither meshes nor
// glyphs can build a list. The general member still accepts every view.
void register_view3d(graph::Registry&, ViewStorage storage = ViewStorage::Stored,
                     CountLinks counts = CountLinks::Granted, TileResolve tiles = TileResolve::PerFrame);

// After register_view3d with the same count policy: adds the sort that is not
// the device's own as a second list member of each identity group, for a
// graph::Chooser to select by its tail_implementation name. Without this call
// its pipelines are not warmed.
void register_other_tail32(graph::Registry&, CountLinks counts = CountLinks::Granted);

}  // namespace palladion::render::view3d
