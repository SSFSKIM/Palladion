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
  std::uint64_t sheets = 0, cards = 0, plane = 0, kept = 0;
  U count = 0, across = 0, down = 0, coloured = 0, columns = 0;
  float far[3]{};
  U levels = 0, pad = 0;
};
using Layout = shaders::push::planes2d::g;
static_assert(sizeof(Push) == Layout::size && offsetof(Push, columns) == Layout::offset::columns && offsetof(Push, far) == Layout::offset::farX);

/// Its shape alone, which a node says before anything of it is laid out.
const PlanePicture& picture_of(const void* frame, std::span<const Node* const> nodes) {
  const FramePlanes& planes = world_of(frame).planes;
  if (nodes.front()->kind->id == kKept2d) {
    const auto at = std::ranges::find(planes.kept, nodes.front()->params[0].hash, [](const auto& k) -> const ir::Hash& { return k->name(); });
    if (at == planes.kept.end()) throw std::invalid_argument("world2d: the frame has no such part of a kept plane");
    return (*at)->shape();
  }
  const auto& all = planes.pictures;
  const auto at = std::ranges::find(all, nodes.front()->params[0].hash, &PlanePicture::name);
  if (at == all.end()) throw std::invalid_argument("world2d: the frame has no such plane");
  return *at;
}

/// And what it is made of.
const PlanePicture& sheets_of(const void* frame, std::span<const Node* const> nodes) {
  if (nodes.front()->kind->id != kKept2d) return picture_of(frame, nodes);
  const auto& kept = world_of(frame).planes.kept;
  return (*std::ranges::find(kept, nodes.front()->params[0].hash, [](const auto& k) -> const ir::Hash& { return k->name(); }))->picture(regions::FrameContext::from(frame).resources);
}

/// Cells of the levels past the fourth.
std::uint64_t halved(const PlanePicture& p) { return p.levels > 4 ? PlanePicture::cells(p.tiles, p.levels) - PlanePicture::cells(p.tiles, 4) : 0; }

