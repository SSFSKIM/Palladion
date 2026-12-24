#include "palladion/render/view3d/meter.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/graph/exec.h"
#include "palladion/graph/forms.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/shaders/pld_loop_meter_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;

enum Port : U { View, Overlay, Picture };
enum LitComponent : U { Ow, S, Edge, Depth, Store };  // graph::kY10's
// meter.slang's MeterParams.
struct Params {
  std::uint64_t samples = 0, overlay = 0, overlay_tiles = 0;
  U width = 0, height = 0, stored = 0, flags = 0;
  float raster[2]{};
  std::uint64_t ow = 0, s = 0, edge = 0, depth = 0, output = 0;
};
static_assert(sizeof(Params) == 88);
struct Push {
  std::uint64_t params = 0;
  U row0 = 0, rows = 0;
};
static_assert(sizeof(Push) == loop::shaders::push::meter::gPush::size);
constexpr U kHasView = 1, kHasOverlay = 2, kAbove = 4, kPerspective = 8;  // meter.slang's

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }

Implementation implementation() {
  Implementation i;
  i.kind = kMeter;
  i.id = "view3d.meter";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {regions::kPackagePicture, "", {{kY10}, {regions::kOverlay, regions::kOverlayTiled}, {regions::kPicture, regions::kPackagePicture}}};
  const auto module = loop::shaders::meter();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csMeter", i.id}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    const auto present = [&](U port) { return nodes[0].inputs.at(port).at(0).from != InputShape::From::Absent; };
    if (present(View) == present(Picture)) throw std::logic_error("engine.meter reads a view or a picture");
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
      for (U c : {Ow, S, Edge, Depth, Store}) read(View, c);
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
      p.s = handle(), p.edge = handle(), p.depth = handle();
      p.stored = U(std::min<std::uint64_t>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes / 64));
      p.samples = e->address(c.uses[use++][0]);
      if (given(Overlay)) {
        p.flags |= kHasOverlay;
        p.overlay = e->address(c.uses[use++][0]);
        if (c.tmpl.uses[use].slot == SlotRef::input(Overlay, 0, regions::OverlayTiles)) p.overlay_tiles = e->address(c.uses[use++][0]);
      }
      const auto& steps = f.description->view->steps;
      const scene::CameraStep& eye = steps[steps.size() / 2];
      std::ranges::copy(raster_depth(eye), p.raster);
      if (eye.projection == schema::Projection::Perspective) p.flags |= kPerspective;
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

}  // namespace

void register_meter(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_meter: " + error); };
  regions::add_package_picture(r);
  const NodeKind *composite = r.kind("engine.composite"), *out = r.kind(output_kind_id(OutputKind::Rgba8));
  if (!composite || !out) throw std::logic_error("register_meter: after the engine's kinds");
  NodeKind k;
  k.id = kMeter;
  k.stage = Stage::Frame;
  k.conversion = Conversion::Composite;
  PortDecl view = composite->inputs.at(0), overlay = composite->inputs.at(1), picture = out->inputs.at(0);
  view.list = overlay.list = false;
  view.optional = overlay.optional = picture.optional = true;
  view.ids_reads = overlay.ids_reads = IdsRead{};
  k.inputs = {view, overlay, picture};
  k.output = composite->output;
  require(r.add_kind(std::move(k), &error));
  require(r.add_implementation(implementation(), &error));
  for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) require(r.prefer(kMeter, c, {"view3d.meter"}, &error));
}

NodeRef add_meter(GraphBuilder& b, NodeRef light, const std::optional<Seen>& seen) {
  if (!seen) return b.add(kMeter, {}, {{Input::absent()}, {Input::absent()}, {Input::of(light)}});
  if (seen->view.from == Input::From::Absent) throw std::invalid_argument("METER_UNSUPPORTED: a frame is measured without motion blur");
  return b.add(kMeter, {}, {{seen->view}, {seen->overlay}, {Input::absent()}});
}

}  // namespace palladion::render::view3d
