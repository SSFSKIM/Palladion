#include "palladion/render/materials/materials.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

#include "glass_step.h"
#include "id_step.h"
#include "lit_step.h"
#include "palladion/eval/shaders.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/pictures/map.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/shadows/placed.h"
#include "palladion/render/rows/rows.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/crowd_tiles.h"
#include "palladion/render/view3d/bracket.h"
#include "palladion/scene/moments.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/scene/cutting.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::materials {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
using enum gpu::Access;
namespace S = schema;
namespace id_step = view3d::id_step;
namespace lit_step = view3d::lit_step;

enum Port : U { Formulas, Seen };  // and the textures last; between them, of a kind that is told what arrives, what lit_step has and then what casts
template <class N>
const auto& textures(const N& node) { return node.inputs.back(); }
template <class N>
bool tiled(const N& node) { return lit_step::kind_of(node) == kTiles; }
template <class N>
bool lit(const N& node) { return node.inputs.size() > lit_step::Front || tiled(node); }
constexpr U textures_port(const NodeShape& node) { return U(node.inputs.size() - 1); }
/// The step whose lamps light a view: its own, but for a wide one, which says.
U light_of(const Node& node) { return node.kind->id == view3d::kWideLitMaterials || node.kind->id == view3d::kWideThroughMaterials ? node.params[node.params.size() - 4].u : node.params[2].u; }
/// Whether it is of a view's see-through fragments (view3d/lit.h, kThroughMaterials), which its own raster lists, and not of its pixels.
template <class N>
bool through(const N& node) { return lit_step::makes_through(lit_step::kind_of(node)); }
/// Whether pixels whose answers bend are asked again, at several places (bends.slang): but for see-through fragments and flat copies all.
template <class N>
bool asks_again(const N& node) { return !through(node) && !tiled(node); }
// How the places are asked that painted surfaces' shaders state (view3d::PlacedBits).
U places_of(const NodeShape& n) { return lit(n) ? n.param("placed")->u : 0; }
U places_of(const Node& n) { return lit(n) ? n.params[n.params.size() - 3].u : 0; }
/// Which of `casters` is in the way of a group of lamps (view3d::scene_of): of what is opaque, and of what is translucent.
std::array<U, 2> in_way(const Node& n, U group) { return {view3d::scene_of(n.params[n.params.size() - 2].u, group), view3d::scene_of(n.params.back().u, group)}; }
template <class N>
const auto& casters(const N& node) { return node.inputs[node.inputs.size() - 2]; }
template <class N>
bool middle(const N& n) { return !tiled(n) && (places_of(n) & view3d::PlacesMiddle); }
template <class N>
bool shared(const N& n) { return !tiled(n) && (places_of(n) & view3d::PlacesOnce); }
template <class N>
U earlier(const N& n) { return shared(n) ? U(n.inputs[n.inputs.size() - 3].size()) : 0; }
shadows::placed::How how_of(const Node& n, const view3d::FrameData& f) {
  const U bits = places_of(n);
  return {.step = middle(n) ? f.view3d.steps3d / 2 : n.params[2].u, .whole = (bits & view3d::PlacesWhole) != 0, .glass = n.params.back().u != ~0u, .moves = (bits & view3d::PlacesMove) != 0};
}
// Step has the view's camera after it. Reported holds the two guarded bump headers, View and the counts. Work holds, after that prefix, what
// Tables, Looks and the values are; the runs; of `lit` the points that need a fit; the points; the lists. Slabs holds each slab's
// dispatch, Fit csFitted's, and Again those of what is asked again: a pass doesn't write where its own dispatches are read from. Meshes and Made are tables that their passes write as they are recorded.
enum Slot : U { Step, Records, Addresses, Meshes, Initial, Work, Report, Made, Slabs, Fit, Changes, Again, Asked, Reported, Middle, kSlots, Extent = kSlots };  // the last of `through` alone
// Where shaders state places, after those: the places (painted_asks.slang's PlacesHead and what is behind it); and where something casts,
// what the rays to them read, find and list, group by group of the lamps (shadows/placed.h).
enum PlaceSlot : U { Places, Shares, Asking, Casters };
template <class N>
U slot_of(const N& node, PlaceSlot s) { return kSlots + U(through(node)) + s - (shared(node) && s >= Asking ? 2 : 0); }
template <class N>
U marks_at(const N& n) { return through(n) ? U(view3d::ThroughMarks) : U(view3d::MaterialsMarks); }
template <class N>
SlotRef placed_slot(const N& n, PlaceSlot s) {
  if (shared(n) && s <= Shares) return SlotRef::output(graph::Port::Main, marks_at(n) + s);
  return SlotRef::own(slot_of(n, s));
}
enum PassAt : U { WriteAddresses, Initialize, InitializeReported, InitializeSlabs, InitializeFit, InitializeAgain, ClearAsked, Handles, ClearHeads, List, Copied, Find, ClearPlaces, ClearAsking, Place, Merge, Few, Many, Gather, Fitted, Shade, Bend, Pick, Repeat, Keep };
constexpr U kBatch = 256;  // fragments that a group of the pass that finds points takes
// Whether a node's surfaces have copies among them, whose list is the last of the view's.
bool of_copies(const NodeShape& n) { return !n.inputs[Formulas].empty() && n.inputs[Formulas].back().form == view3d::kCopiesForm; }

// material_points.slang's and find_materials.slang's.
struct View {
  float origin[3], perspective, ahead[3], exposure, across[3];
  float high = 0;
  float down[3];
  U again = 0;
  float scene[3];
  U again_room = 0;
  U heads = 0, copies = 0, through = 0, none = 0;
  U lists = 0, room = 0, listed = 0, again_listed = 0, pairs = 0, deeps = 0;
};
static_assert(sizeof(View) == 120);
struct Look {
  float own[3][4]{};  // its last column the surface's own colour
  U values = 0, code = 0, lamps = ~0u;  // the places of the lamps that a painted one names, in the frame's, eight bits each; of a
                                        // Matter's face its metal and its roughness, sixteen each
  U cut = 0;                            // kCut, kInsideGiven, kInsideLit; and of a painted one from bit 8 on the lamps' shares that it needn't have
};
static_assert(sizeof(Look) == 64);
struct Run {
  U first, count;
};
struct Inside {  // of a cut face; found_point.slang's
  float own[3][4];     // rows: from a place in the view's space to the one in the space of the body that it belongs to
  float light[4] = {};  // what the body is said to send inside
};
// skin_depth.slang's SkinOf, of a draw's look.
struct Deep {
  float rest[3][4]{};  // from the body's own space to the one that its skin is in, in metres
  float size[3]{};     // what both are multiplied by, along the axes there
  U pad = 0;
  Bytes skin = 0;      // where it lies; 0: the look asks nothing, or is a skin itself
  Bytes pad2 = 0;
};
static_assert(sizeof(Deep) == 80);
struct Code {
  U reads, shift, runs, slabs;
};
struct Slab {
  U x = 64, y = 0, z = 1, runs = 0;
};
// The points' pool gives blocks of 32 words; and of 64 where painted surfaces' have up to 51, so that the most that one group asks
// for, 256 points, stays within what a guarded pool may be asked for (gpu.h, kBumpInFlight).
constexpr U kRunPoints = 64, kReadsUv = 1, kReadsUv2 = 2, kReadsColor = 4, kReadsValue = 8, kAskedOnce = 16, kPainted = 1u << 31, kLampsFrom = 8;
constexpr U block_words(bool lit) { return lit ? 64 : 32; }
constexpr Bytes most_blocks(U words, bool lit) { return 4 * kRunPoints * words / block_words(lit); }  // of one request
/// Code::reads of a shader.
U told(const S::BakedShader& row) { return row.reads() | (row.point() == S::ShaderPoint::PaintedSurface ? kPainted | U(row.lamps()) << kLampsFrom : 0); }
// material_points.slang's arrivingWords.
constexpr U arriving_words(U told) { return std::max<U>(1 + U(std::popcount(told & 0x7fu << 16)) + U(std::popcount(told & 0x43u << 16)) + 4 * (told >> kLampsFrom & 15), told & 1u << 23 ? 9 : 2); }
constexpr U kThroughWords = 5;  // of a fragment that the author's kernel finds
constexpr U point_words(U told, bool through) {
  if (!(told & kPainted)) return through ? kThroughWords : 1;  // a pixel's goes on its shader's list, and in the pool where that is full
  return 13 + (told & kReadsUv ? 5 : 0) + (told & kReadsUv2 ? 4 : 0) + (told & kReadsColor ? 6 : 0) + (told & kReadsValue ? 3 : 0) + arriving_words(told);
}
struct FindPush {
  Bytes shaded, camera, tables, pool, points, counts, slabs, runs;
  U origin[2], end[2];
  Bytes rest;
  U room, looks = 0;
  Bytes moved, k, s, more;
};
static_assert(sizeof(FindPush) == view3d::shaders::push::find_materials::g::size && sizeof(FindPush) <= gpu::kPushBytes &&
              sizeof(FindPush) == view3d::shaders::push::find_painted::g::size && sizeof(FindPush) == view3d::shaders::push::find_through::g::size);
// gather_painted.slang's.
struct GatherPush {
  Bytes shaded, tables, points, runs, slab, view, looks, fit, fits, entries;
  Bytes places, shares, changes, earlier, middle;
};
static_assert(sizeof(GatherPush) == view3d::shaders::push::gather_painted::g::size && sizeof(GatherPush) == view3d::shaders::push::gather_through::g::size);
// merge_places.slang's.
struct MergePush {
  Bytes shaded, tables, points, runs, slab, looks, places, counts, entries;
  U room, slots;
  Bytes earlier, middle, copies;
  U count, stride, steps, pad;
};
static_assert(sizeof(MergePush) == view3d::shaders::push::merge_places::g::size && sizeof(MergePush) == view3d::shaders::push::merge_through::g::size);
constexpr Bytes slots_for(Bytes places) { return std::bit_ceil(2 * places); }
constexpr Bytes places_bytes(Bytes places) { return sizeof(shadows::LightPlacesHead) + places * sizeof(shadows::LightPlace) + 2 * sizeof(U) * slots_for(places); }
// bends.slang's.
struct BendPush {
  Bytes shaded, points, view, looks, rest, others, asked, twice, slabs, runs;
  U origin[2], asking, counts;  // whose lists are counted, and from bit 16 on kTold
  Bytes k, s, more;
};
static_assert(sizeof(BendPush) == view3d::shaders::push::bends::g::size && sizeof(BendPush) <= gpu::kPushBytes);
constexpr U kAgainPlaces = 16, kAgainWords = 3, kAgainRun = 16, kLooksTwice = 1, kLooksAll = 2, kFewPlaces = 4, kBounded = 8, kStrengths = 12;  // material_points.slang's
// cpp/shaderc/src/wrapper.cpp's, for painted_kernel() and surface_kernel().
struct ShadePush {
  Bytes points, runs, looks, view, rest, slab, asked = 0;
  U size = 0, asking = 0;
  Bytes first = 0;
};
struct FoundPush {
  Bytes points, runs, looks, view, rest, slab, shaded, draws, surfaces, moved, asked = 0;
  U size = 0, asking = 0;
  Bytes k, s, more, first;
};
static_assert(sizeof(FoundPush) <= gpu::kPushBytes);
// copied_materials.slang's.
struct CopiedPush {
  Bytes copies, places, looks, tables, worn;
  U own_at, own_stride, draws, wears, first, values, stride, room;
};
static_assert(sizeof(CopiedPush) == view3d::shaders::push::copied_materials::g::size);
constexpr U kPickAcross = 1024;  // csPick's groups
constexpr Bytes kEdgesPs = 2'000'000'000;  // what a film's places aside may take in a view, by their shaders' prices, however little is seen of those
constexpr U kTables = 8;  // the words of Tables before its codes
// After the counts of runs, one for each code. After all of these how many points the list of each code has,
// and then how many of each are asked again, how many it was that bend, and how many of those by how strongly (kStrengths).
enum Told : U { RestNeeded, RunRoom, RestRoom, PlacesNeeded, PlacesRoom, FurtherNeeded, FurtherRoom, ListRoom, AgainRoom, kTold };
constexpr U kEachCode = 4 + kStrengths;  // words
// Of a blurred frame's painted surfaces what each lamp's share goes through meanwhile: arriving.slang's ShareChanges, a table that the
// passes write which gather their light; and further records for the points at which it matters, after all the points.
constexpr U kFurtherStride = 28;  // words
struct ShareChanges {
  U room = 0, nodes = 0, further = 0, further_room = 0;
  Bytes taken = 0;
  std::array<std::array<Bytes, 2>, view3d::kMostNodes> part{};  // an address, a handle
};
template <class N>
const auto& changes(const N& node) { return node.inputs[lit_step::Materials]; }  // of the kinds that make looks
template <class N>
bool changes_in(const N& node) { return lit(node) && !tiled(node) && !changes(node).empty(); }
constexpr U kViewAt = 2 * sizeof(gpu::BumpCounterWords), kHead = kViewAt + sizeof(View);

constexpr U kMostSlabs = 128;  // and so the most dispatches of a pass
static_assert(kMostSlabs >= kMostCodes);
constexpr Bytes align(Bytes v, Bytes to) { return (v + to - 1) / to * to; }

const FrameData& data_of(const void* frame) {
  const auto* d = regions::FrameContext::from(frame).producers.materials.get();
  if (!d) throw std::invalid_argument("the frame context holds nothing of its surfaces' shaders (materials::FrameData)");
  return *d;
}
const S::BakedShader& row_of(const FrameData& d, U code) { return *d.shaders().package().shaders()[d.codes()[code]].row; }

