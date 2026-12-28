// engine.shutter.glass (shutter.h): glass_step's lists over the raster of the opaque triangles' numbers that the view's surfaces give, lit as engine.lit3d
// lights what is transparent, and resolved over the light that the view has already.
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "glass_step.h"
#include "id_step.h"
#include "light_step.h"
#include "images_step.h"
#include "lit_step.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/tile_list.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

constexpr U kSolid = lit_step::FrontAround + 1;  // the port after lit_step's
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
constexpr U kGlass = id_step::kSlots, kLayer = kGlass + glass_step::kSlots, kSlots = kLayer + 1;
// And where some see-through surfaces may part (ShutterData::parts), for apart.slang: the draws' motions with a bit for each that is shown as it is; the
// fragments' own ways, where some have one; the pool's counter, as it begins and as the host reads it; and the tiles that are kept (tile_list.slang, one class).
enum Apart : U { Motions = kSlots, Ways, KeptAtFirst, Kept, KeptReport, KeptTiles, kAll };
constexpr U kKeptWords = 7;  // the capacity, after glass_step's: words of the pool
constexpr Address kKeptHead = sizeof(gpu::BumpCounterWords);
constexpr glass_step::Own kOwn{kGlass, 0, 1, id_step::kIds, raster_step::kDepth, raster_step::kMeshes, id_step::kAddresses};
enum Pass : U { Addresses, ClearHeads, InitPools, ClearTiles, ClearLight, ClearLayer, Build, InitKept, ClearKept, Parting, Keep, ReportKept, Route, Arguments, Layer, Resolve, Report, kPasses };
constexpr const char* kNames[] = {"addresses", "clear.heads", "pools", "clear.tiles", "clear.light", "clear", "build", "kept", "clear.kept", "apart", "keep", "report.kept", "route", "arguments", "layer", "lists", "report"};
enum Pipeline : U { CsAddresses, CsRoute, CsRefs, CsApart, CsKeep, GlassStep, FsWays = GlassStep + glass_step::kPipelines };

// resolve.slang's GlassLayer.
struct GlassLayer {
  U flags = 0;
  float range = 0;
  U records = 0, pad = 0;
  Address samples = 0, store = 0;
  Address depth = 0, solid_ow = 0, solid_s = 0, solid_edge = 0, light = 0, display = 0, near = 0, ow = 0, s = 0, edge = 0;
};
static_assert(sizeof(GlassLayer) == 112);

// apart.slang's.
struct ApartPush {
  Address draws, shown, heads, nodes, ways, own, kept, pool, tiles;
  U width, height;
  float scale, tolerance, limit, range;
};
static_assert(sizeof(ApartPush) == shaders::push::view_apart::g::size);
// through_ways.slang's.
struct ThroughWays {
  Address near = 0, shape_of = 0, shapes = 0, ends = 0, from = 0, to = 0;
  float ahead = 0, scale = 0;
};
static_assert(sizeof(ThroughWays) == 56);

SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
SlotRef drawn(U component) { return SlotRef::input(lit_step::Seen, 0, component); }
SlotRef solid(U component) { return SlotRef::input(kSolid, 0, component); }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = id_step::slots();
  std::ranges::copy(glass_step::slots(), std::back_inserter(f.slots));
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  f.slots.insert(f.slots.end(), {{"layer"}, {"motions", Bytes, Stream}, {"ways"}, {"kept.initial", Bytes, Stream}, {"kept"}, {"kept.report", Bytes, Readback}, {"kept.tiles"}});
  f.capacities = glass_step::capacities();
  if (f.capacities.size() != kKeptWords) throw std::logic_error("shutter glass: the capacities' numbers");
  f.capacities.push_back("kept");
  f.judged = {{"glass pools", {kOwn(glass_step::Report)}}, {"kept", {KeptReport}}};
  const auto own = [](U s, gpu::Access a, U stage) { return UseTemplate{SlotRef::own(s), a, stage}; };
  const auto fixed = Cost::Fs::fs(8'000'000'000ull);
  const auto kept = [&](PassTemplate& p, gpu::Access whole) {
    p.uses.push_back(own(raster_step::kDepth, Read, cs));
    for (U k : {Ow, S, Edge, Store}) p.uses.push_back({solid(k), Read, cs});
    for (U k : {GlassLight, GlassDisplay, GlassNear}) p.uses.push_back({out(k), ReadWrite, cs});
    for (U k : {GlassOw, GlassS, GlassEdge, GlassStore}) p.uses.push_back({out(k), whole, cs});
  };
  const auto pass = [&](Pass which) -> PassTemplate {
    switch (which) {
      case Addresses: {
        auto p = id_step::addresses_pass(nodes.front());
        lit_step::front_uses(p, nodes.front(), cs);
        return p;
      }
      case ClearHeads: return glass_step::clear(kOwn);
      case InitPools: return glass_step::initialize(kOwn);
      case ClearTiles: return {"", gpu::PassKind::Fill, 0, Axis::None, {{out(GlassTiles), Write, copy}}, {}, {}};
      case ClearLight: return light_step::clear(GlassStore);
      case ClearLayer: {
        PassTemplate p{"", gpu::PassKind::Render, 0, Axis::None, {}, {}, {}};
        for (U k : {GlassLight, GlassDisplay, GlassNear}) p.uses.push_back({out(k), Write, gpu::kStageColorTarget});
        p.cost = Cost{fixed, {}, {}};
        return p;
      }
      case Build: {
        auto p = glass_step::build(pc.device_class, nodes.front(), kOwn);
        lit_step::front_uses(p, nodes.front(), gpu::kStageFragment);
        for (U s : {U(Motions), U(Ways)}) p.uses.push_back(own(s, s == Ways ? Write : Read, gpu::kStageFragment));
        return p;
      }
      case InitKept: return {"", gpu::PassKind::Copy, 0, Axis::None, {own(KeptAtFirst, Read, copy), own(Kept, Write, copy)}, {}, {}};
      case ClearKept: return {"", gpu::PassKind::Fill, 0, Axis::None, {own(KeptTiles, Write, copy)}, {}, {}};
      case ReportKept: return {"", gpu::PassKind::Copy, 0, Axis::None, {own(Kept, Read, copy), own(KeptReport, Write, copy)}, {}, {}};
      case Parting:
      case Keep: {
        PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None,
                       {own(KeptTiles, which == Parting ? ReadWrite : Read, which == Parting ? cs : cs | gpu::kStageIndirect), own(Motions, Read, cs), own(kOwn(glass_step::Heads), Read, cs), own(kOwn(glass_step::Nodes), Read, cs), own(Ways, Read, cs),
                        {out(GlassTiles), ReadWrite, cs}}, {}, {}};
        if (which == Keep) p.uses.push_back(own(Kept, ReadWrite, cs));
        p.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(which == Parting ? 100'000 : 50'000)}}};
        return p;
      }
      case Route: {
        PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None,
                       {own(kOwn(glass_step::Heads), ReadWrite, cs), own(kOwn(glass_step::Pools), ReadWrite, cs), {out(GlassTiles), ReadWrite, cs}}, {}, {}};
        p.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(60'000)}}};
        return p;
      }
      case Arguments: return glass_step::arguments(kOwn);
      case Layer: {
        PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, {own(kLayer, Write, cs)}, {}, {}};
        p.cost = Cost{fixed, {}, {}};
        kept(p, Write);
        p.uses.back() = light_step::raised(cs, GlassStore);
        return p;
      }
      case Resolve: {
        auto p = glass_step::resolve(kOwn);
        p.uses.push_back(own(kLayer, Read, cs));
        kept(p, ReadWrite);
        std::erase_if(p.uses, [first = true](const UseTemplate& u) mutable { return u.slot == SlotRef::own(raster_step::kDepth) && !std::exchange(first, false); });
        return p;
      }
      case Report: return glass_step::report(kOwn);
      case kPasses: break;
    }
    throw std::logic_error("shutter glass: no such pass");
  };
  for (U k = 0; k < kPasses; ++k) {
    f.passes.push_back(pass(Pass(k)));
    f.passes.back().name = "shutter.glass." + std::string(kNames[k]);
    // The raster is the surfaces'.
    for (UseTemplate& use : f.passes.back().uses)
      for (const auto& [own, given] : {std::pair{U(id_step::kIds), U(DrawnIds)}, {U(raster_step::kDepth), U(DrawnDepth)}})
        if (use.slot == SlotRef::own(own)) use.slot = drawn(given);
  }
  return f;
}

