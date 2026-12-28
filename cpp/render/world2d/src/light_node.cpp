// engine.world_light: the light of a frame's lamps on each of its layers and sheets that is lit (light2d.slang).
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

constexpr char kCorners[] = "light_corners", kTiles[] = "light_tiles", kCells[] = "light_cells";
enum Pass : U { kAtCorners, kOfTiles, kHowFine, kInside };

struct Push {
  std::uint64_t table = 0, light = 0, list = 0;
  U runs = 0, tiles = 0, corners = 0, columns = 0, first_cell = 0, cells = 0;
  std::uint64_t products = 0;
  U casters = 0, pad = 0;
};
using Layout = shaders::push::light2d::g;
static_assert(sizeof(Push) == Layout::size && offsetof(Push, columns) == Layout::offset::columns && offsetof(Push, cells) == Layout::offset::cells && offsetof(Push, products) == Layout::offset::products);

const FrameLight& light_of(const void* frame, std::span<const Node* const> nodes) {
  const auto& l = world_of(frame).light;
  if (!l || l->name != nodes.front()->params[0].hash) throw std::invalid_argument("world2d: the frame has no such light");
  return *l;
}

Fragment plan(std::span<const NodeShape> shapes, const PlanContext& pc) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"list"}, {"products", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const std::uint64_t scale = pc.device_class == gpu::DeviceClass::AppleTile ? kAppleGuess : 1;
  const auto stage = gpu::kStageCompute;
  const auto pass = [&](Pass k, std::vector<UseTemplate> uses, const char* count, std::uint64_t fs) {
    PassTemplate p;
    p.name = kLightPasses[k];
    Cost c;  // guesses
    c.fixed = Cost::Fs::fs(8'000'000'000 * scale);
    if (count) c.counts = {{count, Cost::Fs::fs(fs * scale)}};
    if (k != kHowFine) {  // what stands in the lamps' way
      uses.push_back({SlotRef::own(2), Read, stage}), p.table = 2;
      for (std::size_t e = 0; e < shapes.front().inputs[0].size(); ++e) uses.push_back({SlotRef::input(0, std::int32_t(e)), Read, stage});
    }
    p.cost = c, p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  const UseTemplate table{SlotRef::own(0), Read, stage};
  pass(kAtCorners, {table, {SlotRef::output(), Write, stage}, {SlotRef::own(1), Write, stage}}, kCorners, 2'000'000);
  pass(kOfTiles, {table, {SlotRef::output(), ReadWrite, stage}, {SlotRef::own(1), ReadWrite, stage}}, kTiles, 1'000'000);
  pass(kHowFine, {table, {SlotRef::output(), ReadWrite, stage}, {SlotRef::own(1), ReadWrite, stage}}, nullptr, 0);
  pass(kInside, {table, {SlotRef::output(), ReadWrite, stage}, {SlotRef::own(1), Read, stage | gpu::kStageIndirect}}, kCells, 2'000'000);
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const FrameLight& l = light_of(c.frame, c.nodes);
    if (c.nodes.front()->inputs[0].size() != l.covers.size()) throw std::invalid_argument("world2d: the light's node reads another number of covers");
    s.slots = {4 * l.table.size(), 4 * (4 + std::uint64_t(l.tiles)), std::max<std::uint64_t>(16, 8 * l.covers.size())};
    s.counts = {{kCorners, l.corners, {}}, {kTiles, l.tiles, {}}, {kCells, l.cells, {}}};
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "world2d: the light could not be laid out";
  }
  return s;
}

void record(RecordContext& c) {
  const FrameLight& l = light_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  Push p;
  p.table = e->address(c.uses[0][0]), p.light = e->address(c.uses[1][0]), p.list = e->address(c.uses[2][0]);
  p.runs = l.runs, p.tiles = l.tiles, p.corners = l.corners, p.first_cell = l.first_cell, p.cells = l.cells, p.casters = l.casters;
  if (c.template_index != kHowFine) p.products = write_products(c, *e, 4);
  const auto pipeline = c.pipelines[c.template_index];
  if (c.template_index == kInside) e->dispatchIndirect(pipeline, &p, sizeof p, 2, 0);
  else {
    const U groups = c.template_index == kHowFine ? 1 : ((c.template_index == kAtCorners ? l.corners : l.tiles) + 63) / 64, rows = (groups - 1) / 65535 + 1;
    p.columns = (groups - 1) / rows + 1;
    e->dispatch(pipeline, &p, sizeof p, p.columns, rows);
  }
  e->end();
}

}  // namespace

Params light_params(const FrameLight& l) { return {Value::of(l.name)}; }
PortDecl light_port() {
  PortDecl p;
  p.name = "light", p.domain = Domain::Data, p.structure = Structure::Records, p.coverage = graph::Coverage::None;
  return p;
}

void add_light(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("world2d: " + error);
  };
  Component words;
  words.name = "words", words.kind = gpu::SlotKind::Bytes, words.record_bytes = 4;
  require(r.add_form({kLightForm, {words}, ""}, &error));
  NodeKind k;
  k.id = kWorldLight, k.stage = Stage::Data;
  PortDecl covers = light_port();
  covers.name = "covers", covers.list = covers.optional = true;
  k.inputs = {covers};
  ParamDecl name;
  name.name = "light", name.type = ParamType::Hash;
  k.params = {name};
  k.output = fixed(ProductType{Domain::Data, Structure::Records, graph::Coverage::None, {}});
  k.reuse = Reuse::Frame;
  require(r.add_kind(std::move(k), &error));

  Component cover;
  cover.name = "words", cover.kind = gpu::SlotKind::Bytes, cover.record_bytes = 4;
  graph::Form form{kCoverForm, {cover}, ""};
  form.together = true;
  require(r.add_form(std::move(form), &error));
  for (const char* kind : {kCover2d, kCover2dDrawn}) {
    require(r.add_kind(cover_kind(kind), &error) && r.add_implementation(cover_member(kind), &error));
    for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) require(r.prefer(kind, cls, {kGroup}, &error));
  }

  Implementation i;
  i.kind = kWorldLight, i.id = i.group = kGroup;
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kLightForm, "", {{kCoverForm}}};
  const auto module = shaders::light2d();
  i.exec.modules = {module};
  for (const char* e : {"lightCorners", "lightTiles", "lightFine", "lightInside"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "world2d." + std::string(e)});
  i.exec.plan = plan;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{4 * light_of(c.frame, c.nodes).words()}, {}}; };
  i.exec.sizes = sizes;
  i.exec.cpu = [](const CpuContext& c) {
    const auto& table = light_of(c.frame, c.nodes).table;
    std::memcpy(c.stream[0].data(), table.data(), 4 * table.size());
  };
  i.exec.record = record;
  require(r.add_implementation(std::move(i), &error));
  for (const auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) require(r.prefer(kWorldLight, cls, {kGroup}, &error));
}

}  // namespace palladion::render::world2d
