// engine.lines.halo and engine.lines.halo.asks (lines_halo.h). shaders/view3d/lines_halo.slang and lines_halo_asks.slang have the kernels.
#include "palladion/render/view3d/lines_halo.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/lines.h"
#include "palladion/render/view3d/solids.h"
#include "palladion/shaders/pld_view3d_shaders.h"
#include "shutter_step.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using shutter_step::Address;
using shutter_step::Named;
using shutter_step::U;
using enum gpu::Access;

enum Param : U { View, Scene, Shown, Width, Height, Across, Down };
enum Slot : U { Grid_, Given, Order, Splats, Args, Light, Where, LightAcross, WhereAcross, Report };
enum Pass : U { Begin, Count, Counted, Begins, Set, Draw, BlurAcross, BlurDown, Gather, Keep };
enum Pipeline : U { CsSplats, CsCounted, CsBegins, CsBlur, CsGather, DrawSplat };
constexpr U kFold = 32768, kLanes = 64, kBlock = 1024;  // lines_halo.slang's

struct HaloGrid {
  HaloShape::Level of[HaloShape::kLevels];
  U levels, shown, room, pad;
  float focal, pad1;
  float per_cell[2];
};
static_assert(sizeof(HaloShape::Level) == 32 && sizeof(HaloGrid) == 32 * HaloShape::kLevels + 32);
struct HaloArgs {
  U vertices = 6, splats = 0, first = 0, first_splat = 0;
  U room = 0, pad[3]{};  // for the report alone
};
constexpr Address kSplatBytes = 80;  // HaloSplat
struct HaloPush {
  Address head = 0, grid = 0, splats = 0, args = 0, begins = 0;
  U along = 0, pad = 0;
  Address light = 0, where = 0, from_light = 0, from_where = 0, between = 0;
};
struct AsksPush {
  Address solids = 0, asked = 0;
  U size[2]{};
  abi::HaloAt at;
};
static_assert(sizeof(HaloPush) == shaders::push::lines_halo::g::size && sizeof(AsksPush) == shaders::push::lines_halo_asks::g::size && sizeof(HaloPush) <= gpu::kPushBytes);
constexpr U over(Address n, U each) { return U((n + each - 1) / each); }

bool glows(const scene::Lines& l, bool shown) { return l.glow != schema::LineGlow::None && (l.domain == schema::RadiometricDomain::DisplayReferred) == shown; }

const ViewLines& lines_of(const void* frame) {
  const auto& all = regions::FrameContext::from(frame).producers;
  const auto& l = all.whole_lines ? all.whole_lines : all.lines;
  if (!l || l->head.steps != 1) throw std::invalid_argument("the frame context holds no lines of its whole shutter (view3d::ViewLines)");
  return *l;
}
HaloShape shape_of(const void* frame, const Node& n) {
  const auto& f = regions::FrameContext::from(frame);
  const auto shape = halo_shape(*f.description, n.params[Width].u, n.params[Height].u, n.params[Shown].u != 0);
  if (!shape) throw std::invalid_argument("no line of the frame glows");
  return *shape;
}

