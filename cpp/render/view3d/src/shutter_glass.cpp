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
#include "palladion/render/view3d/sent_grid.h"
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
constexpr glass_step::Own kOwn{kGlass, 0, 1, id_step::kIds, raster_step::kDepth, raster_step::kMeshes, id_step::kAddresses};
constexpr glass_step::Own own_of(bool metal) {
  auto o = kOwn;
  return o.metal = metal, o;
}
enum Pass : U { Addresses, ClearHeads, InitPools, ClearTiles, ClearLight, ClearLayer, Build, Route, Arguments, Layer, Resolve, Report, kPasses };
constexpr const char* kNames[] = {"addresses", "clear.heads", "pools", "clear.tiles", "clear.light", "clear", "build", "route", "arguments", "layer", "lists", "report"};
enum Pipeline : U { CsAddresses, CsRoute, CsRefs, GlassStep };

// resolve.slang's GlassLayer.
struct GlassLayer {
  U flags = 0;
  float range = 0;
  U records = 0, pad = 0;
  Address samples = 0, store = 0;
  Address depth = 0, solid_ow = 0, solid_s = 0, solid_edge = 0, light = 0, display = 0, near = 0, ow = 0, s = 0, edge = 0;
};
static_assert(sizeof(GlassLayer) == 112);

SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
SlotRef drawn(U component) { return SlotRef::input(lit_step::Seen, 0, component); }
SlotRef solid(U component) { return SlotRef::input(kSolid, 0, component); }

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const auto here = own_of(pc.device_class == gpu::DeviceClass::AppleTile);
  Fragment f;
  f.cpu = true;
  f.slots = id_step::slots();
  std::ranges::copy(glass_step::slots(), std::back_inserter(f.slots));
  f.slots.push_back({"layer"});
  f.capacities = glass_step::capacities();
  f.judged = {{"glass pools", {kOwn(glass_step::Report)}}};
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
        auto p = glass_step::build(pc.device_class, nodes.front(), here);
        lit_step::front_uses(p, nodes.front(), gpu::kStageFragment);
        return p;
      }
      case Route: {
        PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None,
                       {own(kOwn(glass_step::Heads), ReadWrite, cs), own(kOwn(glass_step::Pools), ReadWrite, cs), {out(GlassTiles), ReadWrite, cs}}, {}, {}};
        p.cost = Cost{fixed, {}, {{"pixels", Cost::Fs::fs(60'000)}}};
        return p;
      }
      case Arguments: return glass_step::arguments(here);
      case Layer: {
        PassTemplate p{"", gpu::PassKind::Compute, 0, Axis::None, {own(kLayer, Write, cs)}, {}, {}};
        p.cost = Cost{fixed, {}, {}};
        kept(p, Write);
        p.uses.back() = light_step::raised(cs, GlassStore);
        return p;
      }
      case Resolve: {
        auto p = glass_step::resolve(here);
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

Sizes sizes(const SizeContext& c, bool metal) {
  Sizes s = id_step::sizes(c);
  if (!s.error.empty()) return s;
  const auto& f = data_of(c.frame);
  if (s.error = lit_step::refusal(c, f); !s.error.empty()) return s;
  s.slots[1] += lit_step::bytes(f);
  for (U t : {U(raster_step::kMeshes), U(id_step::kAddresses)}) s.slots[t] += lit_step::head_words(*c.nodes.front()) * sizeof(Address);
  s.slots.resize(kSlots, 0);
  s.extents.assign(kSlots, {0, 0});
  s.absent = {id_step::kIds, raster_step::kDepth};
  s.slots[kLayer] = sizeof(GlassLayer);
  if (!glass_step::sizes(c, c.width, c.height, 1, own_of(metal), s)) return s;
  if (const auto paint = paint_of(c.frame, c.nodes.front()->params[2].u); !paint.empty()) {
    s.slots[0] += paint.size_bytes();
    s.slots[kOwn(glass_step::Heads)] += Address(tiles(c.width)) * tiles(c.height) * sizeof(U);
    if (s.slots[kOwn(glass_step::Heads)] / sizeof(U) > UINT32_MAX) s.error = "a view's glass exceeds tile addressing";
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
    case Build: return glass_step::record_build(c, images_step::of_draws(c.pipelines, GlassStep), c.pipelines[GlassStep + 1], 0, step, {c.width, c.height, 0}, false, true);
    case Arguments: return glass_step::record_arguments(c, glass(), 0);
    default: break;
  }
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  if (c.template_index == Route) {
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

static void register_glass(Registry& r, gpu::DeviceClass cls, bool materials);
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
  for (const auto cls : {gpu::DeviceClass::VulkanCore, gpu::DeviceClass::AppleTile}) register_glass(r, cls, false);
}
void register_shutter_material_glass(Registry& r) { register_glass(r, gpu::DeviceClass::VulkanCore, true); }

static void register_glass(Registry& r, gpu::DeviceClass cls, bool materials) {
  const bool metal = cls == gpu::DeviceClass::AppleTile;
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_glass: " + error); };
  ensure_surface_forms(r);
  Implementation i;
  i.kind = materials ? kShutterMaterialGlass : kShutterGlass, i.id = metal ? "shutter.glass.metal" : "shutter.glass", i.group = "shutter.glass";
  i.classes = {cls};
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
             {"4x depth-only Depth32Float", [](const auto& f) { return (f.msaa.targetDepth32Float & 4) != 0; }},
             {"4x sampled R32Uint", [](const auto& f) { return (f.msaa.sampledTargetR32Uint & 4) != 0; }},
             {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }},
             {"standard sample locations at 4x", [](const auto& f) { return f.msaa.standardSampleLocations; }}};
  i.forms = {kGlassForm, "", {surface_forms(), {kDrawnForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm, kSentGridForm}, {kMirrorForm}, {kSurfacesForm}, {kLampSharesForm, kManySharesForm}, {kAroundForm, kKnottedForm}, {kStoredView}}};
  if (materials) i.forms.inputs.push_back({kThroughForm});
  auto& x = i.exec;
  const auto motion = shaders::view_motion(), refs = regions::shaders::shutter_given();
  x.modules = {shaders::addresses(), motion, refs};
  x.pipelines = {id_step::addresses_pipeline(), gpu::ComputePipelineDesc{motion, "csRoute", "shutter.given.glass.route"},
                 gpu::ComputePipelineDesc{refs, "csRefs", "shutter.given.glass.csRefs"}};
  std::ranges::copy(glass_step::pipelines(true, materials, metal), std::back_inserter(x.pipelines));
  std::ranges::copy(glass_step::modules(true, materials, metal), std::back_inserter(x.modules));
  images_step::with_images(x);
  x.plan = plan;
  x.outputs = [](const SizeContext& c) {
    return std::vector<std::vector<Address>>{{0, 0, 0, 16 + Address(tiles(c.width)) * tiles(c.height) * 4, 0, 0, 0, edge_records(c) * 64}};
  };
  x.sizes = [metal](const SizeContext& c) { return sizes(c, metal); }, x.cpu = upload, x.record = record;
  x.judge = [](U, std::span<const std::span<const std::byte>> words) { return glass_step::judge(1, words.empty() ? std::span<const std::byte>{} : words[0], true); };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(materials ? kShutterMaterialGlass : kShutterGlass, cls, {"shutter.glass"}, &error));
}

}  // namespace palladion::render::view3d
