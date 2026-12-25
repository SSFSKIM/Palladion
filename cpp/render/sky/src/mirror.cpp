#include "palladion/render/sky/mirror.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <string>

#include "../../view3d/src/id_step.h"
#include "../../view3d/src/images_step.h"
#include "../../view3d/src/lit_step.h"
#include "frame.h"
#include "palladion/render/exprnodes/form.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/copies.h"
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
enum Port : U { Formulas, Seen, Shares, Round, Scene, Casters, Veils };
enum Slot : U { StepRecord, Records, Addresses, Values, Own, Rays, Listed, More, Report, Table, Means, Sides, Meshes, Tiles };
enum Pass : U { WriteAddresses, Clear, ClearTiles, First, Share, List, OwnRays, Join, Over, Copy = Over + 5 };

// mirror.slang's.
struct MirrorFrame {
  U first, own, steps;
  float least;
  U mask, room, list;
  float reach;
  U lit, lamps, kinds, casts, takes, things;
  float seen;
  U times, set, overs, pad[2];
  float turns, apart_, bent, dulls, try_[4];
};
static_assert(sizeof(MirrorFrame) == 112);
struct MirrorTable {
  A others, rest, round_rest, k, s, more, part, a, b, light, scene, casters, veils;
  U round_room, has;
  view3d::LampShares shares;
};
static_assert(sizeof(MirrorTable) == 168);
constexpr A kRay = 16, kKept = 16, kSide = 24;  // bytes of a record: Ray, Kept, Side there
struct Push {
  A frame, shaded, own, rays, listed, more, table, kept, sides, tiles;
  A pass;
};
static_assert(sizeof(Push) == shaders::push::mirror::g::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kOwnHead = 64;                                   // bytes
constexpr U kCount = 4, kRest = 5, kGiven = 6;               // words of it

// From these widths of a lobe on a metal and what is none ask nothing (mirror.slang's).
constexpr float kWide = .3f, kWidePlain = .25f;

Fragment plan(std::span<const NodeShape> nodes, bool own) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  const NodeShape& n = nodes.front();
  Fragment f;
  f.cpu = true;
  const auto view = id_step::slots();
  f.slots = {view[0], view[1], view[id_step::kAddresses], {"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"own"}, {"rays"}, {"listed"}, {"more"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}, {"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"means"}, {"sides"}, {"meshes", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}};
  const auto shades = [&](PassTemplate& p) {
    auto uses = id_step::uses(n);
    uses.front().slot = SlotRef::own(Addresses);
    p.uses = std::move(uses);
    p.uses.push_back({SlotRef::own(Values), Read, cs});
    for (const U part : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) p.uses.push_back({SlotRef::input(Seen, 0, part), Read, cs});
    for (U e = 0; e < n.inputs[Shares].size(); ++e)
      for (const U part : {view3d::LampSharesLight, view3d::LampSharesRest}) p.uses.push_back({SlotRef::input(Shares, std::int32_t(e), part), Read, cs});
    for (const U part : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) p.uses.push_back({SlotRef::input(Round, 0, part), Read, cs});
    for (const U port : {U(Scene), U(Casters), U(Veils)})
      if (!n.inputs[port].empty()) p.uses.push_back({SlotRef::input(port, 0), Read, cs});
    p.uses.push_back({SlotRef::own(Table), Read, cs}), p.table = U(Table);
  };
  PassTemplate first{"mirror.first", gpu::PassKind::Compute}, share{"mirror.share", gpu::PassKind::Compute}, many{"mirror.own", gpu::PassKind::Compute}, join{"mirror.join", gpu::PassKind::Compute};
  shades(first), shades(share), shades(many), shades(join);
  for (const U part : {view3d::MirrorLight, view3d::MirrorRest}) {
    first.uses.push_back({SlotRef::output(graph::Port::Main, part), Write, cs}), share.uses.push_back({SlotRef::output(graph::Port::Main, part), ReadWrite, cs});
    join.uses.push_back({SlotRef::output(graph::Port::Main, part), ReadWrite, cs});
  }
  first.uses.push_back({SlotRef::own(Own), ReadWrite, cs}), first.uses.push_back({SlotRef::own(Rays), Write, cs}), first.uses.push_back({SlotRef::own(Sides), Write, cs}), first.uses.push_back({SlotRef::own(Tiles), ReadWrite, cs});
  share.uses.push_back({SlotRef::own(Tiles), Read, cs | gpu::kStageIndirect}), share.uses.push_back({SlotRef::own(Own), ReadWrite, cs}), share.uses.push_back({SlotRef::own(Rays), Read, cs}), share.uses.push_back({SlotRef::own(Listed), Write, cs}), share.uses.push_back({SlotRef::own(Means), Write, cs});
  many.uses.push_back({SlotRef::own(Own), Read, cs | gpu::kStageIndirect}), many.uses.push_back({SlotRef::own(Rays), Read, cs}), many.uses.push_back({SlotRef::own(More), Write, cs});
  join.uses.push_back({SlotRef::own(Own), Read, cs | gpu::kStageIndirect});
  join.uses.push_back({SlotRef::own(Means), ReadWrite, cs});
  for (const U s : {U(Rays), U(Listed), U(More)}) join.uses.push_back({SlotRef::own(s), Read, cs});
  f.passes = {id_step::addresses_pass(n, {StepRecord, Records, Addresses, Meshes}), {"mirror.clear", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Own), Write, copy}}, {}, {}}, {"mirror.clear_tiles", gpu::PassKind::Fill, 0, Axis::None, {{SlotRef::own(Tiles), Write, copy}}, {}, {}}, std::move(first), std::move(share)};
  if (own) {
    PassTemplate list{"mirror.list", gpu::PassKind::Compute};
    shades(list);
    list.uses.push_back({SlotRef::own(Tiles), Read, cs | gpu::kStageIndirect}), list.uses.push_back({SlotRef::own(Own), ReadWrite, cs}), list.uses.push_back({SlotRef::own(Listed), ReadWrite, cs});
    list.uses.push_back({SlotRef::own(Means), Read, cs}), list.uses.push_back({SlotRef::own(Sides), Read, cs});
    f.passes.push_back(std::move(list));
  }
  if (own) f.passes.push_back(std::move(many)), f.passes.push_back(std::move(join));
  for (const char* name : {"mirror.over", "mirror.over2", "mirror.over4", "mirror.over8", "mirror.over16"}) {
    PassTemplate over{name, gpu::PassKind::Compute};
    shades(over);
    for (const U part : {view3d::MirrorLight, view3d::MirrorRest}) over.uses.push_back({SlotRef::output(graph::Port::Main, part), ReadWrite, cs});
    over.uses.push_back({SlotRef::own(Tiles), Read, cs | gpu::kStageIndirect}), over.uses.push_back({SlotRef::own(Means), ReadWrite, cs}), over.uses.push_back({SlotRef::own(Sides), Read, cs});
    f.passes.push_back(std::move(over));
  }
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
// Other numbers for each place that a camera stands in, so that grain is another one from frame to frame while it moves, which the
// eye averages; and the same where it rests, whatever the shutter, where what is still would else shimmer.
U set_of(const scene::CameraStep& c) {
  std::array<float, 18> words;
  std::ranges::copy(c.view_from_world, words.begin());
  words[16] = c.vertical_fov, words[17] = c.ortho_height;
  const auto bytes = std::as_bytes(std::span(words));
  U out;
  std::memcpy(&out, ir::blake3({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()}).bytes.data(), sizeof out);
  return out;
}
// Where what follows a MirrorFrame begins, in bytes.
struct Places {
  std::size_t takes = 0, things = 0, bytes = 0;  // `takes`: 0 for none
};
Places places(const Node& n, const view3d::FrameData& view) {
  const auto even = [](std::size_t b) { return (b + 15) & ~std::size_t(15); };
  const auto& s = *view.source->scene3;
  Places p;
  p.bytes = even(sizeof(MirrorFrame) + view3d::lit_step::bytes(view));
  if (n.params[kThrough].hash != ir::Hash{}) p.takes = p.bytes, p.bytes = even(p.bytes + taken_by(s).bytes());
  p.things = p.bytes, p.bytes += 4 * sizeof(U) * s.draw_count + sizeof(view3d::abi::Chunk) * view.view3d.list->copied.size();  // no draw is after two others
  return p;
}

