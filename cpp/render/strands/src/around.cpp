// engine.strands.open and engine.strands.around (frame.h). shaders/strands: open.slang and around.slang have the kernels.
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>

#include "bodies.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/shaders/pld_strands_shaders.h"

namespace palladion::render::strands {
namespace {
using namespace graph;
using U = std::uint32_t;
using Address = std::uint64_t;
using enum gpu::Access;
constexpr U kOpens = 24;  // open.h.slang's
constexpr Address kOpenBytes = Address(kOpens) * kOpens * kOpens * 8;

struct OpenPush { Address head = 0, look = 0, to = 0, cells = 0, smooth = 0; };
static_assert(sizeof(OpenPush) == shaders::push::open::g::size);

struct AroundHead {
  view3d::SurfaceCamera camera;
  U bodies = 0, room = 0, pad[2]{};
  float bright[4]{};
};
struct AroundBody {
  float own[3][4];
  Address head = 0, open = 0;
  U others = 0, volume = 0;
  Address knots = 0, work = 0;
  float per_light[2]{};
  float level[4]{};
  Address sent = 0, smooth = 0;
};
static_assert(sizeof(AroundHead) == 96 && sizeof(AroundBody) == 128 && offsetof(AroundBody, level) == 96);
struct AroundPush {
  Address head = 0, bodies = 0, others = 0, rest = 0, round = 0, knots = 0, most = 0, light = 0, a = 0, b = 0, round_light = 0, round_a = 0, round_b = 0, k = 0, s = 0, more = 0;
};
static_assert(sizeof(AroundPush) == shaders::push::around::g::size && sizeof(AroundPush) <= gpu::kPushBytes);
enum Port : U { Surfaces, Round, Bodies, Open, Strands };
enum Slot : U { Values, Table, Most, Report };
enum Pass : U { Clear, Mix, Say };

Fragment plan(const NodeShape& node, bool knotted) {
  constexpr U copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"bodies", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"most"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  std::vector<UseTemplate> uses{use(SlotRef::own(Values), Read), use(SlotRef::own(Table), Read), use(SlotRef::own(Most), ReadWrite)};
  for (const U k : {view3d::AroundLightPart, view3d::AroundA, view3d::AroundB, view3d::AroundRest}) uses.push_back(use(out(k), Write)), uses.push_back(use(SlotRef::input(Round, 0, k), Read));
  if (knotted) uses.push_back(use(SlotRef::input(Round, 0, view3d::AroundKnots), Read)), uses.push_back(use(out(view3d::AroundKnots), Write));
  for (const U k : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) uses.push_back(use(SlotRef::input(Surfaces, 0, k), Read));
  for (U b = 0; b < node.inputs[Bodies].size(); ++b) uses.push_back(use(SlotRef::input(Bodies, std::int32_t(b), BodyHeadOf), Read)), uses.push_back(use(SlotRef::input(Open, std::int32_t(b)), Read));
  for (const U k : {StrandsLight, StrandsWorkOf}) uses.push_back(use(SlotRef::input(Strands, 0, k), Read));
  PassTemplate mix{"strands.around", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
  mix.table = Table, mix.cost = Cost{Cost::Fs::fs(200'000'000'000), {}, {}};  // guessed
  f.passes = {{"strands.around.clear", gpu::PassKind::Fill, 0, Axis::None, {use(SlotRef::own(Most), Write, copy)}, {}, {}}, std::move(mix),
              {"strands.around.report", gpu::PassKind::Copy, 0, Axis::None, {use(SlotRef::own(Most), Read, copy), use(SlotRef::own(Report), Write, copy)}, {}, {}}};
  f.judged = {{"around", {Report}}};
  f.capacities = {"rest"};
  return f;
}
// The bodies that throw shade, in the order of the ports'.
std::vector<const FrameStrands::Body*> casting(const FrameStrands& all, const scene::Scene3& s) {
  std::vector<const FrameStrands::Body*> out;
  for (const auto& b : all.bodies)
    if (s.lines[b.line].casts_shadows) out.push_back(&b);
  return out;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    s.slots = {sizeof(AroundHead), c.nodes.front()->inputs[Bodies].size() * sizeof(AroundBody), 8, 8};
    if (casting(strands_of(c.frame), *regions::FrameContext::from(c.frame).description->scene3).size() != c.nodes.front()->inputs[Bodies].size()) s.error = "engine.strands.around: the frame's strands are not the node's inputs";
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void upload(const CpuContext& c) {
  const auto& context = regions::FrameContext::from(c.frame);
  const auto& steps = context.description->view->steps;
  AroundHead h;
  h.camera = view3d::surface_camera(steps[std::min<std::size_t>(c.nodes[0]->params[2].u, steps.size() - 1)], context.width(), context.height(), (c.width - context.width()) / 2);
  h.bodies = U(c.nodes[0]->inputs[Bodies].size()), h.room = U(c.sizes.output_bytes[0][view3d::AroundRest] / view3d::kAroundBytes);
  const auto& s = *context.description->scene3;
  const U step = U(scene::scene3_steps(*context.description)) / 2;  // whose light it is, as the strands have it
  const double exposure = light::exposure(context.description->view->exposure_ev100);
  const auto bright = [&](const scene::Vec3& c) { return float((.2627 * c[0] + .6780 * c[1] + .0593 * c[2]) * exposure); };
  h.bright[0] = bright(s.sky.at(step).overhead), h.bright[1] = bright(s.sky.at(step).horizon), h.bright[2] = bright(s.sky.at(step).ground);
  std::memcpy(c.stream[Values].data(), &h, sizeof h);
}
void record(RecordContext& c, bool knotted) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, 8, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, 8));
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  const U step = c.nodes[0]->params[2].u;
  const FrameStrands& all = strands_of(c.frame);
  const auto extent = light_extent(all.volumes);
  const auto bodies = casting(all, *regions::FrameContext::from(c.frame).description->scene3);
  for (U k = 0; k < bodies.size(); ++k) {
    AroundBody b;
    const auto& own = bodies[k]->own[std::min<std::size_t>(step, bodies[k]->own.size() - 1)];
    std::memcpy(b.own, own.data(), sizeof b.own);
    b.head = c.address(*e, SlotRef::input(Bodies, std::int32_t(k), BodyHeadOf)), b.open = c.address(*e, SlotRef::input(Open, std::int32_t(k))), b.others = records_of(c, SlotRef::input(Round, 0, view3d::AroundRest), view3d::kAroundBytes);
    b.volume = bodies[k]->body.volumes + 2 * U(std::popcount(bodies[k]->body.lamps));
    b.work = c.address(*e, SlotRef::input(Strands, 0, StrandsWorkOf)) + (bodies[k] - all.bodies.data()) * sizeof(abi::StrandsWork), b.sent = c.handle(*e, SlotRef::input(Strands, 0, StrandsLight)), b.smooth = c.device.samplerHandle({});
    if (knotted) b.knots = c.address(*e, out(view3d::AroundKnots));
    const auto bright = [](const float* c) { return .2627f * c[0] + .6780f * c[1] + .0593f * c[2]; };
    for (U a = 0; a < 3; ++a) b.level[a] = bright(bodies[k]->body.sent_along[a]);
    b.level[3] = bright(bodies[k]->body.sent);
    b.per_light[0] = 1.f / float(extent[0]), b.per_light[1] = 1.f / float(extent[1]);
    std::memcpy(row.bytes.data() + k * sizeof b, &b, sizeof b);
  }
  const auto address = [&](SlotRef s) { return c.address(*e, s); };
  const auto handle = [&](SlotRef s) { return c.handle(*e, s); };
  const auto seen = [&](U k) { return SlotRef::input(Surfaces, 0, k); };
  const auto round = [&](U k) { return SlotRef::input(Round, 0, k); };
  AroundPush p;
  p.head = address(SlotRef::own(Values)), p.bodies = row.address, p.others = address(seen(view3d::SurfacesRest)), p.rest = address(out(view3d::AroundRest)), p.round = address(round(view3d::AroundRest)), p.most = address(SlotRef::own(Most));
  if (knotted) p.knots = address(round(view3d::AroundKnots));
  p.light = handle(out(view3d::AroundLightPart)), p.a = handle(out(view3d::AroundA)), p.b = handle(out(view3d::AroundB));
  p.round_light = handle(round(view3d::AroundLightPart)), p.round_a = handle(round(view3d::AroundA)), p.round_b = handle(round(view3d::AroundB));
  p.k = handle(seen(view3d::SurfacesK)), p.s = handle(seen(view3d::SurfacesS)), p.more = handle(seen(view3d::SurfacesMore));
  e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  constexpr U knots = 8 * view3d::kKnotsApart;
  if (knotted) e->dispatch(c.pipelines[1], &p, sizeof p, (c.width + knots - 1) / knots, (c.height + knots - 1) / knots);
  e->end();
}
}  // namespace

bool shuts_sky(const scene::FrameDescription& d) {
  return d.scene3 && std::ranges::any_of(d.scene3->lines, [](const scene::Lines& l) { return l.strand && l.casts_shadows; });
}
NodeRef add_around(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, NodeRef surfaces, NodeRef round, NodeRef strands, U step) {
  const auto all = FrameStrands::of(d, width, height);
  std::vector<graph::Input> bodies, open;
  if (all)
    for (const auto* body : casting(*all, *d.scene3)) {
      const NodeRef of = add_body(b, d.scene3->lines[body->line]);
      bodies.push_back(graph::Input::of(of)), open.push_back(graph::Input::of(add_open(b, of)));
    }
  if (bodies.empty()) return round;
  return b.add(kStrandsAround, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(step)}, {{graph::Input::of(surfaces)}, {graph::Input::of(round)}, bodies, open, {graph::Input::of(strands)}});
}

NodeRef add_open(GraphBuilder& b, NodeRef body) { return b.add(kStrandsOpen, {}, {{graph::Input::of(body)}}); }
void register_open(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_open: " + error); };
  require(r.add_form({kStrandsOpenForm, {Component{"open", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, 8}}, ""}, &error));
  const auto port = [](const char* name, Structure of, bool list) {
    PortDecl p;
    p.name = name, p.structure = of, p.list = list;
    return p;
  };
  NodeKind open = frame_kind(kStrandsOpen, {port("body", Structure::PerPixel, false)}, {});
  open.reuse = Reuse::Shared, open.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  require(r.add_kind(std::move(open), &error));
  Implementation o;
  o.kind = o.id = o.group = kStrandsOpen, o.classes = {gpu::DeviceClass::VulkanCore}, o.forms = {kStrandsOpenForm, "", {{kBodyForm}}};
  const auto opens = shaders::open();
  o.exec.modules = {opens}, o.exec.pipelines = {gpu::ComputePipelineDesc{opens, "csOpenness", "strands.open"}};
  o.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    PassTemplate p{"strands.open", gpu::PassKind::Compute, 0, Axis::None, {use(SlotRef::input(0, 0, BodyHeadOf), Read), use(SlotRef::input(0, 0, BodyLook), Read), use(SlotRef::input(0, 0, BodyCells), Read), use(out(0), Write)}, {}, {}};
    p.cost = Cost{Cost::Fs::fs(2'000'000'000'000), {}, {}};  // guessed
    f.passes = {std::move(p)};
    return f;
  };
  o.exec.sizes = [](const SizeContext&) { return Sizes{}; };
  o.exec.outputs = [](const SizeContext&) { return std::vector<std::vector<Address>>{{kOpenBytes}}; };
  o.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const OpenPush p{c.address(*e, SlotRef::input(0, 0, BodyHeadOf)), c.address(*e, SlotRef::input(0, 0, BodyLook)), c.address(*e, out(0)), c.handle(*e, SlotRef::input(0, 0, BodyCells)), c.device.samplerHandle({})};
    e->dispatch(c.pipelines[0], &p, sizeof p, (kOpens * kOpens * kOpens + 63) / 64);
    e->end();
  };
  require(r.add_implementation(std::move(o), &error) && r.prefer(kStrandsOpen, gpu::DeviceClass::VulkanCore, {kStrandsOpen}, &error));
}

