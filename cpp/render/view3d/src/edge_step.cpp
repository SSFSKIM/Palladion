#include "edge_step.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>

#include "lit_step.h"
#include "palladion/graph/graph.h"
#include "palladion/graph/today.h"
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
  std::vector<loop::ResidentRequest> out;
  out.push_back({edge_step::kHalfLayout, 1, gpu::ResidentUsage::Bytes, {ir::blake3({reinterpret_cast<const std::uint8_t*>(edge_step::kHalfLayout), sizeof edge_step::kHalfLayout - 1})},
                 std::make_shared<HalfPlanes>()});
  if (std::ranges::any_of(s.runs, [](const auto& placed) { return !placed.run->meshes.empty(); })) out.push_back(mesh_rings({}, resources)), out.push_back(mesh_seams({}, resources));
  return out;
}

namespace edge_step {
namespace {
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, ind = gpu::kStageIndirect;
enum Pass : U { ClearTiles, ClearOpen, ClearMany, ClearCleaned, Apart, FindOpen, Tile, TileMany, Publish };
static_assert(Publish + 1 == kPasses);
enum Pipeline : U { ApartAll, ApartLeft, OpenTiles, TileFew, TileOfMany, PublishAll };
static_assert(PublishAll + 1 == kPipelines);
static_assert(sizeof(abi::EdgeCounts) == kCountsBytes);
using Block = shaders::push::edges_tile::g;
static_assert(sizeof(abi::Edges) == Block::size && offsetof(abi::Edges, many) == Block::offset::many && offsetof(abi::Edges, triangles) == Block::offset::triangles &&
              offsetof(abi::Edges, from) == Block::offset::from && offsetof(abi::Edges, films) == Block::offset::films && offsetof(abi::Edges, store) == Block::offset::store && offsetof(abi::Edges, ids) == Block::offset::ids);
using PublishBlock = shaders::push::edges_publish::g;
static_assert(sizeof(abi::EdgesPublish) == PublishBlock::size && offsetof(abi::EdgesPublish, cleaned) == PublishBlock::offset::pixels && offsetof(abi::EdgesPublish, edge) == PublishBlock::offset::edge);

constexpr U kList = 16, kNamed = 16, kTile = 16, kPlane = 64, kCleaned = 32;
constexpr const char* kRoom[] = {"edge triangles", "edge pixels"};
enum Room : U { Triangle, Pixel };
Bytes room(const Sizes& s, U which) { return std::ranges::find(s.counts, kRoom[which], &Count::name)->total; }
Bytes tiles(U width, U height) { return Bytes((width + 7) / 8) * ((height + 7) / 8); }

U y10(const char* name) {
  // The view's form (graph/forms.h), by name, so that a new one says what it lacks.
  constexpr std::array names{"ow", "s", "edge", "store"};
  return U(std::ranges::find(names, std::string_view(name)) - names.begin());
}
}  // namespace

std::vector<SlotTemplate> slots() { return {{"edge tiles"}, {"edge tiles open"}, {"edge tiles with many"}, {"edge pixels"}, {"edge triangles"}}; }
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
  std::vector<PassTemplate> all;
  for (const Slot s : {Tiles, Open, Many, Cleaned})
    all.push_back({"clear " + slots()[s].role, gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}});
  all.push_back(compute("edges apart", {own(Tiles, ReadWrite, cs), out("ow", Read), out("s", Read), out("edge", Read), out("store", ReadWrite)}));
  if (o.left) all.back().uses.push_back({*o.left, Read, cs | ind});
  all.push_back(compute("edges open", {own(Tiles, Read, cs), own(Open, ReadWrite, cs)}));
  all.push_back(compute("edges tile", {own(Open, Read, cs | ind), own(Many, ReadWrite, cs)}));
  all.push_back(compute("edges tile many", {own(Many, Read, cs | ind), own(Triangles, Write, cs)}));
  for (PassTemplate* p : {&all[Tile], &all[TileMany]}) {
    p->uses.insert(p->uses.end(), {own(Cleaned, ReadWrite, cs), {o.ids, Read, cs}, node(o.counters, ReadWrite), out("ow", Read), out("s", Read), out("edge", Read), out("store", ReadWrite)});
    if (o.films) p->uses.push_back({*o.films, Read, cs});
    for (U e = 0; e < view.inputs.at(0).size(); ++e)  // the surfaces given as a formula, whose triangles it reads too
      if (view.inputs[0][e].first_same == e) p->uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, cs});
  }
  all.push_back({"edges publish", gpu::PassKind::Compute, 0, Axis::None,
                 {node(o.records, Read), own(Cleaned, Read, cs | ind), node(o.counters, ReadWrite), out("ow", ReadWrite), out("s", ReadWrite), out("edge", ReadWrite)}, {}, {}});
  // Provisional: the L4's times of the spike (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-4-edges.md), rounded up. A
  // pass over a list is priced as if all of its pool were asked for.
  using Price = Cost::Fs;
  const auto fixed = Price::fs(5'000'000'000);
  all[Apart].cost = Cost{fixed, {}, {{"pixels", Price::fs(100'000)}}};
  all[FindOpen].cost = Cost{fixed, {}, {{"pixels", Price::fs(10'000)}}};
  all[Tile].cost = Cost{fixed, {}, {{kRoom[Pixel], Price::fs(5'000'000)}}};
  all[TileMany].cost = Cost{fixed, {}, {{kRoom[Triangle], Price::fs(2'000'000)}}};
  all[Publish].cost = Cost{fixed, {}, {{kRoom[Pixel], Price::fs(200'000)}}};
  return all;
}

void sizes(const SizeContext& c, U first, Sizes& s) {
  const Bytes pixels = Bytes(c.width) * c.height;
  // What was needed last and a quarter more: from frame to frame it changes a little.
  const auto learned = [&](U k, Bytes fresh) {
    const auto& was = c.learned[first + k];
    return was ? *was + *was / 4 : fresh;
  };
  const Bytes cleaned = std::clamp<Bytes>(learned(Pixel, first_room(pixels, 12, 120)), 64, pixels);
  const Bytes triangles = std::max<Bytes>(learned(Triangle, first_room(pixels, 40, 8)), 64);
  if (triangles >= Bytes(1) << 26) {
    s.error = "the picture's edges have more triangles than their list counts";
    return;
  }
  const Bytes all = tiles(c.width, c.height);
  s.slots.push_back(8 * all);
  s.slots.push_back(kList + kTile * all);
  s.slots.push_back(kList + kTile * all);
  s.slots.push_back(kList + kNamed + kCleaned * cleaned);
  s.slots.push_back(kPlane * triangles);
  const Bytes rooms[] = {triangles, cleaned};
  for (U k = 0; k < kCapacities; ++k) s.counts.push_back({kRoom[k], rooms[k], std::nullopt});
}

namespace {
// What lies between an EdgeFrame and the look's tables: their first bytes after it.
struct Laid { Bytes together, first, tables; };
Laid laid(const FrameData& f) {
  Laid l;
  l.together = (f.set->meshes.size() + f.view3d.list->surfaces.size()) * sizeof(abi::EdgeRing);
  l.first = l.together + f.residence->together.size() * sizeof(abi::EdgeTogether);
  l.tables = l.first;
  for (const auto& t : f.residence->together) l.tables += t.draws.size() * sizeof(U);
  return l;
}
}  // namespace
Bytes frame_bytes(const FrameData& f, U look) { return sizeof(abi::EdgeFrame) + laid(f).tables + regions::composite_step::look_tables(look).size_bytes(); }

void put_frame(const CpuContext& c, const FrameData& f, float contrast, bool shades, std::byte* to) {
  const auto& shown = regions::FrameContext::from(c.frame);
  const U look = shown.view();
  const float peak = shown.output() == ir::OutputTransform::Pq ? 1000.f / 203 : 1.f;  // looks.slang's PEAK_PQ
  const auto& cameras = f.source->view->steps;
  const auto& eye = cameras[std::min<std::size_t>(c.nodes.front()->params[2].u, cameras.size() - 1)];
  const SurfaceCamera camera = surface_camera(eye, f.width, f.height, (c.width - f.width) / 2);
  const auto depth = raster_depth(eye);
  const auto& residents = *f.residents();
  const Residence& at = *f.residence;
  if (at.half == Residence::kNowhere || at.rings.size() != f.set->meshes.size() || at.piece_of.size() != at.rings.size()) throw std::invalid_argument("view3d: a view with edges, whose frame has not asked for what they read (edge_requests)");
  const Laid there = laid(f);
  const abi::EdgeFrame frame{residents.address(at.half), contrast > 0 ? contrast : std::numeric_limits<float>::max(), look, U(room(c.sizes, Triangle)), U(room(c.sizes, Pixel)), U(there.together / 4),
                             U(there.tables / 4), {depth[0], depth[1]}, camera.pixel,
                             camera.perspective, shades && f.source->scene3->densities.empty(), graph::look_exposure(c.nodes.front()->params.back().u), peak, {}};
  std::memcpy(to, &frame, sizeof frame), to += sizeof frame;
  const auto put = [&](const auto& r) { std::memcpy(to, &r, sizeof r), to += sizeof r; };
  for (std::size_t m = 0; m < at.rings.size(); ++m) put(abi::EdgeRing{residents.address(at.rings[m]), at.piece_of[m][0], at.piece_of[m][1]});
  for (const auto& s : f.view3d.list->surfaces) put(abi::EdgeRing{0, f.source->scene3->draw(s.draw).kernel.u_samples - 1, s.layout.cells});
  U first = U(there.first / 4);
  for (const auto& t : at.together) put(abi::EdgeTogether{residents.address(t.place), first, 0}), first += U(t.draws.size());
  for (const auto& t : at.together)
    for (const U draw : t.draws) put(f.set->ids.first[draw]);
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
    std::fprintf(stderr, "[edges] %u triangles, %u pixels, %u tiles cut\n", counts.asked[0], counts.asked[1], counts.cut);
  for (U k = 0; k < kCapacities; ++k) {
    // Where pixels or triangles found no room, what comes after them was asked for less than it needs.
    if (counts.asked[k] > counts.room[k]) j.overflowed(first + k, counts.asked[k]);
    else j.needed(first + k, counts.asked[k]);
  }
}

void add_pipelines(Executable& x, bool shades) {
  using Module = std::shared_ptr<const gpu::ShaderModule>;
  const Module pick = shaders::edges_pick(), tile = shades ? shaders::edges_tile_shades() : shaders::edges_tile(), many = shades ? shaders::edges_many_shades() : shaders::edges_many(),
               publish = shaders::edges_publish();
  x.modules.insert(x.modules.end(), {pick, tile, many, publish});
  const std::array<std::pair<Module, const char*>, kPipelines> all{{{pick, "csApart"}, {pick, "csApartLeft"}, {pick, "csOpen"}, {tile, "csTile"}, {many, "csTile"}, {publish, "csPublish"}}};
  for (const auto& [module, entry] : all) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("view3d.edges.") + entry});
}

void record(RecordContext& c, U pass, const Own& o, const Now& now, std::span<gpu::Pipeline* const> pipelines) {
  if (pass <= ClearCleaned) {
    c.list.fill(c.pass, 0, pass == ClearTiles ? 8 * tiles(c.width, c.height) : pass == ClearCleaned ? kList + kNamed : kList, 0);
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
  const auto indirect = [&](U pipeline, const auto& push, const SlotRef& list) { e->dispatchIndirect(pipelines[pipeline], &push, sizeof push, c.uses[find(list)][0], 0); };
  const Bytes counters = address(SlotRef::own(o.counters)), records = address(SlotRef::own(o.records)) + now.frame;
  if (pass == Publish) {
    const abi::EdgesPublish push{records, counters + o.counts, own(Cleaned), handle(out("ow")), handle(out("s")), handle(out("edge"))};
    indirect(PublishAll, push, SlotRef::own(o.first + Cleaned));
    e->end();
    return;
  }
  const auto& need = c.needed;
  const Bytes shaded = address(SlotRef::own(o.shaded)) + (o.lit ? lit_step::head_words(*c.nodes.front()) * sizeof(Bytes) : 0);
  const abi::Edges push{shaded, records, own(Tiles), own(Open), own(Many), own(Cleaned), pass == Apart && now.left ? address(*o.left) : own(Triangles), counters ? counters + o.report : 0,
                        need.x | need.y << 16, (need.x + need.width) | (need.y + need.height) << 16,
                        now.films ? handle(*o.films) : ~Bytes{0}, address(out("store")), handle(out("ow")), handle(out("s")), handle(out("edge")), handle(o.ids)};
  switch (pass) {
    case Apart:
      if (now.left) indirect(ApartLeft, push, *o.left);
      else e->dispatch(pipelines[ApartAll], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
      break;
    case FindOpen: e->dispatch(pipelines[OpenTiles], &push, sizeof push, U((tiles(c.width, c.height) + 63) / 64)); break;
    default:
      e->bump({U(find(SlotRef::own(o.counters))), o.report, U(c.sizes.output_bytes[0][y10("store")] / 4), 32 * 7, 0, gpu::BumpForm::Guarded});
      indirect(pass == Tile ? TileFew : TileOfMany, push, SlotRef::own(o.first + (pass == Tile ? Open : Many)));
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
