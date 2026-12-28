// engine.cover2d: how much light a drawing stops, for the shadows that it throws in a drawn world (cover2d.slang).
#include <cstring>
#include <stdexcept>

#include "node_parts.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/world2d/node.h"
#include "palladion/shaders/pld_world2d_shaders.h"

namespace palladion::render::world2d {
namespace {

using namespace graph;
using namespace parts;
using U = std::uint32_t;

constexpr char kCells[] = "cover_cells";

struct Push {
  std::uint64_t table = 0, products = 0, light = 0, copy = 0;
  float from[2]{}, step[2]{};
  U parts[2]{}, size[2]{}, reach[2]{};
  U adding = 0, disc = 0, tiles = 0;
  float most = 1;
  U tile = 0, width = 0, height = 0, reads = 0, copies = 0, lit = 0;
};
using Layout = shaders::push::cover2d::g;
static_assert(sizeof(Push) == Layout::size && offsetof(Push, from) == Layout::offset::from && offsetof(Push, tiles) == Layout::offset::tiles && offsetof(Push, tile) == Layout::offset::tile);

const Cover& cover_of(const void* frame, std::span<const Node* const> nodes) {
  const auto& l = world_of(frame).light;
  if (l)
    for (const Cover& c : l->covers)
      if (c.name == nodes.front()->params[0].hash) return c;
  throw std::invalid_argument("world2d: the frame has no such cover");
}
U levels(const Cover& c) { return std::max(c.logs[0], c.logs[1]) + 1; }

enum Slot : U { kTable, kProducts };
Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"products", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const std::uint64_t scale = pc.device_class == gpu::DeviceClass::AppleTile ? kAppleGuess : 1;
  Cost cost;  // guesses
  cost.fixed = Cost::Fs::fs(6'000'000'000 * scale);
  cost.counts = {{kCells, Cost::Fs::fs(60'000 * scale)}};
  const auto stage = gpu::kStageCompute;
  PassTemplate lay;
  lay.name = kCoverPasses[0], lay.cost = cost, lay.table = kProducts;
  lay.uses = {{SlotRef::own(kTable), Read, stage}, {SlotRef::output(), Write, stage}, {SlotRef::own(kProducts), Read, stage}};
  if (shapes.front().kind == kCover2dDrawn)
    for (const U part : {regions::OverlayPixels, regions::OverlayTiles}) lay.uses.push_back({SlotRef::input(0, 0, part), Read, stage});
  else
    for (std::size_t e = 0; e < shapes.front().inputs[0].size(); ++e) lay.uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, stage});
  PassTemplate halve;
  halve.name = kCoverPasses[1], halve.cost = cost, halve.repeat = Axis::Tile;
  halve.uses = {{SlotRef::output(), ReadWrite, stage}};
  f.passes = {std::move(lay), std::move(halve)};
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Cover& of = cover_of(c.frame, c.nodes);
    if (c.nodes.front()->inputs[0].size() != (of.drawn ? 1 : of.from.size())) throw std::invalid_argument("world2d: a cover's node reads another picture's parts");
    s.slots = {std::max<std::uint64_t>(16, 4 * of.table.size()), std::max<std::uint64_t>(16, 8 * of.from.size())};
    s.counts = {{kCells, std::uint64_t{1} << (of.logs[0] + of.logs[1]), {}}};
    s.tiles = levels(of) - 1;
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "world2d: a cover could not be laid out";
  }
  return s;
}

void record(RecordContext& c) {
  const Cover& of = cover_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  Push p;
  p.size[0] = 1u << of.logs[0], p.size[1] = 1u << of.logs[1], p.tiles = of.logs[0] | of.logs[1] << 16;
  U words;
  if (c.template_index == 0) {
    p.table = e->address(c.uses[0][0]), p.copy = e->address(c.uses[1][0]), p.products = write_products(c, *e, 3);
    for (U i = 0; i < 2; ++i) p.from[i] = float(double(of.corner[i]) - double(of.first[i])), p.step[i] = 1, p.parts[i] = of.parts[i], p.reach[i] = of.cells[i];
    if (of.drawn) p.tile = U(of.drawn->tile), p.width = of.drawn->width, p.height = of.drawn->height;
    words = (p.size[0] * p.size[1] + 1) / 2;
  } else {
    p.copy = e->address(c.uses[0][0]), p.reads = c.repetition + 1;
    const U level = c.repetition + 1;
    words = std::max(1u, p.size[0] >> level) * std::max(1u, p.size[1] >> level);  // one for each cell: a word of ends, and of two cells every other time
  }
  e->dispatch(c.pipelines[c.template_index], &p, sizeof p, std::min<U>((words + 63) / 64, 65535), 1);
  e->end();
}

}  // namespace

graph::Params cover_params(const Cover& c) { return {Value::of(c.name)}; }

graph::NodeKind cover_kind(const char* kind) {
  NodeKind k;
  k.id = kind, k.stage = Stage::Data;
  const bool drawn = k.id == kCover2dDrawn;
  PortDecl in;
  in.name = drawn ? "drawn" : "layers", in.domain = Domain::Data, in.structure = Structure::Records, in.coverage = graph::Coverage::None, in.list = in.optional = !drawn;
  k.inputs = {in};
  ParamDecl name;
  name.name = "cover", name.type = ParamType::Hash;
  k.params = {name};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = drawn ? Reuse::Frame : Reuse::Shared;
  return k;
}

Implementation cover_member(const char* kind) {
  Implementation i;
  i.kind = kind, i.id = i.group = kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kCoverForm, "", {{i.kind == kCover2dDrawn ? coverage2d::kLayersForm : coverage2d::kLayerForm}}};
  const auto module = shaders::cover2d();
  i.exec.modules = {module};
  for (const char* e : {"coverLay", "coverHalve"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "world2d." + std::string(e)});
  i.exec.plan = plan;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{4 * cover_of(c.frame, c.nodes).words()}, {}}; };
  i.exec.sizes = sizes;
  i.exec.cpu = [](const CpuContext& c) {
    const Cover& of = cover_of(c.frame, c.nodes);
    if (!of.table.empty()) std::memcpy(c.stream[kTable].data(), of.table.data(), 4 * of.table.size());
  };
  i.exec.record = record;
  return i;
}

}  // namespace palladion::render::world2d