const FrameData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.view; }
Address edge_records(const SizeContext& c) {
  const Address pixels = Address(c.width) * c.height, tiles = light_records(c.width, c.height);
  return std::clamp(c.learned[1].value_or(tiles + first_edges(pixels)), tiles + 1, tiles + pixels);
}

// A visible fragment of any layer may change the pixel, even if it is clear in the first view.
std::span<const U> paint_of(const void* frame, U step) {
  const auto& shutter = regions::FrameContext::from(frame).producers.shutter;
  if (!shutter || step != graph::view_step(0, shutter->view->view3d.steps3d)) return {};
  return shutter->paint[1];
}
U paint_tiles(const Sizes& sizes, U width, U height) {
  return U(sizes.slots[kOwn(glass_step::Heads)] / sizeof(U)) - tiles(width) * tiles(height);
}

// ---- where some part from others
const ShutterData& shutter_of(const void* frame) { return *regions::FrameContext::from(frame).producers.shutter; }
U view_of(const void* frame, U step) { return step == part(0, shutter_of(frame).view->view3d.steps3d).step ? 0 : 1; }
Address tiles_of(const SizeContext& c) { return Address(tiles(c.width)) * tiles(c.height); }
Address shown_at(const ShutterData& data, U view) { return motion_bytes(data, view); }
// The pool behind the tiles' words in the product. A tile takes 256 words and three for each fragment, of which a pixel has 16 at most: kept_sheets.slang.
constexpr Address kMostKept = 256 + 3 * 256 * 16;
Address kept_words(const SizeContext& c) { return std::max<Address>(c.learned[kKeptWords].value_or(Address(c.width) * c.height / 4), kMostKept); }
Address kept_words(const Sizes& s, U width, U height) {
  const Address n = Address(tiles(width)) * tiles(height);
  return (s.output_bytes[0][GlassTiles] - glass_sheets_at(n)) / sizeof(U) - n;
}
// ThroughWays in the build's table behind the meshes', then the draws' numbers and their ChangingShapes.
constexpr Address ways_at(Address meshes) { return (meshes + 15) & ~Address(15); }
Address ways_bytes(const void* frame) {
  const auto& data = shutter_of(frame);
  return sizeof(ThroughWays) + ((Address(data.motions[0].size()) * sizeof(U) + 7) & ~Address(7)) + data.changing.size() * sizeof(ChangingShape);
}
// Writes them: 0 where the recording is refused.
Address put_ways(RecordContext& c, gpu::PassEncoder& e, const Named& by, U view) {
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& data = shutter_of(c.frame);
  const Part q = part(view, data.view->view3d.steps3d);
  const TableRow row = c.table(e);
  if (row.bytes.empty()) return 0;
  const Address size = ways_bytes(c.frame), at = row.bytes.size() - size, address = row.address + at;
  const std::span<std::byte> to = row.bytes.subspan(at);
  std::vector<U> shape_of(data.motions[0].size());
  ThroughWays ways{.near = by.address(SlotRef::own(Ways)), .shape_of = address + sizeof ways, .shapes = address + size - data.changing.size() * sizeof(ChangingShape), .scale = q.scale};
  const Address ends = by.address(SlotRef::own(Motions)) + data.motions[view].size() * sizeof(DrawMotion);
  for (std::size_t i = 0; i < data.changing.size(); ++i) {
    const U draw = data.changing[i];
    const auto& d = f.description->scene3->draw(draw);
    if (!d.translucent) continue;
    if (d.copied) {
      shape_of[draw] = ~0u;
      if (ways.ends) continue;  // one for all: what the camera does
      const Copies& all = Copies::of_frame(c.frame, *data.view);
      const auto& list = c.nodes.front()->inputs.at(lit_step::Formulas);
      const Address product = by.address(SlotRef::input(lit_step::Formulas, std::int32_t(list.size()) - 1));
      ways.ends = ends + i * sizeof(DrawEnds), ways.from = product + all.places_of(q.from), ways.to = product + all.places_of(q.to);
      ways.ahead = data.view->view3d.steps3d == 2 ? (view ? -.5f : .5f) : 0.f;
      continue;
    }
    const auto shape = changing_shape(c, e, draw, q, lit_step::Formulas, ends + i * sizeof(DrawEnds));
    if (!shape) return 0;
    shape_of[draw] = U(i) + 1;
    std::memcpy(to.data() + (ways.shapes - address) + i * sizeof *shape, &*shape, sizeof *shape);
  }
  std::memcpy(to.data(), &ways, sizeof ways);
  std::memcpy(to.data() + sizeof ways, shape_of.data(), shape_of.size() * sizeof(U));
  return address;
}