Sizes sizes(const SizeContext& c, const MirrorQuality& q) {
  const Sizes view = id_step::sizes(c);
  Sizes s;
  s.error = view.error;
  if (!s.error.empty()) return s;
  const auto& f = view_of(c.frame);
  const A pixels = A(c.width) * c.height, own = own_room(c), rest = rest_room(c);
  if (f.view3d.around.size() <= c.nodes[0]->params[kLight].u) s.error = "sky mirror: the frame has no light from all round";
  s.slots = {view.slots[0], view.slots[1], view.slots[id_step::kAddresses], places(*c.nodes[0], f).bytes, kOwnHead + 8 * own, kRay * q.first * (pixels + rest), 4 * (pixels + rest), std::max<A>(kRay * q.own * own, 16), kOwnHead, sizeof(MirrorTable), 2 * kKept * pixels, kSide * pixels, view.slots[view3d::raster_step::kMeshes], 16 + 4 * ((A(c.width) + 7) / 8) * ((A(c.height) + 7) / 8)};
  if (c.dispatch_limit && (c.width + 7) / 8 > c.dispatch_limit) s.error = "sky mirror: more tiles in a row than one dispatch covers";
  else if (q.first * (pixels + rest) > UINT32_MAX) s.error = "sky mirror: more surfaces than 32 bits count";
  else if (c.slot_bytes_limit && std::ranges::max(s.slots) > c.slot_bytes_limit) s.error = "sky mirror: a slot exceeds the contiguous byte limit";
  return s;
}

