#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <mutex>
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

// The numbers of a frame's triangles, by which a draw of many meshes finds each of them and kernels shade what the raster
// holds (shaders/view3d/shade.slang), in the order of DrawList::order. They are counted in chunks of 1 << bits, each draw
// beginning one, so that a number leads to its draw with one read. The numbers at the end of a draw's last chunk are no
// triangle's: a vertex shader still runs for each of them, and a chunk has to be written for each step, so `bits` is
// what makes the least of both, within the 32 bits of a number.
struct TriangleIds {
  std::uint32_t bits = 0, chunks = 0;
  std::vector<std::uint32_t> first;  // per draw: the number of its first triangle, 0 where it has no numbers
};
// `triangles`: how many each numbered draw has, in their order, with its number among all draws. Throws where
// they are more than 32 bits can tell apart.
// `copied`: the triangles of each copied draw, which have no numbers here, and how many copies it may have; they count for
// `bits`.
TriangleIds number_triangles(std::span<const std::pair<std::uint32_t, std::uint32_t>> triangles, std::size_t draws,
                             std::span<const std::pair<std::uint32_t, std::uint32_t>> copied = {});

// The classes of see-through things whose nearest surfaces are found by themselves: those that only fade now, those that are never
// opaque in the scene, and clear solids (scene::Draw3::glass, clear). Shaders know them by a draw's flags.
enum FrontClass : std::uint32_t { kFrontFading, kFrontGlass, kFrontClear, kFrontClasses };

// Chunks that follow one another.
struct ChunkRange {
  std::uint32_t first = 0, count = 0;
};

// What frames share whose objects only move or change their looks: what they draw and the chunks of its triangles. Made
// once and never changed; it holds no memory of the device.
struct DrawSet {
  /// `meshes`: a set that has all of the scene's; throws std::invalid_argument, by the mesh's name, for one that it has not.
  static std::shared_ptr<const DrawSet> of(const scene::Scene3&, std::uint32_t steps3d, const loop::ResidentSet* meshes);

  std::shared_ptr<const DrawList> list;
  // The meshes the frame reads, each once and in the order of their names.
  struct Mesh {
    ir::Hash name;
    PackedMesh packed;
  };
  std::vector<Mesh> meshes;
  static constexpr std::uint32_t kFormula = UINT32_MAX;
  std::vector<std::uint32_t> mesh_of;  // per draw: which of them, or kFormula where its vertices are made for the frame (DrawList::Surface)
  TriangleIds ids;
  // Where the chunks of DrawList::order's parts begin: fading, films, glass, films_end, clear, others, other_films; before them 0, and
  // last the end.
  std::array<std::uint32_t, 9> parts{};
  // The chunks of the draws with images, ascending; each range as long as it can be.
  struct Imaged {
    ChunkRange chunks;
    DrawList::Images images;
  };
  std::vector<Imaged> imaged;
  std::vector<ChunkRange> two_sided;  // likewise of the draws of which both faces are drawn
  std::vector<abi::Chunk> chunks;  // of the frame's triangles, ids.chunks of them
  ir::Hash name;                   // of their bytes
  std::uint32_t index_count(std::uint32_t draw) const {
    const auto* s = list->surface(draw);
    return s ? s->indices() : meshes.at(mesh_of.at(draw)).packed.index_count;
  }
};

// Where a frame's content is on the device: its DrawSet's meshes and what else it reads, and, where frames follow one
// another, the chunks and the runs of objects that hold still. Never changed; it holds no memory of the device.
struct Residence {
  static constexpr std::uint32_t kNowhere = UINT32_MAX;
  std::shared_ptr<const DrawSet> set;
  // In the order of the meshes' names, so that frames which draw the same ones in another order or number read the same
  // set; then what else they read, and then what is kept of the scene. Null: it reads nothing.
  std::shared_ptr<const loop::ResidentSet> residents;
  std::size_t first_also = 0, also = 0;  // the meshes' number, where `also`'s contents begin, and how many those are
  std::vector<std::uint32_t> meshes;   // per DrawSet::meshes: its place in `residents`
  std::vector<ir::Hash> coarser;       // of those the ones that lie there with their coarser versions, ascending
  // Where each texture of `residents` is, by how it is read (ResidentKey::layout) and its content.
  std::map<std::pair<std::string, ir::Hash>, std::uint32_t> textures;
  std::map<ir::Hash, std::uint32_t> faces;  // likewise of the meshes whose points are data over time (shapes/faces.h)
  std::uint32_t chunks = kNowhere;     // the place of DrawSet::chunks
  struct Run {
    std::uint64_t serial = 0;          // scene::Run3::serial of the run that is kept; 0: none
    std::uint32_t place = kNowhere;    // its looks, and then its places
    bool mirrors = false;              // a place of it does
  };
  std::vector<Run> runs;               // as DrawList::runs; empty: none is kept

  /// Of a set that was made for another frame, which has the meshes and nothing of the scene's.
  static std::shared_ptr<const Residence> in(std::shared_ptr<const loop::ResidentSet>, std::shared_ptr<const DrawSet>);
};

