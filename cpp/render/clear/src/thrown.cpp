// engine.thrown: shaders/view3d/thrown.slang.
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../../view3d/src/images_step.h"
#include "frame.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_clear_shaders.h"

namespace palladion::render::clear {
namespace {

using namespace graph;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kView, kScene, kStep, kLight, kSeen };
enum Port : U { Formulas, Opaque, Scene };
enum Slot : U { StepRecord, Records, Addresses, Meshes, Values, Table, Bodies, Places_, Levels, Count, Report };
constexpr U kLevels = 7, kCount = 2;  // thrown.slang's

struct ThrownView {
  A rest_seen, k, s, more, light, stands, rest;
};
struct Push {
  A frame, shaded, table, scene, bodies, at, count, levels;
  U pass, pad;
};
static_assert(sizeof(Push) == shaders::push::thrown::g::size);

enum class Does : U { Addresses, Clear, ClearCount, Bodies, Places, Throw, Gather, Others, Report };
struct Step {
  Does does;
  U pass = 0;
};
std::vector<Step> steps_of() {
  std::vector<Step> out{{Does::Addresses}, {Does::Clear}, {Does::ClearCount}, {Does::Bodies}, {Does::Places}, {Does::Throw}};
  for (U k = kLevels; k-- > 0;) out.push_back({Does::Gather, k});
  out.push_back({Does::Others}), out.push_back({Does::Report});
  return out;
}
constexpr const char* kEntries[] = {"csBodies", "csPlaces", "csThrow", "csGather", "csOthers"};  // Does' from Bodies on

Fragment plan(std::span<const NodeShape> nodes) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream},
             {"bodies"}, {"places"}, {"levels"}, {"count"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  constexpr const char* kNames[] = {"thrown.addresses", "thrown.levels", "thrown.count", "thrown.bodies", "thrown.places", "thrown.rays", "thrown.gather", "thrown.others", "thrown.report"};
  for (const Step s : steps_of()) {
    const char* name = kNames[U(s.does)];
    if (s.does == Does::Addresses) { f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes})); continue; }
    if (s.does == Does::Clear) { f.passes.push_back({name, gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Levels), Write, copy}}, {}, {}}); continue; }
    if (s.does == Does::ClearCount) { f.passes.push_back({name, gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Count), Write, copy}}, {}, {}}); continue; }
    if (s.does == Does::Report) { f.passes.push_back({name, gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Count), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}); continue; }
    PassTemplate p{name, gpu::PassKind::Compute};
    auto uses = id_step::uses(n);
    uses.front().slot = SlotRef::own(Addresses);
    p.uses = std::move(uses);
    const auto of = [&](U slot, gpu::Access how) { p.uses.push_back({SlotRef::own(slot), how, cs}); };
    of(Values, Read);
    for (const U part : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(Opaque, 0, part), Read, cs});
    p.uses.push_back({SlotRef::input(Scene, 0), Read, cs});
    of(Table, Read), p.table = U(Table);
    switch (s.does) {
      case Does::Bodies: of(Bodies, Write); break;
      case Does::Places: of(Places_, Write), of(Count, ReadWrite); break;
      case Does::Throw: of(Bodies, Read), of(Places_, Read), of(Levels, ReadWrite); break;
      case Does::Gather:
        of(Places_, Read), of(Levels, ReadWrite);
        if (!s.pass)
          for (const U part : {view3d::MirrorLight, view3d::MirrorStands}) p.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
        break;
      default: of(Places_, Read), of(Levels, Read), p.uses.push_back({SlotRef::output(graph::Port::Main, view3d::MirrorRest), Write, cs}); break;
    }
    f.passes.push_back(std::move(p));
  }
  f.judged = {{"thrown light", {Report}}};
  f.capacities = {"rest"};
  return f;
}

A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(3 * pixels, c.learned[0] ? *c.learned[0] + *c.learned[0] / 4 : view3d::first_rest(pixels)) + 63) / 64 * 64;
}

Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = *context(c.frame).producers.view;
  const Solids& solids = solids_of(c.frame);
  A cells = A(c.width) * c.height;
  for (U k = 1; k < kLevels; ++k) cells += A((c.width >> k) + 1) * ((c.height >> k) + 1);
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], view.slots[view3d::raster_step::kMeshes], places(f, solids).bytes + sizeof(Pair) * most_pairs(f, solids), sizeof(ThrownView),
             kBody * solids.all.size(), 8 * A(c.width) * c.height, 12 * cells, 4 * kCount, 4 * kCount};
  if (c.dispatch_limit && (std::max(c.width, c.height) + 7) / 8 > c.dispatch_limit) s.error = "thrown light: more tiles in a row than one dispatch covers";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "thrown light: a slot exceeds the contiguous byte limit";
  return s;
}

// So many cells to a side that a frame's rays stay about a million, however many lamps shine on however many solids.
U cells_for(const ThrownQuality& q, std::size_t pairs) {
  U n = q.cells;
  while (n > 8 && A(n) * n * q.parts * q.parts * pairs > A(1) << 20) n /= 2;
  return n;
}

void put(const CpuContext& c, const ThrownQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const U step = n.params[kStep].u;
  const std::vector<Pair> pairs = pairs_of(c.frame, step);
  ClearFrame f{};
  const std::size_t at = places(*context(c.frame).producers.view, solids_of(c.frame)).bytes;
  f.pairs = U(at / 4), f.paired = U(pairs.size()), f.cells = cells_for(q, pairs.size()), f.parts = q.parts;
  f.room = U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes);
  std::byte* to = c.stream[Values].data();
  put_frame(c.frame, f, step, n.params[kLight].u, c.width, to);
  std::memcpy(to + at, pairs.data(), pairs.size() * sizeof(Pair));
}

