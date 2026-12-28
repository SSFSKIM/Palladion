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
// edges_pixel.slang's halfPlane.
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
  if (auto posed = shapes::faces_named(s); !posed.empty()) out.push_back(shape_rings(std::move(posed), resources));
  return out;
}

namespace edge_step {
namespace {
using enum gpu::Access;
constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, ind = gpu::kStageIndirect;
enum Pass : U { ClearTiles, ClearOpen, ClearPixels, ClearCrowded, ClearKept, ClearBorrows, Apart, FindOpen, Pick, Each, EachCrowded, Lend, Keep };
static_assert(Keep + 1 == kPasses);
enum Pipeline : U { ApartAll, ApartLeft, OpenTiles, PickPixels, OnePixel, OneCrowded, LendAll, KeepAll };
static_assert(KeepAll + 1 == kPipelines);
static_assert(sizeof(abi::EdgeCounts) == kCountsBytes);
using Block = shaders::push::edges_each::g;
static_assert(sizeof(abi::Edges) == Block::size && offsetof(abi::Edges, read) == Block::offset::read && offsetof(abi::Edges, kept) == Block::offset::kept && offsetof(abi::Edges, counts) == Block::offset::counts &&
              offsetof(abi::Edges, from) == Block::offset::from && offsetof(abi::Edges, films) == Block::offset::films && offsetof(abi::Edges, store) == Block::offset::store && offsetof(abi::Edges, ids) == Block::offset::ids);
using SeenBlock = shaders::push::edges_each_seen::g;
static_assert(sizeof(abi::EdgesSeen) == SeenBlock::size && offsetof(abi::EdgesSeen, read) == SeenBlock::offset::read && offsetof(abi::EdgesSeen, report) == SeenBlock::offset::report && offsetof(abi::EdgesSeen, from) == SeenBlock::offset::from &&
              offsetof(abi::EdgesSeen, store) == SeenBlock::offset::store && offsetof(abi::EdgesSeen, k) == SeenBlock::offset::seenK && offsetof(abi::EdgesSeen, more) == SeenBlock::offset::seenMore);
using LendBlock = shaders::push::edges_lend_seen::g;
static_assert(sizeof(abi::EdgesLend) == LendBlock::size && offsetof(abi::EdgesLend, counts) == LendBlock::offset::counts && offsetof(abi::EdgesLend, films) == LendBlock::offset::films && offsetof(abi::EdgesLend, store) == LendBlock::offset::store &&
              offsetof(abi::EdgesLend, edge) == LendBlock::offset::edge && offsetof(abi::EdgesLend, seen_k) == LendBlock::offset::seenK && offsetof(abi::EdgesLend, seen_more) == LendBlock::offset::seenMore);
using KeepBlock = shaders::push::edges_keep::g;
static_assert(sizeof(abi::EdgesKeep) == KeepBlock::size && offsetof(abi::EdgesKeep, store) == KeepBlock::offset::store && offsetof(abi::EdgesKeep, edge) == KeepBlock::offset::edge);

constexpr U kRecord = 48;  // words: area_record.slang's kAreaWords
constexpr U kMarks = 16, kList = 16, kTile = 16, kPixel = 8, kKept = 8, kBorrow = 48;
constexpr const char* kRoom = "edge pixels";
Bytes room(const Sizes& s) { return std::ranges::find(s.counts, kRoom, &Count::name)->total; }
Bytes tiles(U width, U height) { return Bytes((width + 7) / 8) * ((height + 7) / 8); }

U y10(const char* name) {
  // The view's form (graph/forms.h), by name, so that a new one says what it lacks.
  constexpr std::array names{"ow", "s", "edge", "store"};
  return U(std::ranges::find(names, std::string_view(name)) - names.begin());
}
}  // namespace

std::vector<SlotTemplate> slots() { return {{"edge tiles"}, {"edge tiles open"}, {"edge pixels"}, {"edge pixels crowded"}, {"edge pixels kept"}, {"edge lights lent"}}; }
std::vector<std::string> capacities() { return {kRoom}; }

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
  for (const Slot s : {Tiles, Open, Pixels, Crowded, Kept, Borrows})
    all.push_back({"clear " + slots()[s].role, gpu::PassKind::Fill, 0, Axis::None, {own(s, Write, copy)}, {}, {}});
  all.push_back(compute("edges apart", {own(Tiles, ReadWrite, cs), out("ow", Read), out("s", Read), out("edge", Read), out("store", ReadWrite)}));
  if (o.left) all.back().uses.push_back({*o.left, Read, cs | ind});
  all.push_back(compute("edges open", {own(Tiles, Read, cs), own(Open, ReadWrite, cs)}));
  all.push_back(compute("edges pick", {own(Open, Read, cs | ind), own(Pixels, ReadWrite, cs)}));
  all.push_back(compute("edges each", {own(Pixels, Read, cs | ind), own(Crowded, ReadWrite, cs)}));
  all.push_back(compute("edges crowded", {own(Crowded, Read, cs | ind)}));
  all.push_back(compute("edges lend", {own(Borrows, Read, cs | ind), out("ow", Read), out("s", Read), out("edge", Read)}));
  if (o.films) all.back().uses.push_back({*o.films, Read, cs});
  for (const Pass k : {Each, EachCrowded}) all[k].uses.insert(all[k].uses.end(), {own(Kept, ReadWrite, cs), own(Borrows, ReadWrite, cs)});
  for (const Pass k : {Pick, Each, EachCrowded, Lend}) {
    PassTemplate* p = &all[k];
    if (o.seen) for (const SlotRef& of : *o.seen) p->uses.push_back({of, Read, cs});
    else p->uses.push_back({o.ids, Read, cs});
    if (k == Pick) continue;
    p->uses.insert(p->uses.end(), {node(o.counters, ReadWrite), out("store", ReadWrite)});
    for (U e = 0; e < view.inputs.at(0).size(); ++e)  // the surfaces given as a formula, whose triangles it reads too
      if (view.inputs[0][e].first_same == e) p->uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, cs});
  }
  all.push_back({"edges keep", gpu::PassKind::Compute, 0, Axis::None,
                 {node(o.records, Read), own(Kept, Read, cs | ind), out("store", ReadWrite), out("ow", ReadWrite), out("s", ReadWrite), out("edge", ReadWrite)}, {}, {}});
  // An L4's times at 1080p with 25,000 to 125,000 pixels to clean (docs/doperpowers/ledgers/2026-12-24-3d-picture-study-4-edges.md). A pass
  // over a list is priced by its pool, which has a quarter more room than was asked for.
  using Price = Cost::Fs;
  const auto priced = [&](Pass p, std::uint64_t fixed, const char* per, std::uint64_t each) { all[p].cost = Cost{Price::fs(fixed), {}, {{per, Price::fs(each)}}}; };
  priced(Apart, 5'000'000'000, "pixels", 40'000);
  priced(FindOpen, 3'000'000'000, "pixels", 1'000);
  priced(Pick, 5'000'000'000, kRoom, 300'000);
  priced(Each, 20'000'000'000, kRoom, 2'500'000);
  priced(EachCrowded, 70'000'000'000, kRoom, 10'000);  // some tens of pixels, and as many turns as the way to their last triangle has
  priced(Lend, 20'000'000'000, kRoom, 600'000);
  priced(Keep, 5'000'000'000, kRoom, 1'200'000);
  return all;
}

void sizes(const SizeContext& c, U first, Sizes& s) {
  const Bytes pixels = Bytes(c.width) * c.height;
  // What was needed last and a quarter more: from frame to frame it changes a little. At most five surfaces of a pixel ask for light, since a
  // sixth is seen by a sample.
  const auto& was = c.learned[first];
  const Bytes some = std::clamp<Bytes>(was ? *was + *was / 4 : first_room(pixels, 12, 120), 64, 5 * pixels), all = tiles(c.width, c.height);
  s.slots.push_back(kMarks * all);
  s.slots.push_back(kList + kTile * all);
  s.slots.push_back(kList + kPixel * some);
  s.slots.push_back(kList + kPixel * some);
  s.slots.push_back(kList + kKept * some);
  s.slots.push_back(kList + kBorrow * some);
  s.counts.push_back({kRoom, some, std::nullopt});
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
  std::map<ir::Hash, std::uint64_t> posed;
  for (std::size_t i = f.first_also(); i < f.first_also() + f.residence->also; ++i)
    if (const U p = residents.place(i); residents.key(p).layout == kShapeRingLayout) posed.emplace(residents.key(p).content, residents.address(p));
  const Residence& at = *f.residence;
  if (at.half == Residence::kNowhere || at.rings.size() != f.set->meshes.size() || at.piece_of.size() != at.rings.size()) throw std::invalid_argument("view3d: a view with edges, whose frame has not asked for what they read (edge_requests)");
  const Laid there = laid(f);
  const bool thin = contrast == kThinEdges;
  U tune[2]{0, 1};  // a trial: whether the nearest beside a thin one count, and two whole pixels or one
  float apart = kEdgeContrasts[0];
  if (const char* t = std::getenv("PLD_EDGE_TUNE")) std::sscanf(t, "%u,%u,%f", &tune[0], &tune[1], &apart);
  const abi::EdgeFrame frame{residents.address(at.half), thin ? apart : contrast > 0 ? contrast : std::numeric_limits<float>::max(), look, U(room(c.sizes)), U(there.together / 4), U(there.tables / 4),
                             shades && !asks_air(*f.source), {depth[0], depth[1]}, camera.pixel, camera.perspective, graph::look_exposure(c.nodes.front()->params.back().u), peak, c.width, thin, tune[0], tune[1]};
  std::memcpy(to, &frame, sizeof frame), to += sizeof frame;
  const auto put = [&](const auto& r) { std::memcpy(to, &r, sizeof r), to += sizeof r; };
  for (std::size_t m = 0; m < at.rings.size(); ++m) put(abi::EdgeRing{residents.address(at.rings[m]), at.piece_of[m][0], at.piece_of[m][1]});
  for (const auto& s : f.view3d.list->surfaces) {
    const scene::Draw3& draw = f.source->scene3->draw(s.draw);
    if (draw.kind == scene::Draw3::Kind::Shape) {
      put(abi::EdgeRing{posed.at(draw.shape->mesh), 0, 0});
      continue;
    }
    const scene::Kernel& k = draw.kernel;
    put(abi::EdgeRing{0, k.u_samples - 1, 2 * s.layout.cells + ((k.domain[1] < k.domain[0]) != (k.domain[3] < k.domain[2]))});
  }
  U first = U(there.first / 4);
  for (const auto& t : at.together) put(abi::EdgeTogether{residents.address(t.place), first, 0}), first += U(t.draws.size());
  for (const auto& t : at.together)
    for (const U draw : t.draws) put(f.set->ids.first[draw]);
  const auto tables = std::as_bytes(regions::composite_step::look_tables(look));
  std::ranges::copy(tables, to);
}

void put_counts(const Sizes& s, std::byte* to) {
  abi::EdgeCounts counts{};
  counts.room = U(room(s));
  std::memcpy(to, &counts, sizeof counts);
}

void judge(Judgement& j, std::span<const std::byte> bytes, U first) {
  abi::EdgeCounts counts{};
  if (bytes.size() >= sizeof counts) std::memcpy(&counts, bytes.data(), sizeof counts);
  if (counts.asked > counts.room) j.overflowed(first, counts.asked);
  else j.needed(first, counts.asked);
}

void add_pipelines(Executable& x, bool lit) {
  using Module = std::shared_ptr<const gpu::ShaderModule>;
  const Module pick = shaders::edges_pick(), find = lit ? shaders::edges_find_seen() : shaders::edges_find(), each = lit ? shaders::edges_each_seen() : shaders::edges_each(),
               crowded = lit ? shaders::edges_crowded_seen() : shaders::edges_crowded(), lend = lit ? shaders::edges_lend_seen() : shaders::edges_lend_shades(), keep = shaders::edges_keep();
  x.modules.insert(x.modules.end(), {pick, find, each, crowded, lend, keep});
  const std::array<std::pair<Module, const char*>, kPipelines> all{{{pick, "csApart"}, {pick, "csApartLeft"}, {pick, "csOpen"}, {find, "csPick"}, {each, "csEach"}, {crowded, "csCrowded"}, {lend, "csLend"}, {keep, "csKeep"}}};
  for (const auto& [module, entry] : all) x.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("view3d.edges.") + entry});
}