// What a point takes, as cpp/render/package's cost has it; finding it and storing what comes of it is some hundreds of operations.
constexpr Bytes kPointOperations = 500;
constexpr Bytes kDepthOperations = 20'000;  // provisional: of one that asks how deep it lies, the way through a skin's tree
Bytes point_ps(const FrameData& d, U code, gpu::DeviceClass cls) {
  const S::BakedShader& row = row_of(d, code);
  const long double fs = (long double)(row.operations() + kPointOperations + (d.deep() && (row.reads() & eval::kReadsDepth) ? kDepthOperations : 0)) * package::operation_price(cls).value() + (long double)row.texture_reads() * package::read_price().value();
  return Bytes(std::min<long double>(fs / 1000 + 1, 1e18L));
}
bool painted(const FrameData& d, U code) { return row_of(d, code).point() == S::ShaderPoint::PaintedSurface; }
std::string too_dear(const FrameData& d, U code) {
  return "the shader \"" + d.shaders().package().shaders()[d.codes()[code]].name + "\" may take " + std::to_string(row_of(d, code).operations()) + " operations and " +
         std::to_string(row_of(d, code).texture_reads()) + " texel reads at one point, more than this machine's GPU is given time for; lower the limits of its loops";
}

// How a frame's work lies.
struct Layout {
  Bytes view, tables, looks, values, runs, points;  // in Work
  Bytes deeps = 0;         // likewise, a Deep for each look of a draw, where one asks
  Bytes fits = 0;          // likewise, words
  Bytes slabs = 0;         // where they begin among what is uploaded, and after them csFitted's; in Slabs, at 0
  U run_room = 0;                                          // of each code, in runs
  U point_room = 0;                                        // in blocks
  U list_room = 0;                                         // of each code, in points
  Bytes lists = 0;                                         // where they begin
  U rest_room = 0;
  Bytes further = 0;  // where the further records begin
  U further_room = 0;
  // What is asked again: kAgainWords a point, each code's one after another; its runs, likewise; and of each code its slabs, none where
  // the machine is not given the time for so many places of its shader.
  Bytes again = 0, again_runs = 0;
  U again_room = 0, again_run_room = 0, again_slab_count = 0;
  struct Twice { U shift, slabs, runs, count; };  // bends.slang's
  std::vector<Twice> twice;
  Bytes twice_at = 0;
  std::vector<Code> codes;
  U slab_count = 0;
  U codes_at = 0, heads_at = 0, insides_at = 0, wears_at = 0;  // in words from `tables`
  // The looks of copies by their places, numbered on from the draws', and the values of those with numbers of their own: made on the GPU.
  Bytes copy_looks = 0, copy_values = 0;
  U places = 0, stride = 0;
  U copy_first() const { return U((copy_looks - looks) / sizeof(Look)); }
};
// GPU table for one recording of a flat copy's draws. The local basis belongs to the draw,
// the projected texel grid to the copy. The rows supply the axis out of the plane as well:
// the place at which a stroke asks for light need not lie on its card.
struct TileDraw {
  Bytes matrices, values;
  U stride, steps, params, pad;
  float place[3][4];
  std::array<std::array<scene::Vec2, 3>, 2> uv;
  float over[9], below[9];
  U own[5], align;
  view3d::abi::Look look;
};
static_assert(sizeof(TileDraw) == 288);
struct TilePush {
  Bytes shaded, tiles, draws, tables, worn, reported;
  U draw_at, wears, first, values, stride, room;
};
static_assert(sizeof(TilePush) == view3d::shaders::push::tile_copies::g::size);
constexpr Bytes kTileHead = lit_step::kLitWords * sizeof(Bytes) + sizeof(view3d::abi::Shaded) + sizeof(view3d::abi::Run);
Bytes tile_table(const FrameData& d) {
  return kTileHead + d.looks().size() * sizeof(TileDraw) + d.fields().size() * sizeof(view3d::abi::CopyParam);
}
Bytes tile_work(const Layout& l) {
  return align(l.further, 16);
}
constexpr Bytes tile_storage(Bytes capacity) {
  return capacity * (sizeof(view3d::abi::Chunk) + sizeof(view3d::abi::Look) + sizeof(view3d::abi::Place));
}

// Of a model or of the placement below the row, just the linear part at the shutter's middle.
// The origin is taken from the tile, already in frame-relative coordinates.
template <class Steps>
void middle_axes(float (&out)[9], const Steps& steps, bool middle) {
  if (steps.empty()) {
    out[0] = out[4] = out[8] = 1;
    return;
  }
  const auto model = [&](std::size_t i) {
    if constexpr (std::is_same_v<std::remove_cvref_t<decltype(steps[i])>, scene::Pose>) return steps[i];
    else return scene::Pose(steps[i]);
  };
  const auto b = view3d::bracket(steps.size(), middle, 8);
  const auto mat = scene::Between(model(b.a), model(b.b)).at(b.at);
  for (int c = 0; c < 3; ++c)
    for (int r = 0; r < 3; ++r) out[c * 3 + r] = float(mat[4 * c + r]);
}

void tile_addresses(RecordContext& c, gpu::Pipeline* pipeline, const FrameData& d, const Layout& l) {
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;
  const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
  const auto& f = d.view();
  const auto& scene = *f.source->scene3;
  const auto head = lit_step::head(c, *e, f, addr(2));
  std::memcpy(row.bytes.data(), head.data(), head.size() * sizeof(Bytes));
  view3d::abi::Shaded shaded{};
  shaded.step = addr(1);
  shaded.runs = addr(0) + kTileHead - sizeof(view3d::abi::Run);
  // One chunk per tile. Its synthetic triangle is tile + 1. All share the same run.
  const Bytes start = addr(4) + tile_work(l);
  view3d::abi::Run run{start, start + l.places * sizeof(view3d::abi::Place), 0, 0};
  shaded.copies = run.looks + l.places * sizeof(view3d::abi::Look);
  std::memcpy(row.bytes.data() + head.size() * sizeof(Bytes), &shaded, sizeof shaded);
  std::memcpy(row.bytes.data() + kTileHead - sizeof run, &run, sizeof run);
  const auto works = rows::works_of(scene);
  const auto input = [&](const auto& w) {
    const auto it = std::ranges::find(works, w.hash, [](const auto& a) { return a->hash; });
    if (it == works.end()) throw std::logic_error("missing table of a painted copy");
    return addr(5 + U(it - works.begin()));
  };
  const auto params_at = kTileHead + d.looks().size() * sizeof(TileDraw);
  U params = 0;
  for (std::size_t k = 0; k < d.looks().size(); ++k) {
    const U draw = d.looks()[k].draw;
    const auto& of = scene.draw(draw);
    if (!of.copied || draw >= d.tiles().size()) continue;
    const auto& copy = *of.copied;
    TileDraw t{};
    for (std::size_t i = 0; i < 3; ++i) std::ranges::copy(d.tiles()[draw].place[i], t.place[i]);
    t.uv = d.tiles()[draw].uv;
    middle_axes(t.over, of.model, scene.middle), middle_axes(t.below, copy.below, scene.middle);
    t.look = f.view3d.look(scene, draw);
    const auto where = rows::layout_of(*copy.places);
    t.matrices = input(*copy.places) + 4 * where.matrices;
    t.stride = U(where.matrices_of(1) - where.matrices), t.steps = where.steps;
    std::ranges::fill(t.own, UINT32_MAX);
    if (copy.looks) {
      const auto values = rows::layout_of(*copy.looks);
      const auto& plan = copy.looks->ask->plan;
      t.values = input(*copy.looks);
      for (std::size_t j = 0; j < copy.own.size(); ++j)
        if (copy.own[j] != UINT32_MAX) t.own[j] = U(values.kept.at(copy.own[j]));
      t.params = U((params_at - kTileHead) / 4) + 2 * params;
      for (const auto& p : copy.params) {
        const view3d::abi::CopyParam param{U(values.kept.at(p.value) + p.component), plan.values.at(plan.wanted.at(p.value)).width};
        std::memcpy(row.bytes.data() + params_at + (params++) * sizeof param, &param, sizeof param);
      }
    }
    std::memcpy(row.bytes.data() + kTileHead + k * sizeof t, &t, sizeof t);
  }
  const view3d::abi::Addresses push{row.address, addr(0), U(row.bytes.size() / sizeof(Bytes)), 0};
  e->dispatch(pipeline, &push, sizeof push, (push.words + 63) / 64);
  e->end();
}

// No inverse matrices or row parameters for copies of the other raster. The
// compact place numbers themselves are shared across both, and must not change.
U places_of(const FrameData& d, const void* frame, bool listed) {
  if (!d.copied() || d.view().view3d.list->copied.empty()) return 0;
  const auto& scene = *d.view().source->scene3;
  if (std::ranges::none_of(d.view().view3d.list->copied, [&](const auto& x) {
        const auto& draw = scene.draw(x.draw);
        return draw.shader && draw.translucent == listed;
      })) return 0;
  return view3d::Copies::of_frame(frame, d.view()).head.places;
}

// Of the records but a pixel's first: the others of `seen`, or of see-through fragments all.
Bytes rest_room(const SizeContext& c) {
  const Bytes pixels = Bytes(c.width) * c.height;
  if (tiled(*c.nodes.front())) return c.nodes.front()->params[3].u;
  if (through(*c.nodes.front())) return std::max<Bytes>(c.learned[2].value_or(std::max<Bytes>(pixels / 8, 4096)), 1);
  return std::min(3 * pixels, c.learned[2].value_or(view3d::first_rest(pixels)));
}

// The least shift of a slab with which `runs` of each of so many codes make no more slabs than there are.
U least_shift(Bytes runs, std::size_t codes) {
  U shift = 6;
  while ((Bytes(1) << shift) < runs && (runs >> shift) + 1 > std::max<Bytes>(kMostSlabs / std::max<std::size_t>(codes, 1), 1)) ++shift;
  return shift;
}

// `pixels`: of the view.
Layout layout(const FrameData& d, Bytes pixels, U places, Bytes blocks, Bytes runs, Bytes rest, Bytes further, Bytes list_room, Bytes again, bool lit, Bytes bound_ps, gpu::DeviceClass cls) {
  Layout l;
  const U codes = U(d.codes().size());
  l.run_room = U(runs), l.point_room = U(blocks), l.rest_room = U(rest), l.further_room = U(further), l.list_room = U(list_room);
  for (U k = 0; k < codes; ++k) {
    U shift = least_shift(runs, codes);
    const Bytes run_ps = kRunPoints * point_ps(d, k, cls) * (again && !(told(row_of(d, k)) & kAskedOnce) ? 2 : 1);  // asked at a second place too
    // As few as the bound on a dispatch allows.
    while ((Bytes(1) << shift) < runs && (!bound_ps || (run_ps << (shift + 1)) <= bound_ps)) ++shift;
    l.codes.push_back({told(row_of(d, k)), shift, k * l.run_room, l.slab_count});
    l.slab_count += U((runs + (Bytes(1) << shift) - 1) >> shift);
  }
  l.again_room = U(again), l.again_run_room = U((again + kAgainRun - 1) / kAgainRun);
  for (U k = 0; k < codes && again; ++k) {
    U shift = least_shift(l.again_run_room, codes);
    const Bytes run_ps = kAgainPlaces * kAgainRun * point_ps(d, k, cls);
    while ((Bytes(1) << shift) < l.again_run_room && (!bound_ps || (run_ps << (shift + 1)) <= bound_ps)) ++shift;
    // By its price where every pixel is listed, and not by the room that earlier frames made it have: or a picture hung on them.
    const bool asks = !(l.codes[k].reads & kAskedOnce) && (!bound_ps || (run_ps << least_shift(pixels / kAgainRun + 1, codes)) <= bound_ps);
    l.twice.push_back({shift, l.again_slab_count, k * l.again_run_room, asks ? U((l.again_run_room + (Bytes(1) << shift) - 1) >> shift) : 0});
    l.again_slab_count += l.twice.back().count;
  }
  const Bytes draws = d.view().source->scene3->draw_count, looks = d.looks().size();
  l.view = kViewAt;
  l.tables = align(kHead + (kEachCode * codes + kTold) * sizeof(U), 16);
  l.codes_at = U(kTables + 4 * codes + draws);
  l.heads_at = U(align(l.codes_at + 2 * looks, 4));  // after the looks' materials the lamps that they name; a head has an address in it
  l.insides_at = U(l.heads_at + looks * (sizeof(view3d::abi::ImageHead) / sizeof(U)));  // and of cut faces their Insides
  l.wears_at = U(l.insides_at + looks * sizeof(Inside) / sizeof(U));
  l.looks = align(l.tables + l.wears_at * sizeof(U) + d.wears().size() * sizeof(FrameData::Wear) + d.fields().size() * sizeof(FrameData::Field), 16);
  l.deeps = l.looks + looks * sizeof(Look);
  l.values = l.deeps + (d.deep() ? looks * sizeof(Deep) : 0);
  l.twice_at = align(l.values + d.value_words() * sizeof(U), 16);
  l.runs = l.twice_at + l.twice.size() * sizeof(Layout::Twice);
  l.places = places, l.stride = (d.own_words() + 3) & ~3u;  // a handle lies on 8 bytes
  l.copy_looks = l.looks + align(l.runs + codes * runs * sizeof(Run) - l.looks, sizeof(Look));
  l.copy_values = l.copy_looks + places * sizeof(Look);
  l.points = places ? l.copy_values + Bytes(places) * l.stride * sizeof(U) : l.runs + codes * runs * sizeof(Run);
  l.slabs = l.runs;
  // As many as there can be painted points.
  U least = 0;
  for (const Code& c : l.codes)
    if (c.reads & kPainted) least = least ? std::min(least, point_words(c.reads, false)) : point_words(c.reads, false);
  l.fits = l.points;
  if (least) l.points = align(l.fits + blocks * block_words(true) / least * sizeof(U), 16);
  l.lists = l.points + blocks * block_words(lit) * sizeof(U);
  l.further = l.lists + codes * list_room * sizeof(U);
  l.again = l.further + further * kFurtherStride * sizeof(U);
  l.again_runs = l.again + 2 * kAgainWords * codes * again * sizeof(U);  // those that are asked, and before that all that bend
  return l;
}
template <class Context>
Layout layout_of(const Context& c, const Sizes& s, gpu::DeviceClass cls) {
  // As `sizes` had it: the counts carry the rooms, so that an attempt's CPU work and its recording see one layout.
  const auto total = [&](std::string_view name) { return std::ranges::find(s.counts, name, &Count::name)->total; };
  const FrameData& d = data_of(c.frame);
  return layout(d, Bytes(c.width) * c.height, U(total("copies")), total("blocks"), total("runs"), total("rest"), total("further"), total("lists"), total("again"), lit(*c.nodes.front()), total("bound"), cls);
}

