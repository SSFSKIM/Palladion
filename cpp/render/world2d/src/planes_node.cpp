// engine.planes2d: the picture of all that lies in one plane (planes2d.slang).
#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "node_parts.h"
#include "palladion/render/world2d/node.h"
#include "palladion/shaders/pld_world2d_shaders.h"

namespace palladion::render::world2d {
namespace {

using namespace graph;
using namespace parts;
using U = std::uint32_t;

struct Push {
  std::uint64_t sheets = 0, cards = 0, plane = 0;
  U count = 0, across = 0, down = 0, coloured = 0, columns = 0;
  float far[3]{};
  U levels = 0, pad = 0;
  std::uint64_t light = 0;  // engine.planes2d.lit's alone
};
using Layout = shaders::push::planes2d::g;
constexpr std::uint32_t kPlain = offsetof(Push, light);
static_assert(kPlain == Layout::size && sizeof(Push) == shaders::push::planes2d_lit::g::size && offsetof(Push, light) == shaders::push::planes2d_lit::g::offset::light && offsetof(Push, columns) == Layout::offset::columns && offsetof(Push, far) == Layout::offset::farX);

const PlanePicture& picture_of(const void* frame, std::span<const Node* const> nodes) {
  const auto& all = world_of(frame).planes.pictures;
  const auto at = std::ranges::find(all, nodes.front()->params[0].hash, &PlanePicture::name);
  if (at == all.end()) throw std::invalid_argument("world2d: the frame has no such plane");
  return *at;
}

/// Cells of the levels past the fourth.
std::uint64_t halved(const PlanePicture& p) { return p.levels > 4 ? PlanePicture::cells(p.tiles, p.levels) - PlanePicture::cells(p.tiles, 4) : 0; }

Fragment plan(std::span<const NodeShape> shapes, const PlanContext&) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"sheets", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = kPlanePass;
  Cost c;  // guesses
  c.fixed = Cost::Fs::fs(8'000'000'000);
  c.counts = {{"plane_sheet_tiles", Cost::Fs::fs(10'000'000)}};
  p.cost = c;
  p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::input(0), Read, gpu::kStageCompute}, {SlotRef::output(), Write, gpu::kStageCompute}};
  if (shapes.front().inputs.size() > 1) p.uses.push_back({SlotRef::input(1), Read, gpu::kStageCompute});
  f.passes.push_back(p);
  p.name = kHalvePass, p.cost->counts = {{"plane_halved", Cost::Fs::fs(3'000'000)}};
  p.uses = {{SlotRef::output(), ReadWrite, gpu::kStageCompute}};
  f.passes.push_back(std::move(p));
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const PlanePicture& p = picture_of(c.frame, c.nodes);
    s.slots = {4 * p.sheets.size()};
    s.counts = {{"plane_sheet_tiles", std::uint64_t(p.tiles[0]) * p.tiles[1] * p.count(), {}}, {"plane_halved", std::max<std::uint64_t>(halved(p), 1), {}}};
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "world2d: a plane could not be laid out";
  }
  return s;
}
void record(RecordContext& c) {
  const PlanePicture& of = picture_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const U groups = of.tiles[0] * of.tiles[1], rows = (groups - 1) / 65535 + 1;
  Push p;
  const bool halves = c.template_index == 1;
  if (!halves) p.sheets = e->address(c.uses[0][0]), p.cards = e->address(c.uses[1][0]);
  p.plane = e->address(c.uses[halves ? 0 : 2][0]), p.levels = of.levels;
  p.count = of.count(), p.across = of.tiles[0], p.down = of.tiles[1], p.coloured = of.coloured, p.columns = (groups - 1) / rows + 1;
  p.far[0] = float(of.far[0]), p.far[1] = float(of.far[1]);
  p.far[2] = float(of.far[2] + 16. * (of.far[0] * of.first[0] + of.far[1] * of.first[1]));
  const bool lit = c.nodes.front()->inputs.size() > 1;
  if (lit && !halves) p.light = e->address(c.uses[3][0]);
  const U bytes = lit ? U(sizeof p) : kPlain;
  if (!halves) e->dispatch(c.pipelines[0], &p, bytes, p.columns, rows);
  else if (halved(of)) e->dispatch(c.pipelines[1], &p, bytes, U((halved(of) + 63) / 64), 1);
  e->end();
}

// ---- engine.lens2d.plane

struct LensPush {
  std::uint64_t from = 0, to = 0;
  std::int32_t corner[2]{};
  U tiles[2]{}, shown[2]{};
  U levels = 0, coloured = 0;
  float disc[3]{}, widest = 0;
  U columns = 0, begin = 0, count = 0, pad = 0;
};
using LensLayout = shaders::push::lens_plane::g;
static_assert(sizeof(LensPush) == LensLayout::size && offsetof(LensPush, disc) == LensLayout::offset::disc && offsetof(LensPush, columns) == LensLayout::offset::columns);