// The sets of the last frames of one scene, or of the few that a frame shows beside each other, whose meshes come from one
// store. Thread-safe: its frames are made on many.
class DrawSets {
 public:
  void beside(std::size_t scenes) {  // a frame shows so many: the last frames of each are kept
    std::lock_guard l(m_);
    most_ = std::max(most_, kKept * scenes);
  }
  std::shared_ptr<const Residence> of(const scene::Scene3&, std::uint32_t steps3d, const ResourceFn&, loop::ResidentStore&,
                                      std::vector<loop::ResidentRequest> also = {}, std::uint32_t picture_height = 0);
  // What frames write anew though it holds still, in bytes, from which on it goes to the device. Less costs a frame less to
  // write, a few microseconds, than another set costs; and where many runs come to rest one after another, not each makes one.
  static constexpr std::uint64_t kWorthKeeping = 16 << 10;

 private:
  static constexpr std::size_t kKept = 4;
  struct Kept {
    std::vector<loop::ResidentRequest> also;  // with no loaders
    std::shared_ptr<const Residence> residence;
    std::vector<std::uint64_t> serials;       // the last frame's, per run
  };
  std::mutex m_;
  std::size_t most_ = kKept;
  std::vector<std::shared_ptr<const Kept>> kept_;  // the last used last
};

// Prepared by the owner only for candidates that need a view. The caller
// supplies the same description and settings to the shared FrameContext.
// The recording borrows no worker scratch or device address.
struct FrameData final {
  // `also`: what else the frame reads, asked for with its meshes, since a frame reads one set. `pictures`: of the cards that
  // are read as pictures. `kept`: the scene's, for frames that follow one another.
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&, const ResourceFn&, loop::ResidentStore&,
            std::vector<loop::ResidentRequest> also = {}, CardFrames pictures = {}, DrawSets* kept = nullptr);
  /// Of another view that reads no mesh or image `of` does not read, from the set that `of` has, so that a frame which draws both
  /// reads one. Throws std::invalid_argument, by the mesh's name, for one that is not in it.
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&, const ResourceFn&, const FrameData& of);
  const std::shared_ptr<const scene::FrameDescription> source;
  const std::uint32_t width, height, steps;
  const CardFrames pictures;
  /// The pictures of cards that stand in light, null without one. A frame drawn step by step draws such a card by its paths.
  const CardPictures* sheets() const { return pictures.at(0) && !pictures.at(0)->sheets.empty() ? pictures.at(0) : nullptr; }
  const std::uint32_t picture_chunks;  // reserve the same numbers for the copies at every step
  const std::shared_ptr<const Residence> residence;
  const std::shared_ptr<const DrawSet> set;
  const std::vector<std::uint8_t> kept;  // per run of the scene: which parts of it are read from the residence (kKept...)
  const PreparedView view3d;
  const bool mirrors;  // the view does at a step, or a surface's place may: front faces may then go clockwise on the screen
  const std::shared_ptr<const loop::ResidentSet>& residents() const { return residence->residents; }
  struct Mesh : PackedMesh {
    std::uint32_t place;  // in residents()
  };
  Mesh mesh(std::size_t draw) const {  // not for one whose vertices are made for the frame
    const std::uint32_t at = set->mesh_of.at(draw);
    return {set->meshes.at(at).packed, residence->meshes.at(at)};
  }
  std::size_t first_also() const { return residence->first_also; }  // of `also`'s contents, among residents()'s
  std::uint32_t index_count(std::uint32_t draw) const { return set->index_count(draw); }
  const TriangleIds& triangle_ids() const { return set->ids; }
  // The chunks of a step: the set's, and one for each card read as a picture, whose number is card_id's.
  std::uint32_t chunk_count() const { return set->ids.chunks + picture_chunks; }
  std::uint32_t card_id(std::uint32_t card) const { return ((set->ids.chunks + card) << set->ids.bits) + 1; }
  // The images' part of a step's records that only the CPU work of a frame's attempt can write (residency.h, handle). `maps`: the
  // handles of the maps in the view's list of surfaces (graph::CpuContext::handles), in the order of FrameDescription::maps.
  void put_images(std::span<std::byte> records, std::span<const std::uint64_t> maps) const;
  /// And of a sky's picture as it is mirrored.
  void put_sky(GlintLight::Picture&) const;
  /// The sampler that mixes the four texels round a place, and stops at the edge.
  std::uint64_t smooth() const { return store_->sampler({}); }
  // Likewise the records of a draw's images that let light through, for a kernel that asks rays (takes.h, Takes::put).
  void put_ray_images(std::uint32_t draw, std::byte* to) const;
  void put_ray_mark(std::uint32_t draw, std::uint32_t which, std::uint32_t step, std::byte* to) const;  // of what is painted onto it, as rays ask it
  // The chunks of DrawList's parts. They are numbered whether or not the frame's graph has a node that looks for them, so
  // one that has it later finds the numbers as they are.
  ChunkRange opaque() const { return range(0, 1); }
  // engine.surfaces.front's of a FrontClass, and with them the copies' of the class, where there are some
  ChunkRange front(std::uint32_t of) const { return of == kFrontClear ? range(5, 6) : of == kFrontGlass ? range(3, 5) : range(1, 3); }
  bool front_copies(std::uint32_t of) const {
    return of != kFrontClear && std::ranges::any_of(view3d.list->copied, [&](const auto& c) { return c.kind == (of == kFrontGlass ? DrawList::Copied::Kind::Glass : DrawList::Copied::Kind::Fading); });
  }
  ChunkRange translucent() const { return range(1, 8); }
  std::array<ChunkRange, 2> films() const { return {range(2, 4), range(7, 8)}; }
  std::array<ChunkRange, 2> listed() const { return {range(1, 2), range(4, 7)}; }  // what of the transparent draws is no film

 private:
  FrameData(std::shared_ptr<const scene::FrameDescription>, const schema::PresetSettingsT&, const ResourceFn&,
            const std::function<std::shared_ptr<const Residence>(const scene::Scene3&, std::uint32_t steps3d)>&, const loop::ResidentStore&,
            CardFrames = {});
  ChunkRange range(int from, int to) const { return {set->parts[from], set->parts[to] - set->parts[from]}; }
  const loop::ResidentStore* store_;  // of the samplers
  struct Head {
    std::uint32_t entry, skin;  // the place in residents() that its corners' own are counted from, or kNowhere
    abi::ImageHead head;
  };
  std::vector<Head> heads_;  // by entry
  struct Image {
    std::uint32_t entry, place, bits;  // the place in residents(), or among the maps
    bool map;
    std::uint64_t sampler;
  };
  std::vector<Image> images_;
  std::uint32_t sky_ = Residence::kNowhere;  // the place of the picture that is mirrored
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
/// engine.view3d for a sharp frame, a view of one step of the exposure, whose picture's edges are cleaned: where it differs
/// visibly from one pixel to the next, a pixel has the light of each surface by its area, and not by what four samples see
/// (src/edge_step.h). The same view and product otherwise, over the same inputs, and a parameter more: the look, as
/// engine.composite has it, since a viewer sees the light through it. lit.h has the same of engine.lit3d. On vulkan_core alone.
inline constexpr char kClean[] = "engine.view3d.clean";
void register_clean_kind(graph::Registry&);
/// From how much on a difference counts, in OKLab times 100, where 2 can just be seen: the preset's choice, by the group that
/// it names for the kind. The first where it names none; 2 cleans every edge there is to see, and 0 none: such a frame is
/// better asked of the plain kinds.
inline constexpr float kEdgeContrasts[] = {16, 8, 32, 2, 0};
std::string edge_group(float contrast);  // "areas.16", and "samples" for 0
float edge_contrast(const graph::ResolvedPreset&, bool lit);  // 0 too where the class has no such kind
/// What such a view reads beside the scene's own: a table, and which triangles lie beside each in its mesh. For FrameData's
/// `also`, after all else in it.
std::vector<loop::ResidentRequest> edge_requests(const scene::Scene3&, const ResourceFn&, std::uint32_t picture_height = 0, std::shared_ptr<const ir::Blobs> blobs = nullptr);
/// The meshes some copies of which may be drawn by coarser lists of their triangles, in a picture so high (0: none), in the
/// names' order. Those are asked for by rung_request.
std::vector<ir::Hash> coarser_meshes(const scene::Scene3&, std::uint32_t picture_height);
/// Whether a node of this kind needs the frame's FrameData (regions::Producers::view).
bool reads_view(std::string_view kind);