Sizes sizes(const SizeContext& c) {
  Sizes s = id_step::sizes(c);
  if (!s.error.empty()) return s;
  const auto& f = data_of(c.frame);
  if (s.error = lit_step::refusal(c, f); !s.error.empty()) return s;
  s.slots[1] += lit_step::bytes(f);
  for (U t : {U(raster_step::kMeshes), U(id_step::kAddresses)}) s.slots[t] += lit_step::head_words(*c.nodes.front()) * sizeof(Address);
  s.slots.resize(kAll, 0);
  s.extents.assign(kAll, {0, 0});
  s.absent = {id_step::kIds, raster_step::kDepth};
  s.slots[kLayer] = sizeof(GlassLayer);
  if (!glass_step::sizes(c, c.width, c.height, 1, kOwn, s)) return s;
  if (const auto paint = paint_of(c.frame, c.nodes.front()->params[2].u); !paint.empty()) {
    s.slots[0] += paint.size_bytes();
    s.slots[kOwn(glass_step::Heads)] += Address(tiles(c.width)) * tiles(c.height) * sizeof(U);
    if (s.slots[kOwn(glass_step::Heads)] / sizeof(U) > UINT32_MAX) s.error = "a view's glass exceeds tile addressing";
  }
  const ShutterData& data = shutter_of(c.frame);
  const U view = view_of(c.frame, c.nodes.front()->params[2].u);
  if (!data.parts) s.absent.insert(s.absent.end(), {Motions, Ways, KeptAtFirst, Kept, KeptReport, KeptTiles});
  else {
    s.slots[Motions] = shown_at(data, view) + f.view3d.display.size() * sizeof(U);
    s.slots[KeptAtFirst] = s.slots[Kept] = s.slots[KeptReport] = kKeptHead;
    s.slots[KeptTiles] = regions::tile_list::bytes(1, U(tiles_of(c)));
    if (data.ways) s.slots[Ways] = std::ranges::find(s.counts, "place bytes", &Count::name)->total / 4, s.slots[raster_step::kMeshes] = ways_at(s.slots[raster_step::kMeshes]) + ways_bytes(c.frame);
    else s.absent.push_back(Ways);
    if (kept_words(c) + tiles_of(c) * kMostKept > UINT32_MAX) s.error = "a view's glass exceeds guarded pool addressing";
  }
  if (edge_records(c) > (UINT32_MAX - Address(gpu::kBumpInFlight) * 16) / 16) s.error = "a view's glass exceeds guarded pool addressing";
  if (c.slot_bytes_limit && std::max(std::ranges::max(s.slots), edge_records(c) * 64) > c.slot_bytes_limit) s.error = "a view's glass exceeds the contiguous byte limit";
  std::ranges::copy(raster_step::counts(c.frame, c.width, c.height), std::back_inserter(s.counts));
  return s;
}

U sample_words(const Sizes& s) { return U(s.output_bytes[0][GlassStore] / 4); }