Fragment lens_plan(std::span<const NodeShape>, const PlanContext&) {
  using enum gpu::Access;
  Fragment f;
  PassTemplate p;
  p.name = kLensPlanePass;
  p.cut = CutAxis{"plane_lens_tiles", 1, std::nullopt};
  Cost c;  // guesses
  c.fixed = Cost::Fs::fs(8'000'000'000);
  c.counts = {{"plane_lens_tiles", Cost::Fs::fs(120'000'000)}};
  p.cost = c;
  p.uses = {{SlotRef::input(0), Read, gpu::kStageCompute}, {SlotRef::output(), Write, gpu::kStageCompute}};
  f.passes.push_back(std::move(p));
  return f;
}
void lens_record(RecordContext& c) {
  const PlanePicture& of = picture_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  LensPush p;
  p.from = e->address(c.uses[0][0]), p.to = e->address(c.uses[1][0]);
  for (std::size_t i = 0; i < 2; ++i) p.corner[i] = of.shown_first[i] - of.first[i], p.tiles[i] = of.tiles[i], p.shown[i] = of.shown_tiles[i], p.disc[i] = float(of.disc[i]);
  p.disc[2] = float(of.disc[2] + 16. * (of.disc[0] * of.shown_first[0] + of.disc[1] * of.shown_first[1]));
  p.widest = float(of.widest), p.levels = of.levels, p.coloured = of.coloured;
  p.begin = U(c.chunk.begin), p.count = U(c.chunk.end - c.chunk.begin);
  if (p.count) {
    const U rows = (p.count - 1) / 65535 + 1;
    p.columns = (p.count - 1) / rows + 1;
    e->dispatch(c.pipelines[0], &p, sizeof p, p.columns, rows);
  }
  e->end();
}

}  // namespace

Params plane_params(const PlanePicture& p) { return {Value::of(p.name)}; }

namespace {
NodeKind planes_kind(bool lit) {
  NodeKind k;
  k.id = lit ? kPlanes2dLit : kPlanes2d, k.stage = Stage::Data;
  PortDecl cards;
  cards.name = "cards", cards.domain = Domain::Data, cards.structure = Structure::Records, cards.coverage = graph::Coverage::None;
  k.inputs = {cards};
  if (lit) k.inputs.push_back(light_port());
  ParamDecl name;
  name.name = "picture", name.type = ParamType::Hash;
  k.params = {name};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  return k;
}
Implementation planes_member(bool lit) {
  Implementation i;
  i.kind = lit ? kPlanes2dLit : kPlanes2d, i.id = i.group = kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kPlaneForm, "", {{coverage2d::kLayerForm}}};
  if (lit) i.forms.inputs.push_back({kLightForm});
  const auto module = lit ? shaders::planes2d_lit() : shaders::planes2d();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "plane", "world2d.plane"}, gpu::ComputePipelineDesc{module, "planeHalve", "world2d.planeHalve"}};
  i.exec.plan = plan;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{4 * picture_of(c.frame, c.nodes).words()}, {}}; };
  i.exec.sizes = sizes;
  i.exec.cpu = [](const CpuContext& c) {
    const auto& sheets = picture_of(c.frame, c.nodes).sheets;
    std::memcpy(c.stream[0].data(), sheets.data(), 4 * sheets.size());
  };
  i.exec.record = record;
  return i;
}
}  // namespace

void add_planes(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("world2d: " + error);
  };
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4;
  require(r.add_form({kPlaneForm, {words}, ""}, &error));

  NodeKind lens = planes_kind(false);
  lens.id = kLens2dPlane, lens.inputs[0].name = "plane";
  require(r.add_kind(planes_kind(false), &error));
  require(r.add_kind(std::move(lens), &error));

  Implementation l;
  l.kind = kLens2dPlane, l.id = l.group = kGroup;
  l.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}, l.forms = {kPlaneForm, "", {{kPlaneForm}}};
  const auto lens_module = shaders::lens_plane();
  l.exec.modules = {lens_module};
  l.exec.pipelines = {gpu::ComputePipelineDesc{lens_module, "lensPlane", "world2d.lensPlane"}};
  l.exec.plan = lens_plan;
  l.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{4 * picture_of(c.frame, c.nodes).shown_words()}, {}}; };
  l.exec.sizes = [](const SizeContext& c) {
    Sizes s;
    try {
      const PlanePicture& p = picture_of(c.frame, c.nodes);
      s.counts = {{"plane_lens_tiles", std::uint64_t(p.shown_tiles[0]) * p.shown_tiles[1], 1 + U(p.coloured)}};
    } catch (const std::exception& e) {
      s.error = *e.what() ? e.what() : "world2d: a plane's lens could not be laid out";
    }
    return s;
  };
  l.exec.record = lens_record;
  require(r.add_implementation(planes_member(false), &error));
  require(r.add_implementation(std::move(l), &error));
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    for (const char* kind : {kPlanes2d, kLens2dPlane}) require(r.prefer(kind, cls, {kGroup}, &error));
}

void add_lit_planes(Registry& r) {
  std::string error;
  bool ok = r.add_kind(planes_kind(true), &error) && r.add_implementation(planes_member(true), &error);
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) ok = ok && r.prefer(kPlanes2dLit, cls, {kGroup}, &error);
  if (!ok) throw std::logic_error("world2d: " + error);
}

}  // namespace palladion::render::world2d
