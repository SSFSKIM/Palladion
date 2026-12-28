// engine.lamp_shares.clouds and engine.many_lamps.clouds: a frame's clouds in its lamps' way (shaders/shadows/clouds.slang).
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
  std::array<U, 6> lamps;
  U pad[2];
};
static_assert(sizeof(Clouded) == 112);
struct Push {
  A frame, head, others, shares, rest;
  U shares_room, first8;
  A first_shares, first, k, s, more, pictures, linear;
};
static_assert(sizeof(Push) == shaders::push::clouds::gClouds::size && sizeof(Push) <= gpu::kPushBytes);
struct ManyPush {
  A frame, head, others, shares, rest, tables;
  U shares_room, across, alone, alone_room;
  A first_shares, first, k, s, more, pictures, linear;
};
static_assert(sizeof(ManyPush) == shaders::push::clouds::gMany::size && sizeof(ManyPush) <= gpu::kPushBytes);
constexpr U kNoShares = ~0u;

enum : U { Lamps, First, Step };             // parameters
enum : U { Seen, Arrives, Shade };           // ports
enum : U { Values, Head, Report };           // slots
enum : U { UValues, UHead, UK, US, UMore, UOthers, UFirst, URest, UShade, UTables, UBefore = UShade + 1, UManyBefore = UTables + 1 };
constexpr U kLight = view3d::LampSharesLight, kRest = view3d::LampSharesRest, kHeadBytes = 16;
static_assert(kLight == U(view3d::ManyLight) && kRest == U(view3d::ManyRest));

const view3d::FrameData& view_of(const void* frame) {
  const auto* view = regions::FrameContext::from(frame).producers.view.get();
  if (!view) throw std::invalid_argument("clouds' shadows: the frame context holds no view");
  return *view;
}
// Of the frame's pictures of clouds those that a node's lamps have, or all where one product holds many, and those lamps: a record
// tells its by the place in them.
struct Mine {
  std::vector<view3d::CloudShadeRecord> records;
  std::vector<view3d::CloudShadeGroup> groups;  // of these, one after the other
  std::vector<U> lamps;
  std::size_t bytes() const { return sizeof(Clouded) + records.size() * sizeof records[0] + groups.size() * sizeof groups[0]; }
};
Mine mine_of(const scene::FrameDescription& d, const view3d::CloudShades& all, U node, U step, bool many, const view3d::Gases* gases) {
  Mine out;
  if (!many) out.lamps = view3d::share_nodes(*d.scene3).at(node);
  std::vector<U> of;
  for (U k = 0; k < all.records.size(); ++k) {
    view3d::CloudShadeRecord one = all.records[k];
    auto at = std::ranges::find(out.lamps, one.lamp);
    if (at == out.lamps.end()) {
      if (!many) continue;
      at = out.lamps.insert(at, one.lamp);
    }
    one.lamp = U(at - out.lamps.begin());
    of.push_back(k), out.records.push_back(one);
  }
  out.groups = view3d::shade_groups(d, all, of, step, gases);
  if (out.lamps.size() > std::tuple_size_v<decltype(Clouded::lamps)>) throw std::logic_error("clouds' shadows: more lamps than one place has");
  return out;
}

constexpr A kMostLooks = 8;  // of a pixel at the clouds' pictures, about

A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[0].value_or(view3d::first_rest(pixels)));
}
A alone_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(4 * pixels, c.learned[1].value_or(view3d::first_room(pixels, 16, 180)));  // many.cpp's
}

