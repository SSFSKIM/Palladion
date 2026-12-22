#include "palladion/render/coverage2d/node.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>
#include <string>

#include "palladion/graph/forms.h"
#include "palladion/graph/graph.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/shaders/pld_coverage2d_shaders.h"

namespace palladion::render::coverage2d {
namespace {

using namespace graph;
namespace layout = shaders::push::coverage2d_compose;
static_assert(layout::g::size == sizeof(ComposePush) && layout::g::offset::found == offsetof(ComposePush, found) &&
              layout::g::offset::width == offsetof(ComposePush, width) &&
              layout::g::offset::values == offsetof(ComposePush, values) &&
              layout::g::offset::columns == offsetof(ComposePush, columns) &&
              layout::g::offset::ids == offsetof(ComposePush, ids));

constexpr char kUploadPass[] = "coverage2d.upload.";
constexpr char kPrefillPass[] = "coverage2d.prefill";
constexpr uint64_t kY5Bytes = sizeof(Y5);

// The composing passes' uses, in order. `found` and the ids come when asked.
enum Use : uint32_t { kTiles, kWords, kPaints, kMain, kRest };
constexpr const char* kLists[] = {kFlatPass, kEdgedPass, kComplexPass};
constexpr const char* kAxes[] = {kFlatTiles, kEdgedTiles, kComplexTiles};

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
  const bool ids = shapes.front().ids;
  Fragment f;
  f.cpu = true;
  for (const char* name : {"tiles", "words", "paints"}) f.slots.push_back({name, gpu::SlotKind::Bytes, gpu::Memory::Stream});
  uint32_t source = 0;
  if (o.copied) {
    source = uint32_t(f.slots.size());
    for (const char* name : {"tiles.copy", "words.copy", "paints.copy"})
      f.slots.push_back({name, gpu::SlotKind::Bytes, gpu::Memory::Scratch});
    for (uint32_t k = 0; k < 3; ++k) {
      PassTemplate p;
      p.name = kUploadPass + std::to_string(k);
      p.kind = gpu::PassKind::Copy;
      p.uses.push_back({SlotRef::own(k), Read, gpu::kStageCopy});
      p.uses.push_back({SlotRef::own(source + k), Write, gpu::kStageCopy});
      f.passes.push_back(std::move(p));
    }
  }
  Complement set;
  set.disjoint = true;
  set.slots.push_back(SlotRef::output(Port::Main));
  if (ids) set.slots.push_back(SlotRef::output(Port::Ids));
  if (o.found) {
    set.slots.push_back(SlotRef::own(uint32_t(f.slots.size())));
    f.slots.push_back({"found", gpu::SlotKind::Bytes, gpu::Memory::Readback});
  }
  if (ids) prefill(f, o);
  const auto pass = [&](std::string name) {
    PassTemplate p;
    p.name = std::move(name);
    for (uint32_t k = 0; k < 3; ++k) p.uses.push_back({SlotRef::own(source + k), Read, gpu::kStageCompute});
    for (const SlotRef& s : set.slots) p.uses.push_back({s, Write, gpu::kStageCompute});
    return p;
  };
  if (o.one_pass) {
    PassTemplate p = pass("coverage2d.all");
    Cost c;  // what the class asks of any dispatch; nothing cuts the arm
    c.fixed = Cost::Fs::fs(1'000'000'000'000);
    c.dispatches = 3;
    p.cost = c;
    f.passes.push_back(std::move(p));
    return f;
  }
  const CostRow* costs = row(o, pc.device_class);
  for (uint32_t k = 0; k < 3; ++k) {
    PassTemplate p = pass(kLists[k]);
    p.cut = CutAxis{kAxes[k], 1, std::nullopt};
    if (costs) p.cost = k == 0 ? costs->flat : k == 1 ? costs->edged : costs->complex;
    set.members.push_back(uint32_t(f.passes.size()));
    f.passes.push_back(std::move(p));
  }
  f.complements.push_back(std::move(set));
  return f;
}

Fragment plan_finished(std::span<const NodeShape> shapes, const PlanContext& pc, const Options& o) {
  using enum gpu::Access;
  Fragment f;
  f.cpu = true;
  f.slots.push_back({"pixels", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  PassTemplate store;
  store.name = kStorePass;
  store.kind = gpu::PassKind::Copy;
  store.uses.push_back({SlotRef::own(0), Read, gpu::kStageCopy});
  store.uses.push_back({SlotRef::output(Port::Main), Write, gpu::kStageCopy});
  f.passes.push_back(std::move(store));
  if (!shapes.front().ids) return f;
  prefill(f, o);
  f.slots.push_back({"entities", gpu::SlotKind::Bytes, gpu::Memory::Stream});
  PassTemplate p;
  p.name = kIdsPass;
  p.cut = CutAxis{kIdRows, 1, std::nullopt};
  if (const CostRow* costs = row(o, pc.device_class)) p.cost = costs->ids;
  p.uses.push_back({SlotRef::own(1), Read, gpu::kStageCompute});
  p.uses.push_back({SlotRef::output(Port::Ids), Write, gpu::kStageCompute});
  f.passes.push_back(std::move(p));
  return f;
}

ir::Hash step_of(std::span<const Node* const> nodes) { return nodes.front()->params[0].hash; }

const FrameData& frame_data(const regions::FrameContext& ctx) {
  if (!ctx.producers.coverage)
    throw std::invalid_argument("the frame context holds no coverage data (coverage2d::FrameData::make)");
  return *ctx.producers.coverage;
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
    if (!s.error.empty()) return s;
    const uint64_t limit = c.slot_bytes_limit ? c.slot_bytes_limit : UINT64_MAX;
    uint64_t largest = uint64_t(c.width) * c.height * kY5Bytes;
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
    if (l.empty.first != 0 || flat + l.edged.count != tiles) {
      s.error = "coverage2d: the lists hold " + std::to_string(flat) + " + " + std::to_string(l.edged.count) + " of " +
                std::to_string(tiles) + " tiles";
      return;
    }
    // A slot has at least one word.
    const StreamBytes n = stream_bytes(l, *step.drawn);
    for (const size_t bytes : {n.tiles, n.words, n.paints}) s.slots.push_back(std::max<uint64_t>(bytes, 4));
    if (o.copied) s.slots.insert(s.slots.end(), {s.slots[0], s.slots[1], s.slots[2]});
    if (o.found) s.slots.push_back(tiles * kFoundWords * 4);
    const ListWork &e = l.edged_work, &x = l.complex_work;
    s.counts = {{kFlatTiles, flat, 1},
                {kEdgedTiles, l.edged.count, 1},
                {kEdgedEntries, e.entries, e.worst.entries},
                {kEdgedPayload, e.payload, e.worst.payload},
                {kEdgedDepth, e.worst.entries, e.worst.entries, true},
                {kComplexTiles, l.complex.count, 1},
                {kComplexEntries, x.batch_entries, x.worst.batch_entries},
                {kComplexMasks, x.payload, x.worst.payload},
                {kComplexDepth, x.worst.batch_entries, x.worst.batch_entries, true}};
  });
}

Sizes sizes_finished(const SizeContext& c) {
  return sizes(c, [&](const StepData&, Sizes& s) {
    const uint64_t pixels = uint64_t(c.width) * c.height;
    s.slots.push_back(pixels * kY5Bytes);
    if (c.fragment.slots.size() > 1) s.slots.push_back(pixels * 4);
    s.counts = {{kIdRows, (c.height + kTile - 1) / kTile, 1}};
  });
}

void count_stream(uint64_t bytes) {
  if (auto* counts = regions::CounterScope::current()) counts->overlay_stream_bytes += bytes;
}

void cpu_records(const CpuContext& c) {
  const Drawn d = drawn(c.frame, c.nodes);
  write_streams(d.step.lists, *d.step.drawn, c.stream[0], c.stream[1], c.stream[2]);
  const StreamBytes n = stream_bytes(d.step.lists, *d.step.drawn);
  count_stream(n.tiles + n.words + n.paints);
}

void cpu_finished(const CpuContext& c) {
  const Drawn d = drawn(c.frame, c.nodes);
  const Overlay* o = d.data.finished(d.hash);
  if (!o) throw std::logic_error("coverage2d: a step that was not finished");
  const auto put = [&](std::span<std::byte> to, auto& from) {
    const auto bytes = std::as_bytes(std::span(from));
    if (to.size() < bytes.size()) throw std::invalid_argument("coverage2d: short stream");
    std::memcpy(to.data(), bytes.data(), bytes.size());
    count_stream(bytes.size());
  };
  put(c.stream[0], o->pixels);
  if (c.stream.size() > 1) put(c.stream[1], o->entity);
}

uint32_t point_samples() {
  const auto& bits = tier0::standard_pattern().bits;
  uint32_t packed = 0;
  for (uint32_t k = 0; k < 4; ++k) packed |= uint32_t(bits[k]) << (8 * k);
  return packed;
}

bool record_prefill(RecordContext& c, const Options& o, uint32_t pipeline) {
  if (c.tmpl.name != kPrefillPass) return false;
  if (gpu::PassEncoder* e = c.open()) {
    const PrefillPush q{c.width, c.height, o.prefill_pattern, 0, e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[pipeline], &q, sizeof q, (c.width + 7) / 8, (c.height + 7) / 8);
    e->end();
  }
  return true;
}

void record_records(RecordContext& c, const Options& o) {
  if (record_prefill(c, o, 6)) return;
  if (c.tmpl.kind == gpu::PassKind::Copy) {  // the arm that copies the streams
    c.list.copy(c.pass, 0, 0, c.sizes.slots[c.template_index]);
    return;
  }
  const TileLists& l = drawn(c.frame, c.nodes).step.lists;
  uint32_t next = kRest;
  const bool ids = c.uses.size() > size_t(kRest) + (o.found ? 1 : 0);
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  ComposePush p;
  p.tiles = e->address(c.uses[kTiles][0]);
  p.words = e->address(c.uses[kWords][0]);
  p.paints = e->address(c.uses[kPaints][0]);
  p.overlay = e->address(c.uses[kMain][0]);
  if (ids) p.ids = e->handle(c.uses[next++][0]);
  if (o.found) p.found = e->address(c.uses[next][0]);
  p.width = c.width, p.height = c.height;
  p.values = l.values.first;
  p.points = point_samples();
  const auto dispatch = [&](uint32_t k, uint64_t begin, uint64_t end) {
    if (begin >= end) return;
    ComposePush q = p;
    q.begin = uint32_t(begin), q.count = uint32_t(end - begin);
    q.list = (k == 0 ? l.flat : k == 1 ? l.edged : l.complex).first;
    q.empties = k == 0 ? l.empty.count : 0;
    const uint32_t rows = (q.count - 1) / 65535 + 1;  // as few, and as full, as they can be
    q.columns = (q.count - 1) / rows + 1;
    if (o.observe) o.observe({kLists[k], c.pass, c.chunk, q, q.columns, rows});
    e->dispatch(c.pipelines[2 * k + (ids ? 1 : 0)], &q, sizeof q, q.columns, rows);
  };
  if (o.one_pass) {
    dispatch(0, 0, uint64_t(l.empty.count) + l.flat.count);
    dispatch(1, 0, l.edged.count);
    dispatch(2, 0, l.complex.count);
  } else {
    const auto k = uint32_t(std::ranges::find(kLists, std::string_view(c.tmpl.name)) - std::begin(kLists));
    dispatch(k, c.chunk.begin, c.chunk.end);
  }
  e->end();
}

void record_finished(RecordContext& c, const Options& o) {
  if (record_prefill(c, o, 1)) return;
  if (c.tmpl.kind == gpu::PassKind::Copy) {
    c.list.copy(c.pass, 0, 0, uint64_t(c.width) * c.height * kY5Bytes);
    return;
  }
  gpu::PassEncoder* e = c.open();
  if (!e) return;
  ComposePush p;
  p.words = e->address(c.uses[0][0]);
  p.ids = e->handle(c.uses[1][0]);
  p.width = c.width, p.height = c.height;
  p.begin = uint32_t(c.chunk.begin), p.count = uint32_t(c.chunk.end - c.chunk.begin);
  const uint32_t x = (c.width + 63) / 64, y = p.count * kTile;
  if (o.observe) o.observe({kIdsPass, c.pass, c.chunk, p, x, y});
  e->dispatch(c.pipelines[0], &p, sizeof p, x, y);
  e->end();
}

}  // namespace

