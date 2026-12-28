#include "edge_step.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>

#include "lit_step.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/sample_layout.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/air.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_edge_shaders.h"
#include "palladion/shaders/pld_view3d_exact_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;

namespace {
// Half planes over the 64 places, by the way they face, 512 round, and by how far the pixel's middle lies in, 128 steps:
// edges_areas.slang's halfPlane.
constexpr char kHalfLayout[] = "view3d.edges.half";
constexpr U kTurns = 512, kSteps = 128;
class HalfPlanes final : public loop::ResidentLoader {
 public:
  loop::ResidentLayout measure(const ir::Hash&) const override {
    loop::ResidentLayout out;
    out.bytes = Bytes(kTurns) * kSteps * 8;
    return out;
  }
  void write(const ir::Hash&, const loop::ResidentLayout&, std::span<std::byte> dst) const override {
    std::byte* to = dst.data();
    for (U t = 0; t < kTurns; ++t) {
      const double turn = t / double(kSteps), u = turn < 2 ? turn - 1 : 3 - turn;  // round a square: |a| + |b| = 1
      double a = turn < 2 ? 1 - std::abs(u) : -(1 - std::abs(u)), b = u;
      const double size = std::hypot(a, b);
      a /= size, b /= size;
      for (U d = 0; d < kSteps; ++d, to += 8) {
        const double c = (d + .5) * 1.4144 / kSteps - .7072;
        std::uint64_t mask = 0;
        for (U k = 0; k < 64; ++k)
          if (c + a * (kG2SampleX[k] / 128. - .5) + b * (kG2SampleY[k] / 128. - .5) >= 0) mask |= std::uint64_t(1) << k;
        std::memcpy(to, &mask, sizeof mask);
      }
    }
  }
};
}  // namespace

std::vector<loop::ResidentRequest> edge_requests(const scene::Scene3& s, const ResourceFn& resources, std::uint32_t picture_height, std::shared_ptr<const ir::Blobs> blobs) {
  std::vector<ir::Hash> meshes;
  for (const auto& placed : s.runs) meshes.insert(meshes.end(), placed.run->meshes.begin(), placed.run->meshes.end());
  std::ranges::sort(meshes);
  meshes.erase(std::ranges::unique(meshes).begin(), meshes.end());
  auto coarser = coarser_meshes(s, picture_height);
  std::erase_if(meshes, [&](const ir::Hash& m) { return std::ranges::binary_search(coarser, m); });
  std::vector<loop::ResidentRequest> out;
  out.push_back({kHalfLayout, 1, gpu::ResidentUsage::Bytes, {ir::blake3({reinterpret_cast<const std::uint8_t*>(kHalfLayout), sizeof kHalfLayout - 1})},
                 std::make_shared<HalfPlanes>()});
  if (!meshes.empty()) out.push_back(mesh_rings(std::move(meshes), resources));
  if (!coarser.empty()) out.push_back(mesh_rings(std::move(coarser), resources, true));
  if (auto posed = shapes::faces_named(s); !posed.empty()) out.push_back(shape_rings(std::move(posed), resources, std::move(blobs)));
  return out;
}