template <bool Many>
Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const bool before = !nodes[0].inputs.at(Arrives).empty();
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"head"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  std::vector<UseTemplate> uses{{SlotRef::own(Values), Read, cs}, {SlotRef::own(Head), ReadWrite, cs},
                                {SlotRef::input(Seen, 0, view3d::SurfacesK), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesS), Read, cs},
                                {SlotRef::input(Seen, 0, view3d::SurfacesMore), Read, cs}, {SlotRef::input(Seen, 0, view3d::SurfacesRest), Read, cs},
                                {SlotRef::output(Port::Main, kLight), Write, cs}, {SlotRef::output(Port::Main, kRest), Write, cs},
                                {SlotRef::input(Shade), Read, cs}};
  if (Many) uses.push_back({SlotRef::output(Port::Main, view3d::ManyTables), before ? ReadWrite : Write, cs});
  if (before) uses.push_back({SlotRef::input(Arrives, 0, kLight), Read, cs}), uses.push_back({SlotRef::input(Arrives, 0, kRest), Read, cs});
  f.passes = {{"shadows.clouds.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Head), Write, copy}}, {}, {}},
              {"shadows.clouds", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}},
              {"shadows.clouds.report", gpu::PassKind::Copy, 0, Axis::None, {{SlotRef::own(Head), Read, copy}, {SlotRef::own(Report), Write, copy}}, {}, {}}};
  // Provisional, for a Mac: three nanoseconds a pixel, and as much again for each of the clouds' pictures that it may look at.
  PassTemplate& shade = f.passes[1];
  shade.cost = Cost{Cost::Fs::fs(5'000'000'000), {}, {{"looks", Cost::Fs::fs(3'000'000)}}};
  if (!Many) shade.cut = CutAxis{"rows", 1, std::nullopt};
  if (Many && before)
    f.passes.insert(f.passes.begin() + 1, {"shadows.clouds.tables", gpu::PassKind::Copy, 0, Axis::None,
                                           {{SlotRef::input(Arrives, 0, view3d::ManyTables), Read, copy}, {SlotRef::output(Port::Main, view3d::ManyTables), Write, copy}}, {}, {}});
  f.judged = {{"shadows.clouds", {Report}}};
  f.capacities = {"rest"};
  if (Many) f.capacities.push_back("alone");
  return f;
}
template <bool Many>
Sizes sizes(const SizeContext& c) {
  Sizes s;
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  if (Many != view3d::many_lamps(*d.scene3) || (!Many && n.params[First].u / kNodeLamps >= view3d::share_nodes(*d.scene3).size())) {
    s.error = "clouds' shadows: the frame's lamps are not the node's";
    return s;
  }
  const auto* gases = regions::FrameContext::from(c.frame).producers.gases.get();
  const Mine mine = mine_of(d, *view3d::cloud_shades(d, n.params[Step].u, gases), n.params[First].u / kNodeLamps, n.params[Step].u, Many, gases);
  s.slots = {mine.bytes(), kHeadBytes, kHeadBytes};
  const A row = 8 * A(c.width) * (1 + std::min<A>(mine.records.size(), kMostLooks)), rows = (c.height + 7) / 8;
  s.counts = {{"rows", rows, 1}, {"looks", row * rows, row}};
  return s;
}
template <bool Many>
void cpu(const CpuContext& c) {
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  const U step = n.params[Step].u;
  const auto* gases = regions::FrameContext::from(c.frame).producers.gases.get();
  const auto kept = view3d::cloud_shades(d, step, gases);
  const view3d::CloudShades& all = *kept;
  const Mine mine = mine_of(d, all, n.params[First].u / kNodeLamps, step, Many, gases);
  const auto& view = view_of(c.frame);
  Clouded f{};
  f.camera = view3d::surface_camera(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)], view.width, view.height, (c.width - view.width) / 2);
  f.one[0] = 1.f / float(all.width), f.one[1] = 1.f / float(all.height), f.shades = U(mine.records.size());
  f.room = U(c.sizes.output_bytes[0][kRest] / (Many ? 8 : 4));
  std::ranges::copy(mine.lamps, f.lamps.begin());
  std::memcpy(c.stream[0].data(), &f, sizeof f);
  std::memcpy(c.stream[0].data() + sizeof f, mine.records.data(), mine.records.size() * sizeof mine.records[0]);
  if (!mine.groups.empty()) std::memcpy(c.stream[0].data() + sizeof f + mine.records.size() * sizeof mine.records[0], mine.groups.data(), mine.groups.size() * sizeof mine.groups[0]);
}
template <bool Many>
void record(RecordContext& c) {
  const auto bytes = [&](U use) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + c.uses[use][0]].slot].bytes; };
  if (c.tmpl.kind == gpu::PassKind::Fill) return void(c.list.fill(c.pass, 0, kHeadBytes, 0));
  if (c.tmpl.kind == gpu::PassKind::Copy) return void(c.list.copy(c.pass, 0, 0, std::min(bytes(0), bytes(1))));
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto address = [&](U use) { return e->address(c.uses[use][0]); };
  const auto handle = [&](U use) { return e->handle(c.uses[use][0]); };
  const auto said = [&](auto p) {
    p.frame = address(UValues), p.head = address(UHead), p.others = address(UOthers), p.rest = address(URest), p.first = handle(UFirst);
    p.k = handle(UK), p.s = handle(US), p.more = handle(UMore), p.pictures = handle(UShade), p.linear = view_of(c.frame).smooth();
    constexpr U before = Many ? U(UManyBefore) : U(UBefore);
    if (c.uses.size() > before) p.first_shares = handle(before), p.shares = address(before + 1), p.shares_room = U(bytes(before + 1) / (Many ? 8 : 4));
    else {
      p.shares = p.others;  // not read, but the entry names it, and a null one is refused
      if (Many) p.shares_room = kNoShares;
    }
    if constexpr (Many) {
      const auto t = view3d::ManyPlaces::of(c.width, c.height);
      p.tables = address(UTables), p.across = t.across, p.alone = U(t.alone), p.alone_room = U((bytes(UTables) - t.alone) / view3d::kManyAloneBytes);
    }
    if constexpr (!Many) p.first8 = U(c.chunk.begin);
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, Many ? (c.height + 7) / 8 : U(c.chunk.end - c.chunk.begin));
  };
  if constexpr (Many) said(ManyPush{});
  else said(Push{});
  e->end();
}
template <bool Many>
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, 4> w{};
  std::memcpy(w.data(), words[0].data(), sizeof w);
  Judgement j;
  for (U k = 0; k < (Many ? 2 : 1); ++k)
    if (w[2 * k] > w[2 * k + 1]) j.overflowed(k, w[2 * k]);
    else j.needed(k, w[2 * k]);
  return j;
}
template <bool Many>
void add_kind(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shadows: " + error); };
  const char *const kind = Many ? kManyLampsClouds : kLampSharesClouds, *const form = Many ? view3d::kManySharesForm : kLampSharesForm;
  NodeKind k;
  k.id = kind, k.stage = Stage::Data;
  PortDecl surfaces, shares, shade;
  surfaces.name = "surfaces", shares.name = "shares", shares.list = true, shade.name = "shade";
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
  i.kind = kind, i.id = "clouds", i.classes = {gpu::DeviceClass::VulkanCore};
  if (!Many) i.classes.push_back(gpu::DeviceClass::AppleTile);  // as many.cpp's product
  const auto classes = i.classes;
  i.forms = {form, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {form}, {view3d::kCloudShadeForm}}};
  i.exec.modules = {shaders::clouds()};
  i.exec.pipelines = {gpu::ComputePipelineDesc{shaders::clouds(), Many ? "csCloudsMany" : "csClouds", Many ? "many_lamps.clouds" : "shadows.clouds"}};
  i.exec.plan = plan<Many>, i.exec.sizes = sizes<Many>, i.exec.cpu = cpu<Many>, i.exec.record = record<Many>, i.exec.judge = judge<Many>;
  i.exec.outputs = [](const SizeContext& c) {
    if (Many) return std::vector<std::vector<A>>{{0, rest_room(c) * 8, view3d::ManyPlaces::of(c.width, c.height).alone + view3d::kManyAloneBytes * alone_room(c)}};
    return std::vector<std::vector<A>>{{0, rest_room(c) * 4}};
  };
  require(r.add_implementation(std::move(i), &error));
  for (const auto cls : classes) require(r.prefer(kind, cls, {"clouds"}, &error));
}
}  // namespace