void put(const CpuContext& c, const MirrorQuality& q) {
  id_step::upload(c);
  const Node& n = *c.nodes[0];
  const auto& view = view_of(c.frame);
  const auto& d = *view.source;
  const auto& s = *d.scene3;
  const U step = n.params[kStep].u, light = n.params[kLight].u;
  const Places at = places(n, view);
  std::byte* to = c.stream[Values].data();
  MirrorFrame f{};
  f.first = q.first, f.own = q.own, f.steps = q.steps, f.least = std::max(q.least, 1u) / 1000.f, f.seen = q.seen / 10.f, f.times = q.times, f.overs = 5, f.turns = .35f, f.apart_ = 1e9f, f.bent = 1, f.dulls = 1, f.set = set_of(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)]);
  f.mask = moments_of(step, U(scene::scene3_steps(d)), n.params[kWhole].u != 0);
  f.reach = n.params[kReach].f[0];
  f.room = U(c.sizes.output_bytes[0][view3d::MirrorRest] / view3d::kMirrorBytes), f.list = U((c.sizes.slots[Own] - kOwnHead) / 8);
  f.lit = sizeof f / 4, f.lamps = view.view3d.lights, f.casts = n.inputs[Casters].empty() && n.inputs[Veils].empty() ? 0 : view3d::shares_where(s);
  view3d::lit_step::put(view, step, light, c.width, to + sizeof f);
  if (at.takes) taken_by(s).put(&view, to, at.takes), f.takes = U(at.takes / 4);
  f.things = U(at.things / 4);
  std::vector<U> things(3 * std::size_t(s.draw_count));
  const auto& next = regions::FrameContext::from(c.frame).producers.rays->scenes.at(0)->next;
  const auto& first = view.triangle_ids().first;
  std::vector<std::uint8_t> follows(s.draw_count);
  for (const U n_ : next)
    if (n_ < s.draw_count) follows[n_] = 1;
  for (U i = 0; i < s.draw_count; ++i) {
    things[3 * i] = i < first.size() ? first[i] : 0, things[3 * i + 2] = U(things.size());
    if (!follows[i])
      for (U k = next.at(i); k < s.draw_count; k = next[k]) things.push_back(k);
  }
  if (!view.view3d.list->copied.empty())
    for (const auto& copied : view3d::Copies::of_frame(c.frame, view).draws) {
      // One with a look of each copy's own has the draw's here, whichever copy a ray meets.
      auto chunk = copied.draw.chunk;
      const auto& list = *view.view3d.list;
      chunk.looks = (U(std::ranges::upper_bound(list.runs, chunk.draw) - list.runs.begin()) - 1) << view3d::abi::kRunFrom | list.flags[chunk.draw];
      things.at(3 * std::size_t(chunk.draw) + 1) = U(things.size());
      things.resize(things.size() + sizeof chunk / sizeof(U));
      std::memcpy(things.data() + things.size() - sizeof chunk / sizeof(U), &chunk, sizeof chunk);
    }
  if (things.size() * sizeof(U) > at.bytes - at.things) throw std::logic_error("sky mirror: more draws than it has room for");
  std::memcpy(to + at.things, things.data(), things.size() * 4);
  std::memcpy(to, &f, sizeof f);
}

