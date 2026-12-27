#include "palladion/render/kept/arrived.h"

#include <cmath>

#include "palladion/render/rows/rows.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/shaders/pld_kept_shaders.h"
#include "step.h"

namespace palladion::render::kept {
namespace {

using namespace step;

A places_bytes(U width, U height, U cell, U each) { return each * view3d::arrived_places(width, height, cell); }

// ---- engine.arrived_joined -----------------------------------------------------------------------------------------------------------

namespace arrived_joined {

enum Port : U { Surfaces, Found, Kept };
struct Push {  // arrived_joined.slang's
  A camera, found, kept, asked, to, k, s;
  U cell, pad;
};
static_assert(sizeof(Push) == shaders::push::arrived_joined::g::size);

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  Fragment f;
  f.cpu = true;
  f.slots = {stream("camera")};
  std::vector<UseTemplate> uses{own(0, Read), in(Surfaces, 0, view3d::SurfacesK), in(Surfaces, 0, view3d::SurfacesS), in(Found, 0, 0), out(0, Write)};
  if (!nodes[0].inputs[Kept].empty()) uses.push_back(in(Kept, 0, ArrivedKeptPlaces)), uses.push_back(in(Kept, 0, ArrivedKeptAsked));
  f.passes = {pass("arrived.join", std::move(uses))};
  return f;
}
void record(RecordContext& c) {
  Recorder r(c);
  if (!r.e) return;
  const U cell = c.nodes[0]->params[0].u;
  const Push p{r.address(SlotRef::own(0)), r.address(SlotRef::input(Found, 0, 0)), r.address(SlotRef::input(Kept, 0, ArrivedKeptPlaces)), r.address(SlotRef::input(Kept, 0, ArrivedKeptAsked)), r.address(SlotRef::output(graph::Port::Main, 0)),
               r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesK)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesS)), cell, 0};
  r.e->dispatch(c.pipelines[0], &p, sizeof p, groups((c.width + cell - 1) / cell), groups((c.height + cell - 1) / cell));
}

}  // namespace arrived_joined

// ---- engine.arrived_key --------------------------------------------------------------------------------------------------------------

namespace arrived_key {

enum Port : U { Surfaces, Arrived };
struct Push {  // arrived_key.slang's
  A camera, from, to, k, s;
  U cell, pad;
};
static_assert(sizeof(Push) == shaders::push::arrived_key::g::size);

Fragment plan(std::span<const NodeShape>, const PlanContext&) {
  Fragment f;
  f.cpu = true;
  f.slots = {stream("camera")};
  f.passes = {pass("arrived_key.pack", {own(0, Read), in(Surfaces, 0, view3d::SurfacesK), in(Surfaces, 0, view3d::SurfacesS), in(Arrived, 0, 0), out(0, Write)})};
  return f;
}
void record(RecordContext& c) {
  Recorder r(c);
  if (!r.e) return;
  const U cell = c.nodes[0]->params[0].u;
  const Push p{r.address(SlotRef::own(0)), r.address(SlotRef::input(Arrived, 0, 0)), r.address(SlotRef::output(graph::Port::Main, 0)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesK)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesS)), cell, 0};
  r.e->dispatch(c.pipelines[0], &p, sizeof p, groups((c.width + cell - 1) / cell), groups((c.height + cell - 1) / cell));
}

}  // namespace arrived_key

// ---- engine.arrived_kept -------------------------------------------------------------------------------------------------------------