U widest(const FrameData& d, bool through) {
  U words = 0;
  for (U k = 0; k < d.codes().size(); ++k) words = std::max(words, point_words(told(row_of(d, k)), through));
  return words;
}

constexpr Bytes kMostStated = shadows::placed::kMostPlaces - 64;
// Of places that shaders state: a guess at first, some hundred pixels to a mark.
Bytes stated_room(const SizeContext& c) {
  const Bytes pixels = Bytes(c.width) * c.height;
  return std::min<Bytes>((std::max<Bytes>(c.learned[4].value_or(std::max<Bytes>(pixels / 64, 4096)), 1) + 63) / 64 * 64, kMostStated);
}

// What askedPlace of material_points.slang finds, and the first of it that is clear before anybody writes.
constexpr Bytes asked_cleared(Bytes width, Bytes height) { return 2 * width * height * sizeof(U); }
constexpr Bytes asked_bytes(Bytes width, Bytes height, Bytes rest) { return (3 * width * height + (width + 7) / 8 * ((height + 7) / 8) + rest) * sizeof(U); }

// Points of one shader that are asked again, of any: along the edges in a material, at a guess at first. 0 where none is.
Bytes again_points(const SizeContext& c, const FrameData& d) {
  const Node& node = *c.nodes.front();
  if (!asks_again(node)) return 0;
  bool any = false;
  for (U k = 0; k < d.codes().size(); ++k) any = any || !(row_of(d, k).reads() & kAskedOnce);
  const Bytes pixels = Bytes(c.width) * c.height;
  return any ? std::max<Bytes>(std::min(4 * pixels, c.learned[4 + (places_of(node) != 0) + changes_in(node)].value_or(std::max<Bytes>(pixels / 16, 1024))), 1) : 0;
}

// Of each list.
constexpr Bytes most_listed(Bytes pixels, std::size_t codes) { return 2 * pixels / codes; }

Sizes sizes(const SizeContext& c, gpu::DeviceClass cls) {
  Sizes s;
  const FrameData* data;
  try {
    data = &data_of(c.frame);
  } catch (const std::invalid_argument& e) {
    s.error = e.what();
    return s;
  }
  const FrameData& d = *data;
  if (d.codes().empty()) {
    s.error = "no surface of the frame wears a shader";
    return s;
  }
  const Node& node = *c.nodes.front();
  const bool lit = materials::lit(node);
  if (!lit && d.painted()) s.error = "a painted surface, and the node of its shader is not told what light arrives";
  else if (tiled(node)) {
    if (d.tiles().size() != d.view().source->scene3->draw_count || node.inputs[Formulas].size() != rows::works_of(*d.view().source->scene3).size())
      s.error = "the flat copies' shapes or tables are not those of the frame";
  } else if (lit) s.error = lit_step::refusal(c, d.view());
  if (!s.error.empty()) return s;
  if (textures(node).size() != d.made_inputs()) {
    s.error = "the graph has " + std::to_string(textures(node).size()) + " textures for the surfaces' shaders, and their frame " + std::to_string(d.made_inputs());
    return s;
  }
  const Sizes view = tiled(node) ? Sizes{} : id_step::sizes(c);
  if (!view.error.empty()) return view;
  const bool listed = through(node) || tiled(node);
  const Bytes pixels = Bytes(c.width) * c.height, rest = rest_room(c), words = widest(d, listed), kBlockWords = block_words(lit);
  const Bytes groups = listed ? (rest + kBatch - 1) / kBatch : Bytes((c.width + 7) / 8) * ((c.height + 7) / 8);
  if (listed && (c.width > 65535 || c.height > 65535 || rest > UINT32_MAX / 4)) {
    s.error = "the fragments of a view's see-through surfaces that wear shaders exceed guarded pool addressing";
    return s;
  }
  // The most points that there can be, and how many there is room for at first.
  // A small picture has room for each of its pixels, a large one at first for half of them.
  // (Beside its points, a request is rounded up to a block, and there is one for each shader that a group shows.)
  const Bytes blocks = std::min((listed ? rest : 4 * pixels) * (words + kBlockWords - 1) / kBlockWords + (listed ? groups * d.codes().size() : 0),
                                c.learned[0].value_or((listed ? rest * words : pixels <= 1u << 20 ? pixels * words * 5 / 4 : pixels * words / 2) / kBlockWords + groups) + most_blocks(words, lit));
  const Bytes runs = listed ? 4 * groups : std::min(4 * groups + 1, c.learned[1].value_or(groups + groups / 4) + 1);
  if (blocks > UINT32_MAX / kBlockWords || blocks > UINT32_MAX - Bytes(gpu::kBumpInFlight) * most_blocks(words, lit)) {
    s.error = "the points of a view's surfaces that wear shaders exceed guarded pool addressing";
    return s;
  }
  // Further records: along the edges of what goes past, at a guess at first. A place in Work is told in words.
  const Bytes further = changes_in(node) ? std::max<Bytes>(std::min(8 * pixels, c.learned[places_of(node) ? 5 : 4].value_or(std::max<Bytes>(pixels / 16, 256))), 1) : 0;
  // Points of one shader that are listed, of any: those along edges, at a guess at first. One may need far more than the others, whose
  // room is as large, so there is a bound on them all: what is past it lies in the pool, in runs of the group that found it.
  const Bytes list_room = listed ? 1 : std::max<Bytes>(std::min(most_listed(pixels, d.codes().size()), c.learned[3].value_or(pixels <= 1u << 20 ? pixels : pixels / 8)), 1);
  const Bytes again = again_points(c, d);
  if (blocks * kBlockWords + d.codes().size() * (list_room + 2 * kAgainWords * again) + further * kFurtherStride > UINT32_MAX) {
    s.error = "the points of a view's surfaces that wear shaders exceed what is numbered";
    return s;
  }
  const U copies = tiled(node) ? U(std::min<Bytes>(rest, std::max<Bytes>(c.learned[2].value_or(32768), 1))) : places_of(d, c.frame, listed);
  const Layout l = layout(d, pixels, copies, blocks, runs, rest, further, list_room, again, lit, c.dispatch_bound_ps, cls);
  if ((l.points - l.looks) / sizeof(U) > UINT32_MAX) s.error = "the materials of a frame's copies take more than is numbered";
  if (!s.error.empty()) return s;
  s.slots.assign(kSlots, 0);
  if (tiled(node)) {
    s.slots[Step] = sizeof(view3d::StepUniforms) + sizeof(view3d::SurfaceCamera);
    s.slots[Records] = lit_step::bytes(d.view());
    s.slots[Addresses] = s.slots[Meshes] = tile_table(d);
  } else {
    s.slots[Step] = view.slots[0] + sizeof(view3d::SurfaceCamera), s.slots[Records] = view.slots[1];
    s.slots[Addresses] = view.slots[id_step::kAddresses], s.slots[Meshes] = view.slots[view3d::raster_step::kMeshes];
    if (lit) {
      s.slots[Records] += lit_step::bytes(d.view());
      for (const U k : {Addresses, Meshes}) s.slots[k] += lit_step::head_words(node) * sizeof(Bytes);
    }
  }
  s.slots[Made] = d.made().size() * sizeof(Bytes);
  s.slots[Slabs] = l.slab_count * sizeof(Slab), s.slots[Fit] = sizeof(Slab);
  s.slots[Changes] = further ? sizeof(ShareChanges) : 2 * sizeof(Bytes) * earlier(node);
  if (middle(node)) s.slots[Middle] = lit_step::camera_lamps_bytes(d.view()) + sizeof(view3d::abi::Place) * d.view().source->scene3->draw_count;
  s.slots[Again] = asks_again(node) ? std::max(l.again_slab_count, 1u) * sizeof(Slab) : 0;
  s.slots[Asked] = !asks_again(node) ? 0 : l.again_slab_count ? asked_bytes(c.width, c.height, rest) : sizeof(U);
  if (!lit) s.absent = {Fit};
  if (!asks_again(node)) s.absent.insert(s.absent.end(), {Again, Asked});
  if (!s.slots[Changes]) s.absent.push_back(Changes);
  if (!middle(node)) s.absent.push_back(Middle);
  s.slots[Initial] = l.slabs + s.slots[Slabs] + s.slots[Fit] + s.slots[Again];
  s.slots[Work] = tiled(node) ? tile_work(l) + tile_storage(copies) : l.again_runs + d.codes().size() * l.again_run_room * sizeof(Run);
  s.slots[Reported] = s.slots[Report] = kHead + (kEachCode * d.codes().size() + kTold) * sizeof(U);
  if (c.slot_bytes_limit && s.slots[Work] > c.slot_bytes_limit) s.error = "the points of a view's surfaces that wear shaders need banding: a slot exceeds the contiguous byte limit";
  Bytes operations = 0, reads = 0, most_operations = 0, most_reads = 0;
  for (U k = 0; k < l.codes.size(); ++k) {
    const Bytes slabs = (runs + (Bytes(1) << l.codes[k].shift) - 1) >> l.codes[k].shift, a_slab = std::min<Bytes>(runs, Bytes(1) << l.codes[k].shift) * kRunPoints;
    const Bytes most = (Bytes(1) << 56) / a_slab / slabs;
    const Bytes times = again && !(row_of(d, k).reads() & kAskedOnce) ? 2 : 1;
    const Bytes o = std::min<Bytes>(times * (row_of(d, k).operations() + kPointOperations), most) * a_slab, t = std::min<Bytes>(times * row_of(d, k).texture_reads(), most) * a_slab;
    operations += o * slabs, reads += t * slabs, most_operations = std::max(most_operations, o), most_reads = std::max(most_reads, t);
  }
  Bytes twice_operations = 0, twice_reads = 0, twice_most_operations = 0, twice_most_reads = 0;
  for (U k = 0; k < l.twice.size(); ++k) {
    const Bytes slabs = l.twice[k].count, a_slab = std::min<Bytes>(l.again_run_room, Bytes(1) << l.twice[k].shift) * kAgainRun * kAgainPlaces;
    if (!slabs) continue;
    const Bytes most = (Bytes(1) << 56) / a_slab / slabs;
    const Bytes o = std::min<Bytes>(row_of(d, k).operations() + kPointOperations, most) * a_slab, t = std::min<Bytes>(row_of(d, k).texture_reads(), most) * a_slab;
    twice_operations += o * slabs, twice_reads += t * slabs, twice_most_operations = std::max(twice_most_operations, o), twice_most_reads = std::max(twice_most_reads, t);
  }
  if (through(node)) {
    s.slots.push_back(0);
    s.extents.assign(s.slots.size(), {0, 0});
    s.extents[Extent] = {c.width, c.height};
  }
  const U stated = places_of(node);
  const Bytes places = stated ? stated_room(c) : 0;
  if (stated && !shared(node)) s.slots.push_back(places_bytes(places));
  if (stated && c.slot_bytes_limit && places_bytes(places) > c.slot_bytes_limit)
    s.error = "painted surfaces' shaders state " + std::to_string(places) + " places at which they are lit (ILitAtPlace), more than a buffer of this machine holds; state one for a mark and not one for each pixel";
  if (stated & view3d::PlacesInShadow) {
    const auto& description = *d.view().source;
    const Bytes groups = shadows::placed::groups(*description.scene3);
    if (casters(node).empty() || groups > view3d::kMostNodes) s.error = "the lamps that cast in this frame are not those that its surfaces' places are asked for";
    if (!shared(node)) s.slots.push_back(groups * shadows::placed::shares_bytes(places));
    s.slots.insert(s.slots.end(), {groups * shadows::placed::list_bytes(places), groups * shadows::placed::frame_bytes(description, how_of(node, d.view()))});
  }
  if (!s.extents.empty()) s.extents.resize(s.slots.size(), {0, 0});
  s.counts = {{listed ? "batches" : "rows", listed ? groups : c.height, 1}, {"pixels", listed ? rest : pixels, listed ? kBatch : c.width}, {"slabs", l.slab_count, 1}, {"operations", operations, most_operations}, {"reads", reads, most_reads},
              {"blocks", blocks, std::nullopt}, {"runs", runs, std::nullopt}, {"rest", rest, std::nullopt}, {"further", further, std::nullopt}, {"lists", list_room, std::nullopt}, {"again", again, std::nullopt}, {"bound", c.dispatch_bound_ps, std::nullopt},
              {"places", std::max<Bytes>(l.places, 1), std::nullopt}, {"copies", l.places, std::nullopt}};
  if (asks_again(node)) {
    s.counts.push_back({"again slabs", std::max(l.again_slab_count, 1u), 1});
    s.counts.push_back({"again operations", twice_operations, twice_most_operations});
    s.counts.push_back({"again reads", twice_reads, twice_most_reads});
  }
  if (listed) s.counts.push_back({"view pixels", pixels, c.width});
  if (stated) s.counts.push_back({"stated", places, std::nullopt});
  return s;
}

/// A shader too much for the device is refused in words of use to its author.
bool fits(const FitContext& c, gpu::DeviceClass cls) {
  if (!c.hard_ceiling_ps || !c.frame) return true;
  const FrameData* d = regions::FrameContext::from(c.frame).producers.materials.get();
  if (!d) return true;  // sizes() says so
  const Bytes most_runs = 4 * Bytes((c.width + 7) / 8) * ((c.height + 7) / 8) + 1;  // of a code, in any attempt; one lies half in its list and half in the pool
  const U shift = least_shift(most_runs, d->codes().size());
  for (U k = 0; k < d->codes().size(); ++k)
    if (const Bytes ps = Bytes(std::min<long double>((long double)(kRunPoints << shift) * point_ps(*d, k, cls), 1e18L)); ps > c.hard_ceiling_ps) {
      c.misfit = {too_dear(*d, k), Shade, ps, c.hard_ceiling_ps, false};
      return false;
    }
  return true;
}

