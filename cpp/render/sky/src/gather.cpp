#include "palladion/render/sky/gather.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "palladion/render/kept/arrived.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/sky/sky.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/arrived.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_mirror_shaders.h"
#include "sends.h"

namespace palladion::render::sky {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
using enum sends::Param;
using enum sends::Port;
namespace id_step = view3d::id_step;

constexpr U Places = sends::kOwnPorts;  // of kArrivedSeen and kArrivedJoined
// Of kGather and kArrivedJoined, the last: what is known already, and which places are left (kept/arrived.h). None: all are asked.
constexpr U kept_port(bool joined) { return sends::kOwnPorts + (joined ? 1 : 0); }
enum Slot : U { StepRecord, Records, Addresses, Values, Table, Meshes, Found, Own, Report };
constexpr U kBands = 4;  // gather.slang's
constexpr U kEntries = 5;
constexpr A kOwnBytes = 16;
struct Push {  // mirror.slang's
  A frame, shaded, own, rays, more, table, kept, sides, tiles;
  A pass;
};
static_assert(sizeof(Push) == shaders::push::gather::g::size && sizeof(Push) <= gpu::kPushBytes);

U cells(U pixels, U cell) { return (pixels + cell - 1) / cell; }
bool by_pixel(const Node& n) { return n.kind->id == kArrivedSeen; }
bool joins_others(const Node& n) { return n.kind->id == kArrivedJoined; }
bool goes_on(const Node& n) { return !by_pixel(n) && !n.inputs[kept_port(joins_others(n))].empty(); }

A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[0] ? *c.learned[0] + *c.learned[0] / 4 : view3d::first_rest(pixels));
}

Fragment plan(const NodeShape& n, bool joins) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const bool seen = n.kind == kArrivedSeen;
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"found"}, {"own"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  f.slots[Found].lifetime_local = true;
  f.passes.push_back(id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}));
  const auto pass = [&](const char* name) {
    PassTemplate p{name, gpu::PassKind::Compute};
    p.uses = sends::uses(n, SlotRef::own(Addresses), SlotRef::own(Values));
    p.uses.push_back({SlotRef::own(Table), Read, cs}), p.table = U(Table);
    return p;
  };
  if (seen) {
    f.passes.push_back({"arrived.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Own), Write, copy}}, {}, {}});
    PassTemplate p = pass("arrived.seen");
    p.uses.push_back({SlotRef::input(Places), Read, cs}), p.uses.push_back({SlotRef::own(Own), ReadWrite, cs}), p.uses.push_back({SlotRef::output(), Write, cs});
    f.passes.push_back(std::move(p));
    f.passes.push_back({"arrived.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Own), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}});
    f.judged = {{"light that arrives", {Report}}};
    f.capacities = {"rest"};
    return f;
  }
  const U kept = kept_port(n.kind == kArrivedJoined);
  const bool goes = !n.inputs[kept].empty();
  const auto reads_kept = [&](PassTemplate& p, U stages) {
    if (!goes) return;
    p.uses.push_back({SlotRef::input(kept, 0, kept::ArrivedKeptPlaces), Read, cs}), p.uses.push_back({SlotRef::input(kept, 0, kept::ArrivedKeptAsked), Read, stages});
  };
  if (n.kind == kArrivedJoined) {
    PassTemplate p = pass("arrived.join");
    p.uses.push_back({SlotRef::input(Places), Read, cs}), p.uses.push_back({SlotRef::output(), Write, cs});
    reads_kept(p, cs);
    f.passes.push_back(std::move(p));
    return f;
  }
  if (goes) {
    PassTemplate p = pass("arrived.gather");
    p.uses.push_back({SlotRef::own(Found), Write, cs});
    reads_kept(p, cs | gpu::kStageIndirect);
    f.passes.push_back(std::move(p));
    p = pass("arrived.join");
    p.uses.push_back({SlotRef::own(Found), Read, cs}), p.uses.push_back({SlotRef::output(), Write, cs});
    reads_kept(p, cs);
    f.passes.push_back(std::move(p));
    return f;
  }
  constexpr const char* kNames[kBands] = {"arrived.gather", "arrived.gather2", "arrived.gather3", "arrived.gather4"};
  for (const char* name : kNames) {
    PassTemplate p = pass(name);
    p.uses.push_back({joins ? SlotRef::own(Found) : SlotRef::output(), name == kNames[0] ? Write : ReadWrite, cs});
    f.passes.push_back(std::move(p));
  }
  if (joins) {
    PassTemplate p = pass("arrived.join");
    p.uses.push_back({SlotRef::own(Found), Read, cs}), p.uses.push_back({SlotRef::output(), Write, cs});
    f.passes.push_back(std::move(p));
  }
  return f;
}

std::vector<std::vector<A>> outputs(const SizeContext& c) {
  if (by_pixel(*c.nodes[0])) return {{view3d::kArrivedSeenBytes * (A(c.width) * c.height + rest_room(c))}};
  return {{view3d::kArrivedBytes * view3d::arrived_places(c.width, c.height, gather_cell(c.height))}};
}
Sizes sizes(const SizeContext& c, bool joins) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = sends::view_of(c.frame);
  const A places = view3d::arrived_places(c.width, c.height, gather_cell(c.height));
  if (f.view3d.around.size() <= c.nodes[0]->params[kLight].u) s.error = "light that arrives: the frame has no light from all round";
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], sends::places(*c.nodes[0], f).bytes, sends::table_bytes(*c.nodes[0]), view.slots[view3d::raster_step::kMeshes],
             (joins && !by_pixel(*c.nodes[0])) || goes_on(*c.nodes[0]) ? view3d::kArrivedBytes * places : 16, kOwnBytes, kOwnBytes};
  if (c.dispatch_limit && (c.width + 7) / 8 > c.dispatch_limit) s.error = "light that arrives: more tiles in a row than one dispatch covers";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "light that arrives: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c, U rays) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  sends::MirrorFrame f{};
  f.first = rays, f.grid = gather_cell(c.height), f.steps = 2, f.least = .1f, f.bent = .5f, f.dulls = .5f, f.tires = 1, f.probes = 1, f.narrow = .15f, f.wide = .3f, f.wide_plain = .25f, f.little = .08f;
  if (by_pixel(n)) f.room = U(c.sizes.output_bytes[0][0] / view3d::kArrivedSeenBytes - A(c.width) * c.height);
  sends::put(c, f, c.stream[Values].data(), n.params[kWhole].u != 0);
}