namespace arrived_kept {

enum Port : U { Surfaces, Keys, Copied, Rows, Made };
constexpr Ports kPlaces{Copied, Rows, Made};
enum Slot : U { Values, Table, Counts, Report };
enum Param : U { Step, Cell, Before, After, Weight, Apart, Little, BrightBefore, BrightAfter };
struct Head {  // arrived_kept.slang's Keep, before its Finder
  U cell = 0, before = 0, after = 0;
  float weight = 0, apart = 0, little = 0, bright_before = 1, bright_after = 1;
};
struct Push {
  A f, t, places, asked, report, k, s;
};
static_assert(sizeof(Push) == shaders::push::arrived_kept::g::size && sizeof(Head) == 32);
constexpr A kReport = 16;

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  Fragment f;
  f.cpu = true;
  f.slots = {stream("values"), stream("table"), {"counts"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  std::vector<UseTemplate> uses{own(Values, Read), own(Table, Read), in(Surfaces, 0, view3d::SurfacesK), in(Surfaces, 0, view3d::SurfacesS), out(ArrivedKeptPlaces, Write), out(ArrivedKeptAsked, ReadWrite), own(Counts, ReadWrite)};
  for (std::size_t k = 0; k < nodes[0].inputs[Keys].size(); ++k) uses.push_back(in(Keys, std::int32_t(k), 0));
  use_places(uses, nodes[0], kPlaces);
  f.passes = {pass("arrived_kept.clear", {{SlotRef::output(graph::Port::Main, ArrivedKeptAsked), Write, cp}}, gpu::PassKind::Fill), pass("arrived_kept.clear", {own(Counts, Write, cp)}, gpu::PassKind::Fill),
              pass("arrived_kept.read", std::move(uses)), pass("arrived_kept.report", {own(Counts, Read, cp), own(Report, Write, cp)}, gpu::PassKind::Copy)};
  f.passes[2].table = Table;
  f.judged = {{"light that arrives, kept", {Report}}};
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Node& n = *c.nodes[0];
    const auto& view = view_of(c.frame);
    const auto& keys = keys_of(c.frame);
    if (keys.keys.size() != n.inputs[Keys].size() || n.params[Before].u >= keys.keys.size() || n.params[After].u >= keys.keys.size()) throw std::invalid_argument("light from keys: the frame's keys are not the node's");
    if (c.width < view.width || c.height < view.height || (c.width - view.width) % 2 || c.width - view.width != c.height - view.height) throw std::invalid_argument("light from keys: a view that is not the frame's with a margin");
    s.slots = {sizeof(Head) + finder_bytes(view, keys.keys.size()), tables_bytes(view, step_of(n, Step), keys), kReport, kReport};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void cpu(const CpuContext& c) {
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const U step = step_of(n, Step);
  const Head h{n.params[Cell].u, n.params[Before].u, n.params[After].u, n.params[Weight].f[0], n.params[Apart].f[0], n.params[Little].f[0], n.params[BrightBefore].f[0], n.params[BrightAfter].f[0]};
  std::memcpy(c.stream[Values].data(), &h, sizeof h);
  put_finder(view, step, camera_of(view, step, c.width), keys_of(c.frame), c.stream[Values].data() + sizeof h);
}
void record(RecordContext& c) {
  const Node& n = *c.nodes[0];
  if (c.tmpl.kind == gpu::PassKind::Fill) return void(c.list.fill(c.pass, 0, bytes_of(c, c.tmpl.uses[0].slot), 0));
  if (c.tmpl.kind == gpu::PassKind::Copy) return void(c.list.copy(c.pass, 0, 0, kReport));
  Recorder r(c);
  if (!r.e) return;
  const TableRow row = c.table(*r.e);
  if (row.bytes.empty()) return;
  const auto& keys = keys_of(c.frame);
  Tables t{};
  for (std::size_t k = 0; k < keys.keys.size(); ++k) t.key[k].lamps = r.address(SlotRef::input(Keys, std::int32_t(k), 0));
  if (!put_places(r, kPlaces, step_of(n, Step), keys, t, row.bytes.data() + sizeof t)) return;
  std::memcpy(row.bytes.data(), &t, sizeof t);
  const Push p{r.address(SlotRef::own(Values)), row.address, r.address(SlotRef::output(graph::Port::Main, ArrivedKeptPlaces)), r.address(SlotRef::output(graph::Port::Main, ArrivedKeptAsked)), r.address(SlotRef::own(Counts)),
               r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesK)), r.handle(SlotRef::input(Surfaces, 0, view3d::SurfacesS))};
  const U cell = n.params[Cell].u;
  r.e->dispatch(c.pipelines[0], &p, sizeof p, groups((c.width + cell - 1) / cell), groups((c.height + cell - 1) / cell));
}

}  // namespace arrived_kept
}  // namespace

