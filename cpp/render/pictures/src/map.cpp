#include "palladion/render/pictures/map.h"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <stdexcept>
#include <string>

#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/shaders/pld_pictures_map_shaders.h"

namespace palladion::render::pictures {
namespace {

using namespace graph;
using U = std::uint32_t;
using Bytes = std::uint64_t;
namespace push = shaders::push::map;

static_assert(sizeof(abi::Map) == push::gMap::size && sizeof(abi::Map) <= gpu::kPushBytes);
static_assert(offsetof(abi::Map, row0) == push::gMap::offset::row0);
static_assert(offsetof(abi::Map, level) == push::gMap::offset::level);
static_assert(offsetof(abi::Map, encoded) == push::gMap::offset::encoded);
static_assert(offsetof(abi::Map, from_width) == push::gMap::offset::fromWidth);
static_assert(offsetof(abi::Map, from) == push::gMap::offset::from);
static_assert(offsetof(abi::Map, to) == push::gMap::offset::to);
static_assert(offsetof(abi::Map, texels) == push::gMap::offset::texels);
static_assert(offsetof(abi::Map, tiles) == push::gMap::offset::tiles);

enum Param : U { Width, Height, Encoded };
enum Pass : U { Lay, Halve, Put };
constexpr Bytes kTexel = 8;  // RGBA16Float
constexpr char kRows[] = "rows", kPixels[] = "map pixels";
constexpr U kMostSide = 16384;  // what every device of ours has

U half(U side, U level) { return std::max(1u, side >> level); }
U levels(const Params& p) { return U(std::bit_width(std::max(p[Width].u, p[Height].u))); }

bool covers(const Params& p) { return p.size() == Encoded; }  // engine.map.cover, which says nothing of numbers

Fragment plan(std::span<const NodeShape> nodes, const PlanContext& pc) {
  constexpr U cs = gpu::kStageCompute, copy = gpu::kStageCopy;
  using gpu::Access;
  SlotTemplate next;
  next.role = "copy";  // the one that is being made
  Fragment f;
  f.slots = {next};
  PassTemplate lay{"map", gpu::PassKind::Compute, 0, Axis::None, {{SlotRef::input(0), Access::Read, cs}, {SlotRef::output(), Access::Write, cs}}, {}, {}};
  if (const auto& in = nodes[0].inputs[0][0]; in.form == regions::kOverlayTiled || in.form == regions::kOverlay) {
    lay.uses[0].slot = SlotRef::input(0, 0, regions::OverlayPixels);
    if (in.form == regions::kOverlayTiled) lay.uses.push_back({SlotRef::input(0, 0, regions::OverlayTiles), Access::Read, cs});
  }
  PassTemplate halve{"copy of a map", gpu::PassKind::Compute, 0, Axis::Tile, {{SlotRef::output(), Access::Read, cs}, {SlotRef::own(0), Access::Write, cs}}, {}, {}};
  PassTemplate put{"copy into its map", gpu::PassKind::Copy, 0, Axis::Tile, {{SlotRef::own(0), Access::Read, copy}, {SlotRef::output(), Access::ReadWrite, copy}}, {}, {}};
  // Provisional: as engine.mix's (loop/mix.cpp). A copy, which is a quarter at most, is told as if it were whole.
  Cost cost;
  const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
  cost.fixed = Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull);
  cost.counts = {{kPixels, Cost::Fs::fs(apple ? 900'000 : 500'000)}};
  for (PassTemplate* p : {&lay, &halve}) p->cost = cost, p->cut = CutAxis{kRows, 1, std::nullopt};
  f.passes = {std::move(lay), std::move(halve), std::move(put)};
  return f;
}

Sizes sizes(const SizeContext& c) {
  const Params& p = c.nodes.front()->params;
  const U w = p[Width].u, h = p[Height].u;
  Sizes s;
  if (std::min(w, h) < 2 || std::max(w, h) > kMostSide) {
    s.error = "engine.map: a map of " + std::to_string(w) + " x " + std::to_string(h) + " px";
    return s;
  }
  s.slots = {Bytes(half(w, 1)) * half(h, 1) * kTexel};
  s.counts = {{kRows, h, 1}, {kPixels, Bytes(w) * h, w}};
  s.tiles = levels(p) - 1;
  return s;
}

void record(RecordContext& c) {
  const Params& given = c.nodes.front()->params;
  const U pass = c.template_index, level = pass == Lay ? 0 : c.repetition + 1;
  const U w = half(given[Width].u, level), h = half(given[Height].u, level);
  if (pass == Put) {
    c.list.copy(c.pass, 0, 0, Bytes(w) * h * kTexel, level, w * U(kTexel));
    return;
  }
  auto* e = c.open();
  if (!e) return;
  // The rows are the whole map's, and a copy has the first of them.
  const U first = U(std::min<Bytes>(c.chunk.begin, h)), last = U(std::min<Bytes>(c.chunk.end, h));
  if (last > first) {
    abi::Map p{};
    p.width = w, p.height = h, p.row0 = first, p.rows = last - first, p.encoded = covers(given) ? 2 : given[Encoded].u;
    const bool overlay = pass == Lay && covers(given);
    if (!overlay) p.from = e->handle(c.uses[0][0]);
    if (overlay) p.texels = e->address(c.uses[0][0]), p.tiles = c.uses.size() > 2 ? e->address(c.uses[2][0]) : 0;
    if (pass == Lay) p.to = e->handle(c.uses[1][0]);
    else {
      p.level = level - 1, p.from_width = half(given[Width].u, level - 1), p.from_height = half(given[Height].u, level - 1);
      p.texels = e->address(c.uses[1][0]);
    }
    const auto groups = [](U n) { return (n + abi::kMapGroup - 1) / abi::kMapGroup; };
    e->dispatch(c.pipelines[pass], &p, sizeof p, groups(w), groups(p.rows));
  }
  e->end();
}

}  // namespace