void record(RecordContext& c, bool joins) {
  const Node& n = *c.nodes[0];
  const bool glass = n.params[kThrough].hash != ir::Hash{}, seen = by_pixel(n), others = joins_others(n);
  const auto pipelines = view3d::images_step::of_frame(c, !sends::view_of(c.frame).view3d.images.empty());
  const U pass = U(c.template_index);
  if (pass == 0) return id_step::record_addresses(c, pipelines[0]);
  if (seen && pass != 2) {
    if (pass == 1) c.list.fill(c.pass, 0, kOwnBytes, 0);
    else c.list.copy(c.pass, 0, 0, kOwnBytes);
    return;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const sends::Reads of{c, *e};
  const TableRow row = sends::put_table(of, sends::table(of));
  const bool goes = goes_on(n), join = others || (!seen && pass == (goes ? 2 : 1 + kBands));
  const auto kept = [&](U part) { return goes ? of.address(SlotRef::input(kept_port(others), 0, part)) : A(0); };
  const A found = of.address(seen || others ? SlotRef::input(Places) : joins || goes ? SlotRef::own(Found) : SlotRef::output());
  const Push p{of.address(SlotRef::own(Values)), of.address(SlotRef::own(Addresses)), seen ? of.address(SlotRef::own(Own)) : 0, found, seen || join ? of.address(SlotRef::output()) : 0, row.address, kept(kept::ArrivedKeptPlaces), 0, kept(kept::ArrivedKeptAsked), seen ? 0 : join ? A(!others && !joins) : pass - 1};
  gpu::Pipeline* pipeline = pipelines[1 + (glass ? kEntries : 0) + (seen ? 2 : goes ? join ? 4 : 3 : join ? 1 : 0)];
  const U cell = seen ? 1 : gather_cell(c.height), across = cells(cells(c.width, cell), 8), down = cells(cells(c.height, cell), 8);
  if (goes && !join) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[of.find(SlotRef::input(kept_port(others), 0, kept::ArrivedKeptAsked))][0], 4 * kept::kArrivedOne);
  else e->dispatch(pipeline, &p, sizeof p, across, seen || join ? down : cells(down, kBands));
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  U most = 0;
  if (!words.empty() && words[0].size() >= sizeof most) std::memcpy(&most, words[0].data(), sizeof most);
  j.needed(0, most);
  return j;
}