NodeRef add_arrived_joined(GraphBuilder& b, NodeRef surfaces, NodeRef found, U cell, U step, std::optional<NodeRef> kept) { return b.add(kArrivedJoined, {Value::u32(cell), Value::u32(step)}, {{Input::of(surfaces)}, {Input::of(found)}, list(kept)}); }

NodeRef add_arrived_key(GraphBuilder& b, NodeRef surfaces, NodeRef arrived, U cell) { return b.add(kArrivedKey, {Value::u32(cell)}, {{Input::of(surfaces)}, {Input::of(arrived)}}); }

NodeRef add_arrived_kept(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, U step, const FrameData& keys, std::span<const NodeRef> lights, std::optional<NodeRef> copies, U cell, const ArrivedRules& rules) {
  if (keys.levels.size() != 1 || lights.size() != keys.keys.size()) throw std::invalid_argument("light from keys: what comes to a place is read from one pair of keys");
  std::vector<Input> of;
  for (const NodeRef n : lights) of.push_back(Input::of(n));
  Reads reads = reads_of(b, d, step, keys);
  const auto& pair = keys.levels[0];
  // Light is kept as the exposure of its instant shows it.
  const auto bright = [&](U key) { return Value::f32(float(std::exp2(keys.keys.at(key).seen->view->exposure_ev100 - d.view->exposure_ev100))); };
  return b.add(kArrivedKept, {Value::u32(step), Value::u32(cell), Value::u32(pair.before), Value::u32(pair.after), Value::f32(pair.weight), Value::f32(rules.apart), Value::f32(rules.little), bright(pair.before), bright(pair.after)},
               {{Input::of(surfaces)}, std::move(of), list(copies), std::move(reads.rows), std::move(reads.made)});
}

