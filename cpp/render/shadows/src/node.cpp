#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

#include "frame.h"
#include "palladion/render/rays/rays.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_shadows_shaders.h"

namespace palladion::render::shadows {
namespace {

using namespace graph;
using U = std::uint32_t;
using A = std::uint64_t;
using enum gpu::Access;

enum : U { kLamps, kThrough, kFirst, kStep, kWhole, kKept };  // parameters
constexpr U kLight = view3d::LampSharesLight, kRest = view3d::LampSharesRest, kAsked = view3d::LampSharesAsked;

// shared_rays.slang's.
struct Push {
  A frame, tiles, own, rest, spare, others;
  A light, between, width, seen, edge;
  A glass, scene, k, s, more;
};
static_assert(sizeof(Push) == 128 && sizeof(Push) == shaders::push::shared_rays::g::size && sizeof(Push) <= gpu::kPushBytes);
constexpr A kTileHead = 64, kOwnHead = 32;  // bytes
constexpr U kOwnCount = 3, kOwnRest = 4;    // words of the latter

// What a pass uses, by Push's field or the product's component.
enum class Of : U { Values, Tiles, Own, Spare, Between, Width, Seen, Edge, Report, K, S, More, Others, Scene, Glass, Light, Rest };
struct Used {
  Of what;
  gpu::Access access;
  bool sizes = false;  // it holds the dispatch's size too
};
struct Step {
  const char *name, *entry;
  U over;  // pixels a group's side, or by a list: kList + its arguments' words
  std::vector<Used> uses;
};
constexpr U kList = 1000;
const std::vector<Step>& steps() {
  using enum Of;
  static const std::vector<Step> all{
      {"first", "csFirst", 8, {{Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}, {Scene, Read}, {Tiles, ReadWrite}, {Own, ReadWrite}, {Spare, Write}, {Width, Write},
                               {Seen, Write}, {Edge, Write}, {Light, Write}, {Rest, Write}}},
      {"need", "csNeed", 64, {{Values, Read}, {Seen, Read}, {Tiles, ReadWrite}}},
      {"rest", "csRest", kList, {{Tiles, Read, true}, {Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}, {Scene, Read}, {Spare, Read}, {Width, Read}, {Edge, ReadWrite},
                                 {Light, ReadWrite}, {Rest, ReadWrite}}},
      {"edges", "csEdges", 64, {{Values, Read}, {Edge, Read}, {Tiles, ReadWrite}}},
      {"alone", "csAlone", kList + 4, {{Tiles, Read, true}, {Values, Read}, {K, Read}, {More, Read}, {Others, Read}, {Edge, Read}, {Own, ReadWrite}, {Light, Read}, {Rest, Read}}},
      {"own", "csOwn", kList, {{Own, Read, true}, {Values, Read}, {K, Read}, {S, Read}, {More, Read}, {Others, Read}, {Scene, Read}, {Spare, Write}, {Width, Write},
                             {Light, ReadWrite}, {Rest, ReadWrite}}},
      {"across", "csAcross", kList + 8, {{Tiles, Read, true}, {Values, Read}, {K, Read}, {More, Read}, {Others, Read}, {Edge, Read}, {Spare, ReadWrite}, {Width, Read}, {Between, Write},
                                         {Light, Read}, {Rest, Read}}},
      {"down", "csDown", kList + 4, {{Tiles, Read, true}, {Values, Read}, {K, Read}, {More, Read}, {Others, Read}, {Edge, Read}, {Spare, Read}, {Width, Read}, {Between, Read},
                                     {Light, ReadWrite}, {Rest, ReadWrite}}}};
  return all;
}
constexpr U kBefore = 2;  // passes that clear the lists' heads

std::vector<SlotTemplate> slots() {
  const auto texture = [](const char* name, gpu::Format format) {
    SlotTemplate s{name, gpu::SlotKind::Texture};
    s.format = format, s.usage = gpu::kTexSampled | gpu::kTexStorage;
    return s;
  };
  return {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"tiles"}, {"own"}, {"spare"}, texture("between", gpu::Format::R32Uint),
          texture("width", gpu::Format::R32Uint), texture("seen", gpu::Format::R32Uint), texture("edge", gpu::Format::RGBA16Float),
          {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
}
SlotRef slot(Of what) {
  switch (what) {
    case Of::K: return SlotRef::input(0, 0, view3d::SurfacesK);
    case Of::S: return SlotRef::input(0, 0, view3d::SurfacesS);
    case Of::More: return SlotRef::input(0, 0, view3d::SurfacesMore);
    case Of::Others: return SlotRef::input(0, 0, view3d::SurfacesRest);
    case Of::Scene: return SlotRef::input(1, 0);
    case Of::Glass: return SlotRef::input(1, 1);
    case Of::Light: return SlotRef::output(Port::Main, kLight);
    case Of::Rest: return SlotRef::output(Port::Main, kRest);
    default: return SlotRef::own(U(what));
  }
}

Fragment plan(std::span<const NodeShape> nodes, const PlanContext&) {
  const bool both = nodes[0].inputs.at(1).size() == 2;
  Fragment f;
  f.cpu = true;
  f.slots = slots();
  const auto pass = [&](const char* name, gpu::PassKind kind, std::vector<UseTemplate> uses) {
    PassTemplate p;
    p.name = std::string("shadows.") + name, p.kind = kind, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  constexpr U copy = gpu::kStageCopy;
  pass("clear", gpu::PassKind::Fill, {{slot(Of::Tiles), Write, copy}});
  pass("clear", gpu::PassKind::Fill, {{slot(Of::Own), Write, copy}});
  for (const Step& s : steps()) {
    std::vector<UseTemplate> uses;
    for (const Used& u : s.uses) uses.push_back({slot(u.what), u.access, gpu::kStageCompute | (u.sizes ? U(gpu::kStageIndirect) : 0u)});
    if (both && std::ranges::any_of(s.uses, [](const Used& u) { return u.what == Of::Scene; })) uses.push_back({slot(Of::Glass), Read, gpu::kStageCompute});
    pass(s.name, gpu::PassKind::Compute, std::move(uses));
  }
  pass("report", gpu::PassKind::Copy, {{slot(Of::Own), Read, copy}, {slot(Of::Report), Write, copy}});
  if (nodes[0].param("kept")->u) pass("keep", gpu::PassKind::Copy, {{slot(Of::Values), Read, copy}, {SlotRef::output(Port::Main, kAsked), Write, copy}});
  f.judged = {{"shadows", {U(Of::Report)}}};
  f.capacities = {"own", "rest"};
  return f;
}

// Surfaces that may ask for themselves, and records of the pixels' other surfaces. The first sizes hold what the study's
// scenes came to; a frame that needs more is drawn again.
A own_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return (std::min(4 * pixels, c.learned[0].value_or(pixels / 4)) + 63) / 64 * 64;
}
A rest_room(const SizeContext& c) {
  const A pixels = A(c.width) * c.height;
  return std::min(3 * pixels, c.learned[1].value_or(std::max<A>(1, pixels / 8)));
}
Asked asked_of(const scene::Scene3& s, const Node& n) {
  const std::vector<U> lamps = casting_lamps(s);
  const auto& p = n.params;
  Asked a;
  for (std::size_t k = p[kFirst].u; k < lamps.size() && a.lamps.size() < kNodeLamps; ++k) a.lamps.push_back(lamps[k]);
  if (a.lamps.empty()) throw std::invalid_argument("shadows: the frame's lamps are not the node's");
  a.step = p[kStep].u, a.whole = p[kWhole].u != 0;
  return a;
}

bool some_glass(const Node& n) { return n.params[kThrough].hash != ir::Hash{}; }
A values_room(const Node& n, const scene::Scene3& s) { return sizeof(Frame) + (some_glass(n) ? s.draws.size() * 4 : 0); }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  const A tiles = A((c.width + 7) / 8) * ((c.height + 7) / 8), own = own_room(c), rest = rest_room(c);
  const auto& scene = *regions::FrameContext::from(c.frame).description->scene3;
  s.slots = {values_room(*c.nodes[0], scene), kTileHead + 3 * 4 * tiles, kOwnHead + 8 * own, 8 * rest, 0, 0, 0, 0, kOwnHead};
  s.extents.resize(s.slots.size());
  for (const Of quarter : {Of::Seen, Of::Edge}) s.extents[U(quarter)] = {(c.width + 3) / 4, (c.height + 3) / 4};
  if (c.dispatch_limit && tiles > c.dispatch_limit)
    s.error = "shadows: " + std::to_string(tiles) + " tiles of 8 x 8, past the " + std::to_string(c.dispatch_limit) + " that one dispatch covers here";
  else if (own > UINT32_MAX || rest > UINT32_MAX)
    s.error = "shadows: more surfaces than 32 bits count";
  return s;
}

void upload(const CpuContext& c, const Rays& rays) {
  const auto& d = *regions::FrameContext::from(c.frame).description;
  const Node& n = *c.nodes[0];
  const Asked a = asked_of(*d.scene3, n);
  Frame f{};
  const auto& views = d.view->steps;
  const auto* view = regions::FrameContext::from(c.frame).producers.view.get();
  if (!view) throw std::invalid_argument("shadows: the frame context holds no view");
  f.camera = view3d::surface_camera(views[std::min<std::size_t>(a.step, views.size() - 1)], view->width, view->height, (c.width - view->width) / 2);
  put_lamps(d, a, f);
  put_points(rays.shared, f);
  f.rays = rays.shared, f.own = rays.own;
  f.solid = n.inputs.at(1).size() == 2 || !some_glass(n);
  put_glass(regions::FrameContext::from(c.frame).producers.rays.get(), f);
  f.room = U(c.sizes.output_bytes[0][kRest] / 4);
  f.list = U((c.sizes.slots[U(Of::Own)] - kOwnHead) / 8);
  std::memcpy(c.stream[0].data(), &f, sizeof f);
  if (some_glass(n)) {
    const auto through = lets_through(*d.scene3);
    std::memcpy(c.stream[0].data() + sizeof f, through.data(), through.size() * 4);
  }
}

void record(RecordContext& c) {
  if (c.template_index < kBefore) {
    c.list.fill(c.pass, 0, c.template_index ? kOwnHead : kTileHead, 0);
    return;
  }
  const U k = c.template_index - kBefore;
  if (k == steps().size()) {
    c.list.copy(c.pass, 0, 0, kOwnHead);
    return;
  }
  if (k > steps().size()) {
    c.list.copy(c.pass, 0, 0, values_room(*c.nodes[0], *regions::FrameContext::from(c.frame).description->scene3));
    return;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const Step& s = steps()[k];
  Push p{};
  U sizes = 0;
  for (std::size_t u = 0; u < s.uses.size(); ++u) {
    const auto& at = c.uses[u];
    if (s.uses[u].sizes) sizes = at[0];
    switch (s.uses[u].what) {
      case Of::Values: p.frame = e->address(at[0]); break;
      case Of::Tiles: p.tiles = e->address(at[0]); break;
      case Of::Own: p.own = e->address(at[0]); break;
      case Of::Spare: p.spare = e->address(at[0]); break;
      case Of::Between: p.between = e->handle(at[0]); break;
      case Of::Width: p.width = e->handle(at[0]); break;
      case Of::Seen: p.seen = e->handle(at[0]); break;
      case Of::Edge: p.edge = e->handle(at[0]); break;
      case Of::Report: break;
      case Of::K: p.k = e->handle(at[0]); break;
      case Of::S: p.s = e->handle(at[0]); break;
      case Of::More: p.more = e->handle(at[0]); break;
      case Of::Others: p.others = e->address(at[0]); break;
      case Of::Scene: p.scene = p.glass = e->handle(at[0]); break;
      case Of::Glass: break;
      case Of::Light: p.light = e->handle(at[0]); break;
      case Of::Rest: p.rest = e->address(at[0]); break;
    }
  }
  if (c.uses.size() > s.uses.size()) p.glass = e->handle(c.uses.back()[0]);
  const bool glass = some_glass(*c.nodes[0]);
  gpu::Pipeline* pipeline = c.pipelines[(glass ? steps().size() : 0) + k];
  if (s.over >= kList) e->dispatchIndirect(pipeline, &p, sizeof p, sizes, 4 * (s.over - kList));
  else e->dispatch(pipeline, &p, sizeof p, (c.width + s.over - 1) / s.over, (c.height + s.over - 1) / s.over);
  e->end();
}

// The head of the list of those that ask for themselves: how many would have, the most of `rest` any pixel names, and,
// from csFirst, how many of each there was room for.
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  std::array<U, kOwnHead / 4> w{};
  std::memcpy(w.data(), words[0].data(), kOwnHead);
  Judgement j;
  const auto hold = [&](U capacity, U demand, U given) {
    if (demand > given) j.overflowed(capacity, demand);
    else j.needed(capacity, demand);
  };
  hold(0, w[kOwnCount], w[6]);
  hold(1, w[kOwnRest], w[7]);
  return j;
}

ir::Hash hash_of(const void* data, std::size_t bytes) { return ir::blake3({static_cast<const std::uint8_t*>(data), bytes}); }

}  // namespace

std::vector<NodeRef> add_shares(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const NodeRef> scenes, U step, bool whole,
                                bool kept) {
  const std::vector<U> lamps = casting_lamps(*d.scene3);
  if (lamps.size() > kMostNodes * kNodeLamps) throw std::invalid_argument("shadows: more than " + std::to_string(kMostNodes * kNodeLamps) + " lamps that cast");
  if (scene::scene3_steps(d) > kMoments)
    throw std::invalid_argument("shadows: a shutter of " + std::to_string(scene::scene3_steps(d)) + " plain steps, past the " + std::to_string(kMoments) + " moments that rays tell apart");
  const std::vector<float> through = lets_through(*d.scene3);
  std::vector<Input> asked;
  for (const NodeRef n : scenes) asked.push_back(Input::of(n));
  if (asked.empty() || asked.size() > 2) throw std::invalid_argument("shadows: " + std::to_string(asked.size()) + " scenes of what casts");
  std::vector<NodeRef> out;
  for (U first = 0; first < lamps.size(); first += kNodeLamps) {
    Frame f{};
    Asked a{{lamps.begin() + first, lamps.begin() + std::min<std::size_t>(first + kNodeLamps, lamps.size())}, step, whole};
    put_lamps(d, a, f);
    // What put_lamps gives, but for the camera and the points: the mask says which step of how many.
    std::vector<std::uint8_t> values(sizeof f.lamp + 8);
    std::memcpy(values.data(), f.lamp, sizeof f.lamp);
    std::memcpy(values.data() + sizeof f.lamp, &f.mask, 4);
    std::memcpy(values.data() + sizeof f.lamp + 4, &f.lamps, 4);
    out.push_back(b.add(kLampSharesKind,
                        {Value::of(hash_of(values.data(), values.size())), Value::of(through.empty() ? ir::Hash{} : hash_of(through.data(), through.size() * 4)),
                         Value::u32(first), Value::u32(step), Value::boolean(whole), Value::boolean(kept)},
                        {{Input::of(surfaces)}, asked}));
  }
  return out;
}

void register_shadows(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_shadows: " + error); };
  NodeKind k;
  k.id = kLampSharesKind;
  k.stage = Stage::Data;
  PortDecl surfaces;
  surfaces.name = "surfaces";
  PortDecl scene;
  scene.name = "scenes", scene.structure = Structure::Records, scene.list = true;
  k.inputs = {surfaces, scene};
  const auto param = [&](const char* name, ParamType type) {
    ParamDecl p;
    p.name = name, p.type = type;
    k.params.push_back(p);
  };
  param("lamps", ParamType::Hash), param("through", ParamType::Hash), param("first", ParamType::U32), param("step", ParamType::U32);
  param("whole", ParamType::Bool), param("kept", ParamType::Bool);
  k.params.back().shape = true;
  k.output = as_port(0);  // as large as the surfaces
  // Its records lie where the surfaces' product has its own, which another making of the same surfaces may order in
  // another way: the two are read together, so this one is not kept for a frame that would make the surfaces again.
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));

  for (const Rays& asked : kRays) {
    Implementation i;
    i.kind = kLampSharesKind;
    i.id = group_of(asked);
    i.classes = {gpu::DeviceClass::VulkanCore};
    i.needs = {{"rays", [](const gpu::DeviceFacts& f) { return f.rays.enabled; }}};
    i.forms = {kLampSharesForm, "", {{view3d::kSurfacesForm}, {rays::kSceneForm}}};
    auto& x = i.exec;
    x.modules = {shaders::shared_rays(), shaders::shared_rays_glass()};
    for (const auto& module : x.modules)
      for (const Step& s : steps()) x.pipelines.push_back(gpu::ComputePipelineDesc{module, s.entry, std::string("shadows.") + s.name});
    x.plan = plan;
    x.outputs = [](const SizeContext& c) { return std::vector<std::vector<A>>{{0, rest_room(c) * 4, c.nodes[0]->params[kKept].u ? values_room(*c.nodes[0], *regions::FrameContext::from(c.frame).description->scene3) : 4}}; };
    x.cpu = [asked](const CpuContext& c) { upload(c, asked); };
    x.sizes = sizes, x.record = record, x.judge = judge;
    require(r.add_implementation(std::move(i), &error));
  }
  const std::string first = group_of(kRays[0]);
  require(r.prefer(kLampSharesKind, gpu::DeviceClass::VulkanCore, {first}, &error));
}

}  // namespace palladion::render::shadows