bool clouds_cast(const scene::FrameDescription& d) { return shadowed(d) && view3d::clouds_shade(*d.scene3); }

std::vector<NodeRef> add_clouds(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const NodeRef> shares, U step, const view3d::Gases* gases) {
  std::vector<NodeRef> out(shares.begin(), shares.end());
  const bool many = view3d::many_lamps(*d.scene3);
  const U nodes = many ? 1 : U(view3d::share_nodes(*d.scene3).size());
  if (!shares.empty() && shares.size() != nodes) throw std::invalid_argument("clouds' shadows: shares of other lamps than the frame's");
  const std::optional<NodeRef> shade = view3d::add_cloud_shades(b, d, step, gases);
  if (!shade) return out;
  const auto all = view3d::cloud_shades(d, step, gases);
  for (U node = 0; node < nodes; ++node) {
    const auto mine = mine_of(d, *all, node, step, many, gases).records;
    if (mine.empty() && !shares.empty()) continue;
    const NodeRef made = b.add(many ? kManyLampsClouds : kLampSharesClouds, {Value::of(hash_of(mine.data(), mine.size() * sizeof mine[0])), Value::u32(node * kNodeLamps), Value::u32(step)},
                               {{Input::of(surfaces)}, shares.empty() ? std::vector<Input>{} : std::vector<Input>{Input::of(shares[node])}, {Input::of(*shade)}});
    if (shares.empty()) out.push_back(made);
    else out[node] = made;
  }
  return out;
}

void register_clouds(Registry& r) {
  view3d::ensure_cloud_shade_form(r);
  add_kind<false>(r);
  add_kind<true>(r);
}

}  // namespace palladion::render::shadows