void upload(const CpuContext& c) {
  id_step::upload(c);
  const auto& f = data_of(c.frame);
  const auto& p = c.nodes.front()->params;
  raster_step::light_at(c.frame, p[3].u, c.stream[0]);
  if (const auto paint = paint_of(c.frame, p[2].u); !paint.empty()) {
    // see_through.slang: the draw bits after the step, size.z the first tile word in the cleared heads.
    const U first = paint_tiles(c.sizes, c.width, c.height);
    std::memcpy(c.stream[0].data() + offsetof(StepUniforms, size) + 2 * sizeof(U), &first, sizeof first);
    std::memcpy(c.stream[0].data() + sizeof(StepUniforms), paint.data(), paint.size_bytes());
  }
  lit_step::put(f, p[2].u, p[3].u, c.width, c.stream[1].data() + (c.stream[1].size() - lit_step::bytes(f)));
  glass_step::upload(c, 1, kOwn, light_step::pool(c.width, c.height, c.sizes.output_bytes[0][GlassStore]));
  const ShutterData& data = shutter_of(c.frame);
  if (!data.parts) return;
  const U view = view_of(c.frame, p[2].u);
  put_motions(data, view, {c.width, c.height}, c.stream[Motions]);
  std::memcpy(c.stream[Motions].data() + shown_at(data, view), f.view3d.display.data(), f.view3d.display.size() * sizeof(U));
  const gpu::BumpCounterWords pool{.capacity = U(kept_words(c.sizes, c.width, c.height))};
  std::memcpy(c.stream[KeptAtFirst].data(), &pool, sizeof pool);
}