// The raster that lists a view's see-through fragments (shaders/view3d/worn_through.slang).
constexpr U kListUses = 9;  // before the view's surfaces
PassTemplate list_pass(const NodeShape& n) {
  constexpr U vf = gpu::kStageVertex | gpu::kStageFragment, fr = gpu::kStageFragment;
  const auto own = [](U slot) { return SlotRef::own(slot); };
  const auto out = [](U component) { return SlotRef::output(graph::Port::Main, component); };
  PassTemplate p{"see-through materials", gpu::PassKind::Render, 0, Axis::None,
                 {{own(Step), Read, vf}, {own(Records), Read, vf}, {own(Meshes), Read, vf}, {own(Addresses), Read, fr}, {own(Reported), ReadWrite, fr},
                  {out(view3d::ThroughHeads), ReadWrite, fr}, {out(view3d::ThroughEntries), Write, fr}, {own(Extent), Write, gpu::kStageDepthTarget}, {SlotRef::input(Seen, 0, view3d::SurfacesRest), Read, fr}}, {}, {}, Meshes};
  const auto& surfaces = n.inputs[Formulas];
  for (U e = 0; e < surfaces.size(); ++e)
    if (surfaces[e].first_same == e) p.uses.push_back({SlotRef::input(Formulas, std::int32_t(e)), Read, vf | gpu::kStageIndirect});
  for (const U k : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore}) p.uses.push_back({SlotRef::input(Seen, 0, k), Read, fr});
  p.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"view pixels", Cost::Fs::fs(600'000)}}};  // provisional; a raster is not divided
  return p;
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  const auto own = [](U slot) { return SlotRef::own(slot); };
  Fragment f;
  f.cpu = true;
  f.slots = {{"step", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"records", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"addresses"},
             {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"initial", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"work"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback},
             {"made", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"slabs"}, {"fit"}, {"changes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"again"}, {"asked"}, {"reported"},
             {"middle", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  // A bump pool is identified by its header until the recording ends. Further, a Vulkan copy source is isolated
  // (#343). Only the counts need either property. All other reads are of this step's writes, up to those counts.
  f.slots[Work].lifetime_local = true;
  const bool tiles = tiled(n), listed = through(n) || tiles;
  const auto tile_list = SlotRef::input(Seen, 0, view3d::CrowdTilesList);
  if (through(n)) f.slots.push_back({"extent", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::Depth32Float, gpu::kTexDepthTarget, 4});  // for its samples; nothing is written
  const U stated = places_of(n);
  if (stated && !shared(n)) f.slots.push_back({"places"});
  if ((stated & view3d::PlacesInShadow) && !shared(n)) f.slots.push_back({"shares"});
  if (stated & view3d::PlacesInShadow) f.slots.insert(f.slots.end(), {{"asking"}, {"casters", gpu::SlotKind::Bytes, gpu::Memory::Stream}});
  PassTemplate handles{"materials' textures", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {own(Made), Read, cs}}, {}, {}, Made};
  for (std::size_t e = 0; e < textures(n).size(); ++e) handles.uses.push_back({SlotRef::input(textures_port(n), std::int32_t(e)), Read, cs});
  handles.cost = Cost{Cost::Fs::fs(5'000'000), {}, {}, std::max(U(textures(n).size()), 1u)};
  PassTemplate copied{"copies' materials", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}}, {}, {}};
  if (tiles) {
    copied.uses.insert(copied.uses.end(), {{tile_list, Read, cs}, {own(Addresses), Read, cs}, {own(Step), Read, cs}, {own(Reported), ReadWrite, cs}});
    for (U k = 0; k < n.inputs[Formulas].size(); ++k) copied.uses.push_back({SlotRef::input(Formulas, std::int32_t(k)), Read, cs});
  } else if (of_copies(n)) copied.uses.push_back({SlotRef::input(Formulas, std::int32_t(n.inputs[Formulas].size()) - 1), Read, cs});
  copied.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"places", Cost::Fs::fs(2'000'000)}}};  // provisional
  PassTemplate find{"find materials", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {own(Slabs), ReadWrite, cs}}, {}, {}};
  if (tiles) find.uses.push_back({SlotRef::input(Seen), Read, cs});
  else if (listed) find.uses.push_back({SlotRef::output(graph::Port::Main, view3d::ThroughEntries), Read, cs});
  else
    for (const U k : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) find.uses.push_back({SlotRef::input(Seen, 0, k), Read, cs});
  std::vector<UseTemplate> view = tiles ? std::vector<UseTemplate>{{own(Addresses), Read, cs}, {own(Step), Read, cs}, {own(Records), Read, cs}} : id_step::uses(n);
  for (UseTemplate& use : view)
    if (!tiles && use.slot == own(id_step::kAddresses)) use.slot = own(Addresses);
  // Where hits were moved to: what finds the points takes them there, in the authors' kernels too.
  if (!listed && !tiles && !n.inputs[Formulas].empty()) view.push_back({SlotRef::input(Seen, 0, view3d::SurfacesMoved), Read, cs});
  find.uses.insert(find.uses.end(), view.begin(), view.end());
  PassTemplate addresses = id_step::addresses_pass(n, {Step, Records, Addresses, Meshes});
  if (tiles) {
    addresses.uses.resize(4);
    addresses.uses.push_back({own(Work), Read, cs});
    for (U k = 0; k < n.inputs[Formulas].size(); ++k) addresses.uses.push_back({SlotRef::input(Formulas, std::int32_t(k)), Read, cs});
  }
  // What arrives at painted surfaces: first at all their points, then at those that need the longer way (gather_painted.slang).
  PassTemplate gather{"painted surfaces' light", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}}, fitted{"their light at edges", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}};
  // Where shaders state places: they say them, those that are the same are made one, and rays are asked for each.
  PassTemplate place{"surfaces' places", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {own(Slabs), Read, cs | gpu::kStageIndirect}}, {}, {}};
  PassTemplate merge{"places that are one", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {own(Slabs), Read, cs | gpu::kStageIndirect}, {through(n) ? SlotRef::output(graph::Port::Main, view3d::ThroughEntries) : own(Step), Read, cs}}, {}, {}};
  PassTemplate few{"places' light", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}}, many{"places' light, by many rays", gpu::PassKind::Compute, 0, Axis::None, {}, {}, {}};
  const auto placed = [&](PlaceSlot s) { return placed_slot(n, s); };
  if (stated) {
    for (std::size_t e = 0; e < textures(n).size(); ++e) place.uses.push_back({SlotRef::input(textures_port(n), std::int32_t(e)), Read, cs});
    merge.uses.push_back({placed(Places), ReadWrite, cs});
  }
  if (stated & view3d::PlacesInShadow)
    for (PassTemplate* p : {&few, &many}) {
      const bool first = p == &few;
      p->uses = {{placed(Casters), Read, cs}, {placed(Places), Read, first ? cs | gpu::kStageIndirect : cs}, {placed(Shares), first ? Write : ReadWrite, cs}, {placed(Asking), first ? ReadWrite : Read, first ? cs : cs | gpu::kStageIndirect}};
      for (U e = 0; e < casters(n).size(); ++e) p->uses.push_back({SlotRef::input(textures_port(n) - 1, std::int32_t(e)), Read, cs});
      if ((stated & view3d::PlacesMove) && of_copies(n)) p->uses.push_back({SlotRef::input(Formulas, std::int32_t(n.inputs[Formulas].size()) - 1), Read, cs});
    }
  if (lit(n)) {
    PassTemplate more;
    if (!tiles) lit_step::uses(more, n);
    if (through(n)) lit_step::front_uses(more, n, cs);
    addresses.uses.insert(addresses.uses.end(), more.uses.begin(), more.uses.end());
    for (PassTemplate* p : {&gather, &fitted}) {
      p->uses = {{own(Work), ReadWrite, cs}, {own(p == &gather ? Slabs : Fit), Read, cs | gpu::kStageIndirect}, {through(n) ? SlotRef::output(graph::Port::Main, view3d::ThroughEntries) : own(Step), Read, cs}};
      if (p == &gather) p->uses.push_back({own(Fit), ReadWrite, cs});
      for (const auto* uses : {&view, &more.uses})
        for (const auto& use : *uses)
          if (std::ranges::find(p->uses, use.slot, &UseTemplate::slot) == p->uses.end()) p->uses.push_back(use);
      if (changes_in(n)) p->table = Changes, p->uses.push_back({own(Changes), Read, cs});
      if (stated) p->uses.push_back({placed(Places), Read, cs});
      if (stated & view3d::PlacesInShadow) p->uses.push_back({placed(Shares), Read, cs});
    }
    for (const auto* uses : {&view, &more.uses})
      for (const auto& use : *uses)
        if (stated && std::ranges::find(merge.uses, use.slot, &UseTemplate::slot) == merge.uses.end()) merge.uses.push_back(use);
  }
  for (PassTemplate* p : {&merge, &gather, &fitted}) {
    if (middle(n)) p->uses.push_back({own(Middle), Read, cs});
    if (!earlier(n)) continue;
    p->table = Changes;
    p->uses.push_back({own(Changes), Read, cs});
    for (U k = 0; k < earlier(n); ++k)
      for (U component : {marks_at(n), marks_at(n) + 1})
        p->uses.push_back({SlotRef::input(textures_port(n) - 2, std::int32_t(k), component), Read, cs});
  }
  find.uses.push_back({own(Reported), ReadWrite, cs});
  if (stated) {
    place.uses.push_back({own(Reported), Read, cs});
    merge.uses.push_back({own(Reported), ReadWrite, cs});
  }
  if (lit(n))
    for (PassTemplate* p : {&gather, &fitted}) p->uses.push_back({own(Reported), changes_in(n) ? ReadWrite : Read, cs});
  find.cut = listed ? CutAxis{"batches", 1, std::nullopt} : CutAxis{"rows", 8, std::nullopt};
  // Provisional: engine.surfaces' own, which reads a triangle for each of the same surfaces.
  find.cost = Cost{Cost::Fs::fs(20'000'000), {}, {{"pixels", Cost::Fs::fs(400'000)}}};
  // Every shader's dispatches are in one pass: none waits for another, as each point has a record of its own.
  PassTemplate shade{"materials", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), Read, cs}, {through(n) ? SlotRef::output(graph::Port::Main, view3d::ThroughLooks) : SlotRef::output(), Write, cs}, {own(Slabs), Read, cs | gpu::kStageIndirect}}, {}, {}};
  if (!tiles && !shared(n) && through(n)) {
    // These components have no reader on a frame without a shared table.
    for (U i : {marks_at(n), marks_at(n) + 1}) shade.uses.push_back({SlotRef::output(graph::Port::Main, i), Write, cs});
  }
  if (shared(n) && !through(n)) {
    shade.uses[1].slot = SlotRef::output(graph::Port::Main, view3d::MaterialsFirst);
    shade.uses.push_back({SlotRef::output(graph::Port::Main, view3d::MaterialsRest), Write, cs});
  }
  // The kernels find their points from what the view shows.
  for (const UseTemplate& use : find.uses)
    if (use.access == Read && use.slot != SlotRef::output(graph::Port::Main, view3d::ThroughEntries)) shade.uses.push_back(use);
  for (std::size_t e = 0; e < textures(n).size(); ++e) shade.uses.push_back({SlotRef::input(textures_port(n), std::int32_t(e)), Read, cs});
  shade.uses.push_back({own(Reported), Read, cs});
  shade.cut = CutAxis{"slabs", 1, std::nullopt};
  shade.cost = Cost{Cost::Fs::fs(500'000), {}, {{"operations", package::operation_price(pc.device_class)}, {"reads", package::read_price()}}, kMostSlabs};
  // The answers beside each other; and those that bend are worked out again.
  PassTemplate bend{"where answers bend", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {SlotRef::output(), Read, cs}}, {}, {}};
  for (const U k : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) bend.uses.push_back({SlotRef::input(Seen, 0, k), Read, cs});
  for (const UseTemplate& use : view)
    if (std::ranges::find(bend.uses, use.slot, &UseTemplate::slot) == bend.uses.end()) bend.uses.push_back(use);
  bend.cut = CutAxis{"rows", 8, std::nullopt};
  bend.cost = Cost{Cost::Fs::fs(5'000'000), {}, {{"pixels", Cost::Fs::fs(400'000)}}};  // provisional
  bend.uses.push_back({own(Asked), Read, cs});
  bend.uses.push_back({own(Reported), ReadWrite, cs});
  // Of those as many places as the frame is given (kBounded).
  PassTemplate pick{"what is asked again", gpu::PassKind::Compute, 0, Axis::None, {{own(Work), ReadWrite, cs}, {own(Again), ReadWrite, cs}, {own(Reported), ReadWrite, cs}}, {}, {}};
  pick.cost = Cost{Cost::Fs::fs(5'000'000), {}, {{"pixels", Cost::Fs::fs(100'000)}}};  // provisional
  PassTemplate repeat = shade;
  if (asks_again(n)) shade.uses.insert(shade.uses.end() - 1, {own(Asked), ReadWrite, cs});
  repeat.name = "materials' edges";
  repeat.uses[2].slot = own(Again);
  repeat.cut = CutAxis{"again slabs", 1, std::nullopt};
  repeat.cost = Cost{Cost::Fs::fs(500'000), {}, {{"again operations", package::operation_price(pc.device_class)}, {"again reads", package::read_price()}}, kMostSlabs};
  f.passes = {std::move(addresses),
              {"initialize", gpu::PassKind::Copy, 0, Axis::None, {{own(Initial), Read, copy}, {own(Work), Write, copy}}, {}, {}},
              {"initialize counts", gpu::PassKind::Copy, 0, Axis::None, {{own(Initial), Read, copy}, {own(Reported), Write, copy}}, {}, {}},
              {"initialize slabs", gpu::PassKind::Copy, 0, Axis::None, {{own(Initial), Read, copy}, {own(Slabs), Write, copy}}, {}, {}},
              {"initialize fits", gpu::PassKind::Copy, 0, Axis::None, {{own(Initial), Read, copy}, {own(Fit), Write, copy}}, {}, {}},
              {"initialize what is asked again", gpu::PassKind::Copy, 0, Axis::None, {{own(Initial), Read, copy}, {own(Again), Write, copy}}, {}, {}},
              {"clear asked", gpu::PassKind::Fill, 0, Axis::None, {{own(Asked), Write, copy}}, {}, {}},
              std::move(handles),
              {"clear see-through heads", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::output(graph::Port::Main, view3d::ThroughHeads), Write, copy}}, {}, {}},
              through(n) ? list_pass(n) : PassTemplate{},
              std::move(copied), std::move(find),
              {"clear places", gpu::PassKind::Fill, 0, Axis::None, {{placed(Places), Write, copy}}, {}, {}},
              {"clear places' lists", gpu::PassKind::Fill, 0, Axis::None, {{placed(Asking), Write, copy}}, {}, {}},
              std::move(place), std::move(merge), std::move(few), std::move(many), std::move(gather), std::move(fitted), std::move(shade), std::move(bend), std::move(pick), std::move(repeat),
              {"report", gpu::PassKind::Copy, 0, Axis::None, {{own(Reported), Read, copy}, {own(Report), Write, copy}}, {}, {}}};
  if (!asks_again(n)) f.passes.erase(f.passes.begin() + Bend, f.passes.begin() + Keep);
  if (!lit(n)) f.passes.erase(f.passes.begin() + Gather, f.passes.begin() + Shade);
  if (!(stated & view3d::PlacesInShadow)) f.passes.erase(f.passes.begin() + Few, f.passes.begin() + Gather);
  if (!stated) f.passes.erase(f.passes.begin() + Place, f.passes.begin() + Few);
  if (!(stated & view3d::PlacesInShadow)) f.passes.erase(f.passes.begin() + ClearAsking);
  if (!stated) f.passes.erase(f.passes.begin() + ClearPlaces);
  if (tiles) std::swap(f.passes[WriteAddresses], f.passes[Initialize]);
  if (!tiles && !of_copies(n)) f.passes.erase(f.passes.begin() + Copied);
  if (!through(n)) f.passes.erase(f.passes.begin() + ClearHeads, f.passes.begin() + List + 1);
  if (textures(n).empty()) f.passes.erase(f.passes.begin() + Handles);
  if (!asks_again(n)) f.passes.erase(f.passes.begin() + InitializeAgain, f.passes.begin() + Handles);
  if (!lit(n)) f.passes.erase(f.passes.begin() + InitializeFit);
  f.judged = {{"materials", {Report}}};
  f.capacities = {"points", "runs", "rest", "lists"};
  if (stated) f.capacities.push_back("places");
  if (changes_in(n)) f.capacities.push_back("further");
  if (asks_again(n)) f.capacities.push_back("again");
  return f;
}

// From a way in the scene to one in the surface's own space: the inverse of `model`'s first three columns, or 0 for one that
// is flat.
void put_own(const float* model, float (&own)[3][4]) {
  double m[3][3];
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) m[r][c] = model[4 * c + r];
  const auto minor = [&](int r, int c) {
    const int a = (r + 1) % 3, b = (r + 2) % 3, x = (c + 1) % 3, y = (c + 2) % 3;
    return m[a][x] * m[b][y] - m[a][y] * m[b][x];
  };
  const double det = m[0][0] * minor(0, 0) + m[0][1] * minor(0, 1) + m[0][2] * minor(0, 2);
  if (!(std::abs(det) > 0) || !std::isfinite(1 / det)) return;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) own[r][c] = float(minor(c, r) / det);
}

void cpu(const CpuContext& c, gpu::DeviceClass cls) {
  if (!tiled(*c.nodes.front())) id_step::upload(c);
  const FrameData& d = data_of(c.frame);
  const auto& f = d.view();
  const auto& steps = f.source->view->steps;
  const U k = c.nodes.front()->params[2].u;
  const bool tiles = tiled(*c.nodes.front());
  if (tiles) std::memcpy(c.stream[Step].data(), &f.view3d.steps.at(k), sizeof(view3d::StepUniforms));
  const U margin = tiles ? 0 : view3d::raster_step::target_of(f, c.width, c.height).margin;
  const view3d::SurfaceCamera camera = view3d::surface_camera(steps[std::min<std::size_t>(k, steps.size() - 1)], f.width, f.height, margin);
  std::memcpy(c.stream[Step].data() + c.stream[Step].size() - sizeof camera, &camera, sizeof camera);
  if (middle(*c.nodes.front())) {
    std::byte* p = c.stream[Middle].data();
    const U mid = f.view3d.steps3d / 2;
    lit_step::put_camera_lamps(f, mid, mid, c.width, p);
    p += lit_step::camera_lamps_bytes(f);
    f.source->scene3->each_draw([&](U i, const scene::Draw3& draw) {
      const auto own = view3d::place_of(draw.model[std::min<std::size_t>(mid, draw.model.size() - 1)]);
      std::memcpy(p + i * sizeof own, &own, sizeof own);
    });
  }
  if (lit(*c.nodes.front())) {
    const U light = light_of(*c.nodes.front());
    if (light != k) view3d::raster_step::light_at(c.frame, light, c.stream[Step]);
    lit_step::put(f, k, light, tiles ? f.width : c.width, c.stream[Records].data() + (c.stream[Records].size() - lit_step::bytes(f)));
  }

  const Layout l = layout_of(c, c.sizes, cls);
  std::byte* to = c.stream[Initial].data();
  std::memset(to, 0, c.stream[Initial].size());
  const auto put = [&](Bytes at, const auto& v) { std::memcpy(to + at, &v, sizeof v); };
  put(0, gpu::BumpCounterWords{0, l.point_room, 0, 0});
  if (through(*c.nodes.front())) put(sizeof(gpu::BumpCounterWords), gpu::BumpCounterWords{0, l.rest_room, 0, 0});
  put(kHead + (l.codes.size() + RunRoom) * sizeof(U), l.run_room);
  put(kHead + (l.codes.size() + RestRoom) * sizeof(U), l.rest_room);
  if (const U stated = places_of(*c.nodes.front())) {
    const Bytes room = std::ranges::find(c.sizes.counts, "stated", &Count::name)->total;
    put(kHead + (l.codes.size() + PlacesRoom) * sizeof(U), U(room));
    if (stated & view3d::PlacesInShadow) {
      const auto how = how_of(*c.nodes.front(), f);
      const std::span<std::byte> all = c.stream[slot_of(*c.nodes.front(), Casters)];
      const U groups = shadows::placed::groups(*f.source->scene3);
      for (U g = 0; g < groups; ++g) {
        const auto [opaque, sheer] = in_way(*c.nodes.front(), g);
        shadows::placed::put(c.frame, how, g, opaque != view3d::kNoScene, sheer != view3d::kNoScene, all.data() + g * (all.size() / groups));
      }
    }
  }
  put(kHead + (l.codes.size() + FurtherRoom) * sizeof(U), l.further_room);
  // At the bound more room is not to be had, nor missed.
  put(kHead + (l.codes.size() + ListRoom) * sizeof(U), l.list_room < most_listed(Bytes(c.width) * c.height, l.codes.size()) ? l.list_room : UINT32_MAX);
  put(kHead + (l.codes.size() + AgainRoom) * sizeof(U), l.again_room);
  for (U s = 0; s <= l.slab_count + l.again_slab_count; ++s) put(l.slabs + s * sizeof(Slab), Slab{});
  View v{};
  std::ranges::copy(camera.origin, v.origin), std::ranges::copy(camera.ahead, v.ahead), std::ranges::copy(camera.across, v.across), std::ranges::copy(camera.down, v.down);
  v.perspective = camera.perspective, v.high = float(f.height);
  v.exposure = float(1.0 / (1.2 * std::exp2(double(f.source->view->exposure_ev100))));
  const auto& origin = f.source->scene3->origin;
  for (std::size_t a = 0; a < 3; ++a) v.scene[a] = float(origin[a]);
  v.heads = l.heads_at - U(kTables + 4 * l.codes.size()), v.copies = l.copy_first(), v.through = through(*c.nodes.front());
  v.lists = U((l.lists - l.points) / sizeof(U)), v.room = l.list_room, v.listed = U((kHead - l.view) / sizeof(U) + l.codes.size() + kTold);
  v.again = U((l.again - l.points) / sizeof(U)), v.again_room = l.again_room, v.pairs = l.rest_room, v.again_listed = v.listed + U(l.codes.size());
  v.deeps = d.deep() ? U((l.deeps - l.looks) / sizeof(U)) : 0;
  put(l.view, v);
  const auto word = [&](U at, U value) { put(l.tables + at * sizeof(U), value); };
  word(0, U(l.codes.size())), word(1, l.codes_at), word(2, l.heads_at), word(3, l.run_room), word(4, l.copy_first()), word(5, l.list_room), word(6, U((l.lists - l.points) / sizeof(U)));
  for (U i = 0; i < l.codes.size(); ++i) put(l.tables + (kTables + 4 * i) * sizeof(U), l.codes[i]);
  const bool casts = (places_of(*c.nodes.front()) & view3d::PlacesInShadow) != 0;
  const auto where = casts ? view3d::shares_where(*f.source->scene3) : std::array<U, 2>{};
  for (U i = 0; i < d.looks().size(); ++i) {
    const auto& look = d.looks()[i];
    const auto& call = d.calls()[look.call];
    word(U(kTables + 4 * l.codes.size()) + look.draw, 1 + i);
    word(l.codes_at + i, call.code);
    U named = ~0u;  // a lamp that gives no light in this frame has no place
    const auto& lamps = f.source->scene3->lamps;
    for (std::size_t n = 0; n < call.of->of->lamps.size(); ++n)
      for (U at = 0; at < std::min<U>(U(lamps.size()), f.view3d.lights); ++at)
        if (lamps[at].named == call.of->of->lamps[n]) named = (named & ~(255u << 8 * n)) | at << 8 * n;
    word(U(l.codes_at + d.looks().size()) + i, named);
    view3d::abi::ImageHead head{};
    const scene::Draw3& draw = f.source->scene3->draw(look.draw);
    if (!tiles && draw.kind == scene::Draw3::Kind::Mesh) {
      const auto mesh = f.mesh(look.draw);
      head.uv[0] = mesh.skin.uv, head.uv[1] = mesh.skin.uv2, head.tangent = mesh.skin.tangent, head.color = mesh.skin.color, head.value = mesh.skin.value;
      head.skin = f.residents()->address(mesh.place);
    } else if (!tiles && draw.kind == scene::Draw3::Kind::Shape) {
      const auto place = f.residence->faces.at(draw.shape->mesh);
      const shapes::Faces faces = shapes::faces_of(f.residents()->layout(place));
      head.uv[0] = faces.uv, head.color = faces.color, head.skin = f.residents()->address(place);
      if (const auto* posed = f.view3d.list->surface(look.draw)) head.value = posed->posed.values_at();
    } else if (!tiles) {
      head.across = draw.kernel.u_samples, head.down = draw.kernel.v_samples;
      const auto streams = exprnodes::layout_of(draw.kernel);
      head.uv[0] = streams.side_corners(), head.uv[1] = streams.folds;
    }
    if (draw.inside_of) head.bits = l.insides_at + i * U(sizeof(Inside) / sizeof(U)) - (l.heads_at + i * U(sizeof head / sizeof(U)));  // found_point.slang's
    put(l.tables + l.heads_at * sizeof(U) + i * sizeof head, head);
    Look out;
    const scene::Draw3& body = draw.inside_of ? f.source->scene3->draw(*draw.inside_of) : draw;
    const scene::Pose& pose = scene::step_of(body.model, k);
    put_own(pose.turn.data(), out.own);
    if (draw.inside_of) {
      Inside in;
      std::memcpy(in.own, out.own, sizeof in.own);
      for (int r = 0; r < 3; ++r) {
        double at = 0;
        for (int a = 0; a < 3; ++a) at += double(out.own[r][a]) * (origin[std::size_t(a)] - pose.at[std::size_t(a)]);
        in.own[r][3] = float(at);
      }
      if (body.cut_light) std::ranges::copy(*body.cut_light, in.light);
      put(l.tables + l.insides_at * sizeof(U) + i * sizeof in, in);
    }
    const bool given = draw.inside_of && body.cut_color;
    // What a Matter leaves unsaid is as its face has it without one, also where images or a value colour the skin.
    const bool matter = call.of->of->point == S::ShaderPoint::Matter;
    for (std::size_t c = 0; c < 3; ++c) out.own[c][3] = given ? (*body.cut_color)[c] : (matter ? draw : body).material.base_color[c];
    out.cut = draw.inside_of ? 1 | (given ? 2 : 0) | (body.cut_light ? 4 : 0) : 0;  // material_points.slang's
    out.values = U((l.values - l.looks) / sizeof(U)) + call.values, out.code = call.code, out.lamps = named;
    if (matter) {
      const auto part = [](float v) { return U(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535)); };
      out.lamps = part(draw.material.metalness) | part(draw.material.roughness) << 16;
    }
    // Shadows that the shader cannot observe cost no rays. Open, around and
    // unshaded are independent of lamp visibility. Any aggregate over shadowed
    // light needs all lamps; otherwise the named lamps alone are sufficient.
    constexpr U all = eval::kUsesTogether | eval::kUsesRest | eval::kUsesHighlight | eval::kUsesShine;
    if (casts && !(l.codes[call.code].reads & all)) {
      out.cut |= ~0u << 8;
      for (U n = 0; n < 4; ++n) {
        const U lamp = named >> (8 * n) & 255;
        if (lamp >= 8) continue;
        const U share = (where[lamp >> 2] >> (8 * (lamp & 3))) & 255;
        if (share) out.cut &= ~(256u << (share - 1));
      }
    }
    put(l.looks + i * sizeof out, out);
    if (const auto& skin = d.skins()[i]) {
      Deep deep;
      const scene::Draw3::InBody lies = body.in_body.value_or(scene::Draw3::InBody{});
      for (std::size_t r = 0; r < 3; ++r)
        for (std::size_t c = 0; c < 4; ++c) deep.rest[r][c] = float(lies.place[4 * r + c]);
      std::ranges::copy(lies.size, deep.size);
      deep.skin = f.residents()->address(*skin);
      put(l.deeps + i * sizeof deep, deep);
    }
  }
  if (!l.twice.empty()) std::memcpy(to + l.twice_at, l.twice.data(), l.twice.size() * sizeof(Layout::Twice));
  if (!d.wears().empty()) std::memcpy(to + l.tables + l.wears_at * sizeof(U), d.wears().data(), d.wears().size() * sizeof(FrameData::Wear));
  if (!d.fields().empty()) std::memcpy(to + l.tables + l.wears_at * sizeof(U) + d.wears().size() * sizeof(FrameData::Wear), d.fields().data(), d.fields().size() * sizeof(FrameData::Field));
  for (const auto& call : d.calls()) {
    std::byte* at = to + l.values + call.values * sizeof(U);
    const auto& words = call.of->words_at(k);
    std::memcpy(at, words.data(), words.size() * sizeof(U));
    at += words.size() * sizeof(U);
    std::size_t texture = 0, sampler = 0;
    if (const auto* fields = row_of(d, call.code).fields())
      for (const S::ShaderField* field : *fields) {
        if (field->type() <= S::ShaderFieldType::Bool) continue;
        if (eval::grid_axes(field->type())) {
          for (U k = 0; k < scene::kFieldTextures; ++k, at += sizeof(Bytes)) {
            const std::int64_t place = call.of->images[texture++];
            const Bytes handle = place < 0 ? 0 : d.shaders().residents()->handle(std::uint32_t(place));
            std::memcpy(at, &handle, sizeof handle);
          }
          continue;
        }
        Bytes handle = 0;  // of a texture that a shader makes: written on the GPU
        if (field->type() == S::ShaderFieldType::Sampler) handle = call.of->samplers[sampler++];
        else if (const std::int64_t place = call.of->images[texture++]; place >= 0) handle = d.shaders().residents()->handle(std::uint32_t(place));
        std::memcpy(at, &handle, sizeof handle);
        at += sizeof handle;
      }
  }
  if (auto* counts = regions::CounterScope::current()) counts->view_stream_bytes += sizeof camera + c.stream[Initial].size();
}

struct Impl {
  std::shared_ptr<const package::Package> package;
  std::vector<std::int64_t> pipeline;  // by the shader's place in the package, or -1
  std::vector<std::int64_t> place;     // likewise of the kernel that states where its light is asked, or -1
  U rays = 0;                          // the first of shadows/placed.h's
  gpu::DeviceClass cls;
  U asking = 0;  // Often's, as kLooksTwice and the rest say
};
// Of one shader, of whose `told` that is: one look is enough for what draws no line of its own.
/// Marks of one light each (kStatesPlace) are wider than a pixel, or are so many that no line of theirs stands alone: in a film the second place
/// changed nothing that is seen of three scenes painted with them, and took 1.7 to 4 ms of each frame.
U asking_of(const Impl& im, U told) {
  if ((im.asking & (kLooksTwice | kLooksAll)) == kLooksTwice && told & eval::kStatesPlace) return kFewPlaces;
  return im.asking & (told & eval::kDrawsByPlace ? ~0u : ~(kLooksTwice | kLooksAll));
}
// The words of where the view's hits were moved to (moved_place.slang), or 0: what is seen through keeps its triangles' places, and
// a view that moved none has a word alone.
Bytes moved_of(gpu::PassEncoder& e, const RecordContext& c) {
  const auto it = std::ranges::find(c.tmpl.uses, SlotRef::input(Seen, 0, view3d::SurfacesMoved), &UseTemplate::slot);
  if (it == c.tmpl.uses.end()) return 0;
  const U moved = c.uses[std::size_t(it - c.tmpl.uses.begin())].at(0);
  return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + moved].slot].bytes > sizeof(U) ? e.address(moved) : 0;
}
enum Pipeline : U { CsAddresses, CsFind, CsCopied, CsGather, CsFitted, CsMerge, CsBends, CsPick, DrawList };  // the last of `through` alone; then the shaders'

void record(RecordContext& c, const Impl& im) {
  const FrameData& d = data_of(c.frame);
  const Node& node = *c.nodes.front();
  const Layout l = layout_of(c, c.sizes, im.cls);
  const bool tiles = tiled(node), copies = tiles || !d.view().view3d.list->copied.empty();
  U at = c.template_index;
  if (tiles && at <= Initialize) at = Initialize - at;
  if (at >= InitializeFit && !lit(node)) ++at;
  if (at >= InitializeAgain && !asks_again(node)) at += 2;
  if (at >= Handles && textures(node).empty()) ++at;
  if (at >= ClearHeads && !through(node)) at += 2;
  if (at >= Copied && !copies) ++at;
  const U stated = places_of(node);
  if (at >= ClearPlaces && !stated) ++at;
  if (at >= ClearAsking && !(stated & view3d::PlacesInShadow)) ++at;
  if (at >= Place && !stated) at += 2;
  if (at >= Few && !(stated & view3d::PlacesInShadow)) at += 2;
  if (at >= Gather && !lit(node)) at += 2;
  if (at >= Bend && !asks_again(node)) at += 3;
  const Bytes room = stated ? std::ranges::find(c.sizes.counts, "stated", &Count::name)->total : 0;
  if (tiles && at == WriteAddresses) return tile_addresses(c, c.pipelines[CsAddresses], d, l);
  if (at == WriteAddresses) return id_step::record_addresses(c, c.pipelines[CsAddresses], lit(node));
  if (at == Initialize || at == InitializeReported || at == Keep) {
    c.list.copy(c.pass, 0, 0, at == Initialize ? l.runs : c.sizes.slots[Reported]);
    return;
  }
  if (at == InitializeSlabs || at == InitializeFit) {
    c.list.copy(c.pass, at == InitializeSlabs ? l.slabs : l.slabs + c.sizes.slots[Slabs], 0, c.sizes.slots[at == InitializeSlabs ? Slabs : Fit]);
    return;
  }
  if (at == InitializeAgain) {
    c.list.copy(c.pass, l.slabs + c.sizes.slots[Slabs] + c.sizes.slots[Fit], 0, c.sizes.slots[Again]);
    return;
  }
  if (at == ClearAsked) {
    const Bytes all = c.sizes.slots[Asked], kept = std::min(asked_cleared(c.width, c.height), all - sizeof(U));
    c.list.fill(c.pass, kept, all - kept, 0);
    return;
  }

  if (at == ClearPlaces) {
    c.list.fill(c.pass, 0, places_bytes(room), 0);
    return;
  }
  if (at == ClearAsking) {
    // One pass fills once: the head of the only list, or all up to the last one's.
    c.list.fill(c.pass, 0, (shadows::placed::groups(*d.view().source->scene3) - 1) * shadows::placed::list_bytes(room) + shadows::placed::kListHead, 0);
    return;
  }
  if (at == ClearHeads) {
    c.list.fill(c.pass, 0, Bytes(c.width) * c.height * sizeof(U), 0);
    return;
  }
  if (at == List) {
    const gpu::Attachment extent{.use = 7, .discard = true, .store = false};
    auto* e = c.list.render(c.pass, {&extent, 1}, {});
    if (!e) return;
    const auto addr = [&](U i) { return e->address(c.uses[i][0]); };
    view3d::abi::Raster push{};
    push.step = addr(0), push.draws = addr(1), push.shaded = addr(3) + lit_step::head_words(node) * sizeof(Bytes);
    push.counter = addr(4) + sizeof(gpu::BumpCounterWords), push.heads = addr(5), push.nodes = addr(6);
    e->bump({4, sizeof(gpu::BumpCounterWords), l.rest_room, 1, 0, gpu::BumpForm::Guarded});
    gpu::Pipeline* const draws = c.pipelines[DrawList];
    if (view3d::glass_step::draw(c, *e, {draws, draws, draws}, push, kListUses, node.params[2].u)) e->end();
    return;
  }
  if (const auto& held = d.shaders().residents(); (at == Shade || at == Repeat) && held && held->size() && held->pin(c).size() != held->size()) return;  // whose handles and addresses lie in Work; refused
  auto* e = c.open();
  if (!e) return;
  const Bytes work = e->address(c.uses[0][0]);
  const auto reported = [&] { return e->address(c.uses.back().at(0)); };
  if ((at == Bend || at == Pick || at == Repeat) && !l.again_slab_count) return e->end();
  const auto address_of = [&](SlotRef slot) {
    const auto at = std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot);
    if (at == c.tmpl.uses.end()) throw std::logic_error("undeclared input of the material's place table");
    return e->address(c.uses[std::size_t(at - c.tmpl.uses.begin())].at(0));
  };
  // A row a pass: only the previous steps' compact additions, not their points.
  const auto history = [&]() -> Bytes {
    if (!earlier(node)) return 0;
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return 0;
    for (U k = 0; k < earlier(node); ++k) {
      for (U i : {0u, 1u}) {
        const Bytes addr = address_of(SlotRef::input(U(node.inputs.size() - 3), std::int32_t(k), marks_at(node) + i));
        std::memcpy(row.bytes.data() + (2 * k + i) * sizeof addr, &addr, sizeof addr);
      }
    }
    return row.address;
  };
  if (at == Handles) {
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return;  // the recording has stopped
    for (std::size_t i = 0; i < d.made().size(); ++i) {
      const Bytes at = i * sizeof(Bytes), handle = e->handle(c.uses[2 + d.made()[i].input].at(0));
      std::memcpy(row.bytes.data() + at, &handle, sizeof handle);
      const view3d::abi::Addresses push{row.address + at, work + l.values + d.made()[i].at * sizeof(U), 1, 0};
      e->dispatch(c.pipelines[CsAddresses], &push, sizeof push, 1);
    }
  } else if (at == Copied) {
    if (tiles) {
      const Bytes address = e->address(c.uses[2][0]);
      const TilePush push{address + lit_step::kLitWords * sizeof(Bytes), e->address(c.uses[1][0]), address + kTileHead,
                          work + l.tables, work + l.looks, e->address(c.uses[4][0]) + kHead + (l.codes.size() + RestNeeded) * sizeof(U),
                          U(kTables + 4 * l.codes.size()), l.wears_at, l.copy_first(), U((l.copy_values - l.looks) / sizeof(U)), l.stride, l.places};
      const U groups = (l.places + 63) / 64;
      e->dispatch(c.pipelines[CsCopied], &push, sizeof push, std::min(groups, 32768u), (groups + 32767u) / 32768u);
    } else if (l.places) {
      const view3d::Copies& all = view3d::Copies::of_frame(c.frame, d.view());
      const Bytes product = e->address(c.uses[1][0]);
      const CopiedPush push{product, product + all.places_of(node.params[2].u), product + Bytes(all.head.looks_at) * sizeof(U), work + l.tables, work + l.looks,
                            all.head.own_at, all.head.own_stride, U(kTables + 4 * l.codes.size()), l.wears_at, l.copy_first(), U((l.copy_values - l.looks) / sizeof(U)), l.stride, l.places};
      constexpr U kAcross = 32768;  // copied_materials.slang's
      const U groups = (l.places + 63) / 64;
      e->dispatch(c.pipelines[CsCopied], &push, sizeof push, std::min(groups, kAcross), (groups + kAcross - 1) / kAcross);
    }
  } else if (at == Find) {
    const U begin = U(c.chunk.begin), end = U(c.chunk.end), words = widest(d, through(node) || tiles);
    e->bump({c.uses.back().at(0), 0, l.point_room, U(most_blocks(words, lit(node))), 0, gpu::BumpForm::Guarded});
    const bool listed = through(node) || tiled(node);
    const U first = listed ? 3 : 6;  // the addresses, after the pool, the slabs and the view's surfaces
    FindPush push{};
    push.shaded = e->address(c.uses[first][0]) + (lit(node) ? lit_step::head_words(node) * sizeof(Bytes) : 0);
    push.camera = e->address(c.uses[first + 1][0]) + c.sizes.slots[Step] - sizeof(view3d::SurfaceCamera);
    push.tables = work + l.tables, push.pool = reported(), push.points = work + l.points, push.counts = reported() + kHead, push.slabs = e->address(c.uses[1][0]), push.runs = work + l.runs;
    if (listed) {
      push.origin[0] = begin, push.end[0] = end, push.rest = e->address(c.uses[2][0]);
    } else {
      push.origin[1] = begin, push.end[0] = c.width, push.end[1] = end;
      push.k = e->handle(c.uses[2][0]), push.s = e->handle(c.uses[3][0]), push.more = e->handle(c.uses[4][0]), push.rest = e->address(c.uses[5][0]);
      push.moved = moved_of(*e, c);
    }
    push.room = l.rest_room, push.looks = U(d.looks().size());
    if (tiles) {
      push.k = e->address(c.uses[2][1]);
      push.s = e->address(c.uses[first][0]) + kTileHead;
      push.looks = l.places;
    }
    constexpr U kAcross = 32768;  // find_materials.slang's
    if (listed) e->dispatch(c.pipelines[CsFind], &push, sizeof push, std::min(end - begin, kAcross), (end - begin + kAcross - 1) / kAcross);
    else e->dispatch(c.pipelines[CsFind], &push, sizeof push, (c.width + 7) / 8, (end - begin + 7) / 8);
  } else if (at == Place || at == Merge) {
    const Bytes slabs = e->address(c.uses[1][0]);
    MergePush push{};
    if (at == Merge) {
      const auto address = [&](U slot) { return e->address(c.uses[std::size_t(std::ranges::find(c.tmpl.uses, SlotRef::own(slot), &UseTemplate::slot) - c.tmpl.uses.begin())].at(0)); };
      push = {address(Addresses) + lit_step::head_words(node) * sizeof(Bytes), work + l.tables, work + l.points, 0, 0, work + l.looks, address_of(placed_slot(node, Places)),
              reported() + kHead + (l.codes.size() + PlacesNeeded) * sizeof(U), through(node) ? e->address(c.uses[2][0]) : 0, U(room), U(slots_for(room))};
      push.count = earlier(node);
      if (push.count && !(push.earlier = history())) return;
      if (middle(node)) {
        push.middle = address(Middle) + lit_step::camera_lamps_bytes(d.view());
        if (copies) {
          const auto& all = view3d::Copies::of_frame(c.frame, d.view());
          const auto key = SlotRef::input(Formulas, std::int32_t(node.inputs[Formulas].size()) - 1);
          push.copies = address_of(key) + all.places_of(0);
          push.stride = all.head.places, push.steps = all.steps;
        }
      }
    }
    for (std::size_t k = 0; k < l.codes.size(); ++k) {
      const std::int64_t of = im.package->find(d.shaders().package().shaders()[d.codes()[k]]);
      if (of < 0 || im.place[std::size_t(of)] < 0) continue;
      for (U slab = l.codes[k].slabs; slab < (k + 1 < l.codes.size() ? l.codes[k + 1].slabs : l.slab_count); ++slab) {
        const Bytes record = slab * sizeof(Slab), runs = work + l.runs + (l.codes[k].runs + ((slab - l.codes[k].slabs) << l.codes[k].shift)) * sizeof(Run);
        if (at == Merge) {
          push.slab = slabs + record, push.runs = runs;
          e->dispatchIndirect(c.pipelines[CsMerge], &push, sizeof push, c.uses[1][0], record);
        } else {
          const ShadePush states{work + l.points, runs, work + l.looks, reported() + l.view, 0, slabs + record};
          e->dispatchIndirect(c.pipelines[std::size_t(im.place[std::size_t(of)])], &states, sizeof states, c.uses[1][0], record);
        }
      }
    }
  } else if (at == Few || at == Many) {
    const auto how = how_of(node, d.view());
    const Bytes groups = shadows::placed::groups(*d.view().source->scene3);
    const U scenes = U(casters(node).size());
    shadows::placed::Push push{};
    push.places = e->address(c.uses[1][0]), push.room = U(room);
    if (c.uses.size() > 4 + scenes) push.copies = e->address(c.uses[4 + scenes][0]);
    for (Bytes g = 0; g < groups; ++g) {
      const auto [opaque, sheer] = in_way(node, U(g));
      const auto scene = [&](U at, U other) { return at != view3d::kNoScene ? e->handle(c.uses[4 + at][0]) : other != view3d::kNoScene ? e->handle(c.uses[4 + other][0]) : 0; };
      push.scene = scene(opaque, sheer), push.glass = scene(sheer, opaque);
      push.group = U(g + 1);
      push.frame = e->address(c.uses[0][0]) + g * (c.sizes.slots[slot_of(node, Casters)] / groups);
      push.shares = e->address(c.uses[2][0]) + g * shadows::placed::shares_bytes(room), push.list = e->address(c.uses[3][0]) + g * shadows::placed::list_bytes(room);
      e->dispatchIndirect(c.pipelines[im.rays + shadows::placed::pipeline(how, sheer != view3d::kNoScene) + U(at == Many)], &push, sizeof push, c.uses[at == Few ? 1 : 3][0], at == Few ? 0 : g * shadows::placed::list_bytes(room));
    }
  } else if (at == Gather || at == Fitted) {
    const auto address = [&](U slot) { return e->address(c.uses[std::size_t(std::ranges::find(c.tmpl.uses, SlotRef::own(slot), &UseTemplate::slot) - c.tmpl.uses.begin())].at(0)); };
    GatherPush push{address(Addresses) + lit_step::head_words(node) * sizeof(Bytes), work + l.tables, work + l.points, 0, 0, reported() + l.view, work + l.looks, address(Fit), work + l.fits,
                    through(node) ? e->address(c.uses[2][0]) : 0};
    if (stated) push.places = address_of(placed_slot(node, Places));
    if (stated & view3d::PlacesInShadow) push.shares = address_of(placed_slot(node, Shares));
    if (middle(node)) push.middle = address(Middle);
    if (earlier(node) && !(push.earlier = history())) return;
    if (changes_in(node)) {
      const TableRow row = c.table(*e);
      if (row.bytes.empty()) return;  // the recording has stopped
      ShareChanges told;
      told.nodes = U(changes(node).size()), told.further = U((l.further - l.points) / sizeof(U)), told.further_room = l.further_room;
      told.taken = reported() + kHead + (l.codes.size() + FurtherNeeded) * sizeof(U), told.room = std::numeric_limits<U>::max();
      for (U k = 0; k < told.nodes; ++k) {
        const auto use = [&](U component) { return std::size_t(std::ranges::find(c.tmpl.uses, SlotRef::input(lit_step::Materials, std::int32_t(k), component), &UseTemplate::slot) - c.tmpl.uses.begin()); };
        const std::size_t rest = use(view3d::LampChangesRest);
        told.part[k] = {e->address(c.uses[rest].at(0)), e->handle(c.uses[use(view3d::LampChangesFirst)].at(0))};
        told.room = U(std::min<Bytes>(told.room, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + c.uses[rest].at(0)].slot].bytes / 8));
      }
      std::memcpy(row.bytes.data(), &told, sizeof told);
      push.changes = row.address;
    }
    if (at == Fitted) {
      e->dispatchIndirect(c.pipelines[CsFitted], &push, sizeof push, c.uses[1][0], 0);
    } else {
      const Bytes slabs = e->address(c.uses[1][0]);
      for (std::size_t k = 0; k < l.codes.size(); ++k)
        for (U slab = l.codes[k].slabs; (l.codes[k].reads & kPainted) && slab < (k + 1 < l.codes.size() ? l.codes[k + 1].slabs : l.slab_count); ++slab) {
          push.slab = slabs + slab * sizeof(Slab), push.runs = work + l.runs + (l.codes[k].runs + ((slab - l.codes[k].slabs) << l.codes[k].shift)) * sizeof(Run);
          e->dispatchIndirect(c.pipelines[CsGather], &push, sizeof push, c.uses[1][0], slab * sizeof(Slab));
        }
    }
  } else if (at == Bend) {
    const auto of_slot = [&](const SlotRef& slot) { return c.uses[std::size_t(std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot) - c.tmpl.uses.begin())][0]; };
    const auto seen = [&](U component) { return of_slot(SlotRef::input(Seen, 0, component)); };
    const U counts = U(l.codes.size()) | kTold << 16;
    const BendPush push{e->address(of_slot(SlotRef::own(Addresses))) + (lit(node) ? lit_step::head_words(node) * sizeof(Bytes) : 0), work + l.points, reported() + l.view, work + l.looks, e->address(seen(view3d::SurfacesRest)),
                        e->address(c.uses[1][view3d::MaterialsRest]), e->address(of_slot(SlotRef::own(Asked))), work + l.twice_at, 0, 0, {c.width << 16, U(c.chunk.begin) | c.height << 16}, im.asking, counts,
                        e->handle(seen(view3d::SurfacesK)), e->handle(seen(view3d::SurfacesS)), e->handle(seen(view3d::SurfacesMore))};
    e->dispatch(c.pipelines[CsBends], &push, sizeof push, (c.width + 7) / 8, U(c.chunk.end - c.chunk.begin + 7) / 8);
  } else if (at == Pick) {
    BendPush push{0, work + l.points, reported() + l.view, 0, 0, 0, 0, work + l.twice_at, e->address(c.uses[1][0]), work + l.again_runs, {0, 0}, im.asking, U(l.codes.size()) | kTold << 16, 0, 0, 0};
    for (U& code = push.origin[0]; code < l.codes.size(); ++code) {
      push.origin[1] = U(std::min<Bytes>(kEdgesPs / (l.codes.size() * point_ps(d, code, im.cls)), 1u << 30));
      if (l.twice[code].count) e->dispatch(c.pipelines[CsPick], &push, sizeof push, std::min((l.again_room + 63) / 64, kPickAcross), (l.again_room + 64 * kPickAcross - 1) / (64 * kPickAcross));
    }
  } else {
    // Of the points of each slab, or where they are asked again of each slab of those.
    const Bytes slabs = e->address(c.uses[2][0]);
    const bool repeats = at == Repeat;
    const auto of_slot = [&](const SlotRef& slot) { return c.uses[std::size_t(std::ranges::find(c.tmpl.uses, slot, &UseTemplate::slot) - c.tmpl.uses.begin())][0]; };
    const Bytes target = shared(node) && !through(node) ? address_of(SlotRef::output(graph::Port::Main, view3d::MaterialsRest)) : e->address(c.uses[1][through(node) || tiles ? 0 : U(view3d::MaterialsRest)]);
    const Bytes first = through(node) || tiles ? 0 : e->handle(c.uses[1][view3d::MaterialsFirst]);
    FoundPush found{work + l.points, 0, work + l.looks, reported() + l.view, target, 0, 0, work + l.tables + (kTables + 4 * l.codes.size()) * sizeof(U)};
    found.shaded = e->address(of_slot(SlotRef::own(Addresses))) + (lit(node) ? lit_step::head_words(node) * sizeof(Bytes) : 0);
    if (!through(node) && !tiles) {
      const auto seen = [&](U component) { return of_slot(SlotRef::input(Seen, 0, component)); };
      found.surfaces = e->address(seen(view3d::SurfacesRest)), found.k = e->handle(seen(view3d::SurfacesK)), found.s = e->handle(seen(view3d::SurfacesS)), found.more = e->handle(seen(view3d::SurfacesMore));
      found.moved = moved_of(*e, c);
    }
    found.first = first;
    U code = 0;
    const auto slabs_of = [&](U k) { return repeats ? l.twice[k].slabs + l.twice[k].count : k + 1 < l.codes.size() ? l.codes[k + 1].slabs : l.slab_count; };
    for (Bytes slab = c.chunk.begin; slab < c.chunk.end; ++slab) {
      while (slab >= slabs_of(code)) ++code;
      const Code& of = l.codes[code];
      const package::Shader& shader = d.shaders().package().shaders()[d.codes()[code]];
      const std::int64_t place = im.package->find(shader);
      if (place < 0 || im.pipeline[std::size_t(place)] < 0) throw std::logic_error("the shader \"" + shader.name + "\" is not among those its registry was made for");
      const Bytes record = slab * sizeof(Slab);
      const Bytes runs = repeats ? work + l.again_runs + (l.twice[code].runs + ((slab - l.twice[code].slabs) << l.twice[code].shift)) * sizeof(Run) : work + l.runs + (of.runs + ((slab - of.slabs) << of.shift)) * sizeof(Run);
      const Bytes asked = repeats || l.twice.empty() || !l.twice[code].count ? 0 : address_of(SlotRef::own(Asked));
      gpu::Pipeline* const pipeline = c.pipelines[std::size_t(im.pipeline[std::size_t(place)])];
      if (of.reads & kPainted) {
        const ShadePush push{work + l.points, runs, work + l.looks, reported() + l.view, target, slabs + record, asked, c.width | c.height << 16, asking_of(im, of.reads), first};
        e->dispatchIndirect(pipeline, &push, sizeof push, c.uses[2][0], record);
      } else {
        found.runs = runs, found.slab = slabs + record, found.asked = asked, found.size = c.width | c.height << 16, found.asking = asking_of(im, of.reads);
        e->dispatchIndirect(pipeline, &found, sizeof found, c.uses[2][0], record);
      }
    }
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::vector<U> told(words.empty() ? 0 : words[0].size() / sizeof(U));
  if (told.size() < kHead / sizeof(U) + kTold + 3) {
    j.exceeded("invalid report of a view's materials", 0, 1);
    return j;
  }
  std::memcpy(told.data(), words[0].data(), told.size() * sizeof(U));
  gpu::BumpCounterWords pool;
  std::memcpy(&pool, told.data(), sizeof pool);
  if (!pool.capacity) j.exceeded("invalid report of a view's materials", 0, 1);
  const auto judged = [&](U capacity, bool over, Bytes demand) { over ? j.overflowed(capacity, demand) : j.needed(capacity, demand); };
  judged(0, pool.overflowed(gpu::BumpForm::Guarded), pool.demand(gpu::BumpForm::Guarded));
  const std::size_t codes = (told.size() - kHead / sizeof(U) - kTold) / kEachCode;
  const auto last = told.begin() + kHead / sizeof(U) + codes, lists = last + kTold;
  const U runs = *std::max_element(told.begin() + kHead / sizeof(U), last), most = *std::max_element(lists, lists + codes);
  judged(1, runs > last[RunRoom], runs);
  gpu::BumpCounterWords fragments;
  std::memcpy(&fragments, told.data() + sizeof pool / sizeof(U), sizeof fragments);
  if (fragments.capacity) judged(2, fragments.overflowed(gpu::BumpForm::Guarded), fragments.demand(gpu::BumpForm::Guarded));
  judged(3, most > last[ListRoom], most);
  // Of the most there can be: nothing more to learn, and in the author's words.
  if (last[PlacesRoom] >= kMostStated && last[PlacesNeeded] > last[PlacesRoom]) j.exceeded("places at which painted surfaces' shaders say they are lit (ILitAtPlace)", last[PlacesRoom], last[PlacesNeeded]);
  if (last[PlacesRoom]) judged(4, last[PlacesNeeded] > last[PlacesRoom], last[PlacesNeeded]);
  if (last[FurtherRoom]) judged(last[PlacesRoom] ? 5 : 4, last[FurtherNeeded] > last[FurtherRoom], last[FurtherNeeded]);
  if (last[AgainRoom]) {
    const U again = *std::max_element(lists + 2 * codes, lists + 3 * codes);
    judged(4 + (last[PlacesRoom] != 0) + (last[FurtherRoom] != 0), again > last[AgainRoom], again);
  }
  if (last[RestNeeded]) j.overflowed(2, last[RestNeeded]);  // what it did need where it had the room, nobody counts
  return j;
}

}  // namespace

