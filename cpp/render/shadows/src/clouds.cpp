// engine.lamp_shares.clouds: a frame's clouds in its lamps' way (shaders/shadows/clouds.slang).
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/cloud_shade.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_shaders.h"

namespace palladion::render::shadows {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

struct Clouded {
  view3d::SurfaceCamera camera;
  float one[2];
  U shades, room;
};
static_assert(sizeof(Clouded) == 80);
struct Push {
  A frame, head, others, shares, rest, first_shares, first, k, s, more, pictures, linear;
  U shares_room, pad;
};
static_assert(sizeof(Push) == shaders::push::clouds::gClouds::size && sizeof(Push) <= gpu::kPushBytes);

enum : U { Lamps, First, Step };             // parameters
enum : U { Seen, Arrives, Shade };           // ports
enum : U { Values, Head, Report };           // slots
enum : U { Clear, Clouds, Say };             // passes
enum : U { UValues, UHead, UK, US, UMore, UOthers, UFirst, URest, UShade, UShares, USharesRest };
constexpr U kLight = view3d::LampSharesLight, kRest = view3d::LampSharesRest, kHeadBytes = 16;

const view3d::FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("clouds' shadows: the frame context holds no view");
  return *view;
}
// Of the frame's pictures of clouds those that a node's lamps have, its lamps told by their places in it.
std::vector<view3d::CloudShadeRecord> records(const scene::FrameDescription& d, const view3d::CloudShades& all, U node, U step) {
  auto out = view3d::shade_records(d, all, step);
  const auto lamps = view3d::share_nodes(*d.scene3).at(node);
  std::erase_if(out, [&](view3d::CloudShadeRecord& r) {
    const auto at = std::ranges::find(lamps, r.lamp);
    r.lamp = U(at - lamps.begin());
    return at == lamps.end();
  });
  return out;
}
view3d::CloudShades shades(const scene::FrameDescription& d, U step) { return view3d::cloud_shades(d, view3d::cloud_atlas(*d.scene3), step); }

A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[0].value_or(view3d::first_rest(pixels)));
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"head"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  std::vector<UseTemplate> uses{{SlotRef::own(Values), Read, cs}, {SlotRef::own(Head), ReadWrite, cs},
                                {SlotRef::input(Seen, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesS), Read, cs},
                                {SlotRef::input(Seen, 0, view3d::SurfacesMore), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesRest), Read, cs},
                                {SlotRef::output(Port::Main, kLight), Write, cs}, {SlotRef::output(Port::Main, kRest), Write, cs},
                                {SlotRef::input(Shade), Read, cs}};
  if (!nodes[0].inputs.at(Arrives).empty()) uses.push_back({SlotRef::input(Arrives, 0, kLight), Read, cs}), uses.push_back({SlotRef::input(Arrives, 0, kRest), Read, cs});
  f.passes = {{"shadows.clouds.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Head), Write, copy}}, {}, {}},
              {"shadows.clouds", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}},
              {"shadows.clouds.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Head), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}};
  f.judged = {{"shadows.clouds", {Report}}};
  f.capacities = {"rest"};
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  if (n.params[First].u / view3d::kNodeLamps >= view3d::share_nodes(*d.scene3).size()) {
    s.error = "clouds' shadows: the frame's lamps are not the node's";
    return s;
  }
  s.slots = {sizeof(Clouded) + records(d, shades(d, n.params[Step].u), n.params[First].u / view3d::kNodeLamps, n.params[Step].u).size() * sizeof(view3d::CloudShadeRecord), kHeadBytes, kHeadBytes};
  return s;
}
void cpu(const CpuContext& c) {
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  const U step = n.params[Step].u;
  const auto all = shades(d, step);
  const auto mine = records(d, all, n.params[First].u / view3d::kNodeLamps, step);
  const auto& view = view_of(c.frame);
  Clouded f{};
  f.camera = view3d::surface_camera(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
  f.one[0] = 1.f / float(all.width), f.one[1] = 1.f / float(all.height), f.shades = U(mine.size());
  f.room = U(c.sizes.output_bytes[0][kRest] / 4);
  std::memcpy(c.stream[0].data(), &f, sizeof f);
  std::memcpy(c.stream[0].data() + sizeof f, mine.data(), mine.size() * sizeof mine[0]);
}
void record(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, kHeadBytes, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, kHeadBytes));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  const auto handle = [&](U use) { return e->handle(c.uses[use][0]); };
  Push p{};
  p.frame = address(UValues), p.head = address(UHead), p.others = address(UOthers), p.rest = address(URest), p.first = handle(UFirst);
  p.k = handle(UK), p.s = handle(US), p.more = handle(UMore), p.pictures = handle(UShade), p.linear = view_of(c.frame).smooth();
  if (c.uses.size() > UShares) p.first_shares = handle(UShares), p.shares = address(USharesRest), p.shares_room = U(c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + USharesRest].slot].bytes / 4);
  e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, 2> w{};
  std::memcpy(w.data(), words[0].data(), sizeof w);
  Judgement j;
  if (w[0] > w[1]) j.overflowed(0, w[0]);
  else j.needed(0, w[0]);
  return j;
}
}  // namespace

bool clouds_cast(const scene::FrameDescription& d) { return d.scene3 && !view3d::many_lamps(*d.scene3) && view3d::clouds_shade(*d.scene3); }

std::vector<NodeRef> add_clouds(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const NodeRef> shares, U step) {
  std::vector<NodeRef> out(shares.begin(), shares.end());
  const U nodes = U(view3d::share_nodes(*d.scene3).size());
  if (!shares.empty() && shares.size() != nodes) throw std::invalid_argument("clouds' shadows: shares of other lamps than the frame's");
  const std::optional<NodeRef> shade = view3d::add_cloud_shades(b, d, step);
  if (!shade) return out;
  const auto all = shades(d, step);
  for (U node = 0; node < nodes; ++node) {
    const auto mine = records(d, all, node, step);
    if (mine.empty() && !shares.empty()) continue;
    const NodeRef made = b.add(kLampSharesClouds, {Value::of(hash_of(mine.data(), mine.size() * sizeof mine[0])), Value::u32(node * kNodeLamps), Value::u32(step)},
                               {{Input::of(surfaces)}, shares.empty() ? std::vector<Input>{} : std::vector<Input>{Input::of(shares[node])}, {Input::of(*shade)}});
    if (shares.empty()) out.push_back(made);
    else out[node] = made;
  }
  return out;
}

void register_clouds(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shadows: " + error); };
  NodeKind k;
  k.id = kLampSharesClouds, k.stage = Stage::Data;
  PortDecl surfaces, shares, shade;
  surfaces.name = "surfaces", shares.name = "shares", shares.optional = true, shade.name = "shade";
  k.inputs = {surfaces, shares, shade};
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("clouds", ParamType::Hash), param("first", ParamType::U32), param("step", ParamType::U32);
  k.output = as_port(0);
  k.reuse = Reuse::Frame;  // its records lie where the surfaces' own do (node.cpp)
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = kLampSharesClouds, i.id = "clouds", i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kLampSharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {kLampSharesForm}, {view3d::kCloudShadeForm}}};
  i.exec.modules = {shaders::clouds()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{shaders::clouds(), "csClouds", "shadows.clouds"}};
  i.exec.plan = plan, i.exec.sizes = sizes, i.exec.cpu = cpu, i.exec.record = record, i.exec.judge = judge;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * 4}}; };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kLampSharesClouds, gpu::DeviceClass::VulkanCore, {"clouds"}, &error));
}

}  // namespace palladion::render::shadows