NodeRef add_map(GraphBuilder& b, Input picture, U width, U height, bool encoded) {
  return b.add(kMap, {Value::u32(width), Value::u32(height), Value::boolean(encoded)}, {{picture}});
}

NodeRef add_cover_map(GraphBuilder& b, Input overlay, U width, U height) { return b.add(kCoverMap, {Value::u32(width), Value::u32(height)}, {{overlay}}); }

void ensure_map_form(Registry& r) {
  if (r.form(kMapForm)) return;
  Component c;
  c.name = "map", c.format = gpu::Format::RGBA16Float, c.usage = gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopyDst, c.levels = true;
  std::string error;
  if (!r.add_form({kMapForm, {c}, ""}, &error)) throw std::logic_error("engine.map: " + error);
}

void register_map(Registry& r) {
  std::string error;
  const auto require = [&](bool ok) {
    if (!ok) throw std::logic_error("register_map: " + error);
  };
  const NodeKind* output = r.kind(output_kind_id(OutputKind::Rgba8));
  if (!output) throw std::logic_error("register_map: after register_today_kinds");
  ensure_map_form(r), regions::add_package_picture(r);
  NodeKind k;
  k.id = kMap;
  k.stage = Stage::Data, k.conversion = Conversion::RenderToTexture;
  PortDecl picture = output->inputs.front();  // what an output kind reads
  picture.name = "picture", picture.other_contexts = true;
  k.inputs = {picture};
  k.params = {{"width", ParamType::U32}, {"height", ParamType::U32}, {"encoded", ParamType::Bool}};
  k.output = [](const TypeArgs& a) {
    ProductType t{Domain::Data, Structure::Records, Coverage::None, {}};
    t.raster.grid = Grid::extent(a.params[Width].u, a.params[Height].u);
    return t;
  };
  k.reuse = Reuse::Shared;
  NodeKind cover = k;
  require(r.add_kind(std::move(k), &error));
  cover.id = kCoverMap;
  cover.inputs = {r.kind("engine.composite")->inputs[1]};
  cover.inputs[0].optional = cover.inputs[0].list = false, cover.inputs[0].other_contexts = true, cover.inputs[0].ids_reads = {};
  cover.params.pop_back();
  require(r.add_kind(std::move(cover), &error));

  Implementation i;
  i.kind = kMap, i.id = "pictures.map";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  i.forms = {kMapForm, "", {regions::picture_forms()}};
  const auto module = shaders::map();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, "csLay", "pictures.map"}, gpu::ComputePipelineDesc{module, "csHalve", "pictures.map.copy"}};
  i.exec.plan = plan, i.exec.sizes = sizes, i.exec.record = record;
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
  i.kind = kCoverMap, i.id = "pictures.map.cover";
  i.forms = {kMapForm, "", {{regions::kOverlay, regions::kOverlayTiled}}};
  i.exec.pipelines[Lay] = gpu::ComputePipelineDesc{module, "csCover", "pictures.map.cover"};
  require(r.add_implementation(i, &error));
  for (auto cls : i.classes) require(r.prefer(i.kind, cls, {i.id}, &error));
}

}  // namespace palladion::render::pictures