// Where Apple's GPUs keep the layers of a view's transparent surfaces: for each sample in the memory of the tile that is
// drawn, by a member of the same group that has .tile after its name and takes the views with few enough triangles, or
// for all in lists. The bytes are the same.
enum class Layers { TileMemory, Lists };

// Full-extent producer: cuts within the resolve bound dispatch work,
// not pool storage. Oversized bindings require the separate band chain
// across view and composite; this implementation refuses them by name.
// With `cards`, a view that reads pictures is shaded from triangle numbers (Metal's .pictures member,
// Vulkan's list member). Without pictures, .opaque takes views where no mesh or glyph can build a list.
/// kClean and its implementation, for vulkan_core; before register_lit_kind, which then has the same of engine.lit3d.
void register_clean(graph::Registry&, ViewStorage storage = ViewStorage::Stored, bool cards = true);
void register_view3d(graph::Registry&, ViewStorage storage = ViewStorage::Stored,
                     CountLinks counts = CountLinks::Granted, TileResolve tiles = TileResolve::PerFrame, bool cards = false,
                     Layers layers = Layers::Lists);

// After register_view3d with the same count policy: adds the sort that is not
// the device's own as a second list member of each identity group, for a
// graph::Chooser to select by its tail_implementation name. Without this call
// its pipelines are not warmed.
void register_other_tail_sort(graph::Registry&, CountLinks counts = CountLinks::Granted);

}  // namespace palladion::render::view3d
