// engine.strands.shade and engine.strands.shares (frame.h). shaders/strands: shade.slang and shares.slang have the kernels.
#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <string>

#include "bodies.h"
#include "palladion/ir/hash.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/render/view3d/surfaces.h"
#include "palladion/shaders/pld_strands_shaders.h"

namespace palladion::render::strands {
namespace {
using namespace graph;
using U = std::uint32_t;
using Address = std::uint64_t;
using enum gpu::Access;
constexpr U kNone = 0xFFFFFFFFu;
constexpr U over(Address n, U each) { return U((n + each - 1) / each); }


// ---- what is left of the light behind them
struct ShadePush {
  Address head = 0, bodies = 0, shades = 0;
  U body = 0, lamp = 0, which = 0, first = kNone;
  Address smooth = 0, to = 0;
};
static_assert(sizeof(ShadePush) == shaders::push::shade::g::size);
enum ShadeSlot : U { Input, Table };
constexpr U kRuns = over(abi::kShadeDeep - 1, abi::kShadeRun);

Fragment plan_shade(const NodeShape& node) {
  Fragment f;
  f.cpu = true;
  f.slots = {{"frame", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"bodies", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const auto pass = [&](std::string name, std::vector<UseTemplate> uses, Address fs) {
    PassTemplate p{std::move(name), gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.uses.push_back(use(SlotRef::own(Input), Read)), p.uses.push_back(use(SlotRef::own(Table), Read)), p.table = Table;
    for (U b = 0; b < node.inputs[0].size(); ++b)
      for (const U k : {BodyHeadOf, BodyCells}) p.uses.push_back(use(SlotRef::input(0, std::int32_t(b), k), Read));
    p.cost = Cost{Cost::Fs::fs(fs), {}, {}};  // guessed
    f.passes.push_back(std::move(p));
  };
  pass("strands.shade.aim", {use(out(StrandShades), Write)}, 5'000'000'000);
  pass("strands.shade.begin", {use(out(StrandShades), Read), use(out(StrandShadePicture), Write)}, 5'000'000'000);
  for (U k = 0; k < kRuns; ++k) pass("strands.shade." + std::to_string(k), {use(out(StrandShades), Read), use(out(StrandShadePicture), ReadWrite)}, 50'000'000'000);
  return f;
}
std::array<U, 2> shade_extent(U shades) { return {abi::kShadeWidth * over(shades, abi::kShadesDown), abi::kShadeHeight * std::min(shades, abi::kShadesDown)}; }
Sizes sizes_shade(const SizeContext& c) {
  Sizes s;
  try {
    const FrameStrands& all = strands_of(c.frame);
    if (c.nodes.front()->inputs[0].size() != all.bodies.size() || !all.shades) s.error = "engine.strands.shade: the frame's strands are not the node's inputs, or throw no shade";
    else if (shade_extent(all.shades)[0] > 16384) s.error = "strands: " + std::to_string(all.bodies.size()) + " bodies throw more shade than one picture holds; have fewer cast shadows, or fewer lamps";
    s.slots = {sizeof(abi::StrandsHead), all.bodies.size() * sizeof(abi::StrandsBody)};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void record_shade(RecordContext& c) {
  const FrameStrands& all = strands_of(c.frame);
  auto* e = c.open();
  if (!e) return;
  const TableRow row = c.table(*e);
  if (row.bytes.empty()) return;  // the recording is refused
  put_bodies(c, *e, row, all, 0, UINT32_MAX);
  const U pass = c.template_index;
  ShadePush p{c.address(*e, SlotRef::own(Input)), row.address, c.address(*e, out(StrandShades))};
  p.smooth = c.device.samplerHandle({});
  if (pass == 0) e->dispatch(c.pipelines[0], &p, sizeof p, U(all.bodies.size()) * abi::kLamps / 8);
  else {
    p.to = c.handle(*e, out(StrandShadePicture)), p.first = pass == 1 ? kNone : (pass - 2) * abi::kShadeRun;
    for (U b = 0; b < all.bodies.size(); ++b)
      for (U k = 0; k < abi::kLamps; ++k)
        if (const U which = all.bodies[b].shade[k]) p.body = b, p.lamp = k, p.which = which - 1, e->dispatch(c.pipelines[1], &p, sizeof p, abi::kShadeSide / 8, abi::kShadeSide / 8);
  }
  e->end();
}

// ---- in a view's shares of its lamps
enum SharePort : U { Surfaces, Shares, Shade, Strands };
enum ShareParam : U { ShareView, ShareSection, ShareNode, ShareStep };
enum ShareSlot : U { Values, Most, Report };
enum SharePass : U { Clear, Mix, Say };
enum ShareComponent : U { Light, Rest };
struct SharesHead {
  view3d::SurfaceCamera camera;
  U bodies = 0, room = 0, pad[2]{};
  float per_texel[2]{}, per_light[2]{};
  light::LampRecord lamp[3]{};
};
static_assert(sizeof(SharesHead) == 96 + 3 * 64);
struct SharesPush {
  Address head = 0, shades = 0, others = 0, rest = 0, shares = 0, most = 0;
  U shares_room = 0, pad = 0;
  Address work = 0;
  Address light = 0, first = 0, k = 0, s = 0, more = 0, shade = 0, smooth = 0, sent = 0;
};
static_assert(sizeof(SharesPush) == shaders::push::shares::g::size);

Fragment plan_shares(const NodeShape& node) {
  constexpr U copy = gpu::kStageCopy;
  Fragment f;
  f.cpu = true;
  f.slots = {{"values", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"most"}, {"report", gpu::SlotKind::Bytes, gpu::Memory::Readback}};
  std::vector<UseTemplate> uses{use(SlotRef::own(Values), Read), use(SlotRef::own(Most), ReadWrite), use(out(Light), Write), use(out(Rest), Write), use(SlotRef::input(Shade, 0, StrandShadePicture), Read), use(SlotRef::input(Shade, 0, StrandShades), Read),
                                use(SlotRef::input(Strands, 0, StrandsLight), Read), use(SlotRef::input(Strands, 0, StrandsWorkOf), Read)};
  for (const U k : {view3d::SurfacesK, view3d::SurfacesS, view3d::SurfacesMore, view3d::SurfacesRest}) uses.push_back(use(SlotRef::input(Surfaces, 0, k), Read));
  if (!node.inputs[Shares].empty())
    for (const U k : {Light, Rest}) uses.push_back(use(SlotRef::input(Shares, 0, k), Read));
  PassTemplate mix{"strands.shares", gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
  mix.cost = Cost{Cost::Fs::fs(150'000'000'000), {}, {}};  // guessed
  f.passes = {{"strands.shares.clear", gpu::PassKind::Fill, 0, Axis::None, {use(SlotRef::own(Most), Write, copy)}, {}, {}}, std::move(mix),
              {"strands.shares.report", gpu::PassKind::Copy, 0, Axis::None, {use(SlotRef::own(Most), Read, copy), use(SlotRef::own(Report), Write, copy)}, {}, {}}};
  f.judged = {{"shares", {Report}}};
  f.capacities = {"rest"};
  return f;
}
Sizes sizes_shares(const SizeContext& c) {
  Sizes s;
  try {
    s.slots = {sizeof(SharesHead) + strands_of(c.frame).bodies.size() * sizeof(abi::ShareBody), 8, 8};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void upload_shares(const CpuContext& c) {
  const auto& context = regions::FrameContext::from(c.frame);
  const auto& d = *context.description;
  const FrameStrands& all = strands_of(c.frame);
  const Node& n = *c.nodes[0];
  const U step = n.params[ShareStep].u, width = context.width();
  const std::vector<U> lamps = view3d::share_nodes(*d.scene3).at(n.params[ShareNode].u);
  SharesHead h;
  h.camera = view3d::surface_camera(d.view->steps[std::min<std::size_t>(step, d.view->steps.size() - 1)], width, context.height(), (c.width - width) / 2);
  h.room = U(c.sizes.output_bytes[0][Rest] / 4);
  const auto extent = shade_extent(all.shades);
  h.per_texel[0] = 1.f / float(extent[0]), h.per_texel[1] = 1.f / float(extent[1]);
  const auto light = light_extent(all.volumes);
  h.per_light[0] = 1.f / float(light[0]), h.per_light[1] = 1.f / float(light[1]);
  std::byte* to = c.stream[Values].data();
  for (U b = 0; b < all.bodies.size(); ++b) {
    const auto& from = all.bodies[b];
    abi::ShareBody body{};
    const auto& own = from.own[std::min<std::size_t>(step, from.own.size() - 1)];
    std::memcpy(body.own, own.data(), sizeof body.own);
    bool any = false;
    for (U j = 0; j < lamps.size() && j < 3; ++j) {
      const auto at = std::ranges::find(all.lamps, lamps[j]);
      const U k = U(at - all.lamps.begin());
      if (at != all.lamps.end() && from.shade[k]) body.lamp[j] = 1 + k, body.which[j] = from.shade[k] - 1, body.light[j] = from.body.volumes + 2 * U(std::popcount(from.body.lamps & ((1u << k) - 1))), h.lamp[j] = all.head.lamp[k], any = true;
    }
    body.body = b;
    if (any) std::memcpy(to + sizeof h + h.bodies++ * sizeof body, &body, sizeof body);
  }
  std::memcpy(to, &h, sizeof h);
}
void record_shares(RecordContext& c) {
  if (c.template_index == Clear) return void(c.list.fill(c.pass, 0, 8, 0));
  if (c.template_index == Say) return void(c.list.copy(c.pass, 0, 0, 8));
  auto* e = c.open();
  if (!e) return;
  const auto address = [&](SlotRef s) { return c.names(s) ? c.address(*e, s) : 0; };
  const auto handle = [&](SlotRef s) { return c.names(s) ? c.handle(*e, s) : 0; };
  const auto seen = [&](U k) { return SlotRef::input(Surfaces, 0, k); };
  SharesPush p;
  p.head = address(SlotRef::own(Values)), p.shades = address(SlotRef::input(Shade, 0, StrandShades)), p.others = address(seen(view3d::SurfacesRest)), p.rest = address(out(Rest));
  p.shares = address(SlotRef::input(Shares, 0, Rest)), p.most = address(SlotRef::own(Most)), p.light = handle(out(Light)), p.first = handle(SlotRef::input(Shares, 0, Light));
  p.k = handle(seen(view3d::SurfacesK)), p.s = handle(seen(view3d::SurfacesS)), p.more = handle(seen(view3d::SurfacesMore));
  p.shade = handle(SlotRef::input(Shade, 0, StrandShadePicture)), p.smooth = c.device.samplerHandle({});
  p.work = address(SlotRef::input(Strands, 0, StrandsWorkOf)), p.sent = handle(SlotRef::input(Strands, 0, StrandsLight));
  p.shares_room = records_of(c, SlotRef::input(Shares, 0, Rest), 4);
  e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (c.height + 7) / 8);
  e->end();
}
}  // namespace

bool throws_shade(const scene::FrameDescription& d) {
  if (!d.scene3 || view3d::many_lamps(*d.scene3) || std::ranges::none_of(d.scene3->lines, [](const scene::Lines& l) { return l.strand && l.casts_shadows; })) return false;
  const auto all = FrameStrands::of(d, 16, 16);
  return all && all->shades;
}
NodeRef add_shade(GraphBuilder& b, const scene::FrameDescription& d, U width, U height) {
  const auto all = FrameStrands::of(d, width, height);
  std::vector<graph::Input> bodies;
  for (const auto& body : all->bodies) bodies.push_back(graph::Input::of(add_body(b, d.scene3->lines[body.line])));
  const auto extent = shade_extent(all->shades);
  // It is the same from wherever it is looked at: by where the lamps and the bodies stand alone.
  std::vector<std::uint8_t> says;
  const auto say = [&](const void* from, std::size_t bytes) { says.insert(says.end(), static_cast<const std::uint8_t*>(from), static_cast<const std::uint8_t*>(from) + bytes); };
  for (U k = 0; k < all->head.lamps; ++k) say(&all->head.lamp[k], offsetof(light::LampRecord, light));
  for (const auto& body : all->bodies) say(body.body.scene, sizeof body.body.scene), say(&body.body.scale, 4), say(body.shade.data(), sizeof body.shade);
  return b.add(kStrandShade, {Value::of(ir::blake3(says)), Value::u32(extent[0]), Value::u32(extent[1])}, {bodies});
}
std::vector<NodeRef> add_shares(GraphBuilder& b, const scene::FrameDescription& d, NodeRef surfaces, std::span<const NodeRef> shares, NodeRef shade, NodeRef strands, U step) {
  std::vector<NodeRef> out;
  const std::size_t nodes = view3d::share_nodes(*d.scene3).size();
  if (!shares.empty() && shares.size() != nodes) throw std::invalid_argument("strands: the shares of other lamps than the frame's");
  for (std::size_t k = 0; k < nodes; ++k) {
    std::vector<graph::Input> others;
    if (!shares.empty()) others.push_back(graph::Input::of(shares[k]));
    out.push_back(b.add(kStrandShares, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(U(k)), Value::u32(step)}, {{graph::Input::of(surfaces)}, others, {graph::Input::of(shade)}, {graph::Input::of(strands)}}));
  }
  return out;
}

void register_strands_shade(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_strands_shade: " + error); };
  Component picture, shades;
  picture.name = "picture", picture.format = gpu::Format::R16Float, picture.usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  shades.name = "shades", shades.kind = gpu::SlotKind::Bytes, shades.record_bytes = abi::kShadeBytes;
  require(r.add_form({kStrandShadeForm, {picture, shades}, ""}, &error));
  PortDecl bodies, surfaces, shares, shade, strands;
  bodies.name = "bodies", bodies.list = true;
  surfaces.name = "surfaces", shares.name = "shares", shares.list = true, shade.name = "shade", strands.name = "strands";
  NodeKind of = frame_kind(kStrandShade, {bodies}, {{"lamps", ParamType::Hash}, {"width", ParamType::U32}, {"height", ParamType::U32}});
  of.reuse = Reuse::Shared;
  of.output = [](const TypeArgs& a) {
    ProductType t{Domain::Data, Structure::PerPixel, graph::Coverage::None, {}};
    t.raster.grid = Grid::extent(a.params[1].u, a.params[2].u);
    return t;
  };
  require(r.add_kind(std::move(of), &error));
  NodeKind in = frame_kind(kStrandShares, {surfaces, shares, shade, strands}, {{"view", ParamType::Hash}, {"scene3", ParamType::Hash}, {"node", ParamType::U32}, {"step", ParamType::U32}});
  in.output = as_port(Surfaces);
  require(r.add_kind(std::move(in), &error));
  Implementation s, m;
  s.kind = s.id = s.group = kStrandShade, m.kind = m.id = m.group = kStrandShares;
  s.classes = m.classes = {gpu::DeviceClass::VulkanCore};
  s.forms = {kStrandShadeForm, "", {{kBodyForm}}}, m.forms = {view3d::kLampSharesForm, "", {{view3d::kSurfacesForm, view3d::kDrawnForm}, {view3d::kLampSharesForm}, {kStrandShadeForm}, {kStrandsForm}}};
  const auto makes = shaders::shade(), mixes = shaders::shares();
  s.exec.modules = {makes}, m.exec.modules = {mixes};
  s.exec.pipelines = {gpu::ComputePipelineDesc{makes, "csAim", "strands.shade.aim"}, gpu::ComputePipelineDesc{makes, "csShade", "strands.shade"}}, m.exec.pipelines = {gpu::ComputePipelineDesc{mixes, "csShares", "strands.shares"}};
  s.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) { return plan_shade(n.front()); }, m.exec.plan = [](std::span<const NodeShape> n, const PlanContext&) { return plan_shares(n.front()); };
  s.exec.sizes = sizes_shade, s.exec.record = record_shade;
  s.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Address>>{{0, strands_of(c.frame).bodies.size() * abi::kLamps * abi::kShadeBytes}}; };
  s.exec.cpu = [](const CpuContext& c) { std::memcpy(c.stream[Input].data(), &strands_of(c.frame).head, sizeof(abi::StrandsHead)); };
  m.exec.sizes = sizes_shares, m.exec.record = record_shares, m.exec.cpu = upload_shares, m.exec.judge = judge_rest;
  m.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<Address>>{{0, rest_room(c) * 4}}; };
  require(r.add_implementation(std::move(s), &error) && r.add_implementation(std::move(m), &error));
  for (const char* id : {kStrandShade, kStrandShares}) require(r.prefer(id, gpu::DeviceClass::VulkanCore, {id}, &error));
}

}  // namespace palladion::render::strands