std::vector<ir::Hash> skins_of(const scene::FrameDescription& d) {
  std::vector<ir::Hash> all;
  if (d.scene3)
    d.scene3->each_draw([&](U, const scene::Draw3& draw) {
      if (!draw.skin.is_zero() && std::ranges::find(all, draw.skin) == all.end()) all.push_back(draw.skin);
    });
  return all;
}

loop::ResidentRequest skins_request(std::vector<ir::Hash> skins, const view3d::ResourceFn& resources) {
  struct Loader final : loop::ResidentLoader {
    view3d::ResourceFn resources;
    loop::ResidentLayout measure(const ir::Hash& skin) const override {
      const std::size_t bytes = resources(skin).size();
      if (!bytes) throw std::runtime_error("the skin " + skin.hex() + " of a body that is cut was not brought with its frame");
      return {.bytes = bytes};
    }
    void write(const ir::Hash& skin, const loop::ResidentLayout& layout, std::span<std::byte> to) const override { std::memcpy(to.data(), resources(skin).data(), layout.bytes); }
  };
  auto loader = std::make_shared<Loader>();
  loader->resources = resources;
  return {"materials.skin", 1, gpu::ResidentUsage::Bytes, std::move(skins), std::move(loader)};
}

FrameData::FrameData(std::shared_ptr<const view3d::FrameData> view, std::shared_ptr<const package::FrameData> shaders, std::size_t skins_at, std::vector<TileShape> tiles) : view_(std::move(view)), shaders_(std::move(shaders)), tiles_(std::move(tiles)) {
  if (!view_ || !shaders_) throw std::invalid_argument("the surfaces' shaders need their view's and their package's data");
  std::map<ir::Hash, U> call_of;
  for (const auto& c : scene::material_calls(*view_->source->scene3)) {
    const auto* call = shaders_->find(c->hash);
    if (!call) throw std::invalid_argument("the frame's data holds no call " + c->hash.hex() + " of a surface's shader");
    call_of.emplace(c->hash, U(calls_.size()));
    painted_ = painted_ || c->point == S::ShaderPoint::PaintedSurface;
    U code = U(std::ranges::find(codes_, call->shader) - codes_.begin());
    if (code == codes_.size()) codes_.push_back(call->shader);
    calls_.push_back({call, code, value_words_});
    value_words_ += U(call->words.size());
    std::size_t texture = 0;
    if (const auto* fields = shaders_->package().shaders()[call->shader].row->fields())
      for (const S::ShaderField* f : *fields) {
        if (f->type() <= S::ShaderFieldType::Bool) continue;
        if (eval::grid_axes(f->type())) {
          for (U k = 0; k < scene::kFieldTextures; ++k, ++texture, value_words_ += 2) {
            if (call->images[texture] >= 0) continue;
            if (!call->of->again(texture)) ++inputs_;
            made_.push_back({value_words_, inputs_ - 1});
          }
          continue;
        }
        if (f->type() != S::ShaderFieldType::Sampler && call->images[texture++] < 0) made_.push_back({value_words_, inputs_++});
        value_words_ += 2;
      }
  }
  if (codes_.size() > kMostCodes) throw std::invalid_argument("the frame's surfaces wear " + std::to_string(codes_.size()) + " different shaders; one frame has at most " + std::to_string(kMostCodes));
  const std::vector<ir::Hash> skins = skins_of(*view_->source);
  view_->source->scene3->each_draw([&](U i, const scene::Draw3& draw) {
    if (!draw.shader) return;
    looks_.push_back({i, call_of.at(draw.shader->hash)});
    auto& skin = skins_.emplace_back();
    if (!draw.skin.is_zero()) skin = view_->residents()->place(view_->first_also() + skins_at + std::size_t(std::ranges::find(skins, draw.skin) - skins.begin())), deep_ = true;
    Wear& w = wears_.emplace_back();
    if (!draw.copied) return;
    copied_ = true;
    w.own = U(std::ranges::any_of(draw.copied->own, [](U k) { return k != UINT32_MAX; })) | U(draw.shader->point == S::ShaderPoint::Matter) << 1;
    const U call = looks_.back().call;
    w.words = (call + 1 < calls_.size() ? calls_[call + 1].values : value_words_) - calls_[call].values;
    w.first = U(fields_.size()), w.count = U(draw.copied->params.size());
    if (w.count) own_words_ = std::max(own_words_, w.words);
    // Which field each word is of, as scene::params_words has them.
    U word = 0;
    auto at = draw.copied->params.begin();
    if (const auto* fields = shaders_->package().shaders()[calls_[call].of->shader].row->fields())
      for (const S::ShaderField* f : *fields) {
        if (!eval::holds_numbers(f->type())) continue;
        for (U k = 0; k < U(f->size()) * f->elements(); ++k, ++word)
          if (at != draw.copied->params.end() && at->word == word) {
            const S::Vec2* range = f->range();
            fields_.push_back({word, U(f->type()) | (range ? 4u : 0u) | (f->color() && k % f->size() != 3 ? 8u : 0u) | at->bare << 4, range ? float(range->x()) : 0, range ? float(range->y()) : 0});
            ++at;
          }
      }
    if (fields_.size() != w.first + w.count) throw std::invalid_argument("the copies of draw " + std::to_string(i) + " have numbers of their own that their shader has no field for");
  });
  for (Wear& w : wears_) w.first += U(wears_.size());  // they lie after these
}

