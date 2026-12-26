// engine.lens2d: a part of a kept picture as the lens blurs it (lens2d.slang).
#include <algorithm>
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

constexpr char kRead[] = "lens_read", kTaps[] = "lens_taps", kTiles[] = "lens_tiles";

struct Push {
  std::uint64_t table = 0, products = 0, light = 0, copy = 0;
  float from[2]{}, step[2]{};
  U parts[2]{}, size[2]{}, reach[2]{};
  U adding = 0, disc = 0, tiles = 0;
  float most = 1;
  U tile = 0, width = 0, height = 0, pad = 0;
  float wide[2]{};
  std::uint64_t cells = 0, written = 0;
};
using Layout = shaders::push::lens2d::g;
static_assert(sizeof(Push) == Layout::size && offsetof(Push, from) == Layout::offset::from && offsetof(Push, adding) == Layout::offset::adding &&
              offsetof(Push, tiles) == Layout::offset::tiles && offsetof(Push, wide) == Layout::offset::wide && offsetof(Push, cells) == Layout::offset::cells);

const Copy& copy_of(const void* frame, std::span<const Node* const> nodes) {
  const Copy* c = world_of(frame).copy(copy_name(nodes.front()->params));
  if (!c) throw std::invalid_argument("world2d: the frame has no such copy");
  return *c;
}
std::array<U, 2> light_size(const Copy& c) { return {c.across() + 2 * c.reach[0], c.down() + 2 * c.reach[1]}; }

/// A cell of the copy, in the picture's.
std::array<double, 2> steps(const Copy& c) { return {double(c.name.cell[0]) * double(c.name.cells[0]), double(c.name.cell[1]) * double(c.name.cells[1])}; }

enum Slot : U { kTable, kLight, kProducts };
Fragment plan(std::span<const NodeShape> shapes, const PlanContext&) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots = {{"table", gpu::SlotKind::Bytes, gpu::Memory::Stream}, {"light"}, {"products", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
  const auto pass = [&](U k, std::vector<UseTemplate> uses, const char* count, std::uint64_t fs) {
    PassTemplate p;
    p.name = kLensPasses[k];
    Cost c;  // guesses
    c.fixed = Cost::Fs::fs(8'000'000'000);
    c.counts = {{count, Cost::Fs::fs(fs)}};
    p.cost = c;
    p.uses = std::move(uses);
    f.passes.push_back(std::move(p));
  };
  const auto stage = gpu::kStageCompute;
  std::vector<UseTemplate> light{{SlotRef::own(kTable), Read, stage}, {SlotRef::own(kLight), Write, stage}, {SlotRef::own(kProducts), Read, stage}};
  if (shapes.front().kind == kLens2dDrawn)
    for (const U part : {regions::OverlayPixels, regions::OverlayTiles}) light.push_back({SlotRef::input(0, 0, part), Read, stage});
  else
    for (std::size_t e = 0; e < shapes.front().inputs[0].size(); ++e) light.push_back({SlotRef::input(0, std::int32_t(e)), Read, stage});
  pass(0, std::move(light), kRead, 100'000);
  f.passes.back().table = kProducts;
  pass(1, {{SlotRef::own(kTable), Read, stage}, {SlotRef::own(kLight), Read, stage}, {SlotRef::output(Port::Main, kCopyCells), Write, stage}}, kTaps, 20'000);
  pass(2, {{SlotRef::output(Port::Main, kCopyCells), Read, stage}, {SlotRef::output(Port::Main, kCopyWords), Write, stage}}, kTiles, 40'000'000);
  return f;
}

Sizes sizes(const SizeContext& c) {
  Sizes s;
  try {
    const Copy& of = copy_of(c.frame, c.nodes);
    if (c.nodes.front()->inputs[0].size() != (of.drawn ? 1 : of.from.size())) throw std::invalid_argument("world2d: a copy's node reads another picture's parts");
    const auto size = light_size(of);
    const std::uint64_t cells = std::uint64_t(size[0]) * size[1], own = std::uint64_t(of.across()) * of.down();
    s.slots = {4 * of.table.size(), 8 * cells, std::max<std::uint64_t>(16, 8 * of.from.size())};
    s.counts = {{kRead, std::uint64_t(double(cells) * (steps(of)[0] + 1) * (steps(of)[1] + 1)), {}}, {kTaps, own * (2 * of.reach[1] + 3), {}}, {kTiles, of.place.tiles(), {}}};
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "world2d: a copy could not be laid out";
  }
  return s;
}

void record(RecordContext& c) {
  const Copy& of = copy_of(c.frame, c.nodes);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  const auto size = light_size(of);
  Push p;
  for (U i = 0; i < 2; ++i) {
    const std::int64_t first = std::int64_t(i ? of.place.y : of.place.x) * COPY_TILE - 1 - std::int64_t(of.reach[i]);
    const double step = steps(of)[i];
    p.from[i] = float(double(first) * step - double(of.first[i])), p.step[i] = float(step);
    p.wide[i] = float(std::max(-double(of.name.disc[i]) * double(of.name.cells[i]), 0.));
    p.parts[i] = of.parts[i], p.size[i] = size[i], p.reach[i] = of.reach[i];
  }
  if (of.drawn) p.tile = U(of.drawn->tile), p.width = of.drawn->width, p.height = of.drawn->height;
  p.adding = of.adding, p.most = of.most;
  p.disc = LAYER_PART_WORDS * of.parts[0] * of.parts[1];
  p.tiles = of.place.across | of.place.down << 16;
  U x = 0, y = 0;
  switch (c.template_index) {
    case 0:
      p.table = e->address(c.uses[0][0]), p.light = e->address(c.uses[1][0]), p.products = write_products(c, *e, 3);
      x = (size[0] + 7) / 8, y = (size[1] + 7) / 8;
      break;
    case 1:
      p.table = e->address(c.uses[0][0]), p.light = e->address(c.uses[1][0]), p.cells = e->handle(c.uses[2][0]);
      x = (of.across() + 15) / 16, y = (of.down() + 15) / 16;
      break;
    default:
      p.written = e->handle(c.uses[0][0]), p.copy = e->address(c.uses[1][0]);
      x = of.place.across, y = of.place.down;
  }
  e->dispatch(c.pipelines[c.template_index], &p, sizeof p, x, y);
  e->end();
}

}  // namespace

Implementation lens_member(const char* kind) {
  Implementation i;
  i.kind = kind, i.id = i.group = kGroup;
  i.classes = {gpu::DeviceClass::VulkanCore};
  i.forms = {kCopyForm, "", {{i.kind == kLens2dDrawn ? coverage2d::kLayersForm : coverage2d::kLayerForm}}};
  const auto module = shaders::lens2d();
  i.exec.modules = {module};
  for (const char* e : {"lensLight", "lensGather", "lensTiles"}) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "world2d." + std::string(e)});
  i.exec.plan = plan;
  i.exec.outputs = [](const SizeContext& c) { return std::vector<std::vector<std::uint64_t>>{{4 * std::uint64_t(copy_of(c.frame, c.nodes).place.tiles()), 0}, {}}; };
  i.exec.sizes = sizes;
  i.exec.cpu = [](const CpuContext& c) {
    const Copy& of = copy_of(c.frame, c.nodes);
    std::memcpy(c.stream[kTable].data(), of.table.data(), 4 * of.table.size());
  };
  i.exec.record = record;
  return i;
}

}  // namespace palladion::render::world2d
