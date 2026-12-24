#include "palladion/render/sky/mirror.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "frame.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_mirror_shaders.h"

namespace palladion::render::sky {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;
namespace id_step = view3d::id_step;

enum Param : U { kView, kScene, kStep, kLight, kWhole, kThrough, kReach };  // the first three are engine.view3d's, which id_step reads
enum Port : U { Formulas, Seen, Round, Scene };
enum Slot : U { StepRecord, Records, Addresses, Values, Own, State, Report, kSlots };
enum Pass : U { WriteAddresses, Clear, First, Judge, OwnRays, Copy };

// mirror.slang's.
struct MirrorFrame {
  view3d::SurfaceCamera camera;
  view3d::AroundLight light;
  U first, own, mask, room, list;
  float reach;
  U pad[2];
};
static_assert(sizeof(MirrorFrame) == 64 + 80 + 32);
struct Push {
  A frame, shaded, own, state, others, rest, round_rest, k, s, more, part, a, b, light, scene;
  U round_room, pad;
};
static_assert(sizeof(Push) == shaders::push::mirror::g::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kOwnHead = 64;                                   // bytes
constexpr U kCount = 4, kRest = 5, kGiven = 6;               // words of it

// From this width of a lobe on nothing asks (mirror.slang's kWide).
constexpr float kWide = .3f;

Fragment plan(std::span<const NodeShape> nodes, bool own) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"own"}, {"state"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const auto shades = [&](PassTemplate& p) {
    auto uses = id_step::uses(n);
    uses.front().slot = SlotRef::own(Addresses);
    p.uses = std::move(uses);
    p.uses.push_back({SlotRef::own(Values), Read, cs});
    for (const U part : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, part), Read, cs});
    for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) p.uses.push_back({SlotRef::input(Round, 0, part), Read, cs});
    p.uses.push_back({SlotRef::input(Scene, 0), Read, cs});
  };
  PassTemplate first{"mirror.first", gpu::PassKind::Compute}, judge{"mirror.judge", gpu::PassKind::Compute}, many{"mirror.own", gpu::PassKind::Compute};
  shades(first), shades(many);
  for (const U part : {view3d::MirrorLight, view3d::MirrorRest}) {
    first.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs});
    many.uses.push_back({SlotRef::output(graph::Port::Main, part), part == view3d::MirrorLight ? Write : ReadWrite, cs});
  }
  first.uses.push_back({SlotRef::own(Own), ReadWrite, cs}), first.uses.push_back({SlotRef::own(State), Write, cs});
  judge.uses = {{SlotRef::own(Values), Read, cs}, {SlotRef::own(Own), ReadWrite, cs}, {SlotRef::own(State), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesMore), Read, cs}};
  many.uses.push_back({SlotRef::own(Own), Read, cs | gpu::kStageIndirect});
  f.passes = {id_step::addresses_pass(n, {StepRecord, Records, Addresses}), {"mirror.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Own), Write, copy}}, {}, {}}, std::move(first)};
  if (own) f.passes.push_back(std::move(judge)), f.passes.push_back(std::move(many));
  f.passes.push_back({"mirror.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Own), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}});
  f.judged = {{"sky mirror", {Report}}};
  f.capacities = {"own", "rest"};
  return f;
}

A roomier(A learned) { return learned + learned / 4; }
A own_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0] ? roomier(*c.learned[0]) : view3d::first_room(pixels, 4, 360)) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1] ? roomier(*c.learned[1]) : view3d::first_rest(pixels));
}
const view3d::FrameData& view_of(const void* frame) {
  const auto& view = regions::FrameContext::from(frame).producers.view;
  if (!view) throw std::invalid_argument("sky mirror: the frame context holds no view");
  return *view;
}
std::size_t frame_bytes(const Node& n, const view3d::FrameData& view) {
  return sizeof(MirrorFrame) + (n.params[kThrough].hash != ir::Hash{} ? taken_by(*view.source->scene3).bytes() : 0);
}