NodeRef add_tiles(GraphBuilder& b, const scene::FrameDescription& d, NodeRef list, std::span<const Input> rows,
                  std::span<const Input> made, const TodayRoots::Placed& placed, U texel_room) {
  if (!texel_room || texel_room >= (1u << 31)) throw std::invalid_argument("the flat copies' texel count does not fit a material address");
  if (placed.how & (view3d::PlacesMove | view3d::PlacesWhole)) throw std::invalid_argument("flat copies ask for light at one moment");
  return b.add(kTiles, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(U(scene::scene3_steps(d) / 2)), Value::u32(texel_room),
                        Value::u32(placed.how), Value::u32(placed.opaque), Value::u32(placed.sheer)},
               {{rows.begin(), rows.end()}, {Input::of(list)}, placed.casts, {made.begin(), made.end()}});
}

void register_tiles(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_tiles: " + error); };
  rows::ensure_form(r);
  require(view3d::ensure_crowd_tiles_form(r, &error));
  if (!r.form(kAnswersForm))
    require(r.add_form({kAnswersForm, {Component{"answers", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, 16}}, ""}, &error));
  NodeKind k;
  k.id = kTiles;
  k.stage = Stage::Data;
  k.reuse = Reuse::Frame;
  const auto& in = *r.kind(view3d::kLitMaterials);
  PortDecl rows, tiles;
  rows.name = "rows", rows.list = true, rows.domain = Domain::Data, rows.structure = Structure::Records;
  tiles.name = "tiles", tiles.domain = Domain::Data, tiles.structure = Structure::Records;
  k.inputs = {rows, tiles, in.inputs[in.inputs.size() - 2], in.inputs.back()};
  k.params = in.params;
  ParamDecl room;
  room.name = "texel_room", room.type = ParamType::U32;
  k.params.insert(k.params.begin() + 3, room);
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  require(r.add_kind(std::move(k), &error));
}

