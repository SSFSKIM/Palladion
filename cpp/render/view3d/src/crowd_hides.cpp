// engine.crowd.hides (crowd.h): what stands before a frame's copies of flat pictures at moments of its shutter, and what parts
// them, from the one view in its middle. shaders/regions/shutter_hides.slang has the kernel.
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/graph/graph.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/crowd.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shutter_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using namespace shutter_step;
using enum gpu::Access;

enum Port : U { Need, Layer, Seen };
enum Param : U { View, Scene, Margin };
enum Slot : U { Motions, Values, Refs };
enum Pass : U { Views, Hides };

struct HidesPush {
  Push lookup;  // whose `picture` the kernel calls `about`; its `drawn` is `picture` there, which nobody reads
  Address then = 0;
};
static_assert(sizeof(HidesPush) == 128);

// shutter_hides.slang's.
struct SolidsRef {
  Address rest = 0;
  std::array<float, 2> depth{};
  SurfaceCamera camera{};
  U pad[2]{};
  Address k = 0, s = 0, more = 0;
};
static_assert(sizeof(SolidsRef) == 112);

SlotRef need(U component) { return SlotRef::input(Need, 0, component); }
SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }

Fragment plan(const NodeShape& node) {
  constexpr U cs = gpu::kStageCompute;
  constexpr auto bytes = gpu::SlotKind::Bytes;
  Fragment f;
  f.cpu = true;
  f.slots = {{"motions", bytes, gpu::Memory::Stream}, {"values", bytes, gpu::Memory::Stream}, {"views"}};
  const auto pass = [&](const char* name, gpu::Access refs, U dispatches, Address pixel_fs) {
    PassTemplate p;
    p.name = name;
    p.uses = {{SlotRef::own(Refs), refs, cs}, {SlotRef::own(Motions), Read, cs}, {need(ViewLists), Read, cs}, {need(ViewNear), Read, cs}, {need(ViewMotion), Read, cs}};
    if (!node.inputs[Layer].empty()) p.uses.push_back({need(ViewGlass), Read, cs}), p.uses.push_back({SlotRef::input(Layer, 0, GlassNear), Read, cs});
    for (U component : {SurfacesK, SurfacesS, SurfacesMore, SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, component), Read, cs});
    p.cost = Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{"pixels", Cost::Fs::fs(pixel_fs)}}, dispatches};
    return p;
  };
  auto hides = pass("crowd.hides", Read, 1, 400'000);  // provisional
  hides.uses.insert(hides.uses.end(), {{SlotRef::own(Values), Read, cs}, {need(ViewKinds), Read, cs}, {out(HidesThen), Write, cs}, {out(HidesAbout), Write, cs}});
  f.passes = {pass("crowd.hides.views", Write, 4, 0), std::move(hides)};
  return f;
}

const ShutterData& data_of(const void* frame) { return *regions::FrameContext::from(frame).producers.shutter; }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const auto& f = regions::FrameContext::from(c.frame);
  const auto& p = c.nodes.front()->params;
  if (!f.producers.shutter || f.producers.shutter->view != f.producers.view || f.producers.view->source != f.description || f.description->view->hash != p[View].hash || f.description->scene3->hash != p[Scene].hash ||
      f.producers.shutter->margin != p[Margin].u)
    s.error = "engine.crowd.hides has no prepared data, or another frame's";
  else if (scene::moving_steps(*f.description) != 3)
    s.error = "engine.crowd.hides takes one view in the middle of a shutter";
  if (!s.error.empty()) return s;
  s.slots = {motion_bytes(*f.producers.shutter, 0), sizeof(Params), kViews * kGivenRef + sizeof(PosedRef) + sizeof(SolidsRef)};
  s.counts = {{"pixels", Address(f.width()) * f.height(), std::nullopt}};
  return s;
}

