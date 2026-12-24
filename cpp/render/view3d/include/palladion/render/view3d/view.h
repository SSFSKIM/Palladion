#pragma once
#include <span>
#include <string>
#include <utility>
#include <vector>
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/card_pictures.h"
#include "palladion/render/view3d/mesh.h"
#include "palladion/render/view3d/prepare.h"

namespace palladion::render::view3d {

// The numbers of a frame's triangles, for the devices whose raster holds them and whose kernels shade from them
// (shaders/view3d/shade.slang): of its opaque ones, and after them of those that engine.surfaces.front finds. They are counted in chunks of 1 << bits, each draw beginning one, so that a number leads
// to its draw with one read; as few chunks as 32 bits allow.
struct TriangleIds {
  std::uint32_t bits = 0, chunks = 0;
  std::vector<std::uint32_t> first;  // per draw: the number of its first triangle, 0 where it has no numbers
};
// `triangles`: how many each numbered draw has, in their order, with its number among all draws. Throws where
// they are more than 32 bits can tell apart.
TriangleIds number_triangles(std::span<const std::pair<std::uint32_t, std::uint32_t>> triangles, std::size_t draws);

// Prepared by the owner only for candidates that need a view. The caller
// supplies the same description and settings to the shared FrameContext.
// The recording borrows no worker scratch or device address.
struct FrameData final {
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&,
            const ResourceFn&, loop::ResidentStore&, std::vector<loop::ResidentRequest> also = {},
            std::shared_ptr<const CardPictures> = nullptr);
  /// Of another view that reads no mesh and no image `of` does not read, from the set that `of` has, so that a frame which draws both
  /// reads one. Throws std::invalid_argument, by the mesh's name, for one that is not in it.
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&, const ResourceFn&, const FrameData& of);
  const std::shared_ptr<const scene::FrameDescription> source;
  const std::uint32_t width, height, steps;
  const std::shared_ptr<const CardPictures> pictures;  // null: every card is drawn from its paths
  const PreparedView view3d;
  // The meshes the frame reads, each once and in the order of their names, so that frames which draw the same ones in
  // another order or number read the same set; after them `also`, and then the images on its surfaces. Null: it reads none.
  const std::shared_ptr<const loop::ResidentSet>& residents() const { return residents_; }
  std::size_t first_also() const { return first_also_; }  // of `also`'s contents, among residents()'s
  struct Mesh : PackedMesh {
    std::uint32_t place;  // in residents()
  };
  const Mesh& mesh(std::size_t draw) const { return meshes_.at(draw); }  // not for a surface given as a formula
  std::uint32_t index_count(std::uint32_t draw) const {
    const auto* s = view3d.surface(draw);
    return s ? s->indices() : mesh(draw).index_count;
  }
  const TriangleIds& triangle_ids() const { return ids_; }
  // The draws whose triangles have numbers, in the numbers' order: the opaque ones, then those whose nearest surfaces are
  // engine.surfaces.front's, which are transparent, visible and lit: first those that fade, then those of glass
  // (scene::Draw3::glass). They are numbered whether or not the frame's graph has such a node, so a view with any of them
  // uploads a chunk or more for each; a graph that has the node later finds the numbers as they are.
  std::span<const std::uint32_t> numbered() const { return numbered_; }
  std::span<const std::uint32_t> front(bool glass) const { return glass ? numbered().subspan(glass_) : numbered().subspan(view3d.opaque.size(), glass_ - view3d.opaque.size()); }
  // The images' part of a step's records that only the CPU work of a frame's attempt can write (residency.h, handle).
  void put_images(std::span<std::byte> records) const;
  // Likewise the records of a draw's images that let light through, for a kernel that asks rays (takes.h, Takes::put).
  void put_ray_images(std::uint32_t draw, std::byte* to) const;

 private:
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&, const ResourceFn&, loop::ResidentStore*, const FrameData*,
            std::vector<loop::ResidentRequest> also, std::shared_ptr<const CardPictures> read);
  std::shared_ptr<const loop::ResidentSet> residents_;
  std::size_t first_also_ = 0;
  std::vector<Mesh> meshes_;
  std::vector<std::uint32_t> numbered_;
  std::size_t glass_ = 0;  // where those of glass begin
  TriangleIds ids_;
  std::vector<std::pair<std::uint32_t, abi::ImageHead>> heads_;  // by entry
  struct Image {
    std::uint32_t entry, place, bits;
    std::uint64_t sampler;
    gpu::SamplerDesc desc;
  };
  std::vector<Image> images_;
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
// How lists of 9 to 128 links are ordered: a list to a group and its four samples one after another (tail.slang), or
// each sorted once for the samples that see one order, four of the short ones to a group (tail_fours.slang). The bytes
// are the same. The list member that carries the group's own name uses the device's sort. The second is not yet timed
// on Apple.
enum class TailSort { Serial, Parallel };
inline TailSort device_tail_sort(gpu::DeviceClass cls) {
  return cls == gpu::DeviceClass::VulkanCore ? TailSort::Parallel : TailSort::Serial;
}
inline std::string tail_implementation(gpu::DeviceClass cls, CountLinks counts, TailSort sort) {
  std::string id = view_implementation(cls, counts);
  if (sort != device_tail_sort(cls)) id += sort == TailSort::Parallel ? ".parallel" : ".serial";
  return id;
}
/// Whether a node of this kind needs the frame's FrameData (regions::Producers::view).
bool reads_view(std::string_view kind);

// Full-extent producer: cuts within the resolve bound dispatch work,
// not pool storage. Oversized bindings require the separate band chain
// across view and composite; this implementation refuses them by name.
// First in each group: .opaque, eligible only when neither meshes nor
// glyphs can build a list. The general member still accepts every view, and
// with `cards` (Vulkan alone) those whose cards are read as pictures.
void register_view3d(graph::Registry&, ViewStorage storage = ViewStorage::Stored,
                     CountLinks counts = CountLinks::Granted, TileResolve tiles = TileResolve::PerFrame, bool cards = false);

// After register_view3d with the same count policy: adds the sort that is not
// the device's own as a second list member of each identity group, for a
// graph::Chooser to select by its tail_implementation name. Without this call
// its pipelines are not warmed.
void register_other_tail_sort(graph::Registry&, CountLinks counts = CountLinks::Granted);

}  // namespace palladion::render::view3d
