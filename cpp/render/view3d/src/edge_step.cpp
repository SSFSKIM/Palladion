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
#include "palladion/render/coverage2d/sample_layout.h"
#include "palladion/render/regions/composite_step.h"
#include "palladion/render/view3d/abi.h"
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

std::vector<loop::ResidentRequest> edge_requests(const scene::Scene3& s, const ResourceFn& resources) {
  std::vector<ir::Hash> meshes;
  for (const auto& placed : s.runs) meshes.insert(meshes.end(), placed.run->meshes.begin(), placed.run->meshes.end());
  std::ranges::sort(meshes);
  meshes.erase(std::ranges::unique(meshes).begin(), meshes.end());
  std::vector<loop::ResidentRequest> out;
  out.push_back({kHalfLayout, 1, gpu::ResidentUsage::Bytes, {ir::blake3({reinterpret_cast<const std::uint8_t*>(kHalfLayout), sizeof kHalfLayout - 1})},
                 std::make_shared<HalfPlanes>()});
  if (!meshes.empty()) out.push_back(mesh_rings(std::move(meshes), resources));
  return out;
}

namespace edge_step {
namespace {
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, ind = gpu::kStageIndirect;
enum Pass : U { ClearTiles, ClearOpen, ClearPicked, ClearParts, Range, Near, Apart, Name, Areas, Crowd, Lend, Shade };
static_assert(Shade + 1 == passes_of(true));
enum Pipeline : U { PRange, PNear, PApart, PName, PAreas, PCrowd, PShade, PLend, PShadeCards = PLend };
static_assert(PLend + 1 == kPipelines);
static_assert(sizeof(abi::EdgeCounts) == kCountsBytes);
using Block = shaders::push::edges_areas::g;
static_assert(sizeof(abi::Edges) == Block::size && offsetof(abi::Edges, counts) == Block::offset::counts && offsetof(abi::Edges, triangles) == Block::offset::triangles &&
              offsetof(abi::Edges, from) == Block::offset::from && offsetof(abi::Edges, ids) == Block::offset::ids);
using CleanedBlock = shaders::push::view_cleaned::gScene;
static_assert(sizeof(abi::Cleaned) == CleanedBlock::size && offsetof(abi::Cleaned, counts) == CleanedBlock::offset::counts && offsetof(abi::Cleaned, room) == CleanedBlock::offset::room &&
              offsetof(abi::Cleaned, edge) == CleanedBlock::offset::outEdge);

constexpr U kList = 16, kNamed = 16, kPartsHead = 16, kPixel = 16, kTile = 16, kPlane = 64, kTouch = 8, kShare = 16, kLight = 8;
constexpr const char* kRoom[] = {"edge triangles", "edge pixels", "edge parts"};
Bytes room(const Sizes& s, U which) { return std::ranges::find(s.counts, kRoom[which], &Count::name)->total; }
Bytes tiles(U width, U height) { return Bytes((width + 7) / 8) * ((height + 7) / 8); }

U y10(const char* name) {
  // The view's form (graph/forms.h), by name, so that a new one says what it lacks.
  constexpr std::array names{"ow", "s", "edge", "store"};
  return U(std::ranges::find(names, std::string_view(name)) - names.begin());
}
}  // namespace

std::vector<SlotTemplate> slots() { return {{"edge ranges"}, {"edge tiles"}, {"edge tiles open"}, {"edge pixels"}, {"edge triangles"}, {"edge parts"}}; }
std::vector<std::string> capacities() { return {kRoom, kRoom + kCapacities}; }

std::vector<PassTemplate> passes(const NodeShape& view, const Own& o) {
  const auto own = [&](Slot s, gpu::Access access, U stage) { return UseTemplate{SlotRef::own(o.first + s), access, stage}; };
  const auto node = [](U slot, gpu::Access access, U stage = cs) { return UseTemplate{SlotRef::own(slot), access, stage}; };
  const auto out = [](const char* component, gpu::Access access) { return UseTemplate{SlotRef::output(Port::Main, y10(component)), access, cs}; };
  // What every kernel reads: the step, its records with abi::EdgeFrame behind them, and where the scene is.
  const auto compute = [&](const char* name, std::vector<UseTemplate> more) {
    PassTemplate p{name, gpu::PassKind::Compute, 0, Axis::None, {node(o.step, Read), node(o.records, Read), node(o.shaded, Read)}, {}, {}};
    p.uses.insert(p.uses.end(), more.begin(), more.end());
    return p;
  };
  // And one that reads triangles: the surfaces given as a formula, and which triangles the samples see.
  const auto triangles = [&](PassTemplate& p) {
    for (U e = 0; e < view.inputs.at(0).size(); ++e)
      if (view.inputs[0][e].first_same == e) p.uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, cs});
    p.uses.push_back({o.ids, Read, cs});
  };
  std::vector<PassTemplate> all;
  for (const Slot s : {Tiles, Open, Picked, Parts})
    all.push_back({"clear " + slots()[s].role, gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}});
  all.push_back(compute("edges range", {own(Ranges, Write, cs), out("ow", Read), out("s", Read)}));
  all.push_back(compute("edges near", {own(Ranges, Read, cs), own(Tiles, ReadWrite, cs)}));
  all.push_back(compute("edges apart", {own(Tiles, Read, cs | ind), own(Open, ReadWrite, cs), out("ow", Read), out("s", Read)}));
  all.push_back(compute("edges name", {own(Open, Read, cs | ind), own(Picked, ReadWrite, cs), own(Triangles, Write, cs)}));
  triangles(all.back());
  all.push_back(compute("edges areas", {own(Picked, Read, cs | ind), own(Triangles, Read, cs), own(Parts, ReadWrite, cs), node(o.counters, ReadWrite)}));
  triangles(all.back());
  all.push_back(compute("edges crowd", {node(o.counters, Read, cs | ind), own(Picked, Read, cs), own(Triangles, Read, cs), own(Parts, ReadWrite, cs)}));
  triangles(all.back());
  all.push_back(compute("edges shade", {own(Picked, Read, cs | ind), own(Parts, Read, cs), node(o.counters, ReadWrite), out("ow", ReadWrite), out("s", ReadWrite), out("edge", ReadWrite),
                                        out("store", ReadWrite)}));
  triangles(all.back());
  if (o.lit) {
    // Its module is the last pass's, which has the picture as storage images: so has it, though it writes none.
    PassTemplate lend = compute("edges lend", {own(Picked, Read, cs | ind), own(Parts, ReadWrite, cs), out("ow", ReadWrite), out("s", ReadWrite), out("edge", ReadWrite), out("store", Read)});
    triangles(lend), lit_step::seen_uses(lend, view);
    all.insert(all.begin() + Lend, std::move(lend));
  }
  if (o.depth != Own::kNot) all.back().uses.push_back(node(o.depth, Read));
  if (o.heads != Own::kNot) all.back().uses.push_back(node(o.heads, Read));
  if (o.films != Own::kNot)
    for (std::size_t k = Lend; k < all.size(); ++k) all[k].uses.push_back(node(o.films, Read));
  if (o.cards)
    for (U e = 0; e < view.inputs.at(1).size(); ++e)
      if (view.inputs[1][e].first_same == e) all.back().uses.push_back({SlotRef::input(1, std::int32_t(e)), Read, cs});
  // Provisional: the L4's times of the spike (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-4-edges.md), rounded up. A
  // pass over a list is priced as if all of its pool were asked for.
  using Price = Cost::Fs;
  const auto fixed = Price::fs(5'000'000'000);
  all[Range].cost = Cost{fixed, {}, {{"pixels", Price::fs(100'000)}}};
  all[Near].cost = Cost{fixed, {}, {{"pixels", Price::fs(20'000)}}};
  all[Apart].cost = Cost{fixed, {}, {{"pixels", Price::fs(100'000)}}};
  all[Name].cost = Cost{fixed, {}, {{kRoom[0], Price::fs(2'000'000)}}};
  all[Areas].cost = all[Crowd].cost = Cost{fixed, {}, {{kRoom[1], Price::fs(3'000'000)}}};
  for (std::size_t k = Lend; k < all.size(); ++k) all[k].cost = Cost{fixed, {}, {{kRoom[1], Price::fs(2'000'000)}}};
  return all;
}

void sizes(const SizeContext& c, U first, Sizes& s) {
  const Bytes pixels = Bytes(c.width) * c.height;
  // What was needed last and a quarter more: from frame to frame it changes a little.
  const auto learned = [&](U k, Bytes fresh) {
    const auto& was = c.learned[first + k];
    return was ? *was + *was / 4 : fresh;
  };
  const Bytes open = std::clamp<Bytes>(learned(1, first_room(pixels, 12, 120)), 64, pixels);
  const Bytes triangles = std::max<Bytes>(learned(0, first_room(pixels, 8, 240)), 64);
  const Bytes parts = std::clamp<Bytes>(learned(2, 3 * open), 64, 8 * pixels);
  if (triangles >= Bytes(1) << 31 || parts >= Bytes(1) << 28) {
    s.error = "the picture's edges have more triangles or parts than their lists count";
    return;
  }
  const Bytes all = tiles(c.width, c.height);
  s.slots.push_back(8 * all);
  s.slots.push_back(kList + 4 * all);
  s.slots.push_back(kList + kTile * all);
  s.slots.push_back(kList + kNamed + kPixel * open);
  s.slots.push_back(kTouch * ((triangles + 1) / 2 * 2) + kPlane * triangles);
  s.slots.push_back(kPartsHead + 4 * ((2 * open + 3) / 4 * 4) + (kShare + kLight) * parts);
  const Bytes rooms[] = {triangles, open, parts};
  for (U k = 0; k < kCapacities; ++k) s.counts.push_back({kRoom[k], rooms[k], std::nullopt});
}

namespace {
Bytes rings(const FrameData& f) { return f.set->meshes.size() + f.view3d.list->surfaces.size(); }
}  // namespace
Bytes frame_bytes(const FrameData& f, U look) { return sizeof(abi::EdgeFrame) + rings(f) * sizeof(abi::EdgeRing) + regions::composite_step::look_tables(look).size_bytes(); }

void put_frame(const CpuContext& c, const FrameData& f, const Own& o, float contrast, std::byte* to) {
  const U look = regions::FrameContext::from(c.frame).view();
  const auto& cameras = f.source->view->steps;
  const auto& eye = cameras[std::min<std::size_t>(c.nodes.front()->params[2].u, cameras.size() - 1)];
  const SurfaceCamera camera = surface_camera(eye, f.width, f.height, (c.width - f.width) / 2);
  const auto depth = raster_depth(eye);
  const auto& residents = *f.residents();
  std::uint64_t half = 0;
  std::map<ir::Hash, std::uint64_t> sides;
  for (std::size_t i = f.first_also(); i < f.first_also() + f.residence->also; ++i) {
    const U p = residents.place(i);
    if (residents.key(p).layout == kHalfLayout) half = residents.address(p);
    else if (residents.key(p).layout == kRingLayout) sides.emplace(residents.key(p).content, residents.address(p));
  }
  if (!half) throw std::invalid_argument("view3d: a view with edges, whose frame has not asked for what they read (edge_requests)");
  static const U thin = std::getenv("PLD_EDGE_THIN") ? U(std::atoi(std::getenv("PLD_EDGE_THIN"))) : 1;
  const abi::EdgeFrame frame{half, contrast > 0 ? contrast : std::numeric_limits<float>::max(), look, U(room(c.sizes, 0)), U(room(c.sizes, 1)), U(room(c.sizes, 2)),
                             U(rings(f) * sizeof(abi::EdgeRing) / 4), {depth[0], depth[1]}, camera.pixel,
                             camera.perspective, thin, {}};
  std::memcpy(to, &frame, sizeof frame), to += sizeof frame;
  const auto put = [&](const abi::EdgeRing& r) { std::memcpy(to, &r, sizeof r), to += sizeof r; };
  for (const DrawSet::Mesh& m : f.set->meshes) put({sides.at(m.name), 0, 0});
  for (const auto& s : f.view3d.list->surfaces) put({0, f.source->scene3->draw(s.draw).kernel.u_samples - 1, s.layout.cells});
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
    std::fprintf(stderr, "[edges] %u triangles, %u pixels, %u parts, %u crowded, %u tiles cut\n", counts.asked[0], counts.asked[1], counts.asked[2], counts.crowd[3], counts.cut);
  for (U k = 0; k < kCapacities; ++k) {
    // Where pixels or triangles found no room, what comes after them was asked for less than it needs.
    if (counts.asked[k] > counts.room[k]) j.overflowed(first + k, counts.asked[k]);
    else j.needed(first + k, counts.asked[k]);
  }
}

namespace {
using Module = std::shared_ptr<const gpu::ShaderModule>;
}
void add_pipelines(Executable& x, bool lit) {
  const Module pick = shaders::edges_pick(), name = shaders::edges_name(), areas = shaders::edges_areas();
  const Module shade = lit ? shaders::view_cleaned_lit() : shaders::view_cleaned(), other = lit ? shade : shaders::view_cleaned_cards();
  x.modules.insert(x.modules.end(), {pick, name, areas, shade});
  if (!lit) x.modules.push_back(other);
  const std::array<std::pair<Module, const char*>, kPipelines> all{{{pick, "csRange"}, {pick, "csNear"}, {pick, "csApart"}, {name, "csName"}, {areas, "csAreas"}, {areas, "csCrowd"}, {shade, "csCleaned"}, {other, lit ? "csLend" : "csCleaned"}}};
  for (const auto& [module, entry] : all) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("view3d.edges.") + entry});
}

void record(RecordContext& c, U pass, const Own& o, Bytes frame, std::span<gpu::Pipeline* const> pipelines) {
  if (!o.lit && pass >= Lend) ++pass;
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
  const auto node = [&](U slot) { return slot == Own::kNot ? 0 : address(SlotRef::own(slot)); };
  const auto image = [&](U slot) { return slot == Own::kNot ? 0 : handle(SlotRef::own(slot)); };
  const auto out = [&](const char* component) { return SlotRef::output(Port::Main, y10(component)); };
  const Bytes shaded = node(o.shaded) + (o.lit ? lit_step::head_words(*c.nodes.front()) * sizeof(Bytes) : 0);
  const Bytes counters = node(o.counters), counts = counters ? counters + o.counts : 0;
  if (pass >= Lend) {
    const U store = U(find(SlotRef::own(o.counters)));
    if (pass == Shade) e->bump({store, o.report, U(c.sizes.output_bytes[0][y10("store")] / 4), 16, 0, gpu::BumpForm::Guarded});
    const bool films = o.films != Own::kNot && (c.sizes.extents.size() <= o.films || c.sizes.extents[o.films] != std::array<U, 2>{1, 1});
    const abi::Cleaned push{node(o.step), node(o.records) + frame, node(o.heads), counters + o.report, address(out("store")), shaded, counts, own(Picked), own(Parts), U(room(c.sizes, 1)), 0,
                            films ? image(o.films) : ~Bytes{0},
                            handle(o.ids), image(o.depth), handle(out("ow")), handle(out("s")), handle(out("edge"))};
    e->dispatchIndirect(pipelines[pass == Lend ? PLend : o.cards ? PShadeCards : PShade], &push, sizeof push, c.uses[find(SlotRef::own(o.first + Picked))][0], 0);
    e->end();
    return;
  }
  const auto& need = c.needed;
  const abi::Edges push{shaded, node(o.records) + frame, counts, own(Tiles), own(Open), own(Picked), own(Triangles), own(Parts), own(Ranges), {need.x, need.y}, {need.x + need.width, need.y + need.height},
                        pass <= Apart ? handle(out("ow")) : 0, pass <= Apart ? handle(out("s")) : 0, handle(o.ids)};
  if (pass == Range) {
    const bool none = !need.width || !need.height;
    e->dispatch(pipelines[PRange], &push, sizeof push, none ? 1 : (c.width + 7) / 8, none ? 1 : (c.height + 7) / 8);
  } else if (pass == Near) {
    e->dispatch(pipelines[PNear], &push, sizeof push, need.width && need.height ? U((tiles(c.width, c.height) + 63) / 64) : 1);
  } else {
    constexpr std::array lists{Tiles, Open, Picked};
    const std::size_t list = pass == Crowd ? find(SlotRef::own(o.counters)) : find(SlotRef::own(o.first + lists[pass - Apart]));
    e->dispatchIndirect(pipelines[PApart + (pass - Apart)], &push, sizeof push, c.uses[list][0], pass == Crowd ? o.counts : 0);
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
  look.name = "look", look.type = ParamType::U32;
  k.params.push_back(look);
  if (std::string error; !r.add_kind(std::move(k), &error)) throw std::logic_error("register_clean_kind: " + error);
}
}  // namespace palladion::render::view3d