void record(RecordContext& c, bool own) {
  const Node& n = *c.nodes[0];
  const U pass = U(c.template_index) + (!own && c.template_index > Share ? 3 : 0);
  const bool glass = n.params[kThrough].hash != ir::Hash{};
  const auto pipelines = view3d::images_step::of_frame(c, !view_of(c.frame).view3d.images.empty());
  switch (pass) {
    case WriteAddresses: return id_step::record_addresses(c, pipelines[0]);
    case Clear: c.list.fill(c.pass, 0, kOwnHead, 0); return;
    case ClearTiles: c.list.fill(c.pass, 0, 16, 0); return;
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
  const auto scene = [&](U port) { return n.inputs[port].empty() ? A(0) : handle(SlotRef::input(port, 0)); };
  MirrorTable to{address(seen(view3d::SurfacesRest)), address(out(view3d::MirrorRest)), address(round(view3d::AroundRest)),
                 handle(seen(view3d::SurfacesK)), handle(seen(view3d::SurfacesS)), handle(seen(view3d::SurfacesMore)), handle(round(view3d::AroundLightPart)), handle(round(view3d::AroundA)), handle(round(view3d::AroundB)),
                 handle(out(view3d::MirrorLight)), scene(Scene), scene(Casters), scene(Veils), 0, 0, {}};
  const auto bytes_of = [&](U use) { return c.graph.slots[c.graph.uses[c.graph.passes[c.pass].firstUse + use].slot].bytes; };
  to.round_room = U(bytes_of(find(round(view3d::AroundRest))) / view3d::kAroundBytes);
  if (const U nodes = U(n.inputs[Shares].size())) {
    to.shares.room = UINT32_MAX, to.shares.where = view3d::shares_where(*view_of(c.frame).source->scene3);
    for (U e = 0; e < nodes; ++e) {
      const SlotRef rest = SlotRef::input(Shares, std::int32_t(e), view3d::LampSharesRest);
      to.shares.room = U(std::min<A>(to.shares.room, bytes_of(find(rest)) / 4));
      to.shares.part[e] = {address(rest), handle(SlotRef::input(Shares, std::int32_t(e), view3d::LampSharesLight))};
    }
  }
  to.has = (n.inputs[Casters].empty() ? 0 : 1) | (n.inputs[Veils].empty() ? 0 : 2);
  const TableRow row = c.table(*e);
  if (!row.bytes.empty()) std::memcpy(row.bytes.data(), &to, sizeof to);
  const Push p{address(SlotRef::own(Values)), address(SlotRef::own(Addresses)), address(SlotRef::own(Own)), address(SlotRef::own(Rays)), address(SlotRef::own(Listed)), address(SlotRef::own(More)), row.address, address(SlotRef::own(Means)), address(SlotRef::own(Sides)), address(SlotRef::own(Tiles)), pass >= Over ? pass - Over : 0};
  gpu::Pipeline* pipeline = pipelines[1 + (glass ? 6 : 0) + (std::min(pass, U(Over)) - First)];
  if (pass == OwnRays || pass == Join) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[find(SlotRef::own(Own))].at(0), 0);
  else if (pass != First) e->dispatchIndirect(pipeline, &p, sizeof p, c.uses[find(SlotRef::own(Tiles))].at(0), 0);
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

std::string mirror_group(const MirrorQuality& q) { return std::to_string(q.first) + "." + std::to_string(q.own) + "." + std::to_string(q.times) + "." + std::to_string(q.steps) + "." + std::to_string(q.least) + "." + std::to_string(q.seen); }

std::optional<NodeRef> Lit::mirror(GraphBuilder& b, const std::vector<Input>& formulas, NodeRef surfaces, const std::vector<Input>& shares, NodeRef around, U step, U light, bool whole, std::array<std::optional<NodeRef>, 2> casters) {
  if (!all_at_) return std::nullopt;  // with nothing in the way the closed form is all
  bool some = false;
  d_->scene3->each_draw([&](U, const scene::Draw3& d) {
    if (some || d.domain != schema::RadiometricDomain::SceneReferred || d.translucent || d.shader) return;
    const auto& m = d.material;
    // A map's own words, or a row's, are known on the GPU alone.
    some = m.roughness * m.roughness < (m.metalness > 0 ? kWide : kWidePlain) || std::ranges::any_of(d.maps, [](const scene::SurfaceMap& map) { return map.kind == schema::SurfaceMapKind::MetalRoughness; }) ||
           (d.copied && d.copied->looks && (d.copied->own[1] != eval::kNone || d.copied->own[2] != eval::kNone));
  });
  if (!some) return std::nullopt;
  const NodeRef node = b.add(kSkyMirror,
               {Value::of(d_->view->hash), Value::of(d_->scene3->hash), Value::u32(step), Value::u32(light), Value::boolean(whole), Value::of(taken_by(*d_->scene3).hash), Value::f32(d_->around->reach)},
               {formulas, {Input::of(surfaces)}, shares, {Input::of(around)}, {Input::of(*all_at_)}, casters[0] ? std::vector{Input::of(*casters[0])} : std::vector<Input>{}, casters[1] ? std::vector{Input::of(*casters[1])} : std::vector<Input>{}});
  mirrors_.push_back(node);
  return node;
}

void register_mirror(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_mirror: " + error); };
  const NodeKind* view = r.kind("engine.view3d");
  if (!view || !r.kind(kSkyLight)) throw std::logic_error("register_mirror: after register_sky");
  NodeKind k;
  k.id = kSkyMirror;
  k.stage = Stage::Data;
  PortDecl seen, shares, round, scene, casters, veils;
  shares.name = "shares", shares.list = true;
  seen.name = "seen", round.name = "around", scene.name = "scene", scene.structure = Structure::Records;
  casters = scene, veils = scene, casters.name = "casters", veils.name = "veils", casters.list = veils.list = true;
  k.inputs = {view->inputs.at(0), seen, shares, round, scene, casters, veils};
  k.params = view->params;
  for (const auto& [name, type] : {std::pair{"light", ParamType::U32}, std::pair{"whole", ParamType::Bool}, std::pair{"through", ParamType::Hash}, std::pair{"reach", ParamType::F32}}) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  }
  k.output = as_port(Seen);  // as large as the surfaces
  k.reuse = Reuse::Frame;    // it has records beside its surfaces' own, as kSkyLight has
  require(r.add_kind(std::move(k), &error));

  view3d::ensure_surface_forms(r);
  const auto addresses = id_step::addresses_pipeline();
  for (const MirrorQuality& quality : kMirrorQualities) {
    Implementation i;
    i.kind = kSkyMirror;
    i.id = mirror_group(quality);
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {view3d::kMirrorForm, "", {view3d::surface_forms(), {view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kLampSharesForm}, {view3d::kAroundForm}, {rays::kSceneForm}, {rays::kSceneForm}, {rays::kSceneForm}}};
    auto& x = i.exec;
    x.modules = {addresses.module, shaders::mirror(), shaders::mirror_glass()};
    x.pipelines = {addresses};
    for (const U glass : {1u, 2u})
      for (const char* entry : {"csFirst", "csShare", "csList", "csOwn", "csJoin", "csOver"}) x.pipelines.push_back(gpu::ComputePipelineDesc{x.modules[glass], entry, std::string("sky_mirror.") + entry});
    const std::array<std::shared_ptr<const gpu::ShaderModule>, 2> pairs[] = {{shaders::mirror(), shaders::mirror_images()}, {shaders::mirror_glass(), shaders::mirror_glass_images()}};
    view3d::images_step::with_images(x, pairs);
    const bool own = quality.own != 0;
    x.plan = [own](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes, own); };
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * view3d::kMirrorBytes}}; };
    x.sizes = [quality](const SizeContext& c) { return sizes(c, quality); }, x.judge = judge;
    x.cpu = [quality](const CpuContext& c) { put(c, quality); };
    x.record = [own](RecordContext& c) { record(c, own); };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kSkyMirror, gpu::DeviceClass::VulkanCore, {mirror_group(kMirrorQualities[0])}, &error));
}

}  // namespace palladion::render::sky