void record(RecordContext& c, const ThrownQuality& q) {
  const Step step = steps_of().at(c.template_index);
  const auto pipelines = view3d::images_step::of_frame(c, !context(c.frame).producers.view->view3d.images.empty());
  switch (step.does) {
    case Does::Addresses: return id_step::record_addresses(c, pipelines[0]);
    case Does::Clear: c.list.fill(c.pass, 0, c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse].slot].bytes, 0); return;
    case Does::ClearCount: c.list.fill(c.pass, 0, 4 * kCount, 0); return;
    case Does::Report: c.list.copy(c.pass, 0, 0, 4 * kCount); return;
    default: break;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto find = [&](const SlotRef& at) { return U(std::ranges::find(c.tmpl.uses, at, &UseTemplate::slot) - c.tmpl.uses.begin()); };
  const auto address = [&](const SlotRef& at) -> A {
    const U u = find(at);
    return u < c.tmpl.uses.size() ? e->address(c.uses[u].at(0)) : 0;
  };
  const auto handle = [&](const SlotRef& at) -> A {
    const U u = find(at);
    return u < c.tmpl.uses.size() ? e->handle(c.uses[u].at(0)) : 0;
  };
  const auto in = [](U part) { return SlotRef::input(Opaque, 0, part); };
  const auto out = [](U part) { return SlotRef::output(graph::Port::Main, part); };
  const ThrownView to{address(in(view3d::SurfacesRest)), handle(in(view3d::SurfacesK)), handle(in(view3d::SurfacesS)), handle(in(view3d::SurfacesMore)), handle(out(view3d::MirrorLight)), handle(out(view3d::MirrorStands)),
                      address(out(view3d::MirrorRest))};
  const TableRow row = c.table(*e);
  if (!row.bytes.empty()) std::memcpy(row.bytes.data(), &to, sizeof to);
  const auto own = [&](U slot) { return address(SlotRef::own(slot)); };
  const Push p{own(Values), own(Addresses), row.address, handle(SlotRef::input(Scene, 0)), own(Bodies), own(Places_), own(Count), own(Levels), step.pass, 0};
  gpu::Pipeline* pipeline = pipelines[1 + U(step.does) - U(Does::Bodies)];
  switch (step.does) {
    case Does::Bodies: e->dispatch(pipeline, &p, sizeof p, U(solids_of(c.frame).all.size() + 15) / 16, 1); break;
    case Does::Throw: {
      const std::size_t pairs = pairs_of(c.frame, c.nodes[0]->params[kStep].u).size();
      const U cells = cells_for(q, pairs);
      if (pairs) e->dispatch(pipeline, &p, sizeof p, (cells * cells * q.parts * q.parts + 63) / 64, U(pairs));
      break;
    }
    default: e->dispatch(pipeline, &p, sizeof p, ((c.width >> step.pass) + 8) / 8, ((c.height >> step.pass) + 8) / 8); break;
  }
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, kCount> w{};
  if (!words.empty() && words[0].size() >= sizeof w) std::memcpy(w.data(), words[0].data(), sizeof w);
  if (w[0] > w[1]) j.overflowed(0, w[0]);
  else j.needed(0, w[0]);
  return j;
}

}  // namespace

std::string thrown_group(const ThrownQuality& q) { return std::to_string(q.cells) + "." + std::to_string(q.parts); }

NodeRef Solids::add_thrown(GraphBuilder& b, const scene::FrameDescription& d, const std::vector<Input>& formulas, NodeRef drawn, U step, U light) const {
  return b.add(kThrown, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(step), Value::u32(light), Value::of(seen->key)}, {formulas, {Input::of(drawn)}, {Input::of(rays::add_scene(b, *seen))}});
}

void register_thrown(Registry& r, bool quick) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_thrown: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  PortDecl opaque, scene;
  opaque.name = "seen", scene.name = "scene", scene.structure = Structure::Records;
  NodeKind k;
  k.id = kThrown;
  k.stage = Stage::Data;
  k.inputs = {view->inputs.at(0), opaque, scene};
  k.params = view->params;
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("light", ParamType::U32), param("seen", ParamType::Hash);
  k.output = as_port(Opaque);
  k.reuse = Reuse::Frame;
  require(r.add_kind(k, &error));
  const auto addresses = id_step::addresses_pipeline();
  for (const ThrownQuality& quality : kThrownQualities) {
    Implementation i;
    i.kind = kThrown;
    i.group = i.id = thrown_group(quality);
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {view3d::kMirrorForm, "", {view3d::surface_forms(), {view3d::kSurfacesForm, view3d::kDrawnForm}, {rays::kSceneForm}}};
    auto& x = i.exec;
    x.modules = {addresses.module, shaders::thrown()};
    x.pipelines = {addresses};
    for (const char* entry : kEntries) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[1], entry, std::string("thrown.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::thrown(), shaders::thrown_images()}};
    view3d::images_step::with_images(x, pairs);
    x.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes); };
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * view3d::kMirrorBytes, 0}}; };
    x.sizes = sizes, x.judge = judge;
    x.record = [quality](RecordContext& c) { record(c, quality); };
    x.cpu = [quality](const CpuContext& c) { put(c, quality); };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kThrown, gpu::DeviceClass::VulkanCore, {thrown_group(kThrownQualities[quick])}, &error));
}

}  // namespace palladion::render::clear