void record(RecordContext& c) {
  const auto glass = [&] { return c.pipelines.subspan(GlassStep); };
  const U step = c.nodes.front()->params[2].u;
  switch (c.template_index) {
    case Addresses: return id_step::record_addresses(c, c.pipelines[CsAddresses], true);
    case ClearHeads: return glass_step::record_clear(c);
    case InitPools: return glass_step::record_initialize(c);
    case Report: return glass_step::record_report(c);
    case ClearTiles: c.list.fill(c.pass, 0, 16, 0); return;
    case ClearLight: return light_step::record_clear(c, c.width, c.height);
    case ClearLayer: {
      const gpu::Attachment targets[] = {{.use = 0}, {.use = 1}, {.use = 2}};
      if (auto* e = c.list.render(c.pass, targets, {})) e->end();
      return;
    }
    case Build: return glass_step::record_build(c, images_step::of_draws(c.pipelines, shutter_of(c.frame).ways ? U(FsWays) : U(GlassStep)), c.pipelines[GlassStep + 1], 0, step, {c.width, c.height, 0}, false, true,
                                                shutter_of(c.frame).ways ? [&](gpu::PassEncoder& e) { return put_ways(c, e, Named{c, &e}, view_of(c.frame, step)); } : glass_step::WaysOf{});
    case InitKept: c.list.copy(c.pass, 0, 0, kKeptHead); return;
    case ClearKept: c.list.fill(c.pass, 0, regions::tile_list::bytes(1, 0), 0); return;
    case ReportKept: c.list.copy(c.pass, 0, 0, kKeptHead); return;
    case Arguments: return glass_step::record_arguments(c, glass(), 0);
    default: break;
  }
  const ShutterData& data = shutter_of(c.frame);
  auto* e = c.open();
  if (!e) return;
  if ((c.template_index == Parting || c.template_index == Keep) && !data.parts) return e->end();
  const Named by{c, e};
  if (c.template_index == Parting || c.template_index == Keep) {
    const U view = view_of(c.frame, step);
    const Part q = part(view, data.view->view3d.steps3d);
    const SlotRef kept = SlotRef::own(Kept);
    const Address motions = by.address(SlotRef::own(Motions)), sheets = by.address(out(GlassTiles)), n = Address(tiles(c.width)) * tiles(c.height);
    const ApartPush p{motions, motions + shown_at(data, view), by.address(SlotRef::own(kOwn(glass_step::Heads))), by.address(SlotRef::own(kOwn(glass_step::Nodes))),
                      data.ways ? by.address(SlotRef::own(Ways)) : 0, sheets + glass_ways_at(n), sheets + glass_sheets_at(n), c.template_index == Keep ? by.address(kept) : 0, by.address(SlotRef::own(KeptTiles)),
                      c.width, c.height, q.scale, tolerance(data.view->height), float(parts_limit(data.view->width, data.view->height)), depth_range(c.frame, step)};
    if (c.template_index == Parting) e->dispatch(c.pipelines[CsApart], &p, sizeof p, tiles(c.width), tiles(c.height));
    else {
      e->bump({by.use(kept), 0, U(kept_words(c.sizes, c.width, c.height)), U(kMostKept), tiles(c.width) * tiles(c.height), gpu::BumpForm::Unguarded});  // one thread of a tile
      e->dispatchIndirect(c.pipelines[CsKeep], &p, sizeof p, by.use(SlotRef::own(KeptTiles)), regions::tile_list::arguments(0));
    }
  } else if (c.template_index == Route) {
    MotionPush p;
    p.width = c.width, p.height = c.height, p.target = c.height << 16 | c.width;
    p.heads = by.address(SlotRef::own(kOwn(glass_step::Heads)));
    if (!paint_of(c.frame, step).empty()) p.tiles = p.heads + Address(paint_tiles(c.sizes, c.width, c.height)) * sizeof(U);
    p.queues = by.address(SlotRef::own(kOwn(glass_step::Pools))) + glass_step::kQueues;
    p.seen = by.address(out(GlassTiles));
    glass_step::declare_queues(*e, by.use(SlotRef::own(kOwn(glass_step::Pools))), 0, c.sizes);
    e->dispatch(c.pipelines[CsRoute], &p, sizeof p, tiles(c.width), tiles(c.height));
  } else if (c.template_index == Layer) {
    GlassLayer layer;
    layer.flags = display_glass(c.frame) ? glass_step::kDisplay : 0;
    layer.range = depth_range(c.frame, step);
    const U store = by.use(solid(Store));
    layer.samples = e->address(store), layer.store = by.address(out(GlassStore));
    layer.records = U(std::min<Address>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + store].slot].bytes / 64));
    layer.depth = by.handle(drawn(DrawnDepth));
    layer.solid_ow = by.handle(solid(Ow)), layer.solid_s = by.handle(solid(S)), layer.solid_edge = by.handle(solid(Edge));
    layer.light = by.handle(out(GlassLight)), layer.display = by.handle(out(GlassDisplay)), layer.near = by.handle(out(GlassNear));
    layer.ow = by.handle(out(GlassOw)), layer.s = by.handle(out(GlassS)), layer.edge = by.handle(out(GlassEdge));
    put_record(*e, c.pipelines[CsRefs], by.address(SlotRef::own(kLayer)), layer);
  } else {
    glass_step::record_resolve(c, *e, glass(), 0, c.width, c.height, by.address(SlotRef::own(kLayer)), sample_words(c.sizes));
  }
  e->end();
}

}  // namespace

static void register_glass(Registry& r, bool materials);
void register_shutter_glass(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shutter_lookup: " + error); };
  const auto texture = [](const char* name, gpu::Format format, U more = 0) {
    Component c;
    c.name = name, c.format = format, c.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc | more;
    return c;
  };
  const auto bytes = [](const char* name, U record) {
    Component c;
    c.name = name, c.kind = gpu::SlotKind::Bytes, c.record_bytes = record;
    return c;
  };
  // Where the layer has nothing, `near` alone says so.
  const auto listed = [](Component c) { return c.defined_by = "near", c; };
  using enum gpu::Format;
  require(r.add_form({kGlassForm,
                      {texture("light", RGBA16Float, gpu::kTexColorTarget), texture("display", RGBA16Float, gpu::kTexColorTarget), texture("near", RG16Float, gpu::kTexColorTarget),
                       bytes("tiles", 4), listed(texture("ow", RGBA16Float)), listed(texture("s", RGBA16Float)), listed(texture("edge", R32Uint)), listed(bytes("store", 64))}, "", false}, &error));
  const NodeKind* wide = r.kind(kWideLit);
  if (!wide) throw std::logic_error("register_shutter_lookup: after register_lit");
  NodeKind k = *wide;
  k.id = kShutterGlass;
  const auto& lit = r.kind(kLit)->inputs;
  k.inputs.insert(k.inputs.end(), lit.begin() + lit_step::Front, lit.begin() + lit_step::Materials);  // neither cards nor bodies
  PortDecl light;
  light.name = "light";
  k.inputs.push_back(light);
  k.output = as_port(kSolid);
  NodeKind worn = k;
  require(r.add_kind(std::move(k), &error));
  PortDecl through;
  through.name = "through", through.list = true;
  worn.id = kShutterMaterialGlass, worn.inputs.push_back(through);
  require(r.add_kind(std::move(worn), &error));
  register_glass(r, false);
}
void register_shutter_material_glass(Registry& r) { register_glass(r, true); }

