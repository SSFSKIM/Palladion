// engine.light_arrived (traced.h): shaders/view3d/traced_arrived.slang's node.
#include <cstdlib>
#include <algorithm>
#include <stdexcept>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "frame.h"
#include "palladion/graph/forms.h"
#include "palladion/render/kept/arrived.h"
#include "palladion/render/rays/met.h"
#include "palladion/render/view3d/arrived.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/render/traced/traced.h"
#include "palladion/shaders/pld_traced_shaders.h"

namespace palladion::render::traced {
namespace {
using namespace graph;
using namespace frame;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

enum : U { kCell = kParams, kWays };
enum : U { Surfaces = kPorts, Kept };
enum Pass : U { WriteAddresses, Find };

struct Push {  // traced_arrived.slang's Finds
  Reads frame;
  A heard = 0, cells = 0, places = 0, k = 0, s = 0;
  A asked = 0;
  U cell = 0, ways = 0, first = 0, moment = 0, of = 1, pad = 0;
};
static_assert(sizeof(Push) == shaders::push::traced_arrived::g::size && sizeof(Push) <= gpu::kPushBytes);

// Of one dispatch, about: 15 to 30 ms of an L4.
constexpr A kPaths = 4 << 20;

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true, f.slots = frame::slots();
  PassTemplate find = follows("light.arrived", n);
  for (const U part : {view3d::SurfacesK, view3d::SurfacesS}) find.uses.push_back({SlotRef::input(Surfaces, 0, part), Read, gpu::kStageCompute});
  find.uses.push_back({SlotRef::output(), Write, gpu::kStageCompute});
  if (!n.inputs[Kept].empty()) find.uses.push_back({SlotRef::input(Kept, 0, kept::ArrivedKeptAsked), Read, gpu::kStageCompute | gpu::kStageIndirect});
  f.passes = {addresses_pass(n), std::move(find)};
  return f;
}
std::vector<std::vector<A>> outputs(const SizeContext& c) { return {{view3d::kArrivedBytes * view3d::arrived_places(c.width, c.height, c.nodes[0]->params[kCell].u)}}; }

void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  if (c.template_index == WriteAddresses) return view3d::id_step::record_addresses(c, pipelines[0]);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  Push p{reads(c, *e)};
  p.places = address_of(c, *e, SlotRef::output());
  p.k = address_of(c, *e, SlotRef::input(Surfaces, 0, view3d::SurfacesK), true), p.s = address_of(c, *e, SlotRef::input(Surfaces, 0, view3d::SurfacesS), true);
  p.cell = n.params[kCell].u, p.ways = n.params[kWays].u;
  // The view's surfaces are where the scene has them at its step, and so are the things that its rays meet then.
  const std::vector<U> steps = steps_of(*view_of(c.frame).source);
  while (p.moment + 1 < steps.size() && steps[p.moment + 1] <= n.params[kStep].u) ++p.moment;
  const U side = 8 * p.cell, wide = (c.width + side - 1) / side, high = (c.height + side - 1) / side;
  gpu::Pipeline* by = pipelines[n.params[kThrough].hash != ir::Hash{} ? 2 : 1];
  if (const auto list = std::ranges::find(c.tmpl.uses, SlotRef::input(Kept, 0, kept::ArrivedKeptAsked), &UseTemplate::slot); list != c.tmpl.uses.end()) {
    // How many tiles it lists the GPU alone knows. Each dispatch takes one tile of so many, as if all of the view's were asked.
    p.asked = address_of(c, *e, list->slot);
    p.of = U((A(wide) * high * 64 * 2 * p.ways + kPaths - 1) / kPaths);
    for (; p.first < p.of; ++p.first) e->dispatchIndirect(by, &p, sizeof p, c.uses[std::size_t(list - c.tmpl.uses.begin())].at(0), 4 * kept::kArrivedOne);
  } else {
    const U rows = U(std::max<A>(kPaths / (A(wide) * 64 * 2 * p.ways), 1));
    for (; p.first < high; p.first += rows) e->dispatch(by, &p, sizeof p, wide, std::min(rows, high - p.first));
  }
  e->end();
}

}  // namespace