Sizes sizes(const SizeContext& c) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = view_of(c.frame);
  const A pixels = A(c.width) * c.height, own = own_room(c), rest = rest_room(c);
  if (f.view3d.around.size() <= c.nodes[0]->params[kLight].u) s.error = "sky mirror: the frame has no light from all round";
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], frame_bytes(*c.nodes[0], f), kOwnHead + 8 * own, 8 * (pixels + rest), kOwnHead};
  if (c.dispatch_limit && (c.width + 7) / 8 > c.dispatch_limit) s.error = "sky mirror: more tiles in a row than one dispatch covers";
  else if (pixels + rest > UINT32_MAX) s.error = "sky mirror: more surfaces than 32 bits count";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "sky mirror: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c, const MirrorQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& cameras = d.view->steps;
  const U step = n.params[kStep].u;
  MirrorFrame f{};
  f.camera = view3d::surface_camera(cameras[std::min<std::size_t>(step, cameras.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
  f.light = view.view3d.around.at(n.params[kLight].u);
  f.first = q.first, f.own = q.own;
  f.mask = moments_of(step, U(scene::scene3_steps(d)), n.params[kWhole].u != 0);
  f.reach = n.params[kReach].f[0];
  f.room = U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes), f.list = U((c.sizes.slots[Own] - kOwnHead) / 8);
  std::byte* to = c.stream[Values].data();
  if (n.params[kThrough].hash != ir::Hash{}) taken_by(*d.scene3).put(&view, to, sizeof f);
  std::memcpy(to, &f, sizeof f);
}

void record(RecordContext& c, bool own) {
  const Node& n = *c.nodes[0];
  const U pass = !own && c.template_index > First ? U(Copy) : U(c.template_index);
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  switch (pass) {
    case WriteAddresses: return id_step::record_addresses(c, pipelines[0]);
    case Clear: c.list.fill(c.pass, 0, kOwnHead, 0); return;
    case Copy: c.list.copy(c.pass, 0, 0, kOwnHead); return;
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
  const auto seen = [](U part) { return SlotRef::input(Seen, 0, part); };
  const auto round = [](U part) { return SlotRef::input(Round, 0, part); };
  const auto out = [](U part) { return SlotRef::output(graph::Port::Main, part); };
  const auto& rest = c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + std::min<U>(find(round(view3d::AroundRest)), U(c.tmpl.uses.size()) - 1)].slot];
  const U rounds = U(rest.bytes / view3d::kAroundBytes);  // csJudge reads none
  const Push p{address(SlotRef::own(Values)), address(SlotRef::own(Addresses)), address(SlotRef::own(Own)), address(SlotRef::own(State)), address(seen(view3d::SurfacesRest)), address(out(view3d::MirrorRest)),
               address(round(view3d::AroundRest)), handle(seen(view3d::SurfacesK)), handle(seen(view3d::SurfacesS)), handle(seen(view3d::SurfacesMore)), handle(round(view3d::AroundLightPart)),
               handle(round(view3d::AroundA)), handle(round(view3d::AroundB)), handle(out(view3d::MirrorLight)), handle(SlotRef::input(Scene, 0)), rounds, 0};
  gpu::Pipeline* pipeline = pipelines[1 + (glass ? 3 : 0) + (pass - First)];
  if (pass == OwnRays) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[find(SlotRef::own(Own))].at(0), 0);
  else e->dispatch(pipeline, &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  std::array<U, kOwnHead / 4> w{};
  if (!words.empty() && words[0].size() >= kOwnHead) std::memcpy(w.data(), words[0].data(), kOwnHead);
  for (const U k : {0u, 1u}) {
    if (w[kCount + k] > w[kGiven + k]) j.overflowed(k, w[kCount + k]);
    else j.needed(k, w[kCount + k]);
  }
  return j;
}

}  // namespace

std::string group_of(const MirrorQuality& q) { return std::to_string(q.first) + "." + std::to_string(q.own); }

std::optional<NodeRef> Lit::mirror(GraphBuilder& b, const std::vector<Input>& formulas, NodeRef surfaces, NodeRef around, U step, U light, bool whole) const {
  if (!all_at_) return std::nullopt;
  bool some = false;
  d_->scene3->each_draw([&](U, const scene::Draw3& d) {
    const bool rough = d.material.roughness * d.material.roughness >= kWide &&
                       std::ranges::none_of(d.maps, [](const scene::SurfaceMap& m) { return m.kind == schema::SurfaceMapKind::MetalRoughness; });
    some = some || (d.domain == schema::RadiometricDomain::SceneReferred && !d.translucent && !rough);
  });
  if (!some) return std::nullopt;
  return b.add(kSkyMirror,
               {Value::of(d_->view->hash), Value::of(d_->scene3->hash), Value::u32(step), Value::u32(light), Value::boolean(whole), Value::of(taken_by(*d_->scene3).hash), Value::f32(d_->around->reach)},
               {formulas, {Input::of(surfaces)}, {Input::of(around)}, {Input::of(*all_at_)}});
}

void register_mirror(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_mirror: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(kSkyLight)) throw std::logic_error("register_mirror: after register_sky");
  NodeKind k;
  k.id = kSkyMirror;
  k.stage = Stage::Data;
  PortDecl seen, round, scene;
  seen.name = "surfaces", round.name = "around", scene.name = "scene", scene.structure = Structure::Records;
  k.inputs = {view->inputs.at(0), seen, round, scene};
  k.params = view->params;
  for (const auto& [name, type] : {std::pair{"light", ParamType::U32}, std::pair{"whole", ParamType::Bool}, std::pair{"through", ParamType::Hash}, std::pair{"reach", ParamType::F32}}) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  }
  k.output = as_port(Seen);  // as large as the surfaces
  k.reuse = Reuse::Frame;    // it has records beside its surfaces' own, as kSkyLight has
  require(r.add_kind(std::move(k), &error));

  exprnodes::ensure_streams_form(r);
  const auto addresses = id_step::addresses_pipeline();
  for (const MirrorQuality& quality : kMirrorQualities) {
    Implementation i;
    i.kind = kSkyMirror;
    i.id = group_of(quality);
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {view3d::kMirrorForm, "", {std::vector<std::string>{exprnodes::kForm}, {view3d::kSurfacesForm}, {view3d::kAroundForm}, {rays::kSceneForm}}};
    auto& x = i.exec;
    x.modules = {addresses.module, shaders::mirror(), shaders::mirror_glass()};
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u})
      for (const char* entry : {"csFirst", "csJudge", "csOwn"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], entry, std::string("sky_mirror.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::mirror(), shaders::mirror_images()}, {shaders::mirror_glass(), shaders::mirror_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    const bool own = quality.own != 0;
    x.plan = [own](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, own); };
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * view3d::kMirrorBytes}}; };
    x.sizes = sizes, x.judge = judge;
    x.cpu = [quality](const CpuContext& c) { put(c, quality); };
    x.record = [own](RecordContext& c) { record(c, own); };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kSkyMirror, gpu::DeviceClass::VulkanCore, {group_of(kMirrorQualities[0])}, &error));
}

}  // namespace palladion::render::sky
