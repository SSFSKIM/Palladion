// engine.placed_light: how much of each lamp arrives at given places (shaders/shadows/placed.slang).
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_shaders.h"

namespace palladion::render::shadows {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

enum : U { PLamps, PThrough, PFirst, PStep, PWhole, PMoving, PSheer, PExpected };
enum : U { Places, Scenes, Copied };              // ports
enum : U { Values, List, Report };                // own slots
enum : U { Clear, Few, Many, Say };               // passes
enum : U { UValues, UPlaces, UShares, UList, UMore };  // a dispatch's uses; then the scenes and the copies

// placed.slang's.
struct Push {
  A frame, places, shares, list, copies;
  U room, pad;
  A scene, glass;
};
static_assert(sizeof(Push) == sizeof(A) * 8 && sizeof(Push) == shaders::push::placed::gPlaced::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kListHead = 32;  // bytes

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const auto& in = nodes[0].inputs;
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy, args = gpu::kStageIndirect;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"list"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  const auto pass = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = std::string("placed_light.") + name, p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  const auto dispatch = [&](const char* name, bool first) {
    std::vector<UseTemplate> uses{{SlotRef::own(Values), Read, cs},
                                  {SlotRef::input(Places), Read, first ? cs | args : cs},
                                  {SlotRef::output(), first ? Write : ReadWrite, cs},
                                  {SlotRef::own(List), first ? ReadWrite : Read, first ? cs : cs | args}};
    for (U k = 0; k < in.at(Scenes).size(); ++k) uses.push_back({SlotRef::input(Scenes, std::int32_t(k)), Read, cs});
    if (!in.at(Copied).empty()) uses.push_back({SlotRef::input(Copied), Read, cs});
    pass(name, gpu::PassKind::Compute, std::move(uses));
  };
  pass("clear", gpu::PassKind::Fill, {{SlotRef::own(List), Write, copy}});
  dispatch("few", true);
  dispatch("many", false);
  pass("report", gpu::PassKind::Copy, {{SlotRef::own(List), Read, copy}, {SlotRef::own(Report), Write, copy}});
  f.judged = {{"placed_light", {Report}}};
  f.capacities = {"places"};
  return f;
}

A room_of(const SizeContext& c) { return (std::max<A>(c.learned[0].value_or(c.nodes[0]->params[PExpected].u), 1) + 63) / 64 * 64; }
bool some_glass(const Node& n) { return n.params[PSheer].u != 0; }
bool some_moves(const Node& n) { return n.params[PMoving].hash != ir::Hash{}; }
const scene::FrameDescription& description(const void* frame) { return *regions::FrameContext::from(frame).description; }
Asked asked_of(const Node& n, const scene::Scene3& s) {
  const auto nodes = view3d::share_nodes(s);
  const U node = n.params[PFirst].u / kNodeLamps;
  if (node >= nodes.size()) throw std::invalid_argument("placed_light: the frame's lamps are not the node's");
  return {nodes[node], n.params[PStep].u, n.params[PWhole].u != 0};
}
// By 1 + a draw, which is what a place names (LightPlace::whose), where surfaces have their chunk.
std::vector<U> draws_of(const scene::Scene3& s) {
  std::vector<U> out(s.draw_count + 1);
  for (U k = 0; k < s.draw_count; ++k) out[1 + k] = k;
  return out;
}

Sizes sizes(const SizeContext& c) {
  const Node& n = *c.nodes[0];
  const auto& d = description(c.frame);
  const A room = room_of(c), after = after_bytes(some_glass(n) ? taken_by(*d.scene3) : view3d::Takes{}, some_moves(n) ? movers(d, n.params[PStep].u) : Movers{}, d.scene3->draw_count + 1);
  Sizes s;
  s.slots = {sizeof(Frame) + after + insides_bytes(d.scene3->draw_count), kListHead + 4 * kNodeLamps * room, kListHead};
  // Its words count the place in 30 bits, and a row of csMany's groups 256.
  if (room >= 1u << 22) s.error = "placed_light: " + std::to_string(room) + " places that ask for their own light, past the " + std::to_string(1u << 22) + " of a frame";
  return s;
}

void upload(const CpuContext& c) {
  const Node& n = *c.nodes[0];
  const auto& context = regions::FrameContext::from(c.frame);
  const auto& d = *context.description;
  const view3d::FrameData* view = context.producers.view.get();
  if (!view) throw std::invalid_argument("placed_light: the frame context holds no view");
  const Asked a = asked_of(n, *d.scene3);
  Frame f{};
  const auto& views = d.view->steps;
  f.camera = view3d::surface_camera(views[std::min<std::size_t>(a.step, views.size() - 1)], view->width, view->height);
  put_lamps(d, a, f);
  const std::size_t scenes = n.inputs[Scenes].size();
  f.solid = scenes == 2 || (scenes && !some_glass(n)), f.sheer = some_glass(n);
  put_glass(context.producers.rays.get(), f);
  const Movers m = some_moves(n) ? movers(d, a.step) : Movers{};
  const std::size_t after = put_after(d, view, a.step, some_glass(n) ? taken_by(*d.scene3) : view3d::Takes{}, m, draws_of(*d.scene3),
            n.inputs[Copied].empty() ? nullptr : &view3d::Copies::of_frame(c.frame, *view), f, c.stream[0].data());
  if (const auto in = insides(*d.scene3, a.lamps); !in.empty()) {
    f.insides = U(sizeof f + after);
    std::memset(c.stream[0].data() + f.insides, 0, insides_bytes(d.scene3->draw_count));
    put_insides(in, c.stream[0].data() + f.insides);
  }
  std::memcpy(c.stream[0].data(), &f, sizeof f);
}

void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, kListHead, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, kListHead));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const Node& n = *c.nodes[0];
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  Push p{};
  p.frame = address(UValues), p.places = address(UPlaces), p.shares = address(UShares), p.list = address(UList);
  p.room = U(c.sizes.output_bytes[0][0] / 8);
  const U scenes = U(n.inputs[Scenes].size());
  if (scenes) p.scene = e->handle(c.uses[UMore][0]), p.glass = e->handle(c.uses[UMore + scenes - 1][0]);
  if (!n.inputs[Copied].empty()) p.copies = address(UMore + scenes);
  const bool first = c.template_index == Few;
  e->dispatchIndirect(c.pipelines[2 * (U(some_glass(n)) + 2 * U(some_moves(n))) + !first], &p, sizeof p, c.uses[first ? UPlaces : UList][0], 0);
  e->end();
}

Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  U w[kListHead / 4];
  std::memcpy(w, words[0].data(), kListHead);
  Judgement j;
  if (w[5] > w[4]) j.overflowed(0, w[5]);
  else j.needed(0, w[5]);
  return j;
}

}  // namespace