NodeRef add_arrived(GraphBuilder& b, const scene::FrameDescription& d, const Things& things, const std::vector<Input>& formulas, const Input& surfaces, U step, const Arrived& how, const std::optional<Input>& kept) {
  if (!things.seen || view3d::arrived_cell(8, 8, view3d::kArrivedBytes * view3d::arrived_places(8, 8, how.cell)) != how.cell || !how.ways) throw std::invalid_argument("light that comes to places: cells of 1, 2, 4 or 8 pixels, some ways, and a frame whose 3D shows a surface");
  const auto scene = [&](const std::shared_ptr<const rays::Casters>& c) { return c ? std::vector{Input::of(rays::add_scene(b, *c))} : std::vector<Input>{}; };
  return b.add(kLightArrived, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(step), Value::of(taken_by(*d.scene3).hash), Value::u32(how.cell), Value::u32(how.ways)},
               {formulas, scene(things.seen), scene(things.casters.opaque), scene(things.casters.translucent), rays::met::add_looks(b, *d.scene3), {surfaces}, kept ? std::vector{*kept} : std::vector<Input>{}});
}

std::string paths_group(U ways) { return "paths." + std::to_string(ways); }
U paths_of(std::string_view group) {
  for (const U ways : kArrivedPaths)
    if (group == paths_group(ways)) return ways;
  return 0;
}

void register_arrived(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_arrived: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(rays::kSceneRays) || !r.kind(view3d::kSurfaces)) throw std::logic_error("register_arrived: after the view's kinds, its surfaces' and the rays'");
  if (!r.form(view3d::kArrivedForm)) {
    Form form{view3d::kArrivedForm, {Component{"places", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, view3d::kArrivedBytes}}, ""};
    form.for_later = true;
    require(r.add_form(std::move(form), &error));
  }
  if (!r.form(kept::kArrivedKeptForm)) require(r.add_form(kept::arrived_kept_form(), &error));
  NodeKind kind;
  kind.id = kLightArrived, kind.stage = Stage::Data, kind.reuse = Reuse::Shared;
  kind.output = as_port(Surfaces);  // as large as the view, which may reach past the frame
  kind.params = params(*view), kind.inputs = ports(*view);
  for (const char* name : {"cell", "ways"}) {
    ParamDecl p;
    p.name = name, p.type = ParamType::U32;
    kind.params.push_back(p);
  }
  PortDecl surfaces;
  surfaces.name = "pixels", surfaces.structure = Structure::PerPixel, surfaces.list = true;
  kind.inputs.push_back(std::move(surfaces));
  PortDecl kept;
  kept.name = "kept", kept.list = true;
  kind.inputs.push_back(std::move(kept));
  require(r.add_kind(std::move(kind), &error));

  Implementation i;
  i.kind = kLightArrived;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  i.forms = {view3d::kArrivedForm, "", frame::forms()}, i.forms.inputs.push_back({view3d::kSurfacesForm, view3d::kDrawnForm}), i.forms.inputs.push_back({kept::kArrivedKeptForm});
  auto& x = i.exec;
  const auto addresses = view3d::id_step::addresses_pipeline();
  x.modules = {addresses.module, shaders::traced_arrived(), shaders::traced_arrived_glass()};
  x.pipelines = {addresses, gpu::ComputePipelineDesc{x.modules[1], "csArrived", "traced.arrived"}, gpu::ComputePipelineDesc{x.modules[2], "csArrived", "traced.arrived.glass"}};
  const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::traced_arrived(), shaders::traced_arrived_images()}, {shaders::traced_arrived_glass(), shaders::traced_arrived_glass_images()}};
  view3d::images_step::with_images(x, pairs);
  x.plan = plan, x.outputs = outputs, x.sizes = [](const SizeContext& c) { return frame::sizes(c); }, x.cpu = [](const CpuContext& c) { frame::put(c); }, x.record = record;
  for (const U ways : kArrivedPaths) i.id = i.group = paths_group(ways), require(r.add_implementation(i, &error));
  if (const char* of = std::getenv("PLD_PATHS")) require(r.prefer(kLightArrived, gpu::DeviceClass::VulkanCore, {of}, &error));  // STUDY
  else require(r.leave_out(kLightArrived, gpu::DeviceClass::VulkanCore, &error));
}

}  // namespace palladion::render::traced
