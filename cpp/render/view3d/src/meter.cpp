#include "palladion/render/view3d/meter.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/graph/exec.h"
#include "palladion/graph/forms.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "id_step.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/shaders/pld_loop_meter_shaders.h"
#include "palladion/shaders/pld_view3d_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;

constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
constexpr char kDistance[] = "engine.meter.distance", kDistanceForm[] = "meter_distance.v1";
enum Port : U { View, Overlay, Picture, Distance };
enum LitComponent : U { Ow, S, Edge, Store };  // graph::kStoredView's
// meter.slang's MeterParams.
struct Params {
  std::uint64_t samples = 0, overlay = 0, overlay_tiles = 0;
  U width = 0, height = 0, stored = 0, flags = 0;
  std::uint64_t ow = 0, s = 0, edge = 0, distance = 0, output = 0;
};
static_assert(sizeof(Params) == 80);
struct Push {
  std::uint64_t params = 0;
  U row0 = 0, rows = 0;
};
static_assert(sizeof(Push) == loop::shaders::push::meter::gPush::size);
constexpr U kHasView = 1, kHasOverlay = 2, kAbove = 4;  // meter.slang's

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }

Implementation implementation() {
  Implementation i;
  i.kind = kMeter;
  i.id = "view3d.meter";
  i.classes.assign(std::begin(kClasses), std::end(kClasses));
  i.forms = {regions::kPackagePicture, "", {{kStoredView}, {regions::kOverlay, regions::kOverlayTiled}, {regions::kPicture, regions::kPackagePicture}, {kDistanceForm}}};
  const auto module = loop::shaders::meter();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csMeter", i.id}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    const auto present = [&](U port) { return nodes[0].inputs.at(port).at(0).from != InputShape::From::Absent; };
    if (present(View) == present(Picture) || present(View) != present(Distance)) throw std::logic_error("engine.meter reads a view or a picture");
    Fragment f;
    f.slots = {{"meter", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
    PassTemplate p;
    p.name = "meter";
    p.uses = {{SlotRef::own(0), gpu::Access::Read, gpu::kStageCompute}};
    p.table = 0;
    const auto read = [&](U port, U component) { p.uses.push_back({SlotRef::input(port, 0, component), gpu::Access::Read, gpu::kStageCompute}); };
    if (present(Picture)) {
      read(Picture, 0);
    } else {
      for (U c : {Ow, S, Edge, Store}) read(View, c);
      read(Distance, 0);
      if (present(Overlay)) {
        read(Overlay, regions::OverlayPixels);
        if (nodes[0].inputs[Overlay].at(0).form == regions::kOverlayTiled) read(Overlay, regions::OverlayTiles);
      }
    }
    p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000 : 8'000'000'000), {}, {{"meter.texels", Cost::Fs::fs(apple ? 600'000 : 100'000)}}};
    p.cut = CutAxis{"meter.rows", 8, std::nullopt};
    f.passes = {std::move(p)};
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    z.slots = {sizeof(Params)};
    z.counts = {{"meter.rows", c.height, 1}, {"meter.texels", std::uint64_t(c.width) * c.height, c.width}};
    return z;
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const auto& f = regions::FrameContext::from(c.frame);
    const Node& n = *c.nodes[0];
    const auto given = [&](U port) { return n.inputs[port].at(0).from != Input::From::Absent; };
    U use = 1;
    const auto handle = [&] { return e->handle(c.uses[use++][0]); };
    Params p;
    p.width = c.width, p.height = c.height;
    if (f.description->overlay_above) p.flags |= kAbove;
    p.ow = handle();
    if (given(View)) {
      p.flags |= kHasView;
      p.s = handle(), p.edge = handle();
      p.stored = U(std::min<std::uint64_t>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes / 64));
      p.samples = e->address(c.uses[use++][0]);
      p.distance = handle();
      if (given(Overlay)) {
        p.flags |= kHasOverlay;
        p.overlay = e->address(c.uses[use++][0]);
        if (c.tmpl.uses[use].slot == SlotRef::input(Overlay, 0, regions::OverlayTiles)) p.overlay_tiles = e->address(c.uses[use++][0]);
      }
    }
    p.output = handle();
    const TableRow row = c.table(*e);
    if (row.bytes.empty()) return e->end();
    std::memcpy(row.bytes.data(), &p, sizeof p);
    const Push push{row.address, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin)};
    e->dispatch(c.pipelines[0], &push, sizeof push, groups(c.width, 8), groups(push.rows, 8));
    e->end();
  };
  return i;
}

// meter_distance.slang's.
struct DistancePush {
  float raster[2];
  U perspective, width, row0, rows;
  std::uint64_t depth, output;
};
static_assert(sizeof(DistancePush) == loop::shaders::push::meter_distance::gDistance::size);