std::vector<NodeRef> add_placed_light(GraphBuilder& b, const scene::FrameDescription& d, NodeRef places, std::span<const CastScenes> scenes, U step, bool whole, U expected) {
  const auto nodes = view3d::share_nodes(*d.scene3);
  if (scenes.size() != nodes.size()) throw std::invalid_argument("placed_light: scenes of " + std::to_string(scenes.size()) + " nodes for " + std::to_string(nodes.size()));
  const Reads reads = reads_of(d, scenes, step, whole);
  const std::vector<Input> copies = copies_of(reads, scenes);
  std::vector<NodeRef> out;
  for (U node = 0; node < nodes.size(); ++node) {
    const ir::Hash through = scenes[node].translucent ? reads.through : ir::Hash{};
    out.push_back(b.add(kPlacedLight,
                        {Value::of(lamps_hash(d, {nodes[node], step, whole})), Value::of(through), Value::u32(node * kNodeLamps), Value::u32(step), Value::boolean(whole), Value::of(reads.moving),
                         Value::boolean(through != ir::Hash{}), Value::u32(expected)},
                        {{Input::of(places)}, inputs_of(scenes[node]), copies}));
  }
  return out;
}

void register_placed(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_placed: " + error); };
  Component places;
  places.name = "places", places.kind = gpu::SlotKind::Bytes, places.record_bytes = sizeof(LightPlace);
  require(r.add_form({.id = kLightPlacesForm, .components = {places}, .rounding = ""}, &error));
  Component shares;
  shares.name = "shares", shares.kind = gpu::SlotKind::Bytes, shares.record_bytes = 8;
  require(r.add_form({.id = kPlacedLightForm, .components = {shares}, .rounding = "", .lies_as_inputs = true}, &error));

  NodeKind k;
  k.id = kPlacedLight;
  k.stage = Stage::Data;
  PortDecl in, scenes, copies;
  in.name = "places", in.structure = Structure::Records;
  scenes.name = "scenes", scenes.structure = Structure::Records, scenes.list = true;
  copies.name = "copies", copies.structure = Structure::Records, copies.list = true;
  k.inputs = {in, scenes, copies};
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("lamps", ParamType::Hash), param("through", ParamType::Hash), param("first", ParamType::U32), param("step", ParamType::U32);
  param("whole", ParamType::Bool), param("moves", ParamType::Hash);
  param("sheer", ParamType::Bool), k.params.back().shape = true;
  param("expected", ParamType::U32);
  k.output = fixed({Domain::Data, Structure::Records, Coverage::None, {}});
  k.reuse = Reuse::Frame;  // read by the places' own numbers, as the shares are by the surfaces'
  require(r.add_kind(std::move(k), &error));

  Implementation i;
  i.kind = kPlacedLight;
  i.id = "rays";
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
  i.forms = {kPlacedLightForm, "", {{kLightPlacesForm}, {rays::kSceneForm}, {view3d::kCopiesForm}}};
  auto& x = i.exec;
  x.modules = {shaders::placed(), shaders::placed_glass(), shaders::placed_moves(), shaders::placed_glass_moves()};
  for (const auto& m : x.modules)
    for (const char* entry : {"csPlaced", "csMany"}) x.pipelines.push_back(gpu::ComputePipelineDesc{m, entry, std::string("placed_light.") + entry});
  x.plan = plan;
  x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{8 * room_of(c)}}; };
  x.cpu = upload, x.sizes = sizes, x.record = record, x.judge = judge;
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kPlacedLight, gpu::DeviceClass::VulkanCore, {"rays"}, &error));
}

}  // namespace palladion::render::shadows
