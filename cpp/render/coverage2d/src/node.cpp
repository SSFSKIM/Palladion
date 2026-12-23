#include "palladion/render/coverage2d/node.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/tier0/pattern.h"
#include "node_parts.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d {
namespace {

using namespace graph;
using namespace parts;
namespace layout = shaders::push::coverage2d_compose;
static_assert(layout::g::size == sizeof(ComposePush) && layout::g::offset::found == offsetof(ComposePush, found) &&
              layout::g::offset::width == offsetof(ComposePush, width) &&
              layout::g::offset::values == offsetof(ComposePush, values) &&
              layout::g::offset::records == offsetof(ComposePush, records) &&
              layout::g::offset::edged == offsetof(ComposePush, edged) &&
              layout::g::offset::columns == offsetof(ComposePush, columns) &&
              layout::g::offset::base == offsetof(ComposePush, base) &&
              layout::g::offset::ids == offsetof(ComposePush, ids) && layout::g::offset::ends == offsetof(ComposePush, ends) &&
              layout::g::offset::one == offsetof(ComposePush, one) && layout::g::offset::places == offsetof(ComposePush, places) &&
              layout::g::offset::products == offsetof(ComposePush, products));
static_assert(shaders::push::coverage2d_places::g::size == sizeof(PlacesPush));
constexpr uint32_t kProductsAtOnce = 13;
struct ProductsPush {
  uint64_t out = 0;
  uint32_t first = 0, count = 0;
  uint64_t at[kProductsAtOnce] = {};
};
static_assert(sizeof(ProductsPush) == shaders::push::coverage2d_products::g::size);
using gpu::PassEncoder;
static_assert(kMostLevels == 16);  // coverage2d_levels.slang's kMostBelow

constexpr uint32_t kPipelines = 6;       // of plain steps
constexpr uint32_t kPaintPipelines = 4;  // of the others: they write the ids or not as `base` says
constexpr uint32_t kLevelPipelines = 5;  // more of the others'
constexpr char kPrefillPass[] = "coverage2d.prefill";
static_assert(sizeof(Y5) == 16 && regions::kOverlayTile == kTile);

// The pass's uses, in order. The ids and `found` come when asked.
enum Use : uint32_t { kUseTiles, kUseWords, kUsePaints, kUsePlaces, kUseMain, kUseRest };

const CostRow* row(const Options& o, gpu::DeviceClass c) {
  const std::span<const CostRow> rows = o.costs.empty() ? cost_rows() : std::span<const CostRow>(o.costs);
  const auto at = std::ranges::find(rows, c, &CostRow::device_class);
  return at == rows.end() ? nullptr : &*at;
}

void prefill(Fragment& f, const Options& o) {
  if (!o.prefill) return;
  PassTemplate p;
  p.name = kPrefillPass;
  Cost c;  // a pixel once: not a price anyone reads
  c.fixed = Cost::Fs::fs(1'000'000'000'000);
  p.cost = c;
  p.uses.push_back({SlotRef::output(Port::Ids), gpu::Access::Write, gpu::kStageCompute});
  f.passes.push_back(std::move(p));
}

Fragment plan_records(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  for (const char* name : {"tiles", "words", "paints"}) f.slots.push_back({name, gpu::SlotKind::Bytes, gpu::Memory::Stream});
  f.slots.push_back({"places"});
  f.slots.back().lifetime_local = true;
  f.passes.push_back(places_pass(pc.device_class, 2, 3));
  PassTemplate p;
  p.name = kComposePass;
  p.cut = CutAxis{kTiles, 1, std::nullopt};
  if (const CostRow* costs = row(o, pc.device_class)) {
    p.cost = costs->compose;
    if (shapes.front().ids) p.cost->unit = Cost::Fs::fs(p.cost->unit.value() + costs->ids.value());
  }
  for (uint32_t k = 0; k < 4; ++k) p.uses.push_back({SlotRef::own(k), Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(Port::Main), Write, gpu::kStageCompute});
  if (shapes.front().ids) {
    prefill(f, o);
    p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
  }
  if (o.found) {
    p.uses.push_back({SlotRef::own(uint32_t(f.slots.size())), Write, gpu::kStageCompute});
    f.slots.push_back({"found", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  }
  if (const uint32_t layers = layers_of(shapes.front())) {
    plan_products(f, layers);
    read_products(p, uint32_t(f.slots.size()) - 1, layers);
  }
  f.passes.push_back(std::move(p));
  return f;
}

// After `sizes`: the step is there and has no error.
struct Drawn {
  const FrameData& data;
  ir::Hash hash;
  const StepData& step;
};
Drawn drawn(const void* frame, std::span<const Node* const> nodes) {
  const FrameData& data = frame_data(regions::FrameContext::from(frame));
  const ir::Hash hash = step_of(nodes);
  const StepData* s = data.find(hash);
  if (!s || !s->error.empty()) throw std::logic_error("coverage2d: a step that was not sized");
  return {data, hash, *s};
}

template <class Fill>
Sizes sizes(const SizeContext& c, Fill&& fill) {
  Sizes s;
  try {
    const regions::FrameContext& ctx = regions::FrameContext::from(c.frame);
    const StepData* step = frame_data(ctx).build(step_of(c.nodes), ctx);
    if (!step) s.error = "the frame has no overlay step of the node's hash";
    else if (!step->error.empty()) s.error = step->error;
    else if (step->lists.width != c.width || step->lists.height != c.height)
      s.error = "coverage2d: the step was not drawn at the node's size";
    else fill(*step, s);
    if (s.error.empty() && step->lists.paints.places.size() > kMostPlaces) s.error = "coverage2d: more than " + std::to_string(kMostPlaces) + " pictures in a step";
    if (!s.error.empty()) return s;
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    uint64_t largest = regions::overlay_pixel_bytes(c.width, c.height);
    for (const uint64_t n : s.slots) largest = std::max(largest, n);
    if (largest > limit)
      s.error = "coverage2d: a buffer of " + std::to_string(largest) + " bytes; the device binds at most " + std::to_string(limit);
  } catch (const std::exception& e) {
    s.error = *e.what() ? e.what() : "coverage2d: the step could not be drawn";
  }
  return s;
}

Sizes sizes_records(const SizeContext& c, const Options& o) {
  return sizes(c, [&](const StepData& step, Sizes& s) {
    const TileLists& l = step.lists;
    const uint64_t tiles = uint64_t(l.tiles_x) * ((l.height + kTile - 1) / kTile);
    const uint64_t flat = uint64_t(l.empty.count) + l.flat.count;
    const uint32_t edged = l.edged.count + l.few.count + l.many.count + l.layers.count, complex = l.complex.count + l.few_complex.count + l.many_complex.count;
    if (l.empty.first != 0 || flat + edged != tiles) {
      s.error = "coverage2d: the lists hold " + std::to_string(flat) + " + " + std::to_string(edged) + " of " +
                std::to_string(tiles) + " tiles";
      return;
    }
    // A slot has at least one word.
    const StreamBytes n = stream_bytes(l, *step.drawn);
    for (const size_t bytes : {n.tiles, n.words, n.paints}) s.slots.push_back(std::max<uint64_t>(bytes, 4));
    s.slots.push_back(places_bytes(l.paints));
    if (o.found) s.slots.push_back(tiles * kFoundWords * 4);
    if (const size_t layers = c.nodes.front()->inputs.at(0).size()) s.slots.push_back(products_bytes(layers));
    const ListWork &e = l.edged_work, &x = l.complex_work;
    s.counts = {{kTiles, tiles + edged + complex, 1},
                {kEdgedTiles, edged, std::min(edged, 1u)},
                {kEdgedEntries, e.entries, e.worst.entries},
                {kEdgedPayload, e.payload, e.worst.payload},
                {kEdgedDepth, e.worst.entries, e.worst.entries, true},
                {kComplexTiles, complex, std::min(complex, 1u)},
                {kComplexEntries, x.batch_entries, x.worst.batch_entries},
                {kComplexMasks, x.payload, x.worst.payload},
                {kComplexDepth, x.worst.batch_entries, x.worst.batch_entries, true},
                {kLevelEntries, l.level_entries, l.most_level_entries},
                {kPictures, l.paints.places.size(), std::nullopt}};
  });
}

void cpu_records(const CpuContext& c) {
  const Drawn d = drawn(c.frame, c.nodes);
  write_streams(d.step.lists, *d.step.drawn, c.stream[0], c.stream[1], c.stream[2]);
  const StreamBytes n = stream_bytes(d.step.lists, *d.step.drawn);
  count_stream(n.tiles + n.words + n.paints);
}

void record_prefill(RecordContext& c, const Options& o) {
  if (gpu::PassEncoder* e = c.open()) {
    const PrefillPush q{c.width, c.height, o.prefill_pattern, 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[kPipelines + kPaintPipelines + kLevelPipelines + 1], &q, sizeof q, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  }
}

void record_records(RecordContext& c, const Options& o) {
  if (c.tmpl.name == kPrefillPass) return record_prefill(c, o);
  if (c.tmpl.name == kProductsPass) return record_products(c);
  const TileLists& l = drawn(c.frame, c.nodes).step.lists;
  if (c.tmpl.name == kPlacesPass)
    return record_places(c, l.paints, 4 * l.places, c.pipelines[kPipelines + kPaintPipelines + kLevelPipelines]);
  uint32_t next = kUseRest;
  const std::vector<UseTemplate>& uses = c.tmpl.uses;
  const bool ids = uses.size() > kUseRest && uses[kUseRest].slot == SlotRef::output(Port::Ids);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  ComposePush p;
  p.tiles = e->address(c.uses[kUseTiles][0]);
  p.words = e->address(c.uses[kUseWords][0]);
  p.paints = e->address(c.uses[kUsePaints][0]);
  p.places = e->address(c.uses[kUsePlaces][0]);
  p.pixels = e->address(c.uses[kUseMain][regions::OverlayPixels]);
  p.records = e->address(c.uses[kUseMain][regions::OverlayTiles]);
  if (ids) p.ids = e->handle(c.uses[next++][0]);
  if (o.found) p.found = e->address(c.uses[next][0]);
  if (const size_t layers = c.nodes.front()->inputs.at(0).size(); layers) p.products = e->address(*own_use(c, uint32_t(c.sizes.slots.size()) - 1));
  p.width = c.width, p.height = c.height;
  p.values = l.values.first;
  p.empties = l.empty.count, p.flats = l.flat.count, p.edged = l.edged.first;
  p.points = point_samples();
  p.base = l.base | uint32_t(ids) << 31;
  p.ends = l.ends;
  // The chunk's part of [at, at + all): tiles `first` on of a list. No place
  // is written twice, so nothing waits between the dispatches.
  const uint32_t half = l.plain ? 0 : kPipelines, levels = kPipelines + kPaintPipelines;
  const auto dispatch = [&](const char* name, uint32_t pipeline, uint32_t list, uint64_t at, uint64_t all, uint32_t each = 1) {
    const uint64_t begin = std::max(c.chunk.begin, at), end = std::min(c.chunk.end, at + all);
    if (begin >= end) return;
    p.begin = uint32_t(begin - at), p.count = uint32_t(end - begin), p.list = list;
    const uint32_t groups = (p.count - 1) / each + 1;
    const uint32_t rows = (groups - 1) / 65535 + 1;  // as few, and as full, as they can be
    p.columns = (groups - 1) / rows + 1;
    if (o.observe) o.observe({name, each, c.pass, c.chunk, p, p.columns, rows});
    e->dispatch(c.pipelines[pipeline], &p, sizeof p, p.columns, rows);
  };
  const uint64_t flat = uint64_t(l.empty.count) + l.flat.count;
  uint64_t at = flat + l.edged.count + l.few.count + l.many.count + l.layers.count;
  dispatch("records", half, l.flat.first, 0, at, 64);
  if (ids) dispatch("flat ids", half + 1, l.flat.first, 0, flat);
  const auto drawn_list = [&](const char* name, uint32_t pipeline, const TileList& list) {
    dispatch(name, pipeline, list.first, at, list.count);
    at += list.count;
  };
  drawn_list("edged", l.plain ? 2 + ids : kPipelines + 2, l.edged);
  drawn_list("few", levels, l.few), drawn_list("many", levels + 2, l.many), drawn_list("layers", levels + 4, l.layers);
  drawn_list("complex", l.plain ? 4 + ids : kPipelines + 3, l.complex);
  drawn_list("few complex", levels + 1, l.few_complex), drawn_list("many complex", levels + 3, l.many_complex);
  e->end();
}

}  // namespace

std::shared_ptr<const gpu::ShaderModule> parts::paint_kernels(const Options& o) {
  return o.paint_module ? o.paint_module : shaders::coverage2d_compose_paint();
}
uint32_t parts::layers_of(const NodeShape& s) { return s.inputs.empty() ? 0 : uint32_t(s.inputs[0].size()); }
void parts::plan_products(Fragment& f, uint32_t layers) {
  const uint32_t slot = uint32_t(f.slots.size());
  f.slots.push_back({"products"});
  f.slots[slot].lifetime_local = true;
  PassTemplate p;
  p.name = kProductsPass;
  Cost c;
  c.fixed = Cost::Fs::fs(1'000'000'000);
  c.dispatches = (layers + kProductsAtOnce - 1) / kProductsAtOnce;
  p.cost = c;
  p.uses.push_back({SlotRef::own(slot), gpu::Access::Write, gpu::kStageCompute});
  for (uint32_t k = 0; k < layers; ++k) p.uses.push_back({SlotRef::input(0, int32_t(k)), gpu::Access::Read, gpu::kStageCompute});
  f.passes.insert(f.passes.begin(), std::move(p));
}
void parts::read_products(PassTemplate& p, uint32_t slot, uint32_t layers) {
  p.uses.push_back({SlotRef::own(slot), gpu::Access::Read, gpu::kStageCompute});
  for (uint32_t k = 0; k < layers; ++k) p.uses.push_back({SlotRef::input(0, int32_t(k)), gpu::Access::Read, gpu::kStageCompute});
}
uint64_t parts::products_bytes(size_t layers) { return 8 * uint64_t(layers); }
gpu::ComputePipelineDesc parts::products_pipeline() { return {shaders::coverage2d_products(), "coverage_products", "coverage2d.coverage_products"}; }
void parts::record_products(RecordContext& c) {
  PassEncoder* e = c.open();
  if (!e) return;
  ProductsPush p;
  p.out = e->address(c.uses[0][0]);
  const uint32_t all = uint32_t(c.uses.size()) - 1;
  for (; p.first < all; p.first += p.count) {
    p.count = std::min(kProductsAtOnce, all - p.first);
    for (uint32_t k = 0; k < p.count; ++k) p.at[k] = e->address(c.uses[1 + p.first + k][0]);
    e->dispatch(c.pipelines.back(), &p, sizeof p, 1);
  }
  e->end();
}
std::optional<uint32_t> parts::own_use(const RecordContext& c, uint32_t slot) {
  for (size_t k = 0; k < c.tmpl.uses.size(); ++k)
    if (c.tmpl.uses[k].slot == SlotRef::own(slot)) return c.uses[k][0];
  return std::nullopt;
}
gpu::ComputePipelineDesc parts::places_kernel(std::vector<std::shared_ptr<const gpu::ShaderModule>>& modules) {
  modules.push_back(shaders::coverage2d_places());
  return {modules.back(), "picture_places", "coverage2d.places"};
}
// Guesses. How many dispatches it makes follows from the step's pictures, so it declares the most, and more are refused.
PassTemplate parts::places_pass(gpu::DeviceClass device_class, uint32_t paints, uint32_t places) {
  const uint64_t scale = device_class == gpu::DeviceClass::AppleTile ? 20 : 1;
  PassTemplate p;
  p.name = kPlacesPass;
  Cost c;
  c.fixed = Cost::Fs::fs(5'000'000 * scale);  // of each
  c.counts.push_back({kPictures, Cost::Fs::fs(200'000'000 * scale)});
  c.dispatches = kMostPlaces / 4;
  p.cost = c;
  p.uses = {{SlotRef::own(paints), gpu::Access::Read, gpu::kStageCompute}, {SlotRef::own(places), gpu::Access::Write, gpu::kStageCompute}};
  return p;
}
void parts::record_places(RecordContext& c, const PaintTable& table, uint64_t at, gpu::Pipeline* pipeline, bool residents) {
  std::vector<uint64_t> resident;
  if (table.places.empty()) {  // every pass is opened
    if (gpu::PassEncoder* e = c.open()) e->end();
    return;
  }
  if (residents)
    if (const auto& set = frame_data(regions::FrameContext::from(c.frame)).residents())
      for (const gpu::Pin& pin : set->pin(c)) {
        if (!pin.ok()) return;  // the recording is refused
        resident.push_back(pin.address);
      }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  PlacesPush p;
  p.from = e->address(c.uses[0][0]) + at, p.to = e->address(c.uses[1][0]);
  const uint64_t own = p.from + table.places.size() * sizeof table.places[0];
  const auto send = [&] {
    if (p.count) e->dispatch(pipeline, &p, sizeof p, 1);
    p.first += p.count, p.count = 0;
  };
  for (size_t i = 0; i < table.places.size(); ++i) {
    std::ranges::copy(table.addresses(i, own, resident), p.at.begin() + PLACE_ADDRESSES * p.count);
    if (++p.count == 4) send();
  }
  send();
  e->end();
}
uint32_t parts::point_samples() {
  const auto& bits = tier0::standard_pattern().bits;
  uint32_t packed = 0;
  for (uint32_t k = 0; k < 4; ++k) packed |= uint32_t(bits[k]) << (8 * k);
  return packed;
}

void register_coverage2d(Registry& r, const Options& o) {
  if (!r.form(regions::kOverlayTiled)) throw std::logic_error("coverage2d: register the composite first, with its overlay forms");
  if (o.found && !o.module) throw std::logic_error("coverage2d: the counts found need the check build");
  ensure_layer_form(r);
  const auto module = o.module ? o.module : shaders::coverage2d_compose();
  // First, so that it is the group's choice wherever it fits.
  std::string error;
  if (o.members != Options::Members::Records)
    for (const bool folds : {false, true})
      if (!r.add_implementation(front_member(o, folds), &error)) throw std::logic_error(error);
  if (o.members == Options::Members::Front) return;
  Implementation i = member(kRecords);
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  const auto paints = paint_kernels(o);
  i.exec.modules = {module, paints};
  for (const char* e : {"coverage_records", "coverage_flat_ids", "coverage_edged", "coverage_edged_ids", "coverage_complex",
                        "coverage_complex_ids"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "coverage2d." + std::string(e)});
  for (const char* e : {"coverage_records", "coverage_flat_ids", "coverage_edged_ids", "coverage_complex_ids"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{paints, e, "coverage2d." + std::string(e) + ".paint"});
  for (const char* e : {"coverage_few", "coverage_few_complex", "coverage_many", "coverage_many_complex", "coverage_layers"})
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{paints, e, "coverage2d." + std::string(e)});
  i.exec.pipelines.push_back(places_kernel(i.exec.modules));
  if (o.prefill) {
    i.exec.modules.push_back(o.prefill);
    i.exec.pipelines.push_back(gpu::ComputePipelineDesc{o.prefill, "prefill_ids", "coverage2d.prefill_ids"});
  }
  i.exec.modules.push_back(shaders::coverage2d_products());
  i.exec.pipelines.push_back(products_pipeline());
  i.exec.plan = [o](auto shapes, const PlanContext& pc) { return plan_records(shapes, pc, o); };
  i.exec.sizes = [o](const SizeContext& c) { return sizes_records(c, o); };
  i.exec.cpu = cpu_records;
  i.exec.record = [o](RecordContext& c) { record_records(c, o); };
  if (!r.add_implementation(i, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::coverage2d