void register_coverage2d(Registry& r, const Options& o) {
  if (!r.form(regions::kOverlay)) throw std::logic_error("coverage2d: register the composite first, with its overlay form");
  if (o.found && !o.module) throw std::logic_error("coverage2d: the counts found need the check build");
  const auto module = o.module ? o.module : shaders::coverage2d_compose();
  const auto add = [&](const char* id, std::vector<const char*> entries) {
    Implementation i;
    i.kind = kKind;
    i.id = id;
    i.group = kGroup;
    i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
    i.forms = {regions::kOverlay, graph::kIds, {}};
    i.exec.modules = {module};
    for (const char* e : entries) i.exec.pipelines.push_back(gpu::ComputePipelineDesc{module, e, "coverage2d." + std::string(e)});
    if (o.prefill) {
      i.exec.modules.push_back(o.prefill);
      i.exec.pipelines.push_back(gpu::ComputePipelineDesc{o.prefill, "prefill_ids", "coverage2d.prefill_ids"});
    }
    return i;
  };
  std::string error;
  Implementation records = add(kRecords, {"coverage_flat", "coverage_flat_ids", "coverage_edged", "coverage_edged_ids",
                                          "coverage_complex", "coverage_complex_ids"});
  records.exec.plan = [o](auto shapes, const PlanContext& pc) { return plan_records(shapes, pc, o); };
  records.exec.sizes = [o](const SizeContext& c) { return sizes_records(c, o); };
  records.exec.cpu = cpu_records;
  records.exec.record = [o](RecordContext& c) { record_records(c, o); };
  if (!r.add_implementation(records, &error)) throw std::logic_error(error);
  Implementation finished = add(kFinished, {"coverage_ids"});
  finished.exec.plan = [o](auto shapes, const PlanContext& pc) { return plan_finished(shapes, pc, o); };
  finished.exec.sizes = sizes_finished;
  finished.exec.cpu = cpu_finished;
  finished.exec.record = [o](RecordContext& c) { record_finished(c, o); };
  if (!r.add_implementation(finished, &error)) throw std::logic_error(error);
}

}  // namespace palladion::render::coverage2d