void add_members(Registry& r, bool worn) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_gather: " + error); };
  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  const auto add = [&](const char* kind, const std::string& group, U rays, bool joins) {
    Implementation i;
    i.kind = kind;
    i.group = group, i.id = worn ? group + ".materials" : group;
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    const bool seen = std::string_view(kind) == kArrivedSeen, others = std::string_view(kind) == kArrivedJoined;
    i.forms = {seen ? view3d::kArrivedSeenForm : view3d::kArrivedForm, "", sends::forms()};
    if (seen || others) i.forms.inputs.push_back({view3d::kArrivedForm});
    if (!seen) i.forms.inputs.push_back({kept::kArrivedKeptForm});
    auto& x = i.exec;
    x.modules = worn ? decltype(x.modules){addresses.module, shaders::gather_materials(), shaders::gather_materials_glass()} : decltype(x.modules){addresses.module, shaders::gather(), shaders::gather_glass()};
    x.fits = [worn](const FitContext& c) { return c.within(worn ? "surfaces without a package's shader" : "surfaces that wear a package's shader", c.nodes[0]->inputs[Materials].empty() == worn, 0); };
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u})
      for (const char* entry : {"csGather", "csJoin", "csSeen", "csGatherAsked", "csJoinAsked"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], entry, std::string("arrived.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::gather(), shaders::gather_images()}, {shaders::gather_glass(), shaders::gather_glass_images()},
        {shaders::gather_materials(), shaders::gather_materials_images()}, {shaders::gather_materials_glass(), shaders::gather_materials_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    x.plan = [joins](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front(), joins); };
    x.outputs = outputs;
    x.sizes = [joins](const SizeContext& c) { return sizes(c, joins); };
    if (seen) x.judge = judge;
    x.cpu = [rays](const CpuContext& c) { put(c, rays); };
    x.record = [joins](RecordContext& c) { record(c, joins); };
    require(r.add_implementation(std::move(i), &error));
  };
  for (const GatherQuality& q : kGatherQualities) add(kGather, gather_group(q), q.first, q.joins);
  add(kArrivedSeen, "cells", 0, false), add(kArrivedJoined, "cells", 0, false);
}

}  // namespace

std::string gather_group(const GatherQuality& q) { return std::to_string(q.first) + (q.joins ? "" : ".alone"); }
std::uint32_t gather_cell(std::uint32_t height) { return height > 1620 ? 8 : 4; }

std::optional<NodeRef> Lit::places(GraphBuilder& b, const std::vector<Input>& formulas, NodeRef surfaces, const Lighted& lit, U step, U light, bool whole, std::span<const std::array<std::optional<NodeRef>, 2>> casters, const Arriving& how) {
  if (!all_ || (!gathers_ && !how.found)) return std::nullopt;
  if (!all_at_) all_at_ = rays::add_scene(b, *all_);
  gathered_ = true;
  auto [params, inputs] = sends::made(b, *d_, formulas, surfaces, all_at_, lit.materials, step, light, whole, casters);
  inputs[Shares] = lit.shares;
  if (lit.around) inputs[Round] = {Input::of(*lit.around)};
  if (how.found) inputs.push_back({Input::of(*how.found)});
  inputs.push_back(how.kept ? std::vector{Input::of(*how.kept)} : std::vector<Input>{});
  return b.add(how.found ? kArrivedJoined : kGather, std::move(params), std::move(inputs));
}
std::optional<NodeRef> Lit::arrived(GraphBuilder& b, const std::vector<Input>& formulas, NodeRef surfaces, const std::vector<Input>& shares, NodeRef around, const std::vector<Input>& materials, U step, U light, bool whole, std::span<const std::array<std::optional<NodeRef>, 2>> casters, const Arriving& how) {
  if (!all_at_) return std::nullopt;
  const auto at = places(b, formulas, surfaces, {shares, around, materials}, step, light, whole, casters, how);
  if (!at) return std::nullopt;
  auto [params, inputs] = sends::made(b, *d_, formulas, surfaces, all_at_, materials, step, light, whole, casters);
  inputs[Shares] = shares, inputs[Round] = {Input::of(around)};
  inputs.push_back({Input::of(*at)});
  return b.add(kArrivedSeen, std::move(params), std::move(inputs));
}

void register_gather(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_gather: " + error); };
  if (!r.kind(kSkyLight)) throw std::logic_error("register_gather: after register_sky");
  require(r.add_form({.id = view3d::kArrivedForm, .components = {{.name = "places", .kind = gpu::SlotKind::Bytes, .record_bytes = view3d::kArrivedBytes}}, .rounding = ""}, &error));
  if (!r.form(kept::kArrivedKeptForm)) require(r.add_form(kept::arrived_kept_form(), &error));
  PortDecl places, kept;
  places.name = "places", kept.name = "kept", kept.list = kept.optional = true;
  const auto add = [&](const char* id, std::initializer_list<PortDecl> after) {
    NodeKind k = sends::kind(r);
    k.id = id, k.reuse = Reuse::Frame;
    k.inputs.insert(k.inputs.end(), after);
    require(r.add_kind(std::move(k), &error));
  };
  add(kGather, {kept}), add(kArrivedSeen, {places}), add(kArrivedJoined, {places, kept});
  add_members(r, false);
  if (const char* of = std::getenv("PLD_ARRIVED")) require(r.prefer(kGather, gpu::DeviceClass::VulkanCore, {of}, &error));  // STUDY
  else require(r.leave_out(kGather, gpu::DeviceClass::VulkanCore, &error));
  for (const char* kind : {kArrivedSeen, kArrivedJoined}) require(r.prefer(kind, gpu::DeviceClass::VulkanCore, {"cells"}, &error));
}
void add_gather_materials(Registry& r) {
  if (r.kind(kGather) && r.kind(view3d::kMaterials)) add_members(r, true);
}

}  // namespace palladion::render::sky
