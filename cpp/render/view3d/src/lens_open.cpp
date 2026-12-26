// engine.lens.open (lens.h).
#include <cstdlib>
#include <stdexcept>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/lens.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Slot : U { Most, Far };
SlotRef tiles_out() { return SlotRef::output(graph::Port::Main, LensTiles); }
SlotRef edges_out() { return SlotRef::output(graph::Port::Main, LensEdges); }
SlotRef near_out() { return SlotRef::output(graph::Port::Main, LensNear); }
enum Pass : U { ClearMost, ClearTiles, FindEdges, FindWider, OpenThem, FindFrom };
struct Push {
  float kr, focus;
  U size[2];
  float deep, pad = 0;
  Address edges, most, tiles;
  U all[2]{};
  Address k = 0, motion = 0, shown = 0, near = 0, far = 0;
};
static_assert(sizeof(Push) == shaders::push::lens_open::g::size);

SlotRef seen() { return SlotRef::input(0, 0, SurfacesK); }
SlotRef motion() { return SlotRef::input(1, 0, ViewMotion); }
SlotRef shown() { return SlotRef::input(1, 0, ViewNear); }

Fragment plan(std::span<const NodeShape>, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  Fragment f;
  f.slots = {{"most"}, {"far", gpu::SlotKind::Texture, gpu::Memory::Scratch, gpu::Format::RGBA16Float, gpu::kTexSampled | gpu::kTexStorage}};
  const auto cost = [](PassTemplate& p, Address fs) { p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(fs)}}, 1}; };
  PassTemplate most, tiles, edges, wider, open, from;
  most.name = "lens.open.clear.most", most.kind = gpu::PassKind::Fill, most.uses = {{SlotRef::own(Most), Write, copy}};
  tiles.name = "lens.open.clear.tiles", tiles.kind = gpu::PassKind::Fill, tiles.uses = {{tiles_out(), Write, copy}};
  edges.name = "lens.open.edges", edges.uses = {{seen(), Read, cs}, {motion(), Read, cs}, {edges_out(), Write, cs}, {SlotRef::own(Most), ReadWrite, cs}, {SlotRef::own(Far), Write, cs}};
  wider.name = "lens.open.wider", wider.uses = {{SlotRef::own(Far), ReadWrite, cs}};
  open.name = "lens.open.tiles", open.uses = {{edges_out(), Read, cs}, {SlotRef::own(Most), Read, cs}, {tiles_out(), ReadWrite, cs}};
  from.name = "lens.open.from", from.uses = {{tiles_out(), Read, cs | gpu::kStageIndirect}, {seen(), Read, cs}, {motion(), Read, cs}, {shown(), Read, cs}, {SlotRef::own(Far), Read, cs}, {near_out(), Write, cs}};
  cost(edges, 50'000), cost(wider, 1'000), cost(open, 20'000), cost(from, 100'000);
  f.passes = {most, tiles, edges, wider, open, from};
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const auto& f = regions::FrameContext::from(c.frame);
  if (!f.description || !f.description->view || !f.producers.view) return s.error = "the lens's tiles have no prepared view", s;
  if (!discs_of(camera_of(c.frame, 1), f.producers.view->height)) return s.error = "the lens is closed in the middle of the shutter", s;
  s.slots = {4, 0};
  s.extents = {{0, 0}, {tiles(c.width) * 12, tiles(c.height) * 8 + 4}};
  s.counts.push_back({"pixels", Address(c.width) * c.height, std::nullopt});
  return s;
}

void record(RecordContext& c) {
  if (c.template_index == ClearMost) return void(c.list.fill(c.pass, 0, 4, 0));
  if (c.template_index == ClearTiles) return void(c.list.fill(c.pass, 0, kOpenWords * 4, 0));
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const auto& f = regions::FrameContext::from(c.frame);
  const Discs lens = *discs_of(camera_of(c.frame, 1), f.producers.view->height);
  Push p{float(lens.kr), float(lens.focus), {c.width, c.height}, float(raster_depth(camera_of(c.frame, 1))[1] / lens.kr), 0, by.if_named(edges_out()), by.if_named(SlotRef::own(Most)), by.if_named(tiles_out())};
  p.all[0] = std::getenv("PLD_OPENALL") != nullptr;  // trial
  if (c.template_index == FindEdges || c.template_index == FindFrom) p.k = by.handle(seen()), p.motion = by.handle(motion());
  if (c.template_index != OpenThem) p.far = by.handle(SlotRef::own(Far));
  if (c.template_index == FindFrom) {
    p.shown = by.handle(shown()), p.near = by.handle(near_out());
    e->dispatchIndirect(c.pipelines[FindFrom - FindEdges], &p, sizeof p, c.uses[0][0], 4 * sizeof(U));
  } else {
    const U side = c.template_index == FindEdges ? 16 : 8, across = c.template_index == FindEdges ? c.width : tiles(c.width), down = c.template_index == FindEdges ? c.height : tiles(c.height);
    e->dispatch(c.pipelines[c.template_index - FindEdges], &p, sizeof p, (across + side - 1) / side, (down + side - 1) / side);
  }
  e->end();
}
}  // namespace

void register_lens_open(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lens_open: " + error); };
  const NodeKind* wide = r.kind(kWideSurfaces);
  if (!wide || !r.kind(kShutterNeed)) throw std::logic_error("register_lens_open: after register_shutter_lookup");
  NodeKind k;
  k.id = kLensOpen;
  k.stage = wide->stage, k.conversion = wide->conversion, k.output = wide->output;
  k.reuse = Reuse::Frame;
  PortDecl seen, need;
  seen.name = "seen", need.name = "need";
  k.inputs = {seen, need};
  k.params = wide->params;
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = i.id = i.group = kLensOpen;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kLensOpenForm, "", {{kSurfacesForm, kDrawnForm}, {kShutterForm}}};
  const auto module = shaders::lens_open();
  i.exec.modules = {module};
  for (const char* entry : {"csEdges", "csWide", "csOpenTiles", "csFrom"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, "lens.open." + std::string(entry)});
  i.exec.plan = plan;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Address>>{{(kOpenWords + Address(tiles(c.width)) * tiles(c.height)) * 4, 0, Address(tiles(c.width)) * tiles(c.height) * 16}}; };
  i.exec.sizes = sizes;
  i.exec.record = record;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kLensOpen, gpu::DeviceClass::VulkanCore, {kLensOpen}, &error));
}
}  // namespace palladion::render::view3d