// The view's solid surfaces drawn once more, for their depth: the raster that shades from triangle numbers, without shading.
Implementation distance_implementation(Registry& r) {
  ensure_surface_forms(r);
  Implementation i;
  i.kind = kDistance;
  i.id = "view3d.distance";
  i.classes.assign(std::begin(kClasses), std::end(kClasses));
  i.needs = {{"4x MSAA", [](const auto& f) { return (f.sampleCounts & 4) != 0; }},
             {"4x sampled Depth32Float", [](const auto& f) { return (f.msaa.sampledTargetDepth32Float & 4) != 0; }}};
  i.forms = {kDistanceForm, "", {surface_forms()}};
  const auto module = loop::shaders::meter_distance();
  const auto raster = id_step::pipeline("meter.view");
  i.exec.modules = {shaders::view_ids(), module};
  i.exec.pipelines = {raster, raster_step::cut(raster), gpu::ComputePipelineDesc{module, "csDistance", i.id}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    f.cpu = true;
    f.slots = raster_step::slots();
    f.slots[id_step::kIds] = id_step::slots()[id_step::kIds];
    f.slots[raster_step::kDepth].usage |= gpu::kTexSampled;
    PassTemplate p{"distance", gpu::PassKind::Compute, 0, Axis::None,
                   {{SlotRef::own(raster_step::kDepth), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::output(), gpu::Access::Write, gpu::kStageCompute}}, {}, {}};
    p.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"meter.texels", Cost::Fs::fs(200'000)}}};
    p.cut = CutAxis{"meter.rows", 8, std::nullopt};
    f.passes = {id_step::pass(pc.device_class, nodes.front()), std::move(p)};
    return f;
  };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z = raster_step::sizes(c, false);
    if (!z.error.empty()) return z;
    z.counts = raster_step::counts(c.frame, c.width, c.height);
    z.counts.push_back({"meter.rows", c.height, 1});
    z.counts.push_back({"meter.texels", std::uint64_t(c.width) * c.height, c.width});
    return z;
  };
  i.exec.cpu = [](const CpuContext& c) { id_step::upload(c); };
  i.exec.record = [](RecordContext& c) {
    if (c.template_index == 0) return id_step::record(c, {c.pipelines[0], c.pipelines[1], c.pipelines[0]}, {}, true);
    auto* e = c.open();
    if (!e) return;
    const auto& steps = regions::FrameContext::from(c.frame).description->view->steps;
    const scene::CameraStep& eye = steps[std::min<std::size_t>(c.nodes[0]->params[2].u, steps.size() - 1)];
    const auto raster = raster_depth(eye);
    const DistancePush push{{raster[0], raster[1]}, eye.projection == schema::Projection::Perspective, c.width, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin),
                            e->handle(c.uses[0][0]), e->handle(c.uses[1][0])};
    e->dispatch(c.pipelines[2], &push, sizeof push, groups(c.width, 8), groups(push.rows, 8));
    e->end();
  };
  return i;
}

}  // namespace

void register_meter(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_meter: " + error); };
  regions::add_package_picture(r);
  const NodeKind *composite = r.kind("engine.composite"), *out = r.kind(output_kind_id(OutputKind::Rgba8));
  if (!composite || !out) throw std::logic_error("register_meter: after the engine's kinds");
  const NodeKind* seen = r.kind("engine.view3d");
  if (!seen) throw std::logic_error("register_meter: after register_view3d");
  NodeKind d;
  d.id = kDistance;
  d.stage = Stage::Data;
  d.inputs = {seen->inputs.at(0)};  // no pictures of cards
  d.params = seen->params;
  Raster raster;
  raster.grid = Grid::frame();
  const ProductType distances{Domain::Data, Structure::PerPixel, Coverage::None, raster};
  d.output = fixed(distances);
  d.reuse = Reuse::Frame;
  require(r.add_kind(std::move(d), &error));
  require(r.add_form({kDistanceForm, {{"distance", gpu::SlotKind::Texture, gpu::Format::R32Float, gpu::kTexSampled | gpu::kTexStorage, 0, gpu::Memory::Scratch, ""}}, "", false}, &error));
  require(r.add_implementation(distance_implementation(r), &error));
  NodeKind k;
  k.id = kMeter;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Composite;
  PortDecl view = composite->inputs.at(0), overlay = composite->inputs.at(1), picture = out->inputs.at(0);
  view.list = overlay.list = false;
  view.optional = overlay.optional = picture.optional = true;
  view.ids_reads = overlay.ids_reads = IdsRead{};
  PortDecl distance;
  distance.name = "distance", distance.optional = true;
  k.inputs = {view, overlay, picture, distance};
  k.output = composite->output;
  require(r.add_kind(std::move(k), &error));
  require(r.add_implementation(implementation(), &error));
  for (const gpu::DeviceClass c : kClasses) require(r.prefer(kMeter, c, {"view3d.meter"}, &error) && r.prefer(kDistance, c, {"view3d.distance"}, &error));
}

NodeRef add_meter(GraphBuilder& b, NodeRef light, const std::optional<Seen>& seen) {
  if (!seen) return b.add(kMeter, {}, {{Input::absent()}, {Input::absent()}, {Input::of(light)}, {Input::absent()}});
  if (seen->view.from == Input::From::Absent) throw std::invalid_argument("METER_UNSUPPORTED: a frame is measured without motion blur");
  const NodeRef distance = b.add(kDistance, seen->what, {seen->surfaces});
  return b.add(kMeter, {}, {{seen->view}, {seen->overlay}, {Input::absent()}, {Input::of(distance)}});
}

}  // namespace palladion::render::view3d