void record(RecordContext& c, U pass, const Own& o, const Now& now, std::span<gpu::Pipeline* const> pipelines) {
  if (pass <= ClearBorrows) {
    c.list.fill(c.pass, 0, pass == ClearTiles ? kMarks * tiles(c.width, c.height) : kList, 0);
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
  if (pass == Keep) {
    const abi::EdgesKeep push{records, own(Kept), address(out("store")), handle(out("ow")), handle(out("s")), handle(out("edge"))};
    indirect(KeepAll, push, SlotRef::own(o.first + Kept));
    e->end();
    return;
  }
  const auto& need = c.needed;
  const Bytes shaded = address(SlotRef::own(o.shaded)) + (o.lit ? lit_step::head_words(*c.nodes.front()) * sizeof(Bytes) : 0);
  // The list that the pass goes over, and the one that it makes.
  const Bytes read = pass == Apart ? (now.left ? address(*o.left) : 0) : pass == Pick ? own(Open) : pass == Each ? own(Pixels) : pass == EachCrowded ? own(Crowded) : pass == Lend ? own(Borrows) : 0;
  const Bytes write = pass == FindOpen ? own(Open) : pass == Pick ? own(Pixels) : pass == Each ? own(Crowded) : 0;
  const Bytes counts = counters ? counters + o.counts : 0, report = counters ? counters + o.report : 0, films = now.films ? handle(*o.films) : ~Bytes{0};
  const U from = need.x | need.y << 16, to = (need.x + need.width) | (need.y + need.height) << 16;
  const auto go = [&](const auto& push) {
    switch (pass) {
      case Apart:
        if (now.left) indirect(ApartLeft, push, *o.left);
        else e->dispatch(pipelines[ApartAll], &push, sizeof push, (c.width + 7) / 8, (c.height + 7) / 8);
        break;
      case FindOpen: e->dispatch(pipelines[OpenTiles], &push, sizeof push, U((tiles(c.width, c.height) + 63) / 64)); break;
      case Pick: indirect(PickPixels, push, SlotRef::own(o.first + Open)); break;
      case Lend: indirect(LendAll, push, SlotRef::own(o.first + Borrows)); break;
      default:
        e->bump({U(find(SlotRef::own(o.counters))), o.report, U(c.sizes.output_bytes[0][y10("store")] / 4), pass == Each ? 255 / kRecord * kRecord : kRecord, 0, gpu::BumpForm::Guarded});
        indirect(pass == Each ? OnePixel : OneCrowded, push, SlotRef::own(o.first + (pass == Each ? Pixels : Crowded)));
    }
  };
  const Bytes store = address(out("store")), ow = handle(out("ow")), light = handle(out("s")), edge = handle(out("edge")), lent = pass == Lend ? 0 : own(Borrows);
  if (pass < Pick || !o.seen) {
    go(abi::Edges{shaded, records, own(Tiles), read, write, own(Kept), lent, counts, report, from, to, films, store, ow, light, edge, handle(o.ids)});
  } else {
    const Bytes k = handle((*o.seen)[0]), s = handle((*o.seen)[1]), more = handle((*o.seen)[2]), rest = address((*o.seen)[3]);
    if (pass == Lend) go(abi::EdgesLend{shaded, records, rest, read, counts, from, to, films, store, ow, light, edge, k, s, more});
    else go(abi::EdgesSeen{shaded, records, rest, read, write, own(Kept), lent, counts, report, from, to, store, k, s, more});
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