void upload(const CpuContext& c) {
  const auto& f = regions::FrameContext::from(c.frame);
  const ShutterData& data = data_of(c.frame);
  const U width = f.width() + 2 * data.margin, height = f.height() + 2 * data.margin;
  put_motions(data, 0, {width, height}, c.stream[Motions]);
  Params p = params_of(c.frame, width, height, 3, {});
  if (has_layer(*f.description->scene3)) p.flags |= kLayered;
  std::memcpy(c.stream[Values].data(), &p, sizeof p);
}

void record(RecordContext& c) {
  const auto& f = regions::FrameContext::from(c.frame);
  const ShutterData& data = data_of(c.frame);
  auto* e = c.open();
  if (!e) return;
  const Named by{c, e};
  const Address refs = by.address(SlotRef::own(Refs));
  if (c.template_index == Views) {
    const Part q = part(0, 3);
    GivenRef view;
    view.at = q.at, view.from = q.begin, view.until = q.end;
    view.motion = by.handle(need(ViewMotion)), view.near = by.handle(need(ViewNear));
    if (has_layer(*f.description->scene3)) view.glass_motion = by.handle(need(ViewGlass)), view.glass_near = by.handle(SlotRef::input(Layer, 0, GlassNear));
    put_record(*e, c.pipelines[Views], refs, view);
    PosedRef p;
    p.posed = by.address(SlotRef::own(Motions)), p.shown = by.handle(need(ViewNear));
    if (!data.changing.empty()) p.ways = by.address(need(ViewLists)) + kAllThings * Address(tiles(f.width() + 2 * data.margin)) * tiles(f.height() + 2 * data.margin);
    put_record(*e, c.pipelines[Views], refs + kViews * kGivenRef, p);
    const auto seen = [&](U component) { return SlotRef::input(Seen, 0, component); };
    const auto& eye = camera_of(c.frame, q.step);
    SolidsRef solids;
    solids.rest = by.address(seen(SurfacesRest)), solids.depth = raster_depth(eye), solids.camera = surface_camera(eye, f.width(), f.height(), data.margin);
    solids.k = by.handle(seen(SurfacesK)), solids.s = by.handle(seen(SurfacesS)), solids.more = by.handle(seen(SurfacesMore));
    put_record(*e, c.pipelines[Views], refs + kViews * kGivenRef + sizeof(PosedRef), solids);
  } else {
    HidesPush p;
    p.lookup.params = by.address(SlotRef::own(Values)), p.lookup.views = refs;
    p.lookup.lists = by.address(need(ViewLists)), p.lookup.kinds = by.address(need(ViewKinds));
    p.lookup.picture = by.address(out(HidesAbout)), p.then = by.handle(out(HidesThen));
    e->dispatch(c.pipelines[Hides], &p, sizeof p, (f.width() + 7) / 8, (f.height() + 7) / 8);
  }
  e->end();
}

}  // namespace

void register_crowd_hides(Registry& r) {
  ensure_surface_forms(r);
  std::string error;
  Implementation i;
  i.kind = i.id = i.group = kCrowdHides;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kCrowdHidesForm, "", {{kShutterForm}, {kGlassForm}, {kSurfacesForm, kDrawnForm}}};
  const auto module = regions::shaders::shutter_posed_hides();
  i.exec.modules = {module};
  for (const char* entry : {"csRefs", "csHides"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("crowd.hides.") + entry});
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes;
  i.exec.outputs = [](const SizeContext& c) {
    const auto& f = regions::FrameContext::from(c.frame);
    return std::vector<std::vector<Address>>{{0, Address(8) * (abi::kCrowdPoses - 1) * ((f.width() + 7) / 8) * ((f.height() + 7) / 8)}};
  };
  i.exec.cpu = upload;
  i.exec.record = record;
  if (!r.add_implementation(std::move(i), &error) || !r.prefer(kCrowdHides, gpu::DeviceClass::VulkanCore, {kCrowdHides}, &error)) throw std::logic_error("crowd hides: " + error);
}

}  // namespace palladion::render::view3d
