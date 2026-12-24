#include "palladion/render/view3d/glow.h"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>

#include "palladion/graph/exec.h"
#include "palladion/graph/forms.h"
#include "palladion/ir/look.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/shaders/pld_loop_light_shaders.h"

namespace palladion::render::view3d {
namespace {

using namespace graph;
using U = std::uint32_t;

enum Port : U { View, Wide, Glass, Overlay };
enum LitComponent : U { Ow, S, Edge, Depth, Store };  // graph::kY10's
struct Push {
  std::uint64_t records = 0, samples = 0, overlay = 0, overlay_tiles = 0, glass_samples = 0;
  U extent = 0, margin = 0, stored = 0, glass_stored = 0, chunk = 0, flags = 0;
  float level = 0, exposure = 1;
  std::uint64_t ow = 0, s = 0, edge = 0, glass_near = 0, glass_ow = 0, glass_s = 0, glass_edge = 0;
};
static_assert(sizeof(Push) == loop::shaders::push::finish_light::gLight::size);
static_assert(offsetof(Push, ow) == loop::shaders::push::finish_light::gLight::offset::ow);
static_assert(offsetof(Push, glass_edge) == loop::shaders::push::finish_light::gLight::offset::glassEdge);
constexpr U kHasOverlay = 2, kGlass = 4, kLookShift = 8;  // finish_light.slang's

constexpr U groups(std::uint64_t n, U size) { return U((n + size - 1) / size); }

bool present(const NodeShape& n, U port) { return n.inputs.at(port).at(0).from != InputShape::From::Absent; }

// `glass`: whether the registry has the two views' layer of what is transparent.
Implementation implementation(bool glass) {
  Implementation i;
  i.kind = kGlowLight;
  i.id = "view3d.glow";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {loop::kGlowSource, "", {{kY10}, {kY10}, {glass ? kGlassForm : kY10}, {regions::kOverlay, regions::kOverlayTiled}}};
  const auto module = loop::shaders::finish_light();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csGlowLight", i.id}};
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext& pc) {
    const NodeShape& n = nodes[0];
    PassTemplate p;
    p.name = "glow light";
    const auto read = [&](U port, U component) { p.uses.push_back({SlotRef::input(port, 0, component), gpu::Access::Read, gpu::kStageCompute}); };
    if (present(n, View) == present(n, Wide)) throw std::logic_error("engine.finish.source3d reads one view");
    for (U c : {Ow, S, Edge, Store}) read(present(n, View) ? View : Wide, c);
    if (present(n, Glass))
      for (U c : {GlassNear, GlassOw, GlassS, GlassEdge, GlassStore}) read(Glass, c);
    if (present(n, Overlay)) {
      read(Overlay, regions::OverlayPixels);
      if (n.inputs[Overlay].at(0).form == regions::kOverlayTiled) read(Overlay, regions::OverlayTiles);
    }
    p.uses.push_back({SlotRef::output(), gpu::Access::Write, gpu::kStageCompute});
    // Not timed yet: of a frame that is all brighter than its level. One that isn't leaves most pixels at once.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000 : 8'000'000'000), {}, {{"glow.texels", Cost::Fs::fs(apple ? 600'000 : 100'000)}}};
    p.cut = CutAxis{"glow.rows", 4, std::nullopt};
    Fragment f;
    f.passes = {std::move(p)};
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) -> std::vector<std::vector<std::uint64_t>> { return {{loop::glow_source_bytes(c.width, c.height)}, {}}; };
  i.exec.sizes = [](const SizeContext& c) {
    Sizes z;
    z.counts = {{"glow.rows", groups(c.height, 4), 1}, {"glow.texels", std::uint64_t(c.width) * c.height, std::uint64_t(c.width) * 4}};
    return z;
  };
  i.exec.record = [](RecordContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    auto* e = c.open();
    if (!e) return;
    const Node& n = *c.nodes[0];
    U use = 0;
    const auto handle = [&] { return e->handle(c.uses[use++][0]); };
    const auto store = [&](U& records) {
      records = U(std::min<std::uint64_t>(UINT32_MAX, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes / 64));
      return e->address(c.uses[use++][0]);
    };
    Push p;
    p.ow = handle(), p.s = handle(), p.edge = handle();
    p.samples = store(p.stored);
    const bool wide = n.inputs[Wide].at(0).from != Input::From::Absent;
    if (wide) p.margin = f.producers.shutter->margin;
    if (n.inputs[Glass].at(0).from != Input::From::Absent) {
      p.flags |= kGlass;
      p.glass_near = handle(), p.glass_ow = handle(), p.glass_s = handle(), p.glass_edge = handle();
      p.glass_samples = store(p.glass_stored);
    }
    if (n.inputs[Overlay].at(0).from != Input::From::Absent) {
      p.flags |= kHasOverlay;
      p.overlay = e->address(c.uses[use++][0]);
      if (use + 1 < c.uses.size()) p.overlay_tiles = e->address(c.uses[use++][0]);
    }
    p.records = e->address(c.uses[use][0]);
    const std::string_view shown = ir::shown_by(f.settings.view_transform, f.description->view->look);
    for (const ir::Look& l : ir::kLooks)
      if (l.view_transform == shown) p.flags |= U(l.id) << kLookShift;
    p.extent = c.width | c.height << 16;
    p.chunk = U(c.chunk.begin) | U(c.chunk.end - c.chunk.begin) << 16;
    p.level = n.params[0].f[0], p.exposure = n.params[1].f[0];
    e->dispatch(c.pipelines[0], &p, sizeof p, groups(groups(c.width, 4), 16), groups(c.chunk.end - c.chunk.begin, 4));
    e->end();
  };
  return i;
}

}  // namespace

void register_glow_light(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_glow_light: " + error); };
  const NodeKind *flat = r.kind(loop::kFinishSource), *composite = r.kind("engine.composite");
  if (!flat || !composite) throw std::logic_error("register_glow_light: after register_finish");
  NodeKind k = *flat;
  k.id = kGlowLight;
  PortDecl view = composite->inputs.at(0), wide, glass, overlay = composite->inputs.at(1);
  view.list = overlay.list = false;
  view.optional = overlay.optional = true;
  view.ids_reads = overlay.ids_reads = IdsRead{};
  wide.name = "wide", wide.optional = true;
  glass.name = "glass", glass.optional = true;
  k.inputs = {view, wide, glass, overlay};
  k.params.push_back(composite->params.at(2));  // the look
  require(r.add_kind(std::move(k), &error));
  require(r.add_implementation(implementation(r.form(kGlassForm) != nullptr), &error));
  for (const gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) require(r.prefer(kGlowLight, c, {"view3d.glow"}, &error));
}

NodeRef add_glow_light(GraphBuilder& b, const Seen& seen, const loop::Finish& f, schema::Look look) {
  return b.add(kGlowLight, {Value::f32(f.bloom_from), Value::f32(f.exposure), look_param(look, 1)}, {{seen.view}, {seen.wide}, {seen.glass}, {seen.overlay}});
}

}  // namespace palladion::render::view3d