static void register_glass(Registry& r, bool materials) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_glass: " + error); };
  ensure_surface_forms(r);
  Implementation i;
  i.kind = materials ? kShutterMaterialGlass : kShutterGlass, i.id = "shutter.glass";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
             {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }},
             {"4x sampled R32Uint", [](const auto& f) { return (f.msaa.sampledTargetR32Uint & 4) != 0; }},
             {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }},
             {"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }}};
  i.forms = {kGlassForm, "", {surface_forms(), {kDrawnForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm}, {kMirrorForm}, {kSurfacesForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm}, {kStoredView}}};
  if (materials) i.forms.inputs.push_back({kThroughForm});
  auto& x = i.exec;
  const auto motion = shaders::view_motion(), refs = regions::shaders::shutter_given(), apart = shaders::view_apart();
  x.modules = {shaders::addresses(), motion, refs, apart};
  x.pipelines = {id_step::addresses_pipeline(), gpu::ComputePipelineDesc{motion, "csRoute", "shutter.given.glass.route"},
                 gpu::ComputePipelineDesc{refs, "csRefs", "shutter.given.glass.csRefs"}, gpu::ComputePipelineDesc{apart, "csApart", "shutter.given.glass.apart"},
                 gpu::ComputePipelineDesc{apart, "csKeep", "shutter.given.glass.keep"}};
  std::ranges::copy(glass_step::pipelines(true, materials), std::back_inserter(x.pipelines));
  // The meshes' once more, whose fragments keep their ways.
  auto ways = std::get<gpu::RenderPipelineDesc>(x.pipelines[GlassStep]);
  ways.constants = {{"kWays", true}}, ways.label += ".ways";
  x.pipelines.push_back(std::move(ways));
  std::ranges::copy(glass_step::modules(true, materials), std::back_inserter(x.modules));
  images_step::with_images(x);
  x.plan = plan;
  x.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<Address>>{{0, 0, 0, shutter_of(c.frame).parts ? glass_sheets_at(tiles_of(c)) + (tiles_of(c) + kept_words(c)) * sizeof(U) : 16 + tiles_of(c) * 4, 0, 0, 0, edge_records(c) * 64}};
  };
  x.sizes = sizes, x.cpu = upload, x.record = record;
  x.judge = [](U point, std::span<const std::span<const std::byte>> words) {
    if (point == 1) {
      Judgement j;
      gpu::BumpCounterWords pool;
      if (words.empty() || words[0].size() < sizeof pool) return j;
      std::memcpy(&pool, words[0].data(), sizeof pool);
      constexpr auto form = gpu::BumpForm::Unguarded;
      pool.overflowed(form) ? j.overflowed(kKeptWords, pool.demand(form)) : j.needed(kKeptWords, pool.demand(form));
      return j;
    }
    return glass_step::judge(1, words.empty() ? std::span<const std::byte>{} : words[0], true);
  };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(materials ? kShutterMaterialGlass : kShutterGlass, gpu::DeviceClass::VulkanCore, {"shutter.glass"}, &error));
}

}  // namespace palladion::render::view3d