std::string group_of(Often a) { return a == Often::Film ? "materials.points" : a == Often::Quick ? "materials.points.quick" : "materials.points.every"; }
bool asks(std::string_view kind) { return kind == view3d::kMaterials || kind == view3d::kWideMaterials || kind == view3d::kLitMaterials || kind == view3d::kWideLitMaterials; }

void add_materials(Registry& r, std::shared_ptr<const package::Package> package, bool cards) {
  const auto wears = [](const package::Shader& s) { return eval::on_surface(s.point); };
  if (!package || !r.kind(view3d::kMaterials) || std::ranges::none_of(package->shaders(), wears)) return;
  register_tiles(r);
  constexpr gpu::DeviceClass cls = gpu::DeviceClass::VulkanCore;
  const bool rays = r.kind(shadows::kPlacedLight) != nullptr;  // and else nothing casts
  for (const char* kind : {view3d::kMaterials, view3d::kWideMaterials, view3d::kLitMaterials, view3d::kWideLitMaterials, view3d::kThroughMaterials, view3d::kWideThroughMaterials, kTiles}) {
    const bool tiles = std::string_view(kind) == kTiles;
    const bool listed = lit_step::makes_through(kind), lit = tiles || listed || kind == view3d::kLitMaterials || kind == view3d::kWideLitMaterials;
    if (lit && !listed && std::ranges::none_of(package->shaders(), [](const auto& s) { return s.point == S::ShaderPoint::PaintedSurface; })) continue;
    Impl im{package, std::vector<std::int64_t>(package->shaders().size(), -1), std::vector<std::int64_t>(package->shaders().size(), -1), 0, cls};
    Implementation i;
    i.kind = kind;
    i.classes = {cls};
    std::vector<std::string> texels{pictures::kMapForm};
    for (int f = int(S::TexelFormat::MIN); f <= int(S::TexelFormat::MAX); ++f) texels.push_back(std::string(graph::package_texel_kind(S::TexelFormat(f))) + ".v1");
    const std::vector<std::string> surfaces = {view3d::kSurfacesForm, view3d::kDrawnForm}, shares = {view3d::kLampSharesForm, view3d::kManySharesForm}, around = {view3d::kAroundForm, view3d::kKnottedForm};
    i.forms = {listed ? view3d::kThroughForm : view3d::kMaterialsForm, "", {r.implementation(view3d::kSurfaces, "surfaces.ids")->forms.inputs.at(0), surfaces}};
    if (lit) i.forms.inputs.insert(i.forms.inputs.end(), {shares, around, {view3d::kMirrorForm}, surfaces, shares, around, {view3d::kLampChangesForm}, {listed ? view3d::kThroughForm : view3d::kMaterialsForm}, {rays ? rays::kSceneForm : view3d::kCopiesForm}});
    if (tiles) i.forms = {kAnswersForm, "", {{rows::kForm}, {view3d::kCrowdTilesForm}, {rays ? rays::kSceneForm : view3d::kCopiesForm}}};
    i.forms.inputs.push_back(texels);
    auto& x = i.exec;
    x.modules = {view3d::shaders::addresses(), tiles ? view3d::shaders::find_tiles() : listed ? view3d::shaders::find_through() : lit ? view3d::shaders::find_painted() : view3d::shaders::find_materials()};
    x.modules.push_back(tiles ? view3d::shaders::tile_copies() : view3d::shaders::copied_materials());
    x.pipelines = {id_step::addresses_pipeline(), gpu::ComputePipelineDesc{x.modules[1], "csFindMaterials", "materials.find"},
                   gpu::ComputePipelineDesc{x.modules[2], tiles ? "csTileCopies" : "csCopiedMaterials", "materials.copies"}};
    const auto gathers = tiles ? view3d::shaders::gather_tiles() : listed ? view3d::shaders::gather_through() : view3d::shaders::gather_painted();
    x.modules.push_back(gathers);
    for (const char* entry : {"csGather", "csFitted"}) x.pipelines.push_back(gpu::ComputePipelineDesc{gathers, entry, std::string("materials.") + entry});
    x.modules.push_back(tiles ? view3d::shaders::merge_tiles() : listed ? view3d::shaders::merge_through() : view3d::shaders::merge_places());
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csMerge", "materials.places"});
    x.modules.push_back(view3d::shaders::bends());
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csBends", "materials.bends"});
    x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules.back(), "csPick", "materials.pick"});
    if (listed) {
      if (const auto* lists = r.implementation(view3d::kLit, "lit.surfaces")) i.needs = lists->needs;
      auto draws = view3d::raster_step::pipeline("materials.list");
      draws.module = view3d::shaders::worn_through(), draws.vertex = "vsSee", draws.fragment = "fsWorn";
      draws.colors.clear(), draws.depthCompare = gpu::CompareOp::Always, draws.depthWrite = false;
      x.modules.push_back(draws.module), x.pipelines.push_back(std::move(draws));
    }
    for (std::size_t k = 0; k < package->shaders().size(); ++k) {
      const package::Shader& s = package->shaders()[k];
      if (!wears(s) || (!lit && s.point == S::ShaderPoint::PaintedSurface)) continue;
      im.pipeline[k] = std::int64_t(x.pipelines.size());
      x.modules.push_back(s.module);
      x.pipelines.push_back(gpu::ComputePipelineDesc{s.module, s.module->entries[0].name, "materials." + s.name});
      if (!s.place) continue;
      im.place[k] = std::int64_t(x.pipelines.size());
      x.modules.push_back(s.place);
      x.pipelines.push_back(gpu::ComputePipelineDesc{s.place, s.place->entries[0].name, "materials.place." + s.name});
    }
    if (const bool stated = std::ranges::any_of(im.place, [](std::int64_t k) { return k >= 0; }); lit && stated && rays) {
      im.rays = U(x.pipelines.size());
      for (const auto& m : shadows::placed::modules()) x.modules.push_back(m);
      for (auto& p : shadows::placed::pipelines()) x.pipelines.push_back(std::move(p));
    }
    x.plan = plan;
    x.outputs = [listed, tiles](const SizeContext& c) {
      if (tiles) return std::vector<std::vector<Bytes>>{{rest_room(c) * 16}};
      const bool publish = shared(*c.nodes.front());
      const Bytes codes = data_of(c.frame).codes().size();
      const Bytes marks = publish ? places_bytes(stated_room(c)) : 8;
      const Bytes light = publish ? shadows::placed::groups(*data_of(c.frame).view().source->scene3) * shadows::placed::shares_bytes(stated_room(c)) : 8;
      return std::vector<std::vector<Bytes>>{listed ? std::vector<Bytes>{Bytes(c.width) * c.height * sizeof(U), rest_room(c) * 16, rest_room(c) * 16, marks, light}
                                                     : std::vector<Bytes>{0, (rest_room(c) + 2 * codes * again_points(c, data_of(c.frame))) * 16, marks, light}};  // and two for each point asked again (packedPair)
    };
    x.sizes = [](const SizeContext& c) { return sizes(c, cls); };
    x.fits = [](const FitContext& c) { return fits(c, cls); };
    x.cpu = [](const CpuContext& c) { cpu(c, cls); };
    x.judge = judge;
    std::string error;
    for (const Often often : {Often::Film, Often::Quick, Often::Every}) {
      if (often != Often::Film && !asks(kind)) continue;
      im.asking = often == Often::Every ? kLooksTwice | kLooksAll : kBounded | (often == Often::Quick ? kFewPlaces : kLooksTwice);
      i.id = group_of(often);
      x.record = [shared = std::make_shared<const Impl>(im)](RecordContext& c) { record(c, *shared); };
      if (!r.add_implementation(i, &error)) throw std::logic_error("add_materials: " + error);
    }
    if (!r.prefer(kind, cls, {group_of(Often::Film)}, &error)) throw std::logic_error("add_materials: " + error);
  }
  view3d::register_material_lit(r, view3d::ViewStorage::Stored, view3d::TileResolve::PerFrame, cards);
}

}  // namespace palladion::render::materials