namespace edge_step {
namespace {
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, ind = gpu::kStageIndirect;
enum Pass : U { ClearOpen, ClearMany, ClearPicked, ClearParts, Apart, FindOpen, Name, NameMany, Areas, Store };
static_assert(Store + 1 == kPasses && Store - Apart + 1 == kPipelines);
static_assert(sizeof(abi::EdgeCounts) == kCountsBytes);
using Block = shaders::push::edges_areas::g;
static_assert(sizeof(abi::Edges) == Block::size && offsetof(abi::Edges, many) == Block::offset::many && offsetof(abi::Edges, triangles) == Block::offset::triangles &&
              offsetof(abi::Edges, from) == Block::offset::from && offsetof(abi::Edges, store) == Block::offset::store && offsetof(abi::Edges, depth) == Block::offset::depth);
using StoreBlock = shaders::push::edges_store::g;
static_assert(sizeof(abi::EdgesStore) == StoreBlock::size && offsetof(abi::EdgesStore, report) == StoreBlock::offset::report && offsetof(abi::EdgesStore, edge) == StoreBlock::offset::edge);

constexpr U kList = 16, kNamed = 16, kPartsHead = 16, kPixel = 16, kTile = 16, kPlane = 64, kShare = 16;
constexpr const char* kRoom[] = {"edge triangles", "edge pixels", "edge parts"};
enum Room : U { Triangle, Pixel, Part };
Bytes room(const Sizes& s, U which) { return std::ranges::find(s.counts, kRoom[which], &Count::name)->total; }
Bytes tiles(U width, U height) { return Bytes((width + 7) / 8) * ((height + 7) / 8); }

U y10(const char* name) {
  // The view's form (graph/forms.h), by name, so that a new one says what it lacks.
  constexpr std::array names{"ow", "s", "edge", "store"};
  return U(std::ranges::find(names, std::string_view(name)) - names.begin());
}
}  // namespace

std::vector<SlotTemplate> slots() { return {{"edge tiles"}, {"edge tiles open"}, {"edge tiles with many"}, {"edge pixels"}, {"edge triangles"}, {"edge parts"}}; }
std::vector<std::string> capacities() { return {kRoom, kRoom + kCapacities}; }

std::vector<PassTemplate> passes(const NodeShape& view, const Own& o) {
  const auto own = [&](Slot s, gpu::Access access, U stage) { return UseTemplate{SlotRef::own(o.first + s), access, stage}; };
  const auto node = [](U slot, gpu::Access access, U stage = cs) { return UseTemplate{SlotRef::own(slot), access, stage}; };
  const auto out = [](const char* component, gpu::Access access) { return UseTemplate{SlotRef::output(Port::Main, y10(component)), access, cs}; };
  // What every kernel reads: the step's records with abi::EdgeFrame behind them, and all but the last where the scene is.
  const auto compute = [&](const char* name, std::vector<UseTemplate> more) {
    PassTemplate p{name, gpu::PassKind::Compute, 0, Axis::None, {node(o.records, Read), node(o.step, Read), node(o.shaded, Read)}, {}, {}};
    p.uses.insert(p.uses.end(), more.begin(), more.end());
    return p;
  };
  const auto stored = [&](PassTemplate& p) {
    for (const char* component : {"ow", "s", "edge", "store"}) p.uses.push_back(out(component, Read));
  };
  std::vector<PassTemplate> all;
  for (const Slot s : {Open, Many, Picked, Parts})
    all.push_back({"clear " + slots()[s].role, gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}});
  all.push_back(compute("edges apart", {own(Tiles, Write, cs), out("ow", Read), out("s", Read), out("edge", Read), out("store", ReadWrite)}));
  all.push_back(compute("edges open", {own(Tiles, Read, cs), own(Open, ReadWrite, cs)}));
  all.push_back(compute("edges name", {own(Open, Read, cs | ind), own(Many, ReadWrite, cs), own(Picked, ReadWrite, cs), own(Triangles, Write, cs), {o.ids, Read, cs}}));
  all.push_back(compute("edges name many", {own(Many, Read, cs | ind), own(Picked, ReadWrite, cs), own(Triangles, ReadWrite, cs), {o.ids, Read, cs}}));
  all.push_back(compute("edges areas", {own(Picked, Read, cs | ind), own(Triangles, Read, cs), own(Parts, ReadWrite, cs), {o.ids, Read, cs}, {o.depth, Read, cs}}));
  stored(all.back());
  for (PassTemplate* p : {&all[Name], &all[NameMany], &all[Areas]})
    for (U e = 0; e < view.inputs.at(0).size(); ++e)  // formula surfaces, posed shapes and copies, which each finds by addresses in o.shaded
      if (view.inputs[0][e].first_same == e) p->uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, cs});
  all.push_back({"edges store", gpu::PassKind::Compute, 0, Axis::None,
                 {node(o.records, Read), own(Picked, Read, cs | ind), own(Parts, Read, cs), node(o.counters, ReadWrite), out("ow", ReadWrite), out("s", ReadWrite), out("edge", ReadWrite), out("store", ReadWrite)}, {}, {}});
  // Provisional: the L4's times of the spike (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-4-edges.md), rounded up. A
  // pass over a list is priced as if all of its pool were asked for.
  using Price = Cost::Fs;
  const auto fixed = Price::fs(5'000'000'000);
  all[Apart].cost = Cost{fixed, {}, {{"pixels", Price::fs(100'000)}}};
  all[FindOpen].cost = Cost{fixed, {}, {{"pixels", Price::fs(10'000)}}};
  all[Name].cost = Cost{fixed, {}, {{kRoom[Triangle], Price::fs(2'000'000)}}};
  all[NameMany].cost = all[Name].cost;
  all[Areas].cost = Cost{fixed, {}, {{kRoom[Pixel], Price::fs(3'000'000)}}};
  all[Store].cost = Cost{fixed, {}, {{kRoom[Pixel], Price::fs(2'000'000)}}};
  return all;
}

void sizes(const SizeContext& c, U first, Sizes& s) {
  const Bytes pixels = Bytes(c.width) * c.height;
  // What was needed last and a quarter more: from frame to frame it changes a little.
  const auto learned = [&](U k, Bytes fresh) {
    const auto& was = c.learned[first + k];
    return was ? *was + *was / 4 : fresh;
  };
  const Bytes open = std::clamp<Bytes>(learned(Pixel, first_room(pixels, 12, 120)), 64, pixels);
  const Bytes triangles = std::max<Bytes>(learned(Triangle, first_room(pixels, 6, 180)), 64);
  const Bytes parts = std::clamp<Bytes>(learned(Part, 3 * open), 64, 8 * pixels);
  if (triangles >= Bytes(1) << 28 || parts >= Bytes(1) << 28) {
    s.error = "the picture's edges have more triangles or parts than their lists count";
    return;
  }
  const Bytes all = tiles(c.width, c.height);
  s.slots.push_back(8 * all);
  s.slots.push_back(kList + kTile * all);
  s.slots.push_back(kList + kTile * all);
  s.slots.push_back(kList + kNamed + kPixel * open);
  s.slots.push_back(kPlane * triangles);
  s.slots.push_back(kPartsHead + 4 * ((open + 3) / 4 * 4) + kShare * parts);
  const Bytes rooms[] = {triangles, open, parts};
  for (U k = 0; k < kCapacities; ++k) s.counts.push_back({kRoom[k], rooms[k], std::nullopt});
}

namespace {
Bytes rings(const FrameData& f) { return f.set->meshes.size() + f.view3d.list->surfaces.size(); }
const scene::Patches* patches_of(const FrameData& f, U draw) { return f.source->scene3->draw(draw).kernel.patches.get(); }
Bytes before_patches(const FrameData& f, U look) {
  return (sizeof(abi::EdgeFrame) + rings(f) * sizeof(abi::EdgeRing) + regions::composite_step::look_tables(look).size_bytes() + 15) / 16 * 16;
}
Bytes patches_bytes(const scene::Patches& p) { return sizeof(abi::EdgePatches) + 16 * Bytes(p.count); }
void put_patches(const scene::Patches& p, std::byte* to) {
  // Its words (patches/grid.cpp, packed): the count, the bases, what is closed, and from the tenth on the patches.
  const U* const each = p.words.data() + 10;
  const abi::EdgePatches head{p.count, p.words[3], {p.words[1], p.words[2]}};
  std::vector<std::array<U, 3>> all(p.count);  // of each its first corner and its number
  for (U k = 0; k < p.count; ++k) all[k] = {each[3 * k + 1] << (24 - each[3 * k]), each[3 * k + 2] << (24 - each[3 * k]), k};
  std::ranges::sort(all, [](const auto& a, const auto& b) {
    const U u = a[0] ^ b[0], v = a[1] ^ b[1];
    return v < u && v < (u ^ v) ? a[0] < b[0] : a[1] < b[1];
  });
  std::memcpy(to, &head, sizeof head), to += sizeof head;
  std::memcpy(to, each, 12 * std::size_t(p.count)), to += 12 * std::size_t(p.count);
  for (const auto& a : all) std::memcpy(to, &a[2], 4), to += 4;
}
}  // namespace
Bytes frame_bytes(const FrameData& f, U look) {
  Bytes out = before_patches(f, look);
  for (const auto& s : f.view3d.list->surfaces)
    if (const auto* p = patches_of(f, s.draw)) out += patches_bytes(*p);
  return out;
}

void put_frame(const CpuContext& c, const FrameData& f, float contrast, bool shades, std::byte* to) {
  const auto& shown = regions::FrameContext::from(c.frame);
  const U look = shown.view();
  const float peak = shown.output() == ir::OutputTransform::Pq ? 1000.f / 203 : 1.f;  // looks.slang's PEAK_PQ
  const auto& cameras = f.source->view->steps;
  const auto& eye = cameras[std::min<std::size_t>(c.nodes.front()->params[2].u, cameras.size() - 1)];
  const SurfaceCamera camera = surface_camera(eye, f.width, f.height, (c.width - f.width) / 2);
  const auto depth = raster_depth(eye);
  const auto& residents = *f.residents();
  std::uint64_t half = 0;
  std::map<ir::Hash, std::uint64_t> sides, posed;
  for (std::size_t i = f.first_also(); i < f.first_also() + f.residence->also; ++i) {
    const U p = residents.place(i);
    if (residents.key(p).layout == kHalfLayout) half = residents.address(p);
    else if (residents.key(p).layout == kRingLayout || residents.key(p).layout == kRungRingLayout) sides.emplace(residents.key(p).content, residents.address(p));
    else if (residents.key(p).layout == kShapeRingLayout) posed.emplace(residents.key(p).content, residents.address(p));
  }
  if (!half) throw std::invalid_argument("view3d: a view with edges, whose frame has not asked for what they read (edge_requests)");
  const abi::EdgeFrame frame{half, contrast > 0 ? contrast : std::numeric_limits<float>::max(), look, U(room(c.sizes, Triangle)), U(room(c.sizes, Pixel)), U(room(c.sizes, Part)),
                             U(rings(f) * sizeof(abi::EdgeRing) / 4), {depth[0], depth[1]}, camera.pixel,
                             camera.perspective, shades && !asks_air(*f.source), graph::look_exposure(c.nodes.front()->params.back().u), peak, c.width};
  std::byte* const from = to;
  std::memcpy(to, &frame, sizeof frame), to += sizeof frame;
  const auto put = [&](const abi::EdgeRing& r) { std::memcpy(to, &r, sizeof r), to += sizeof r; };
  for (const DrawSet::Mesh& m : f.set->meshes) put({sides.at(m.name), 0, 0});
  Bytes patches = before_patches(f, look);
  for (const auto& s : f.view3d.list->surfaces) {
    const scene::Draw3& draw = f.source->scene3->draw(s.draw);
    if (draw.kind == scene::Draw3::Kind::Shape) {
      put({posed.at(draw.shape->mesh), 0, 0});
      continue;
    }
    const scene::Kernel& k = draw.kernel;
    const auto* p = patches_of(f, s.draw);
    put(p ? abi::EdgeRing{0, 0, U(patches / 4)} : abi::EdgeRing{0, k.u_samples - 1, 2 * s.layout.cells + ((k.domain[1] < k.domain[0]) != (k.domain[3] < k.domain[2]))});
    if (p) put_patches(*p, from + patches), patches += patches_bytes(*p);
  }
  const auto tables = std::as_bytes(regions::composite_step::look_tables(look));
  std::ranges::copy(tables, to);
}

void put_counts(const Sizes& s, std::byte* to) {
  abi::EdgeCounts counts{};
  for (U k = 0; k < kCapacities; ++k) counts.room[k] = U(room(s, k));
  std::memcpy(to, &counts, sizeof counts);
}

void judge(Judgement& j, std::span<const std::byte> bytes, U first) {
  abi::EdgeCounts counts{};
  if (bytes.size() >= sizeof counts) std::memcpy(&counts, bytes.data(), sizeof counts);
  if (std::getenv("PLD_EDGE_SAY"))
    std::fprintf(stderr, "[edges] %u triangles, %u pixels, %u parts, %u tiles cut\n", counts.asked[0], counts.asked[1], counts.asked[2], counts.cut);
  for (U k = 0; k < kCapacities; ++k) {
    // Where pixels or triangles found no room, what comes after them was asked for less than it needs.
    if (counts.asked[k] > counts.room[k]) j.overflowed(first + k, counts.asked[k]);
    else j.needed(first + k, counts.asked[k]);
  }
}

void add_pipelines(Executable& x) {
  using Module = std::shared_ptr<const gpu::ShaderModule>;
  const Module pick = shaders::edges_pick(), name = shaders::edges_name(), many = shaders::edges_many(), areas = shaders::edges_areas(), store = shaders::edges_store();
  x.modules.insert(x.modules.end(), {pick, name, many, areas, store});
  const std::array<std::pair<Module, const char*>, kPipelines> all{{{pick, "csApart"}, {pick, "csOpen"}, {name, "csName"}, {many, "csName"}, {areas, "csAreas"}, {store, "csStore"}}};
  for (const auto& [module, entry] : all) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("view3d.edges.") + entry});
}

void record(RecordContext& c, U pass, const Own& o, Bytes frame, std::span<gpu::Pipeline* const> pipelines) {
  if (pass <= ClearParts) {
    c.list.fill(c.pass, 0, pass == ClearPicked ? kList + kNamed : kList, 0);
    return;
  }
  auto* e = c.open();
  if (!e) return;
  const auto find = [&](const SlotRef& at) { return std::size_t(std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot) - c.tmpl.uses.begin()); };
  // Zero where the pass has no such use: its kernel reads no such field.
  const auto address = [&](const SlotRef& at) -> Bytes {
    const std::size_t u = find(at);
    return u < c.uses.size() ? e->address(c.uses[u].at(0)) : 0;
  };
  const auto handle = [&](const SlotRef& at) -> Bytes {
    const std::size_t u = find(at);
    return u < c.uses.size() ? e->handle(c.uses[u].at(0)) : 0;
  };
  const auto own = [&](Slot s) { return address(SlotRef::own(o.first + s)); };
  const auto out = [&](const char* component) { return SlotRef::output(Port::Main, y10(component)); };
  const Bytes counters = address(SlotRef::own(o.counters)), counts = counters ? counters + o.counts : 0, records = address(SlotRef::own(o.records)) + frame;
  gpu::Pipeline* const pipeline = pipelines[pass - Apart];
  if (pass == Store) {
    e->bump({U(find(SlotRef::own(o.counters))), o.report, U(c.sizes.output_bytes[0][y10("store")] / 4), 16, 0, gpu::BumpForm::Guarded});
    const abi::EdgesStore push{records, counts, own(Picked), own(Parts), counters + o.report, address(out("store")), handle(out("ow")), handle(out("s")), handle(out("edge"))};
    e->dispatchIndirect(pipeline, &push, sizeof push, c.uses[find(SlotRef::own(o.first + Picked))][0], 0);
    e->end();
    return;
  }
  const auto& need = c.needed;
  const Bytes shaded = address(SlotRef::own(o.shaded)) + (o.lit ? lit_step::head_words(*c.nodes.front()) * sizeof(Bytes) : 0);
  const abi::Edges push{shaded, records, own(Tiles), own(Open), own(Many), own(Picked), own(Triangles), own(Parts), {need.x, need.y}, {need.x + need.width, need.y + need.height},
                        address(out("store")), handle(out("ow")), handle(out("s")), handle(out("edge")), handle(o.ids), handle(o.depth)};
  if (pass == Apart) {
    e->dispatch(pipeline, &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
  } else if (pass == FindOpen) {
    e->dispatch(pipeline, &push, sizeof push, U((tiles(c.width, c.height) + 63) / 64));
  } else {
    const std::size_t list = find(SlotRef::own(o.first + (pass == Name ? Open : pass == NameMany ? Many : Picked)));
    e->dispatchIndirect(pipeline, &push, sizeof push, c.uses[list][0], 0);
  }
  e->end();
}

}  // namespace edge_step

void register_clean_kind(Registry& r) {
  const NodeKind* view = r.kind("engine.view3d");
  if (!view) throw std::logic_error("register_clean_kind: after the engine's kinds");
  NodeKind k = *view;
  k.id = kClean;
  ParamDecl look;
  look.name = "look", look.type = ParamType::U32;  // the last one, which put_frame takes
  k.params.push_back(look);
  if (std::string error; !r.add_kind(std::move(k), &error)) throw std::logic_error("register_clean_kind: " + error);
}
}  // namespace palladion::render::view3d