Fragment plan(std::span<const NodeShape> shapes, const PlanContext&) {
  using enum gpu::Access;
  const auto& in = shapes.front().inputs;
  const bool kept = in.size() > 1 && !in[1].empty();
  Fragment f;
  f.cpu = true;
  f.slots = {{"sheets", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  PassTemplate p;
  p.name = kPlanePass;
  Cost c;  // guesses
  c.fixed = Cost::Fs::fs(8'000'000'000);
  c.counts = {{"plane_sheet_tiles", Cost::Fs::fs(10'000'000)}};
  if (kept) c.counts.push_back({"plane_kept_tiles", Cost::Fs::fs(60'000'000)});
  p.cost = c;
  p.uses = {{SlotRef::own(0), Read, gpu::kStageCompute}, {SlotRef::output(), Write, gpu::kStageCompute}};
  if (!in[0].empty()) p.uses.push_back({SlotRef::input(0), Read, gpu::kStageCompute});
  if (kept) {
    p.table = U(f.slots.size());
    f.slots.push_back({"kept", gpu::SlotKind::Bytes, gpu::Memory::Stream});
    p.uses.push_back({SlotRef::own(*p.table), Read, gpu::kStageCompute});
    for (std::size_t e = 0; e < in[1].size(); ++e) p.uses.push_back({SlotRef::input(1, std::int32_t(e)), Read, gpu::kStageCompute});
  }
  f.passes.push_back(p);
  p.table.reset();
  p.name = kHalvePass, p.cost->counts = {{"plane_halved", Cost::Fs::fs(3'000'000)}};
  p.uses = {{SlotRef::output(), ReadWrite, gpu::kStageCompute}};
  f.passes.push_back(std::move(p));
  return f;
}
Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const PlanePicture& p = sheets_of(c.frame, c.nodes);
    s.slots = {4 * (p.sheets.size() + p.keys.size())};
    s.counts = {{"plane_sheet_tiles", std::uint64_t(p.tiles[0]) * p.tiles[1] * p.count(), {}}, {"plane_halved", std::max<std::uint64_t>(halved(p), 1), {}}};
    if (!p.reads.empty()) {
      s.slots.push_back(8 * p.reads.size());
      std::uint64_t tiles = 0;
      for (std::size_t k = 0; k < p.sheets.size(); k += SHEET_WORDS)
        if (p.sheets[k + SHEET_FLAGS] & SHEET_IS_KEPT) tiles += std::uint64_t(p.sheets[k + SHEET_ACROSS]) * p.sheets[k + SHEET_ACROSS + 1];
      s.counts.push_back({"plane_kept_tiles", tiles, {}});
    }
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "world2d: a plane could not be laid out";
  }
  return s;
}
void record(RecordContext& c) {
  const PlanePicture& of = sheets_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const U groups = of.tiles[0] * of.tiles[1], rows = (groups - 1) / 65535 + 1;
  Push p;
  const bool halves = c.template_index == 1;
  if (!halves) {
    p.sheets = e->address(c.uses[0][0]);
    p.cards = of.cards ? e->address(c.uses[2][0]) : p.sheets;  // or none is read
    if (!of.reads.empty()) p.kept = write_products(c, *e, 3 + std::size_t(of.cards));
  }
  p.plane = e->address(c.uses[halves ? 0 : 1][0]), p.levels = of.levels;
  p.count = of.count(), p.across = of.tiles[0], p.down = of.tiles[1], p.coloured = of.coloured, p.columns = (groups - 1) / rows + 1;
  p.far[0] = float(of.far[0]), p.far[1] = float(of.far[1]);
  p.far[2] = float(of.far[2] + 16. * (of.far[0] * of.first[0] + of.far[1] * of.first[1]));
  if (!halves) e->dispatch(c.pipelines[of.reads.empty() ? 0 : 2], &p, sizeof p, p.columns, rows);
  else if (halved(of)) e->dispatch(c.pipelines[1], &p, sizeof p, U((halved(of) + 63) / 64), 1);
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

void add_planes(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("world2d: " + error);
  };
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4;
  for (const char* form : {kPlaneForm, kKeptForm}) require(r.add_form({form, {words}, ""}, &error));

  NodeKind k;
  k.id = kPlanes2d, k.stage = Stage::Data;
  PortDecl cards;
  cards.name = "cards", cards.domain = Domain::Data, cards.structure = Structure::Records, cards.coverage = graph::Coverage::None;
  k.inputs = {cards};
  ParamDecl name;
  name.name = "picture", name.type = ParamType::Hash;
  k.params = {name};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  NodeKind lens = k, kept = k;
  lens.id = kLens2dPlane, lens.inputs[0].name = "plane";
  kept.id = kKept2d, kept.reuse = Reuse::Shared;
  k.inputs[0].list = k.inputs[0].optional = true;  // none where all of it is kept
  PortDecl still = k.inputs[0];
  still.name = "kept";
  k.inputs.push_back(still);
  require(r.add_kind(std::move(k), &error));
  require(r.add_kind(std::move(kept), &error));
  require(r.add_kind(std::move(lens), &error));

  Implementation i;
  i.kind = kPlanes2d, i.id = i.group = kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kPlaneForm, "", {{coverage2d::kLayerForm}, {kKeptForm}}};
  const auto module = shaders::planes2d();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "plane", "world2d.plane"}, gpu::ComputePipelineDesc{module, "planeHalve", "world2d.planeHalve"}, gpu::ComputePipelineDesc{module, "planeKept", "world2d.planeKept"}};
  i.exec.plan = plan;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{4 * picture_of(c.frame, c.nodes).words()}, {}}; };
  i.exec.sizes = sizes;
  i.exec.cpu = [](const CpuContext& c) {
    const PlanePicture& p = sheets_of(c.frame, c.nodes);
    std::memcpy(c.stream[0].data(), p.sheets.data(), 4 * p.sheets.size());
    if (!p.keys.empty()) std::memcpy(c.stream[0].data() + 4 * p.sheets.size(), p.keys.data(), 4 * p.keys.size());
  };
  i.exec.record = record;
  Implementation of_kept = i;
  of_kept.kind = kKept2d, of_kept.forms.main = kKeptForm, of_kept.forms.inputs.pop_back();
  Implementation l;
  l.kind = kLens2dPlane, l.id = l.group = kGroup;
  l.classes = i.classes, l.forms = {kPlaneForm, "", {{kPlaneForm}}};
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
  require(r.add_implementation(std::move(i), &error));
  require(r.add_implementation(std::move(of_kept), &error));
  require(r.add_implementation(std::move(l), &error));
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    for (const char* kind : {kPlanes2d, kKept2d, kLens2dPlane}) require(r.prefer(kind, cls, {kGroup}, &error));
}

}  // namespace palladion::render::world2d