void register_strands_around(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_strands_around: " + error); };
  const auto port = [](const char* name, Structure of, bool list) {
    PortDecl p;
    p.name = name, p.structure = of, p.list = list;
    return p;
  };
  NodeKind around = frame_kind(kStrandsAround, {port("surfaces", Structure::PerPixel, false), port("round", Structure::PerPixel, false), port("bodies", Structure::PerPixel, true), port("open", Structure::Records, true), port("strands", Structure::PerPixel, false)},
                               {{"view", ParamType::Hash}, {"scene3", ParamType::Hash}, {"step", ParamType::U32}});
  around.output = as_port(Surfaces);
  require(r.add_kind(std::move(around), &error));

  const auto mixes = shaders::around();
  for (const bool knotted : {false, true}) {
    Implementation i;
    i.kind = kStrandsAround, i.id = i.group = knotted ? "strands.around.knots" : "strands.around", i.classes = {gpu::DeviceClass::VulkanCore};
    i.forms = {knotted ? view3d::kKnottedForm : view3d::kAroundForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {knotted ? view3d::kKnottedForm : view3d::kAroundForm}, {kBodyForm}, {kStrandsOpenForm}, {kStrandsForm}}};
    i.exec.modules = {mixes}, i.exec.pipelines = {gpu::ComputePipelineDesc{mixes, knotted ? "csApart" : "csAround", knotted ? "strands.around.apart" : "strands.around"}};
    if (knotted) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{mixes, "csKnots", "strands.around.knots"});
    i.exec.plan = [knotted](std::span<const NodeShape> n, const PlanContext&) { return plan(n.front(), knotted); };
    i.exec.sizes = sizes, i.exec.judge = judge_rest;
    i.exec.outputs = [knotted](const SizeContext& c) {
      std::vector<Address> of{0, 0, 0, rest_room(c) * view3d::kAroundBytes};
      if (knotted) of.push_back(view3d::knots_bytes(c.width, c.height));
      return std::vector<std::vector<Address>>{of};
    };
    i.exec.cpu = upload, i.exec.record = [knotted](RecordContext& c) { record(c, knotted); };
    require(r.add_implementation(std::move(i), &error));
  }
  require(r.prefer(kStrandsAround, gpu::DeviceClass::VulkanCore, {"strands.around.knots", "strands.around"}, &error));
}

}  // namespace palladion::render::strands