void register_arrived(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("kept::register_arrived: " + error); };
  Component places;
  places.name = "places", places.kind = gpu::SlotKind::Bytes, places.record_bytes = kArrivedKeyBytes;
  Form key;
  key.id = kArrivedKeyForm, key.components = {places}, key.rounding = "";
  require(r.add_form(std::move(key), &error));
  if (!r.form(kArrivedKeptForm)) require(r.add_form(arrived_kept_form(), &error));

  const auto port = [](const char* name, bool records = false, bool is_list = false) {
    PortDecl p;
    p.name = name, p.list = is_list, p.optional = is_list;
    if (records) p.structure = Structure::Records;
    return p;
  };
  const auto param = [](const char* name, ParamType type, bool shape = false) {
    ParamDecl p;
    p.name = name, p.type = type, p.shape = shape;
    return p;
  };
  const std::vector<std::string> surfaces{view3d::kSurfacesForm, view3d::kDrawnForm};
  const auto add = [&](NodeKind k, Implementation i) {
    k.stage = Stage::Data, k.output = as_port(0);  // as large as the surfaces
    i.kind = k.id, i.classes = {gpu::DeviceClass::VulkanCore};
    const std::string id = k.id;
    require(r.add_kind(std::move(k), &error));
    if (id == kArrivedKey) {
      for (const U ways : kArrivedKeyWays) i.group = i.id = std::to_string(ways), require(r.add_implementation(Implementation(i), &error));
      return require(r.leave_out(id, gpu::DeviceClass::VulkanCore, &error));
    }
    i.group = i.id = "cells";
    require(r.add_implementation(std::move(i), &error));
    require(r.prefer(id, gpu::DeviceClass::VulkanCore, {"cells"}, &error));
  };
  const auto camera = [](const SizeContext&) { Sizes s; s.slots = {sizeof(view3d::SurfaceCamera)}; return s; };
  {
    NodeKind k;
    k.id = kArrivedJoined, k.reuse = Reuse::Frame;
    k.inputs = {port("surfaces"), port("found"), port("kept", false, true)}, k.params = {param("cell", ParamType::U32), param("step", ParamType::U32)};
    Implementation i;
    i.forms = {view3d::kArrivedForm, "", {surfaces, {view3d::kArrivedForm}, {kArrivedKeptForm}}};
    i.exec.modules = {shaders::arrived_joined()};
    i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csArrivedJoined", "arrived.join"}};
    i.exec.plan = arrived_joined::plan, i.exec.record = arrived_joined::record, i.exec.sizes = camera;
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{places_bytes(c.width, c.height, c.nodes[0]->params[0].u, view3d::kArrivedBytes)}}; };
    i.exec.cpu = [](const CpuContext& c) {
      const auto camera = camera_of(view_of(c.frame), step_of(*c.nodes[0], 1), c.width);
      std::memcpy(c.stream[0].data(), &camera, sizeof camera);
    };
    add(std::move(k), std::move(i));
  }
  {
    NodeKind k;
    k.id = kArrivedKey, k.reuse = Reuse::Shared;
    k.inputs = {port("surfaces"), port("arrived")}, k.params = {param("cell", ParamType::U32)};
    Implementation i;
    i.forms = {kArrivedKeyForm, "", {surfaces, {view3d::kArrivedForm}}};
    i.exec.modules = {shaders::arrived_key()};
    i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csArrivedKey", "arrived_key.pack"}};
    i.exec.plan = arrived_key::plan, i.exec.record = arrived_key::record;
    i.exec.sizes = camera;
    i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{places_bytes(c.width, c.height, c.nodes[0]->params[0].u, kArrivedKeyBytes)}}; };
    i.exec.cpu = [](const CpuContext& c) {
      const auto camera = camera_of(view_of(c.frame), 0, c.width);
      std::memcpy(c.stream[0].data(), &camera, sizeof camera);
    };
    add(std::move(k), std::move(i));
  }
  {
    NodeKind k;
    k.id = kArrivedKept, k.reuse = Reuse::Frame;
    k.inputs = {port("surfaces"), port("keys", false, true), port("copies", true, true), port("rows", true, true), port("made", true, true)};
    k.params = {param("step", ParamType::U32), param("cell", ParamType::U32), param("before", ParamType::U32), param("after", ParamType::U32), param("weight", ParamType::F32), param("apart", ParamType::F32), param("little", ParamType::F32), param("bright_before", ParamType::F32), param("bright_after", ParamType::F32)};
    Implementation i;
    i.forms = {kArrivedKeptForm, "", {surfaces, {kArrivedKeyForm}, {view3d::kCopiesForm}, {rows::kForm}, view3d::surface_forms()}};
    i.exec.modules = {shaders::arrived_kept()};
    i.exec.pipelines = {gpu::ComputePipelineDesc{i.exec.modules[0], "csArrivedKept", "arrived_kept.read"}};
    i.exec.plan = arrived_kept::plan, i.exec.sizes = arrived_kept::sizes, i.exec.cpu = arrived_kept::cpu, i.exec.record = arrived_kept::record;
    i.exec.outputs = [](const SizeContext& c) {
      const U cell = c.nodes[0]->params[arrived_kept::Cell].u;
      return std::vector<std::vector<A>>{{places_bytes(c.width, c.height, cell, view3d::kArrivedBytes), arrived_asked_bytes(c.width, c.height, cell)}};
    };
    i.exec.judge = [](U, std::span<const std::span<const std::byte>>) { return Judgement{}; };  // read by who looks alone
    add(std::move(k), std::move(i));
  }
}

}  // namespace palladion::render::kept