UseTemplate use(SlotRef s, gpu::Access a, U stage = gpu::kStageCompute) { return {s, a, stage}; }
UseTemplate own(U s, gpu::Access a, U stage = gpu::kStageCompute) { return use(SlotRef::own(s), a, stage); }
SlotRef out(U component) { return SlotRef::output(graph::Port::Main, component); }
Cost cost(const char* count, Address fs) { return Cost{Cost::Fs::fs(8'000'000'000ull), {}, {{count, Cost::Fs::fs(fs)}}}; }

Fragment plan(const NodeShape&) {
  using enum gpu::SlotKind;
  using enum gpu::Memory;
  using gpu::Format;
  constexpr U copy = gpu::kStageCopy, cs = gpu::kStageCompute, vs = gpu::kStageVertex, fr = gpu::kStageFragment, target = gpu::kStageColorTarget;
  constexpr U read = gpu::kTexSampled | gpu::kTexStorage;
  Fragment f;
  f.cpu = true;
  f.slots = {{"grids", Bytes, Stream}, {"given", Bytes, Stream}, {"begins"}, {"splats"}, {"splats to draw"},
             {"light", Texture, Scratch, Format::RGBA16Float, read | gpu::kTexColorTarget}, {"where", Texture, Scratch, Format::RGBA32Float, read | gpu::kTexColorTarget},
             {"light across", Texture, Scratch, Format::RGBA16Float, read}, {"where across", Texture, Scratch, Format::RGBA32Float, read}, {"report", Bytes, Readback}};
  const auto compute = [&](const char* name, std::vector<UseTemplate> uses, const char* count, Address fs) {
    PassTemplate p{name, gpu::PassKind::Compute, 0, Axis::None, std::move(uses), {}, {}};
    p.uses.push_back(own(Grid_, Read));
    p.cost = cost(count, fs);
    return p;
  };
  // Provisional, all of these.
  PassTemplate draw{"lines.halo.draw", gpu::PassKind::Render, 0, Axis::None,
                    {own(Light, Write, target), own(Where, Write, target), own(Grid_, Read, vs | fr), own(Splats, Read, vs), own(Args, Read, gpu::kStageIndirect)}, {}, {}};
  draw.cost = cost("pieces", 100'000'000);
  f.passes = {{"lines.halo.begin", gpu::PassKind::Copy, 0, Axis::None, {own(Given, Read, copy), own(Args, Write, copy)}, {}, {}},
              compute("lines.halo.count", {use(SlotRef::input(0, 0), Read), own(Order, Write)}, "pieces", 10'000'000),
              compute("lines.halo.counted", {use(SlotRef::input(0, 0), Read), own(Order, ReadWrite)}, "pieces", 100'000),
              compute("lines.halo.begins", {use(SlotRef::input(0, 0), Read), own(Order, ReadWrite), own(Args, ReadWrite)}, "pieces", 10'000),
              compute("lines.halo.set", {use(SlotRef::input(0, 0), Read), own(Order, Read), own(Splats, Write)}, "pieces", 10'000'000),
              std::move(draw),
              compute("lines.halo.across", {own(LightAcross, Write), own(WhereAcross, Write), own(Light, Read), own(Where, Read)}, "cells", 200'000),
              compute("lines.halo.down", {own(Light, Write), own(Where, Write), own(LightAcross, Read), own(WhereAcross, Read)}, "cells", 200'000),
              compute("lines.halo.gather", {use(out(HaloLight), Write), use(out(HaloWhere), Write), own(Light, Read), own(Where, Read)}, "cells", 200'000),
              {"lines.halo.report", gpu::PassKind::Copy, 0, Axis::None, {own(Args, Read, copy), own(Report, Write, copy)}, {}, {}}};
  (void)cs;
  f.judged = {{"halo", {Report}}};
  f.capacities = {"splats"};
  return f;
}

// What there is room for: as much as earlier frames needed, or at first what lines at rest do and some that go.
constexpr U kMostSplats = 1u << 26;
U room_of(const SizeContext& c) { return U(std::clamp<Address>(c.learned[0].value_or(3 * Address(lines_of(c.frame).head.points) + 1024), 1, kMostSplats)); }

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Node& n = *c.nodes.front();
    const auto& f = regions::FrameContext::from(c.frame);
    if (f.description->view->hash != n.params[View].hash || f.description->scene3->hash != n.params[Scene].hash) return s.error = "the light round a frame's lines has another frame's data", s;
    const HaloShape shape = shape_of(c.frame, n);
    if (shape.of[0].size[0] != n.params[Across].u || shape.of[0].size[1] != n.params[Down].u) return s.error = "the light round a frame's lines: the grid is another one than its node says", s;
    const Address splats = kSplatBytes * room_of(c), cells = Address(shape.width) * shape.height;
    if (c.slot_bytes_limit && splats > c.slot_bytes_limit) return s.error = "the light round the lines of a frame needs " + std::to_string(splats) + " bytes as one buffer; the device binds at most " + std::to_string(c.slot_bytes_limit), s;
    const U points = lines_of(c.frame).head.points;
    if (points > kBlock * kBlock) return s.error = "the light round a frame's lines: " + std::to_string(points) + " points are more than a frame's lines may have", s;
    s.slots = {sizeof(HaloGrid), sizeof(HaloArgs), 4 * (Address(kBlock) + points), splats, sizeof(HaloArgs), 0, 0, 0, 0, sizeof(HaloArgs)};
    const std::array<U, 2> none{0, 0}, all{shape.width, shape.height};
    s.extents = {none, none, none, none, none, all, all, all, all, none};
    s.counts = {{"pieces", points, std::nullopt}, {"cells", cells, std::nullopt}};
  } catch (const std::exception& e) {
    s.error = e.what();
  }
  return s;
}
void upload(const CpuContext& c) {
  const Node& n = *c.nodes.front();
  const HaloShape shape = shape_of(c.frame, n);
  const ViewLines& lines = lines_of(c.frame);
  HaloGrid g{};
  std::ranges::copy(shape.of, g.of);
  g.levels = shape.levels, g.shown = n.params[Shown].u, g.room = U(c.sizes.slots[Splats] / kSplatBytes);
  g.focal = lines.cameras[lines.head.given / 2].focal;
  g.per_cell[0] = 1.f / float(shape.width), g.per_cell[1] = 1.f / float(shape.height);
  std::memcpy(c.stream[Grid_].data(), &g, sizeof g);
  HaloArgs a;
  a.room = g.room;
  std::memcpy(c.stream[Given].data(), &a, sizeof a);
}
Judgement judge(U, std::span<const std::span<const std::byte>> words) {
  Judgement j;
  HaloArgs a;
  if (!words.empty() && words[0].size() >= sizeof a) std::memcpy(&a, words[0].data(), sizeof a);
  if (!a.room) j.exceeded("invalid report of the light round a frame's lines", 0, 1);
  else if (a.splats > kMostSplats) j.overflowed(0, kUnmeetableDemand);
  else a.splats > a.room ? j.overflowed(0, a.splats) : j.needed(0, a.splats);
  return j;
}
void record(RecordContext& c) {
  if (c.template_index == Begin || c.template_index == Keep) {
    c.list.copy(c.pass, 0, 0, sizeof(HaloArgs));
    return;
  }
  const HaloShape shape = shape_of(c.frame, *c.nodes.front());
  gpu::PassEncoder* e = nullptr;
  if (c.template_index == Draw) {
    const gpu::Attachment targets[] = {{.use = 0}, {.use = 1}};
    e = c.list.render(c.pass, targets, {});
  } else e = c.open();
  if (!e) return;
  const Named by{c, e};
  HaloPush p;
  p.grid = by.address(SlotRef::own(Grid_));
  switch (c.template_index) {
    case Count:
    case Set: {
      p.head = by.address(SlotRef::input(0, 0)), p.begins = by.address(SlotRef::own(Order)), p.along = c.template_index == Set;
      if (p.along) p.splats = by.address(SlotRef::own(Splats));
      const U groups = over(lines_of(c.frame).head.points, kLanes);
      e->dispatch(c.pipelines[CsSplats], &p, sizeof p, std::min(groups, kFold), over(groups, kFold));
      break;
    }
    case Counted:
    case Begins:
      p.head = by.address(SlotRef::input(0, 0)), p.begins = by.address(SlotRef::own(Order));
      if (c.template_index == Begins) p.args = by.address(SlotRef::own(Args));
      e->dispatch(c.pipelines[c.template_index == Begins ? CsBegins : CsCounted], &p, sizeof p, c.template_index == Begins ? 1 : over(lines_of(c.frame).head.points, kBlock));
      break;
    case Draw:
      p.splats = by.address(SlotRef::own(Splats));
      e->drawIndirect(c.pipelines[DrawSplat], &p, sizeof p, by.use(SlotRef::own(Args)), 0);
      break;
    case BlurAcross:
    case BlurDown: {
      const bool down = c.template_index == BlurDown;
      p.along = down;
      p.light = by.handle(SlotRef::own(down ? Light : LightAcross)), p.where = by.handle(SlotRef::own(down ? Where : WhereAcross));
      p.from_light = by.handle(SlotRef::own(down ? LightAcross : Light)), p.from_where = by.handle(SlotRef::own(down ? WhereAcross : Where));
      e->dispatch(c.pipelines[CsBlur], &p, sizeof p, over(shape.width, 8), over(shape.height, 8));
      break;
    }
    case Gather:
      p.light = by.handle(out(HaloLight)), p.where = by.handle(out(HaloWhere)), p.from_light = by.handle(SlotRef::own(Light)), p.from_where = by.handle(SlotRef::own(Where));
      p.between = c.device.samplerHandle({});
      e->dispatch(c.pipelines[CsGather], &p, sizeof p, over(shape.of[0].size[0], 8), over(shape.of[0].size[1], 8));
      break;
    default: break;
  }
  e->end();
}

ParamDecl param(const char* name, ParamType type) {
  ParamDecl p;
  p.name = name, p.type = type;
  return p;
}
PortDecl port(const char* name, Structure of) {
  PortDecl p;
  p.name = name, p.structure = of;
  return p;
}
constexpr gpu::DeviceClass kClasses[] = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
}  // namespace

std::optional<HaloShape> halo_shape(const scene::FrameDescription& d, U width, U height, bool shown) {
  // The deviations of the two Gaussians that a glow's light is made of, of its size (lines_halo.slang).
  constexpr double kLine = .1977, kDot = .1792, kWide = 4, kCells = 1.25, kFinest = 2, kLeast = 1;
  if (!d.scene3) return {};
  double least = 1e30, most = 0;
  bool any = false, space = false;
  for (const scene::Lines& l : d.scene3->lines) {
    if (!glows(l, shown)) continue;
    any = true;
    if (l.in_space) space = true;
    else {
      const double s = double(l.glow_size) / d.view->frame_size[1] * height * (l.dots ? kDot : kLine);
      least = std::min(least, s), most = std::max(most, kWide * s);
    }
  }
  if (!any) return {};
  const double fine = std::max(kFinest * height / 1080., kLeast);
  double cell = space ? fine : std::max(fine, least / kCells);
  // No picture is so small that its grid need have fewer cells than this.
  cell = std::min(cell, std::max(1., std::max(width, height) / 8.));
  HaloShape out;
  const double levels = space ? HaloShape::kLevels : 1 + std::floor(std::log2(std::max(most / (kCells * cell), 1.)) + 1e-3);
  U below = 0;
  for (U k = 0; k < std::min(U(levels), HaloShape::kLevels) && (k == 0 || cell * (1u << k) <= std::max(width, height) / 4.); ++k) {
    auto& l = out.of[k];
    const double its = cell * (1u << k);
    l.cell = float(its), l.from[0] = l.from[1] = float(-double(HaloShape::kMargin) * its);
    l.size[0] = U(std::ceil(width / its)) + 2 * HaloShape::kMargin, l.size[1] = U(std::ceil(height / its)) + 2 * HaloShape::kMargin;
    // What makes a splat as wide as a grid is meant for, less what its being read adds: once by the reader, and before that by the finest grid.
    l.blur = float(std::sqrt(1.5625 - .36 - (k ? 1. / 3 : 0.) - 1. / 3 / double(1u << (2 * k))));
    if (k) l.at[0] = out.of[0].size[0], l.at[1] = below, below += l.size[1];
    out.levels = k + 1;
    out.width = std::max(out.width, l.at[0] + l.size[0]), out.height = std::max(out.height, l.at[1] + l.size[1]);
  }
  return out;
}

abi::HaloAt halo_at(const HaloShape& s, U margin) {
  const auto& l = s.of[0];
  abi::HaloAt at;
  at.per_pixel = 1.f / l.cell;
  for (std::size_t k = 0; k < 2; ++k) at.from[k] = l.from[k] + float(margin), at.per_cell[k] = 1.f / float(l.size[k]);
  return at;
}

NodeRef add_halo(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, bool shown) {
  const auto shape = halo_shape(d, width, height, shown);
  if (!shape) throw std::invalid_argument("no line of the frame glows");
  return b.add(kLinesHalo, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(shown), Value::u32(width), Value::u32(height), Value::u32(shape->of[0].size[0]), Value::u32(shape->of[0].size[1])},
               {{Input::of(add_lines(b, d, width, height, 0, true))}});
}
NodeRef add_halo_asks(GraphBuilder& b, const scene::FrameDescription& d, U width, U height, bool shown, NodeRef halo, const Input& solids) {
  return b.add(kHaloAsks, {Value::of(d.view->hash), Value::of(d.scene3->hash), Value::u32(shown), Value::u32(width), Value::u32(height)}, {{Input::of(halo)}, {solids}});
}

void ensure_halo_form(Registry& r) {
  if (r.form(kLineHaloForm)) return;
  constexpr U usage = gpu::kTexSampled | gpu::kTexStorage | gpu::kTexCopySrc;
  std::string error;
  if (!r.add_form({kLineHaloForm, {{"light", gpu::SlotKind::Texture, gpu::Format::RGBA16Float, usage}, {"where", gpu::SlotKind::Texture, gpu::Format::RGBA32Float, usage}}, ""}, &error)) throw std::logic_error("lines' halo: " + error);
}
void register_halo_asks_form(Registry& r) {
  std::string error;
  if (!r.add_form({kHaloAsksForm, {Component{"asked", gpu::SlotKind::Bytes, gpu::Format::Undefined, 0, 4, gpu::Memory::Scratch, ""}}, ""}, &error)) throw std::logic_error("lines' halo: " + error);
}

void register_lines_halo(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_lines_halo: " + error); };
  if (!r.kind(kLines)) throw std::logic_error("register_lines_halo: after register_lines");
  ensure_halo_form(r);
  NodeKind k;
  k.id = kLinesHalo, k.stage = Stage::Data, k.reuse = Reuse::Frame;
  k.inputs = {port("lines", Structure::Records)};
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("shown", ParamType::U32), param("width", ParamType::U32), param("height", ParamType::U32), param("across", ParamType::U32), param("down", ParamType::U32)};
  k.output = [](const TypeArgs& a) {
    Raster cells;
    cells.grid = Grid::extent(a.params[Across].u, a.params[Down].u);
    return ProductType{Domain::Data, Structure::PerPixel, graph::Coverage::None, cells};
  };
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = i.id = i.group = kLinesHalo;
  i.classes.assign(std::begin(kClasses), std::end(kClasses));
  i.forms = {kLineHaloForm, "", {{kLinesForm}}};
  const auto module = shaders::lines_halo();
  i.exec.modules = {module, shaders::lines_halo_splats()};
  for (const char* entry : {"csSplats", "csCounted", "csBegins", "csBlur", "csGather"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, entry, std::string("lines.halo.") + entry});
  gpu::RenderPipelineDesc splat;
  splat.module = i.exec.modules[1], splat.vertex = "vsSplat", splat.fragment = "fsSplat", splat.label = "lines.halo.splat";
  for (const auto format : {gpu::Format::RGBA16Float, gpu::Format::RGBA32Float}) splat.colors.push_back({format, true, gpu::BlendFactor::One, gpu::BlendFactor::One});
  i.exec.pipelines.push_back(std::move(splat));
  i.exec.plan = [](std::span<const NodeShape> nodes, const PlanContext&) { return plan(nodes.front()); };
  i.exec.sizes = sizes, i.exec.cpu = upload, i.exec.record = record, i.exec.judge = judge;
  require(r.add_implementation(std::move(i), &error));
  for (const auto cls : kClasses) require(r.prefer(kLinesHalo, cls, {kLinesHalo}, &error));
}

void register_halo_asks(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) { if (!ok) throw std::logic_error("register_halo_asks: " + error); };
  ensure_halo_form(r);
  NodeKind k;
  k.id = kHaloAsks, k.stage = Stage::Data, k.reuse = Reuse::Frame;
  k.inputs = {port("halo", Structure::PerPixel), port("solids", Structure::Records)};
  k.params = {param("view", ParamType::Hash), param("scene3", ParamType::Hash), param("shown", ParamType::U32), param("width", ParamType::U32), param("height", ParamType::U32)};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  require(r.add_kind(std::move(k), &error));
  Implementation i;
  i.kind = i.id = i.group = kHaloAsks;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kHaloAsksForm, "", {{kLineHaloForm}, {kSolidTilesForm}}};
  const auto module = shaders::lines_halo_asks();
  i.exec.modules = {module}, i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csAsks", "lines.halo.asks"}};
  i.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {{"lines.halo.asks", gpu::PassKind::Compute, 0, Axis::None, {use(SlotRef::input(0, 0, HaloLight), Read), use(SlotRef::input(0, 0, HaloWhere), Read), use(SlotRef::input(1, 0, SolidTilesOf), Read), use(out(0), Write)}, {}, {}}};
    f.passes[0].cost = cost("tiles", 5'000'000);
    return f;
  };
  i.exec.outputs = [](const SizeContext& c) {
    const auto [across, down] = solid_tiles(c.nodes.front()->params[Width].u, c.nodes.front()->params[Height].u);
    return std::vector<std::vector<Address>>{{4 * Address(across) * down}};
  };
  i.exec.sizes = [](const SizeContext& c) {
    const auto [across, down] = solid_tiles(c.nodes.front()->params[Width].u, c.nodes.front()->params[Height].u);
    Sizes s;
    s.counts = {{"tiles", Address(across) * down, std::nullopt}};
    return s;
  };
  i.exec.record = [](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const Named by{c, e};
    const Node& n = *c.nodes.front();
    AsksPush p;
    p.at = halo_at(shape_of(c.frame, n));
    p.at.light = by.handle(SlotRef::input(0, 0, HaloLight)), p.at.where = by.handle(SlotRef::input(0, 0, HaloWhere)), p.at.between = c.device.samplerHandle({});
    p.solids = by.address(SlotRef::input(1, 0, SolidTilesOf)), p.asked = by.address(out(0));
    p.size[0] = n.params[Width].u, p.size[1] = n.params[Height].u;
    const auto [across, down] = solid_tiles(p.size[0], p.size[1]);
    e->dispatch(c.pipelines[0], &p, sizeof p, (across + 7) / 8, (down + 7) / 8);
    e->end();
  };
  require(r.add_implementation(std::move(i), &error));
  require(r.prefer(kHaloAsks, gpu::DeviceClass::VulkanCore, {kHaloAsks}, &error));
}

}  // namespace palladion::render::view3d
