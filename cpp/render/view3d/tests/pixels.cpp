// The legacy comparison supplies captured overlays, never a legacy 3D pixel.
// Same abuf_px_cs, overlay records, shutter order, sRGB rounding and opening pick.
// Match legacy exactly with its contraction policy. Isolate the production pin
// with the same shader source and an unchanged output pass.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "closedform_render.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "pressure_graph.h"
#include "forecast.h"
#include "cold.h"
#include "../src/pool_bounds.h"
#include "../src/static.h"
#include "scratch.h"
#include "store.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/regions/reference.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
using U = std::uint32_t;
using A = std::uint64_t;
constexpr U width = 320, height = 180, count = width * height, steps = 8;
constexpr char output[] = "control.rgba8-and-linear";

// One submission per attempt, never one per judged segment. GPU intervals
// exclude CPU gaps (notably growth); this is not an output rate.
struct Intervals {
  A first = 0, retry = 0;
  U samples = 0;
  void add(const gpu::Completion& c) {
    if (c.gpuEndNs <= c.gpuStartNs) return;
    (samples ? retry : first) += c.gpuEndNs - c.gpuStartNs;
    ++samples;
  }
  bool complete(U attempts) const { return attempts && samples == attempts; }
};

struct Result : frame::CpuFrame {
  Intervals gpu;
  regions::ProducerCounts work;
  U attempts = 0, fitted = 0, views = 0;
  bool paired_limit = false;
  A retained_nodes = 0, view_nodes = 0, peak_nodes = 0, tail_tickets = 0;
  A short_tickets = 0;
  std::array<A, 8> tail32{};
  A initial_bytes = 0, charge = 0;
  A pages = 0, active_pages = 0;
  U readmissions = 0, early_mask = 0;
  std::array<std::array<A, 4>, steps> early_tickets{};
  std::array<A, 6> demand{};  // maxima of accepted views only
  std::array<std::array<A, 6>, steps> accepted{};
  CapacityId node_pool;
  std::vector<U> linear;  // compare float bits, including differences hidden by sRGB rounding
};

struct Overlay {
  std::vector<U> records, ids;
};

struct Capture {
  rhi::Device& device;
  rhi::Buffer *records = nullptr, *ids = nullptr;
  ~Capture() {
    if (records) device.destroy(records);
    if (ids) device.destroy(ids);
  }
  void copy(rhi::CommandEncoder& e, const frame::StepCapture& c) {
    if (c.step || !c.overlay || !c.overlay->steps) return;
    const auto& y = *c.overlay;
    if (y.width != width || y.height != height || y.steps != steps || !y.overlay || !y.entity)
      throw std::runtime_error("unexpected W-3d overlay");
    auto take = [&](rhi::Buffer*& b, rhi::Buffer* src, A bytes) {
      if (!b) b = device.createBuffer({bytes, rhi::kBufReadback | rhi::kBufCopyDst, "control.y5"});
      if (!b) throw std::runtime_error("overlay readback allocation");
      e.copyBufferToBuffer(src, 0, b, 0, bytes);
    };
    take(records, y.overlay, A(count) * steps * 16);
    take(ids, y.entity, A(count) * 4);
  }
  void read(Overlay& y) {
    ASSERT_TRUE(records && ids);
    const auto* r = static_cast<const U*>(device.mapRead(records));
    const auto* i = static_cast<const U*>(device.mapRead(ids));
    ASSERT_TRUE(r && i);
    y.records.assign(r, r + count * steps * 4);
    y.ids.assign(i, i + count);
    ASSERT_TRUE(std::ranges::any_of(y.ids, [](U id) { return id != 0; }));
    ASSERT_NE(std::memcmp(r, r + (steps - 1) * count * 4, count * 16), 0) << "stationary control bar";
  }
};

enum class Shot { Workload, NoOverlay, Movers, Frozen };

std::vector<std::uint8_t> snapshot(const perf::w3d::Workload& scene, Shot shot, U frame = 17) {
  auto bytes = scene.snapshot(frame);
  if (shot == Shot::Workload) return bytes;
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (shot != Shot::NoOverlay) {
    snap->view->steps.resize(1);
    for (auto& card : snap->tier1->cards) card->plane.resize(1);
    if (shot == Shot::Frozen)
      for (auto& draw : snap->tier1->draws) draw->model.resize(1);
  }
  {
    snap->overlay->steps.resize(1);
    snap->overlay->steps.front()->draws.clear();
  }
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  return {fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()};
}

void compare_pixels(const frame::CpuFrame& expected, const frame::CpuFrame& actual) {
  ASSERT_EQ(expected.rgba8.size(), count * 4);
  ASSERT_EQ(actual.rgba8.size(), expected.rgba8.size());
  ASSERT_EQ(expected.entity.size(), count);
  ASSERT_EQ(actual.entity.size(), expected.entity.size());
  U changed = 0, worst = 0, first = count, wrong_ids = 0;
  for (U i = 0; i < count; ++i) {
    U delta = 0;
    for (U k = i * 4; k < i * 4 + 4; ++k)
      delta = std::max(delta, U(std::abs(int(expected.rgba8[k]) - int(actual.rgba8[k]))));
    if (delta) ++changed;
    worst = std::max(worst, delta);
    if (expected.entity[i] != actual.entity[i]) ++wrong_ids;
    if (delta || expected.entity[i] != actual.entity[i]) first = std::min(first, i);
  }
  if (first != count) {
    ADD_FAILURE() << changed << " pixels differ, largest code delta " << worst << ", " << wrong_ids
                  << " ids differ; first mismatch at (" << first % width << ", " << first / width << ")";
  }
}

struct Args {
  A overlay, entities, pixels;
  U w, h, first_row, rows;
  A out_id, picture;
};
using ControlBlock = check::push::control::g;
static_assert(sizeof(Args) == ControlBlock::size);
static_assert(offsetof(Args, first_row) == ControlBlock::offset::firstRow);
static_assert(offsetof(Args, rows) == ControlBlock::offset::rows);
static_assert(offsetof(Args, out_id) == ControlBlock::offset::outId);

// Only the test registry sees Y5. Select by the node's section hash, not
// traversal order: the graph can reorder and merge producers.
void fixture(Registry& r, const scene::FrameDescription& desc, const Overlay& y, bool replay) {
  using enum gpu::Access;
  constexpr auto stage = gpu::kStageCompute;
  Implementation i;
  i.kind = replay ? "engine.overlay2d" : output_kind_id(OutputKind::Rgba8);
  i.id = replay ? "control.overlay" : "control.encode";
  i.classes = {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore};
  if (replay) {
    i.forms = {regions::kOverlay, kIds, {}};
  } else {
    Component rgba;
    rgba.name = "rgba";
    rgba.kind = gpu::SlotKind::Bytes;
    rgba.memory = gpu::Memory::Readback;
    rgba.record_bytes = 20;  // one packed plane followed by four linear words per pixel
    ASSERT_TRUE(r.add_form({output, {rgba}, "exact"}));
    i.forms = {output, "", {{regions::kPicture}}};
  }
  auto module = check::control();
  i.exec.modules = {module};
  i.exec.pipelines = {gpu::ComputePipelineDesc{module, replay ? "csReplay" : "csEncode", i.id}};
  i.exec.plan = [replay](std::span<const NodeShape> nodes, const PlanContext& pc) {
    Fragment f;
    PassTemplate p;
    p.name = "control";
    // 40 bytes including replay IDs, 36 for capture plus the output
    // transform. For direct L4 readback budget the measured 156.66 ms
    // per 4K RGBA32F including composite, scaled to the 20-byte output.
    const bool apple = pc.device_class == gpu::DeviceClass::AppleTile;
    const U ps = replay ? 400 : apple ? 1'000 : 24'000;
    p.cost = Cost{apple ? 6'500'000u : 8'000'000u, 0, {{"pixels", ps}}};
    p.cut = CutAxis{"rows", 1, std::nullopt};
    if (replay) {
      f.cpu = true;
      f.slots = {{"Y5", gpu::SlotKind::Bytes, gpu::Memory::Stream}};
      p.uses.push_back({SlotRef::own(0), Read, stage});
      if (nodes[0].ids) {
        f.slots.push_back({"id", gpu::SlotKind::Bytes, gpu::Memory::Stream});
        p.uses.push_back({SlotRef::own(1), Read, stage});
      }
    } else {
      p.uses.push_back({SlotRef::input(0), Read, stage});
    }
    p.uses.push_back({SlotRef::output(), Write, stage});
    if (nodes[0].ids) p.uses.push_back({SlotRef::output(Port::Ids), Write, stage});
    f.passes.push_back(p);
    return f;
  };
  i.exec.sizes = [replay](const SizeContext& c) {
    Sizes s;
    if (replay && (c.width != width || c.height != height)) {
      s.error = "control requires the captured extent";
      return s;
    }
    s.counts = {{"rows", c.height, 1}, {"pixels", A(c.width) * c.height, c.width}};
    if (replay) {
      s.slots = {count * 16};
      if (c.fragment.slots.size() == 2) s.slots.push_back(count * 4);
    }
    return s;
  };
  if (replay) {
    i.exec.cpu = [&](const CpuContext& c) {
      const auto key = c.nodes.front()->params[0].hash;
      for (U k = 0; k < desc.overlay.size(); ++k) {
        if (desc.overlay[k]->hash != key) continue;
        if (y.records.size() < (k + 1) * count * 4 || y.ids.size() != count)
          throw std::runtime_error("incomplete Y5 capture");
        std::memcpy(c.stream[0].data(), y.records.data() + k * count * 4, count * 16);
        // There is no Y5 entity plane except at step zero. Older plans
        // demand one for all steps, but none of those later ids may be read.
        if (c.stream.size() == 2) {
          if (!k) std::memcpy(c.stream[1].data(), y.ids.data(), count * 4);
          else std::memset(c.stream[1].data(), 0xff, count * 4);
        }
        return;
      }
      throw std::runtime_error("unknown overlay in control");
    };
  }
  i.exec.record = [replay](RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    Args push{0, 0, 0, c.width, c.height, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin), 0, 0};
    if (replay) {
      const bool ids = c.uses.size() == 4;
      push.overlay = e->address(c.uses[0][0]);
      push.pixels = e->address(c.uses[ids ? 2 : 1][0]);
      if (ids) {
        push.entities = e->address(c.uses[1][0]);
        push.out_id = e->handle(c.uses[3][0]);
      }
    } else {
      push.picture = e->handle(c.uses[0][0]);
      push.pixels = e->address(c.uses[1][0]);
    }
    e->dispatch(c.pipelines.front(), &push, sizeof push, (c.width + 7) / 8, (push.rows + 7) / 8);
    e->end();
  };
  std::string why;
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
}

void trace_inputs(gpu::trace::TraceDevice& trace, gpu::Recording& rec, const Instance& instance, const Plan& plan, bool overlay) {
  const auto& u = instance.units.front();
  const auto& wiring = plan.nodes[plan.picture].wiring[1];
  if (overlay) ASSERT_EQ(wiring.size(), steps);
  for (U k = 0; overlay && k < steps; ++k) {
    U checked = 0;
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& slot = u.slots[i];
      if (slot.role != SlotSite::Role::Own || slot.node != wiring[k].node || slot.component != 0) continue;
      auto b = trace.bytes(rec, i);
      ASSERT_EQ(b.size(), count * 16);
      U mark;
      std::memcpy(&mark, b.data(), sizeof mark);
      EXPECT_EQ(mark, k + 1);
      ++checked;
    }
    EXPECT_EQ(checked, 1u);
  }
  for (const auto& j : u.judged) {
    const U report[34] = {0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
    auto b = trace.bytes(rec, j.readbacks.at(0));
    const bool paired = instance.works[j.work].nodes.front()->kind->id == trial::paired;
    ASSERT_EQ(b.size(), sizeof(U) * (paired ? 34 : 26));
    std::memcpy(b.data(), report, b.size());
  }
}

enum class Fold { Whole, Swept };
enum class Arithmetic { Pinned, Default };

// Under-size one real node pool for one view, not its output or its
// report. The retry must use the GPU's actual demand. Other steps keep
// their own pre-sized bounds, even though the capacity ID is shared.
void register_short_view(Registry& r, U step, ViewStorage storage) {
  Registry source = r;
  register_view3d(source, storage);
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d") continue;
    auto copy = *item;
    copy.exec.sizes = [measure = item->exec.sizes, step](const SizeContext& c) {
      auto s = measure(c);
      if (!s.error.empty()) return s;
      const auto& slots = c.fragment.slots;
      const auto nodes = std::ranges::find(slots, "nodes", &SlotTemplate::role);
      auto& bytes = s.slots.at(nodes - slots.begin());
      constexpr A capacity = A(count) * 16;
      if (c.nodes.front()->params[2].u != step) bytes = capacity * 32;
      else if (c.learned[0] == capacity) bytes = 32;
      return s;
    };
    std::string error;
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
    for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
  }
}

// Retry projection, not a report. No previous complete frame yet: if the
// node list failed, a downstream queue or edge count may still be hidden.
// Budget one small-tail ticket per nine links (the minimum list length),
// and scale the initial edge allowance by the observed list pressure.
// Keep the real verdict and all bounds; the guess can still be too small.
template<class F>
auto project_cold(const SizeContext& c, const F& calculate, bool requested, bool apple) {
  const A pixels = A(c.width) * c.height;
  if (c.learned.empty()) return calculate(c);
  const A nodes = c.learned[0].value_or(0);
  if (nodes <= pixels || nodes > UINT32_MAX / 8) return calculate(c);
  std::array<std::optional<A>, 6> projected;
  if (c.learned.size() != projected.size()) throw std::logic_error("unexpected view pool layout");
  std::copy_n(c.learned.begin(), projected.size(), projected.begin());
  A edges;
  if (requested) {
    A deferred = 0;
    for (U i = 2; i < projected.size(); ++i)
      deferred = std::min(pixels, deferred + std::min(pixels, projected[i].value_or(0)));
    edges = testing::cold_edges(pixels, nodes, deferred);
  } else {
    edges = testing::forecast_records(std::min(pixels, (nodes + 15) / 16), 0, 1, pixels);
    projected[2] = std::max(projected[2].value_or(0), std::min(pixels, nodes / 9));
  }
  projected[1] = std::max(projected[1].value_or(0), edges);
  const PoolLimits limits{pixels, c.slot_bytes_limit, c.dispatch_bound_ps, c.dispatch_limit, apple};
  PoolLimits::Records effective;
  for (U i = 0; i < projected.size(); ++i) effective[i] = projected[i].value_or(0);
  if (!limits.fit(effective)) return calculate(c);
  auto hint = c;
  hint.learned = projected;
  return calculate(hint);
}

void register_projection(Registry& r, ViewStorage storage, CountLinks counts) {
  Registry source = r;
  register_view3d(source, storage, counts);
  const bool requested = counts == CountLinks::Requested;
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d") continue;
    auto copy = *item;
    ASSERT_EQ(copy.classes.size(), 1u);
    const bool apple = copy.classes.front() == gpu::DeviceClass::AppleTile;
    copy.exec.outputs = [f = item->exec.outputs, requested, apple](const SizeContext& c) {
      return project_cold(c, f, requested, apple);
    };
    copy.exec.sizes = [f = item->exec.sizes, requested, apple](const SizeContext& c) {
      return project_cold(c, f, requested, apple);
    };
    std::string error;
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
    for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
  }
}

constexpr U feedback_lag = 4;

struct Cycle {
  bool enabled = false;
  U fail = UINT32_MAX;  // force just this view's node overflow
  LocalCapacityTable* history = nullptr;  // instead, start cold and learn across frames
  std::array<A, 6>* previous = nullptr;
  U position = UINT32_MAX;  // finite only in the first-encounter comparison
  U horizon = 1;
  bool capacity_only = false;
  bool compare_policy = false, candidate = false;
  bool early_test = false, requested = false;
  bool capture_large = false;
  U group_limit = 0;
  bool share = false;
  bool short_capture = false;
  A per_view = count * 16, retained = count * 16;
};

A node_capacity(const Work& w) {
  const auto& slots = w.fragment->slots;
  const auto nodes = std::ranges::find(slots, "nodes", &SlotTemplate::role);
  return w.sizes.slots.at(nodes - slots.begin()) / 32;
}

// No shaders on the trace device. For the learning control the complete
// list reveals a ticket demand that could not be trusted on the first try.
// Use actual capacities, so both retry growth and next-frame learning matter.
void trace_demand(gpu::trace::TraceDevice& trace, gpu::Recording& rec, const Instance& inst, Cycle cycle) {
  for (const auto& j : inst.units.front().judged) {
    const auto& w = inst.works[j.work];
    const U step = w.nodes.front()->params[2].u;
    if (cycle.short_capture && w.nodes.front()->kind->id == trial::source) {
      const U avail = U(w.sizes.output_bytes[0][1] / 4);
      std::array<U, 26> words{avail, avail, avail < 808 ? 808 - avail : 0, 0};
      auto b = trace.bytes(rec, j.readbacks.at(0));
      ASSERT_EQ(b.size(), sizeof words);
      std::memcpy(b.data(), words.data(), sizeof words);
      continue;
    }
    const bool prefix = cycle.position != UINT32_MAX && step == 0;
    if (!prefix && step != (cycle.history ? 3 : cycle.fail)) continue;
    const U nodes = U(node_capacity(w)), need = cycle.history ? count + 100 : 101;
    const U tickets = U(w.sizes.counts.at(0).total);
    std::array<U, 26> report{0, 8 * nodes, 0, 0, 0, 16, 0, 0, 0, 0, 0, 2 * tickets};
    if (nodes < need) {
      report[0] = report[1];
      report[2] = 8 * (need - nodes);
    } else if (cycle.history && tickets < 2000) {
      report[10] = report[11];
      report[12] = 2 * (2000 - tickets);
    }
    if (cycle.position != UINT32_MAX) {
      // Only a complete list can report all tickets; only a complete
      // ticket queue can expose the last of the edges.
      // Frame 4 needs the ticket floor and migration room. From frame
      // 5 the nodes also rise beyond what a one-frame trend covers.
      constexpr U motion[] = {172800, 175800, 178800, 181800, 183000, 191000, 193000, 195000};
      ASSERT_LT(cycle.position, std::size(motion));
      const U n = motion[cycle.position], t = 8400 + cycle.position * 300;
      const U e = nodes < n ? 6400 : tickets < t ? 8200 : 10600 + cycle.position * 100;
      report = {};
      auto bump = [&](U at, U words, U cap, U requests) {
        report[at] = words * std::min(requests, cap);
        report[at + 1] = words * cap;
        report[at + 2] = words * (requests - std::min(requests, cap));
      };
      const U medium = cycle.early_test ? 180 + 20 * cycle.position :
          7 + 32 * cycle.position + (cycle.position >= feedback_lag ? 300 : 0);
      // Position zero loses the whole prefix. Other cold frames
      // must still carry their successful opening when possible.
      const bool zero_cut = cycle.early_test || (cycle.compare_policy && cycle.position == 0);
      bump(0, 8, nodes, prefix && !zero_cut ? 34 * medium : n);
      bump(4, 16, U(w.sizes.output_bytes[0][4] / 64), prefix ? 1 : e);
      bump(10, 2, tickets, prefix || (nodes < n && !cycle.requested) ? 0 : t);
      // The only medium-tail pixels belong to the accepted prefix.
      bump(14, 2, U(w.sizes.counts.at(1).total), prefix && (nodes >= n || !cycle.early_test || cycle.requested) ? medium : 0);
    }
    auto b = trace.bytes(rec, j.readbacks.at(0));
    ASSERT_EQ(b.size(), sizeof report);
    std::memcpy(b.data(), report.data(), b.size());
  }
}

// Count the pages issued even for a condemned suffix. Indirect groups
// are the complete granted tickets, not the demand or an atomic overshoot.
// Keep counts by class so another quantum can be priced offline without
// changing a dispatch bound, and never time anything under validation.
void account_pages(const Work& w, const std::array<U, 26>& report, bool trace, bool suppressed, Result& result) {
  ASSERT_GT(report[1], 0u);
  A reserved = 0, active = 0;
  std::cout << "pages attempt=" << result.attempts << " step=" << w.nodes.front()->params[2].u
            << " capacity/quantum/granted=";
  for (U bucket = 0; bucket < 4; ++bucket) {
    const auto& size = w.sizes.counts.at(bucket);
    ASSERT_TRUE(size.worst);
    const A q = *size.worst;
    const U at = 10 + 4 * bucket;
    if (!trace) ASSERT_EQ(report[at + 1], 2 * size.total);
    const U words = std::min(report[at], report[at + 1]);
    ASSERT_EQ(words % 2, 0u);
    const A granted = suppressed ? 0 : words / 2;
    ASSERT_LE(granted, size.total);
    std::cout << size.total << "/" << q << "/" << granted << ",";
    if (!size.total) continue;
    ASSERT_GT(q, 0u);
    reserved += (size.total + q - 1) / q;
    active += (granted + q - 1) / q;
  }
  ASSERT_EQ(reserved, w.sizes.bands);
  result.pages += reserved;
  result.active_pages += active;
  std::cout << " reserved=" << reserved << " active=" << active << "\n";
}

// Only a successful attempt may supply the picture. An opening pick
// already copied in an earlier attempt survives only on explicit carry.
void submit_attempt(gpu::Device& d, gpu::trace::TraceDevice* trace, const InstanceContext& ctx,
                    const Instance& inst, const std::shared_ptr<gpu::Frame>& frame, bool overlay,
                    Cycle cycle, Result& result, UnitOutcome& out, U& id_segment) {
  const auto& u = inst.units.front();
  ASSERT_TRUE(u.recycling.declined.empty()) << u.recycling.declined;
  ASSERT_EQ(u.recycling.views, cycle.enabled ? steps : 0u);
  if (cycle.enabled) {
    U pieces = 0;
    for (const auto& slot : u.slots)
      if (slot.role == SlotSite::Role::Product && ctx.plan->products[slot.index].form == kY10) ++pieces;
    ASSERT_EQ(pieces, 5u) << "recycling not selected";
  }
  regions::ProducerCounts work;
  regions::CounterScope charging(&work);
  std::string why;
  ASSERT_TRUE(prepare(inst, 0, *frame, ctx, &why)) << why;
  auto rec = d.record(frame, u.graph, u.bindings, u.labels);
  ASSERT_TRUE(record(inst, 0, *rec, d, ctx, &why)) << why;
  if (trace) {
    ASSERT_NO_FATAL_FAILURE(trace_inputs(*trace, *rec, inst, *ctx.plan, overlay));
    ASSERT_NO_FATAL_FAILURE(trace_demand(*trace, *rec, inst, cycle));
    if (cycle.capture_large) {
      for (U i = 0; i < u.slots.size(); ++i) {
        const auto& slot = u.slots[i];
        if (slot.role != SlotSite::Role::Product || ctx.plan->products[slot.index].form != output) continue;
        ASSERT_FALSE(u.graph.slots[i].carried);
        auto b = trace->bytes(*rec, i);
        std::memset(b.data(), int(16 * cycle.position + result.attempts + 1), b.size());
      }
    }
    if (cycle.capacity_only || cycle.capture_large) {
      // Trace does not execute the composite. Model its ID write just
      // as we model the queue reports. Never refill a carried pick.
      for (U i = 0; i < u.slots.size(); ++i) {
        const auto& slot = u.slots[i];
        if (slot.role != SlotSite::Role::Product || u.graph.slots[i].carried ||
            ctx.plan->products[slot.index].form != regions::kPicking) continue;
        auto b = trace->bytes(*rec, i);
        const auto& settings = *ctx.preset->table.settings;
        ASSERT_EQ(b.size(), A(settings.output_width) * settings.output_height * sizeof(U));
        std::memset(b.data(), int(cycle.position + 1), b.size());
      }
    }
  }
  result.work += work;
  ++result.attempts;
  result.views += U(u.judged.size());
  result.width = ctx.preset->table.settings->output_width;
  result.height = ctx.preset->table.settings->output_height;
  const U pixels = result.width * result.height;
  if (!cycle.capacity_only) {
    result.rgba8.resize(pixels * 4);
    result.linear.resize(pixels * 4);
  }
  U copied = result.entity.empty() ? 0u : 2u;
  const bool carried = !result.entity.empty();
  result.entity.resize(pixels);
  result.charge = std::max(result.charge, frame->reserved());
  std::array<std::array<U, 26>, steps> reports{};
  out.assign(u.graph.segments.size(), {false, gpu::Outcome::Completed, {}});
  rec->onSegment([&](gpu::SegmentEvent& event) {
    const U k = event.segment();
    out[k] = {true, event.completion().outcome, {}};
    if (out[k].outcome != gpu::Outcome::Completed) return;
    out[k].verdict = judge(inst, 0, k, *rec);
    if (!trace) {
      for (const auto& j : u.judged) {
        if (j.segment != k) continue;
        auto bytes = rec->readback(j.readbacks.front());
        const bool paired = inst.works[j.work].nodes.front()->kind->id == trial::paired;
        if (bytes.size() != sizeof(U) * (paired ? 34 : 26)) continue;
        U words[34]{};
        std::memcpy(words, bytes.data(), bytes.size());
        if (paired) {
          result.short_tickets += words[10] / 2;
          for (U i = 0; i < result.tail32.size(); ++i) result.tail32[i] += words[26 + i];
        }
        const auto n = A(words[0]) / 8;
        if (inst.works[j.work].nodes.front()->kind->id == trial::source) result.retained_nodes += n;
        else {
          if (cycle.share && words[9]) result.paired_limit = true;  // Report::truncated
          result.view_nodes += n;
          result.peak_nodes = std::max(result.peak_nodes, n);
          for (U q = 0; q < 4; ++q) result.tail_tickets += words[10 + q * 4] / 2;
        }
      }
    }
    if (cycle.position != UINT32_MAX) {
      for (const auto& j : u.judged) {
        if (j.segment != k) continue;
        auto b = rec->readback(j.readbacks.front());
        const U step = inst.works[j.work].nodes.front()->params[2].u;
        if (step < steps && b.size() == sizeof reports[step])
          std::memcpy(reports[step].data(), b.data(), b.size());
      }
    }
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& slot = u.slots[i];
      if (slot.role != SlotSite::Role::Product || slot.last_segment != std::int32_t(k)) continue;
      const auto& form = ctx.plan->products[slot.index].form;
      if (form != output && form != regions::kPicking) continue;
      const auto b = rec->readback(i);
      if (b.size() != pixels * (form == output ? 20 : 4)) continue;
      if (form == output) {
        if (cycle.capacity_only) continue;
        std::memcpy(result.rgba8.data(), b.data(), pixels * 4);
        std::memcpy(result.linear.data(), b.data() + pixels * 4, pixels * 16);
        copied |= 1;
      } else {
        std::memcpy(result.entity.data(), b.data(), b.size());
        id_segment = k;
        copied |= 2;
      }
    }
  });
  std::vector<gpu::SegmentRef> refs;
  for (U k = 0; k < out.size(); ++k) refs.push_back({rec, k});
  const auto serial = d.submit(refs);
  ASSERT_NE(serial, 0u) << rec->refusal();
  if (trace) trace->completeAll();
  const auto done = d.wait(serial);
  ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
  ASSERT_EQ(d.errorCount(), 0u);
  result.gpu.add(done);
  for (const auto& o : out) {
    ASSERT_TRUE(o.submitted);
    ASSERT_EQ(o.outcome, gpu::Outcome::Completed);
    ASSERT_FALSE(o.verdict.reject);
    for (U n = 0; n < o.verdict.count; ++n) {
      const auto [cap, demand] = o.verdict.demands[n];
      std::cout << "overflow segment=" << (&o - out.data()) << " pool=" << inst.capacities.at(cap).role
                << " demand=" << demand << " records\n";
    }
  }
  ASSERT_EQ(copied, cycle.capacity_only ? 2u : 3u);
  if (cycle.position != UINT32_MAX) {
    // An accepted stored prefix contributes its demand across attempts;
    // nothing from a failed recycled fold or a condemned suffix does.
    const auto stop = cutoff(out);
    for (const auto& j : u.judged) {
      const auto& w = inst.works.at(j.work);
      const U step = w.nodes.front()->params[2].u;
      const auto& report = reports.at(step);
      const bool suppressed = cycle.requested && (report[2] || report[3]);
      if (suppressed) {
        const bool repeated = result.early_mask & (1u << step);
        result.early_mask |= 1u << step;
        for (U q = 0; q < 4; ++q) {
          gpu::BumpCounterWords queue{};
          std::memcpy(&queue, &report[10 + 4 * q], sizeof queue);
          const auto demand = queue.demand(gpu::BumpForm::Guarded) / 2;
          if (repeated) ASSERT_EQ(result.early_tickets[step][q], demand);
          result.early_tickets[step][q] = demand;
        }
      }
      if (cycle.capacity_only)
        ASSERT_NO_FATAL_FAILURE(account_pages(w, report, trace != nullptr, suppressed, result));
      if (stop && (cycle.enabled || j.segment >= *stop)) continue;
      ASSERT_GT(report[1], 0u);
      ASSERT_FALSE(result.fitted & (1u << step));
      result.fitted |= 1u << step;
      constexpr U offsets[] = {0, 4, 10, 14, 18, 22}, words[] = {8, 16, 2, 2, 2, 2};
      for (U i = 0; i < result.demand.size(); ++i) {
        const U at = offsets[i];
        ASSERT_LE(report[at], report[at + 1]);
        ASSERT_EQ(report[at] % words[i], 0u);
        result.accepted[step][i] = report[at] / words[i];
        result.demand[i] = std::max(result.demand[i], result.accepted[step][i]);
      }
    }
  }
  ASSERT_EQ(id_segment == UINT32_MAX, carried);
  std::cout << "attempt=" << result.attempts << " recycle=" << cycle.enabled << " views=" << u.judged.size()
            << " draws=" << work.view_draws << " triangles=" << work.view_triangles
            << " stream=" << work.view_stream_bytes << " charge=" << frame->reserved()
            << " overflow=" << bool(cutoff(out)) << "\n";
}

void replay(const InstanceContext& ctx, Instantiated& inst, std::shared_ptr<gpu::Frame>& frame,
            const UnitOutcome& out, Cycle cycle, Result& result, U id_segment) {
  const auto failed = *cutoff(out);
  const auto& u = inst.instance->units.front();
  U bad = 0, first = steps;
  for (const auto& j : u.judged) {
    const auto& w = inst.instance->works[j.work];
    const auto& verdict = out[j.segment].verdict;
    if (!verdict.retry) continue;
    ++bad;
    const U step = w.nodes.front()->params[2].u;
    if (j.segment == failed) first = step;
    if (cycle.history) continue;
    if (cycle.short_capture) {
      ASSERT_EQ(w.nodes.front()->kind->id, trial::source);
      ASSERT_EQ(step, 0u);
    } else ASSERT_EQ(step, cycle.fail);
    ASSERT_EQ(verdict.count, 1u);
    ASSERT_EQ(verdict.demands[0].first, w.capacities.front());
    ASSERT_GT(verdict.demands[0].second, 1u);
  }
  ASSERT_LT(first, steps);
  if (!cycle.history) ASSERT_EQ(bad, 1u);
  auto retrying = retry(*inst.instance, std::span(&out, 1), ctx);
  ASSERT_TRUE(retrying.instance) << retrying.error;
  ASSERT_EQ(retrying.instance->units.size(), 1u);
  const auto& next = retrying.instance->units.front();
  ASSERT_EQ(next.continues, 0u);
  const U prefix = cycle.enabled ? 0 : first;
  ASSERT_EQ(next.judged.size(), steps - prefix + cycle.short_capture);
  std::array<bool, steps> seen{};
  for (const auto& j : next.judged) {
    const auto& w = retrying.instance->works.at(j.work);
    const U k = w.nodes.front()->params[2].u;
    if (cycle.short_capture && w.nodes.front()->kind->id == trial::source) {
      ASSERT_EQ(w.sizes.output_bytes[0][1] / 32, out.at(failed).verdict.demands[0].second);
      continue;
    }
    ASSERT_GE(k, prefix);
    ASSERT_FALSE(seen.at(k));
    seen[k] = true;
    if (k == cycle.fail) ASSERT_EQ(node_capacity(w), out.at(failed).verdict.demands[0].second);
  }
  bool carry_pick = false;
  for (U i = 0; i < next.slots.size(); ++i) {
    const auto& slot = next.slots[i];
    if (slot.role != SlotSite::Role::Product || !next.graph.slots[i].carried) continue;
    const auto& form = ctx.plan->products[slot.index].form;
    if (cycle.enabled) ASSERT_NE(form, kY10);
    if (form == regions::kPicking) carry_pick = true;
  }
  if (carry_pick) {
    // No write here means the previous attempt already carried the pick.
    if (id_segment != UINT32_MAX) ASSERT_LT(id_segment, failed);
  } else {
    result.entity.clear();
  }
  if (cycle.candidate && !failed && !std::ranges::any_of(next.graph.slots, &gpu::SlotDecl::carried)) {
    // The single Keep-only frame is drained. Nothing has been published,
    // no surface or product claim needs retiring, and all reports are in.
    auto& device = *ctx.device;
    auto fresh = ctx;
    fresh.demands = retrying.instance->demands;
    ASSERT_EQ(result.fitted, 0u);
    ASSERT_FALSE(carry_pick);
    frame->release();
    frame.reset();
    ASSERT_EQ(device.frameBudget().used(), 0u);
    ASSERT_TRUE(device.reclaim());
    auto made = instantiate(fresh);
    ASSERT_TRUE(made.instance) << made.error;
    ASSERT_EQ(made.instance->demands, fresh.demands);
    ASSERT_EQ(made.instance->units.size(), 1u);
    const auto& unit = made.instance->units.front();
    ASSERT_EQ(unit.judged.size(), steps);
    ASSERT_FALSE(unit.continues);
    auto a = testing::serial_admit(device, unit.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    frame = std::move(a.frame);
    inst = std::move(made);
    ++result.readmissions;
    return;
  }
  if (const auto more = growth(next, *frame))
    ASSERT_EQ(frame->grow(gpu::kWholeFrame, more, nullptr), gpu::Grow::Granted);
  inst = std::move(retrying);
}

// A frame-local data edge, never a history hit. Same step keys, ordered
// composite, output and opening ID walk as build_today without overlays.
BuildResult shared_graph(const scene::FrameDescription& desc, const RegistrySnapshot& registry) {
  GraphBuilder b(registry);
  const auto& v = *desc.view;
  const auto& s = *desc.scene3;
  const auto params = [&](U k) { return Params{Value::of(v.hash), Value::of(s.hash), Value::u32(k)}; };
  auto fixed = b.add(trial::source, params(0));
  std::vector<Input> views, overlays;
  for (U k = 0; k < scene::scene3_steps(desc); ++k) {
    views.push_back(Input::of(b.add(trial::paired, params(k), {{Input::of(fixed)}})));
    overlays.push_back(Input::absent());
  }
  auto picture = b.add("engine.composite", {Value::f32s(v.background), Value::f32s(v.frame_size)}, {views, overlays});
  b.picture(picture);
  b.root(RootKind::Output, b.add(output_kind_id(OutputKind::Rgba8), {}, {{Input::of(picture)}}));
  b.root(RootKind::Ids, picture);
  return b.build();
}

void run_graph(gpu::Device& d, gpu::trace::TraceDevice* trace,
               const std::shared_ptr<const scene::FrameDescription>& source,
               const ResourceFn& resources, TestStore& meshes, ShapeCache& shapes, const Overlay& y,
               Result& result, Fold fold = Fold::Whole, Arithmetic arithmetic = Arithmetic::Pinned,
               bool cut = false, bool control = false, Cycle cycle = {}) {
  const auto& desc = *source;
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  if (cycle.previous) ASSERT_NE(cycle.history, nullptr);
  const auto storage = cycle.enabled ? ViewStorage::Recyclable : ViewStorage::Stored;
  const auto counts = cycle.requested ? CountLinks::Requested : CountLinks::Granted;
  if (cycle.share) {
    ASSERT_TRUE(cycle.requested && !cycle.history && !cycle.capacity_only);
    ASSERT_TRUE(std::ranges::all_of(desc.overlay, [](const auto& o) { return o->draws.empty(); }));
    trial::register_pair(r, storage);
  } else if (cycle.fail != UINT32_MAX) {
    ASSERT_TRUE(!cycle.history && cycle.fail < steps);
    ASSERT_NO_FATAL_FAILURE(register_short_view(r, cycle.fail, storage));
  } else if (cycle.previous && !cycle.history->size()) {
    ASSERT_NO_FATAL_FAILURE(register_projection(r, storage, counts));
  } else if (control) {
    ASSERT_NE(trace, nullptr);
    ASSERT_NO_FATAL_FAILURE(testing::register_undeclared(r));
  } else {
    register_view3d(r, storage, counts);
  }
  if (arithmetic == Arithmetic::Default) {
    regions::testing::default_contraction(r);
  } else {
    regions::register_composite(r);
  }
  ASSERT_NO_FATAL_FAILURE(fixture(r, desc, y, false));
  ASSERT_NO_FATAL_FAILURE(fixture(r, desc, y, true));
  auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  // Trace exercises the same roots and counters without allocating a
  // multi-gigabyte host frame. Only native runs supply 4K demand.
  const bool large = (cycle.capacity_only || cycle.capture_large) && !trace;
  s.output_width = large ? 3840 : cycle.capture_large ? 256 : width;
  s.output_height = large ? 2160 : cycle.capture_large ? 144 : height;
  const U pixels = s.output_width * s.output_height;
  s.shutter_steps = steps;
  s.samples_3d = 4;
  s.view_transform = "AgX";
  s.output_transform = "sRGB";
  std::string why;
  // The real scene, not the deliberately generous pool, now sets
  // the walk count. Force a cut on both classes even for a 320px view.
  constexpr U tight_ns = 100'000;
  if (cycle.group_limit) {
    auto entry = std::make_unique<schema::TuningEntryT>();
    entry->name = "dispatch_limit";
    entry->value = cycle.group_limit;
    preset->tuning->entries.push_back(std::move(entry));
  }
  if (cut) {
    auto entry = std::make_unique<schema::TuningEntryT>();
    entry->name = "dispatch_ns";
    entry->value = tight_ns;
    preset->tuning->entries.push_back(std::move(entry));
  }
  auto resolved = resolve_preset(*preset, *registry, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(resolved) << why;
  TodayRoots roots{{OutputKind::Rgba8}, false, true};
  if (cycle.capacity_only) roots.outputs.clear();
  const auto built = cycle.share ? shared_graph(desc, *registry) : build_today(desc, *registry, roots);
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  const auto plan = lower(canon.shape, *resolved, *registry);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(d, d.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  LocalCapacityTable capacities;
  // A wiring test, not the overflow test. A non-fitting report fails this control.
  const auto impl = view_implementation(d.deviceClass(), counts);
  const char* view_kind = cycle.share ? trial::paired : "engine.view3d";
  if (cycle.share) capacities.learn({trial::source, impl, "nodes", resolved->key}, cycle.short_capture ? 1 : cycle.retained);
  capacities.learn({view_kind, impl, "nodes", resolved->key}, cycle.per_view);
  capacities.learn({view_kind, impl, "edges", resolved->key}, count);
  // Pre-size the comparison, as for nodes and edges. Growth and replay
  // are separate tests. No more than one ticket per pixel.
  // Roughly twice the 8,427–8,468 tickets measured on this 320px W-3d
  // camera on Metal. Classification uses raw links before masks and
  // deduplication, not the visible layer count.
  capacities.learn({view_kind, impl, "tail32", resolved->key}, 16'384);
  capacities.learn({view_kind, impl, "tail128", resolved->key}, 512);
  regions::Producers data;
  {
    regions::WorkerScope scope(nullptr, &shapes);
    data.view = std::make_shared<const FrameData>(source, s, resources, meshes);
  }
  const regions::FrameContext view(source, s, resources, data, footprint(data.view), fold == Fold::Swept);
  InstanceContext ctx;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  ctx.registry = registry;
  ctx.preset = &*resolved;
  ctx.resolver = &resolver;
  ctx.capacities = cycle.history ? cycle.history : &capacities;
  ctx.device = &d;
  ctx.frame = view.context();
  ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
  ASSERT_TRUE(ctx.pipelines) << why;
  regions::WorkerScope worker(nullptr, &shapes);
  auto inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  const auto& need = inst.instance->units.front().reservation;
  if (cycle.capacity_only || cycle.compare_policy) {
    const auto pool = tk::framePool(d);
    std::cout << "admission scratch=" << need.scratch << " pool=" << pool.bytes << " idle=" << pool.idleBytes
              << " live=" << d.frameBudget().used() << " limit=" << pool.limit << std::endl;
    ASSERT_EQ(d.frameBudget().used(), 0u);
  }
  auto a = (cycle.capacity_only || cycle.compare_policy) ? testing::serial_admit(d, need) : d.admit(d.frameBudget(), need);
  ASSERT_TRUE(a.frame) << a.what;
  result = {};
  result.initial_bytes = inst.instance->units.front().reservation.total();
  result.node_pool = {view_kind, impl, "nodes", resolved->key};
  const auto& u = inst.instance->units.front();
  ASSERT_EQ(u.judged.size(), scene::scene3_steps(desc) + cycle.share);
  {
    U split = 0;
    for (const auto& site : u.passes) {
      if (site.kind != PassSite::Kind::Work) continue;
      const auto& work = inst.instance->works[site.work];
      const auto& pass = work.fragment->passes.at(site.tmpl);
      if (pass.kind != gpu::PassKind::Compute) continue;
      ASSERT_TRUE(site.estimated);
      if (cut && site.estimate_ps > A(tight_ns) * 1000) {
        EXPECT_EQ(d.deviceClass(), gpu::DeviceClass::VulkanCore);
        EXPECT_EQ(pass.name, "tail");
        EXPECT_FALSE(inst.instance->reports.empty());
      }
      if (pass.name == "resolve" && site.chunk.index == 0 && site.chunk.count > 1) ++split;
    }
    const bool expect_split = cut || (large && d.deviceClass() == gpu::DeviceClass::AppleTile);
    ASSERT_EQ(split, expect_split ? scene::scene3_steps(desc) : 0u);
  }
  if (fold == Fold::Swept) {
    ASSERT_TRUE(view.local());
    ASSERT_GT(view.active(), 0u);
    // Only recorded work has sizes. An earlier colour-only draft for
    // the same picture can be superseded when its opening pick is demanded.
    const auto active = std::ranges::find_if(u.works, [&](U i) {
      return inst.instance->works[i].node == plan.plan->picture;
    });
    ASSERT_NE(active, u.works.end());
    const auto& work = inst.instance->works[*active];
    const auto& slots = work.fragment->slots;
    const auto slot = std::ranges::find(slots, "runs", &SlotTemplate::role);
    ASSERT_NE(slot, slots.end());
    const auto runs = work.sizes.slots.at(slot - slots.begin());
    EXPECT_EQ(runs, view.run_bytes());
    EXPECT_LT(runs, pixels * 32);
  }
  std::cout << "composite: " << view.active() << " active tiles, " << view.run_bytes()
            << " run bytes, unit reservation " << u.reservation.total() << "\n";
  for (;;) {
    const auto& unit = inst.instance->units.front();
    if (trace) {
      const U sizes = cycle.fail != UINT32_MAX && unit.judged.size() > 1 ? 2 : 1;
      ASSERT_NO_FATAL_FAILURE(testing::check_scratch(*inst.instance, control, sizes, cycle.share));
    }
    UnitOutcome out;
    U id_segment = UINT32_MAX;
    ASSERT_NO_FATAL_FAILURE(submit_attempt(d, trace, ctx, *inst.instance, a.frame, !y.records.empty(),
                                          cycle, result, out, id_segment));
    if (!cutoff(out)) break;
    if (result.paired_limit) {
      // Raw pre-occlusion depth can exceed the limit even if the visible
      // list fits. Discard everything, including picks. Charge both runs.
      ASSERT_TRUE(cycle.share);
      a.frame->release();
      a.frame.reset();
      Result fallback;
      cycle.share = cycle.short_capture = false;
      cycle.per_view = count * 16;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, source, resources, meshes, shapes, y, fallback,
                                        fold, arithmetic, cut, control, cycle));
      result.work += fallback.work;
      result.attempts += fallback.attempts;
      result.views += fallback.views;
      result.charge = std::max(result.charge, fallback.charge);
      result.view_nodes += fallback.view_nodes;
      result.peak_nodes = std::max(result.peak_nodes, fallback.peak_nodes);
      result.tail_tickets += fallback.tail_tickets;
      result.linear = std::move(fallback.linear);
      result.rgba8 = std::move(fallback.rgba8);
      result.entity = std::move(fallback.entity);
      return;
    }
    ASSERT_TRUE(cycle.history || cycle.fail != UINT32_MAX || cycle.short_capture) << "pre-sized control overflowed";
    ASSERT_LT(result.attempts, cycle.history ? 8u : 2u) << "unexpected repeated overflow";
    ASSERT_NO_FATAL_FAILURE(replay(ctx, inst, a.frame, out, cycle, result, id_segment));
  }
  a.frame->release();
  if (cycle.capacity_only || cycle.compare_policy) {
    // Isolate this arm's scratch and retry-growth chunks from the next
    // arm. The 4K job owns reclaim and never reports a delivery rate.
    ASSERT_EQ(d.frameBudget().used(), 0u);
    const auto pool = tk::framePool(d);
    ASSERT_TRUE(d.reclaim());
    std::cout << "released pool=" << pool.bytes << " idle=" << pool.idleBytes
              << " idle_after_trim=" << tk::framePool(d).idleBytes << "\n";
  }
  if (cycle.fail != UINT32_MAX) ASSERT_EQ(result.attempts, 2u) << "one-node pool did not overflow";
  if (cycle.previous) {
    ASSERT_EQ(result.fitted, (1u << steps) - 1);
    const auto& last = *inst.instance;
    const auto& w = last.works.at(last.units.front().judged.front().work);
    ASSERT_EQ(w.capacities.size(), result.demand.size());
    LocalCapacityTable next;
    const PoolLimits limits{pixels, resolved->tuning("slot_bytes_limit").value_or(0),
                            resolved->tuning("dispatch_ns").value_or(0) * 1000,
                            resolved->tuning("dispatch_limit").value_or(0),
                            d.deviceClass() == gpu::DeviceClass::AppleTile};
    const auto floor = limits.active_pages();
    const auto ceilings = limits.ceilings();
    PoolLimits::Records hints{};
    for (U i = 0; i < result.demand.size(); ++i) {
      const A n = result.demand[i];
      const A cap = ceilings[i];
      const A page = i < 2 ? 0 : cycle.candidate ? floor[i - 2] : 1;
      auto& hint = hints[i];
      hint = testing::forecast_records(n, cycle.previous->at(i), cycle.horizon, cap, page);
      if (!cycle.candidate && i == 3) {
        // Pixels can cross the 32-link threshold abruptly while the
        // combined population changes little. Give only tail128 room
        // for one move per 32 adjacent-class pixels per position.
        const A spare = (cycle.horizon * (result.demand[2] + result.demand[3]) + 31) / 32;
        hint = std::max(hint, std::min(cap, n + spare));
      }
    }
    if (limits.fit(hints)) {
      for (U i = 0; i < hints.size(); ++i)
        if (hints[i]) next.learn(last.capacities.at(w.capacities.at(i)), hints[i]);
    }
    *cycle.previous = result.demand;
    *cycle.history = std::move(next);
  } else if (cycle.history) {
    for (const auto& [key, n] : inst.instance->demands) cycle.history->learn(key, n);
  }
}

// The producer still renders all eight 3D views. Change only how their
// pixels are combined, and compare before the output transform as well.
void check_movers(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  const auto bytes = snapshot(workload, Shot::Movers);
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
  ASSERT_EQ(std::ranges::count_if(desc->scene3->draws, [](auto& draw) { return draw.model.size() == steps; }), 4);
  TestStore cache(d);
  ShapeCache shapes;
  if (trace) {
    Result before;
    for (auto fold : {Fold::Whole, Fold::Swept})
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, before,
                                        fold, Arithmetic::Pinned, false, true));
  }
  Result whole, swept;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, whole));
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, swept, Fold::Swept));
  // The two paths could agree by accidentally repeating the opening pose.
  // Actually broadcast that pose through the same eight-step whole fold.
  const auto frozen_bytes = snapshot(workload, Shot::Frozen);
  auto first = scene::describe_snapshot(frozen_bytes, diagnostics);
  ASSERT_TRUE(first);
  ASSERT_FALSE(scene::validate_description(*first, steps).has_errors());
  ASSERT_EQ(scene::scene3_steps(*first), 1u);
  ASSERT_NE(first->scene3->hash, desc->scene3->hash);
  Result frozen;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, first, resources, cache, shapes, {}, frozen));
  if (trace) return;  // recorded the graph and checked sizing, no shader results
  ASSERT_TRUE(std::ranges::any_of(whole.entity, [](U id) { return id != 0; }));
  EXPECT_EQ(whole.entity, frozen.entity);
  bool motion = false;
  for (U i = 0; i < count; ++i)
    if (std::memcmp(whole.linear.data() + 4 * i, frozen.linear.data() + 4 * i, 3 * sizeof(U))) {
      motion = true;
      break;
    }
  EXPECT_TRUE(motion) << "the whole frame is identical to eight copies of the opening pose";
  compare_pixels(whole, swept);
  const auto mismatch = std::ranges::mismatch(whole.linear, swept.linear);
  EXPECT_EQ(mismatch.in1, whole.linear.end()) << "first differing linear word " << mismatch.in1 - whole.linear.begin();
}

void check_deep(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const auto shot = testing::deep_colour(width, height);
  const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(shot.mesh); };
  TestStore cache(d);
  ShapeCache shapes;
  Result result;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, shot.frame, resources, cache, shapes, {}, result));
  if (!trace) ASSERT_TRUE(testing::check_deep_colour(width, height, result.linear, result.rgba8, result.entity));
  // A 16-group grid forces both axes of the shallow dispatch to
  // iterate. The active deep ticket is beyond the argument writer's
  // first 512 outputs (the first class reserves 16,384 / 16 pages).
  Result narrow;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, shot.frame, resources, cache, shapes, {}, narrow,
                                    Fold::Whole, Arithmetic::Pinned, false, false, {.group_limit = 16}));
  if (!trace) {
    ASSERT_EQ(narrow.linear, result.linear);
    ASSERT_EQ(narrow.rgba8, result.rgba8);
    ASSERT_EQ(narrow.entity, result.entity);
  }
}

TEST(ViewControlTrace, DeepColourAndOpeningPick) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    ASSERT_NO_FATAL_FAILURE(check_deep(trace->device(), trace.get()));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

TEST(ViewControl, DeepColourAndOpeningPick) {
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(), "metal");
#else
  ASSERT_EQ(tk::executor(), "vulkan");
#endif
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check_deep(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControlTrace, FourMoversWithFixedCameraAndCards) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    ASSERT_NO_FATAL_FAILURE(check_movers(trace->device(), trace.get()));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

void exact(const Result& reference, const Result& next) {
  ASSERT_EQ(reference.linear, next.linear);
  ASSERT_EQ(reference.rgba8, next.rgba8);
  ASSERT_EQ(reference.entity, next.entity);
}

// Never accept a partial measurement: e.g. the failed submission
// has no interval but the replay has one.
TEST(ViewControlTrace, CycleRequiresEverySubmissionInterval) {
  Intervals intervals;
  gpu::Completion c{};
  c.gpuStartNs = 10;
  c.gpuEndNs = 20;
  intervals.add(c);
  EXPECT_TRUE(intervals.complete(1));
  EXPECT_FALSE(intervals.complete(2));
  c.gpuStartNs = 28;
  c.gpuEndNs = 31;
  intervals.add(c);
  ASSERT_TRUE(intervals.complete(2));
  EXPECT_EQ(intervals.first, 10u);
  EXPECT_EQ(intervals.retry, 3u);
  c.gpuEndNs = 28;
  Intervals missing;
  missing.add(c);
  c.gpuEndNs = 31;
  missing.add(c);
  EXPECT_FALSE(missing.complete(2));
  c.gpuEndNs = 27;
  intervals.add(c);
  EXPECT_FALSE(intervals.complete(3));
}

void check_cycles(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers), diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_EQ(scene::scene3_steps(*desc), steps);
  TestStore cache(d);
  ShapeCache shapes;
  Result stored;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, stored));
  ASSERT_EQ(d.errorCount(), 0u);
  ASSERT_GT(stored.work.view_draws, 0u);
  ASSERT_GT(stored.work.view_triangles, 0u);
  if (!trace) ASSERT_TRUE(std::ranges::any_of(stored.entity, [](U id) { return id != 0; }));
  for (auto fold : {Fold::Whole, Fold::Swept}) {
    for (int k = -1; k < int(steps); ++k) {
      SCOPED_TRACE(k);
      for (bool recycle : {false, true}) {
        SCOPED_TRACE(recycle);
        Result actual;
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, actual,
                                          fold, Arithmetic::Pinned, false, false, {recycle, U(k)}));
        ASSERT_EQ(d.errorCount(), 0u);
        const U views = steps + (k < 0 ? 0 : recycle ? steps : steps - U(k));
        ASSERT_EQ(actual.attempts, k < 0 ? 1u : 2u);
        ASSERT_EQ(actual.work.view_draws * steps, stored.work.view_draws * views);
        ASSERT_EQ(actual.work.view_triangles * steps, stored.work.view_triangles * views);
        if (!trace) ASSERT_NO_FATAL_FAILURE(exact(stored, actual));
        if (!trace) {
          ASSERT_TRUE(actual.gpu.complete(actual.attempts)) << "missing submission interval";
        }
      }
    }
  }
}

// Learn only from completed frames, never from a generous reference or
// from the other schedule. Compare moving frames, then replay the same
// sequence with the learned capacities but no picture cache.
void check_learning(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  std::array<LocalCapacityTable, 2> tables;
  std::array<CapacityId, 2> nodes;
  constexpr U frames = 4;
  std::array<Result, frames> expected;
  for (U lap : {0u, 1u}) {
    std::array<U, 2> retried{}, extra{};
    for (U i = 0; i < frames; ++i) {
      SCOPED_TRACE(i);
      ir::Diagnostics diagnostics;
      auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers, 17 + i), diagnostics);
      ASSERT_TRUE(desc);
      ASSERT_EQ(scene::scene3_steps(*desc), steps);
      if (!lap) ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, expected[i]));
      for (U arm : {i % 2, 1u - i % 2}) {
        SCOPED_TRACE(arm);
        Result actual;
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, actual,
            Fold::Swept, Arithmetic::Pinned, false, false, {arm != 0, UINT32_MAX, &tables[arm]}));
        ASSERT_EQ(d.errorCount(), 0u);
        if (lap) ASSERT_EQ(actual.attempts, 1u) << "unexpected retry after learning the identical sequence";
        if (!trace) ASSERT_NO_FATAL_FAILURE(exact(expected[i], actual));
        nodes[arm] = actual.node_pool;
        retried[arm] += actual.attempts > 1;
        extra[arm] += actual.attempts - 1;
      }
    }
    for (U arm : {0u, 1u}) {
      std::cout << "learn lap=" << lap << " recycled=" << arm << " frames=" << frames
                << " overflow_frames=" << retried[arm] << " retries=" << extra[arm] << "\n";
      // If the defaults were sufficient, report that as zero natural
      // retries, not as evidence that this device successfully learned.
      if (!lap && (trace || !retried[arm])) {
        if (!retried[arm]) ASSERT_EQ(tables[arm].size(), 0u);
        std::cout << "forcing separate one-node learning control recycled=" << arm << "\n";
        LocalCapacityTable tiny;
        tiny.learn(nodes[arm], 1);
        ir::Diagnostics diagnostics;
        auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers), diagnostics);
        ASSERT_TRUE(desc);
        for (U n : {0u, 1u}) {
          Result actual;
          ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, actual,
              Fold::Swept, Arithmetic::Pinned, false, false, {arm != 0, UINT32_MAX, &tiny}));
          ASSERT_EQ(d.errorCount(), 0u);
          ASSERT_GT(tiny.get(nodes[arm]).value_or(0), 1u);
          ASSERT_EQ(actual.attempts > 1, n == 0);
          if (!trace) ASSERT_NO_FATAL_FAILURE(exact(expected[0], actual));
        }
      } else if (!lap) {
        ASSERT_GT(tables[arm].size(), 0u);
      }
      // The trace models two dependent overflows on the first frame.
      if (trace && !lap) {
        ASSERT_EQ(retried[arm], 1u);
        ASSERT_EQ(extra[arm], 2u);
        ASSERT_EQ(tables[arm].size(), 2u);
      }
    }
  }
}

// Serial GPU execution with deliberately delayed feedback. A frame
// writes its own arm's forecast for i+4, never the following three
// reservations. This measures replay work, not concurrent throughput.
void forecast_phase(gpu::Device& d, gpu::trace::TraceDevice* trace, U first, bool capacity_only = false,
                    bool compare_policy = false, U positions = 0, bool early_test = false) {
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  struct Arm {
    std::array<LocalCapacityTable, feedback_lag> pending;
    std::array<A, 6> previous{};  // preceding observation, not preceding ring occupant
    A cold_retries = 0, total_charge = 0, peak_initial = 0;
    A pages = 0, active_pages = 0;
    A attempts = 0, recorded = 0, retried = 0, triangles = 0, peak = 0, first_bytes = 0;
  };
  std::array<Arm, 4> arms;
  const U frames = trace ? 8 : positions ? positions : capacity_only ? 16 : 100;
  const char* arm_field = compare_policy ? " candidate=" : " aware=";
  if (compare_policy)
    std::cout << (early_test ? "requests first=" : "policy first=") << first << " frames=" << frames << " device_color_only=" << capacity_only << "\n";
  for (U i = 0; i < frames; ++i) {
    SCOPED_TRACE(i);
    ir::Diagnostics diagnostics;
    auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers, first + i), diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    ASSERT_EQ(scene::scene3_steps(*desc), steps);
    std::array<Result, 4> results;
    for (U j = 0; j < arms.size(); ++j) {
      const U index = (i + ((i / 4) % 2 ? 3 - j : j)) % 4;
      SCOPED_TRACE(index);
      auto& arm = arms[index];
      auto& actual = results[index];
      const bool recycle = index & 1u, aware = index & 2u;
      const bool candidate = compare_policy && (early_test || aware);
      auto& slot = arm.pending[i % feedback_lag];
      const bool cold = i < feedback_lag;
      ASSERT_EQ(slot.size() == 0, cold);
      if (capacity_only)
        std::cout << "capacity frame=" << first + i << " recycle=" << recycle << arm_field << aware << "\n";
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, actual,
          Fold::Swept, Arithmetic::Pinned, false, false,
          {recycle, UINT32_MAX, &slot, &arm.previous, i, (compare_policy || aware) ? feedback_lag : 1u,
           capacity_only, compare_policy, candidate, early_test, early_test && aware}));
      if (early_test && aware) {
        std::cout << "requested mask=" << actual.early_mask << "\n";
        if (cold) ASSERT_NE(actual.early_mask, 0u);
        for (U k = 0; k < steps; ++k) {
          if (!(actual.early_mask & (1u << k))) continue;
          for (U q = 0; q < 4; ++q)
            ASSERT_EQ(actual.early_tickets[k][q], actual.accepted[k][2 + q]) << k << ":" << q;
        }
      }
      if (trace && compare_policy && !early_test) {
        EXPECT_EQ(actual.readmissions, U(candidate && i == 0));
        if (candidate && cold) {
          const CapacityId medium{actual.node_pool.kind, actual.node_pool.implementation, "tail128", actual.node_pool.preset};
          const auto hint = slot.get(medium);
          ASSERT_TRUE(hint);
          EXPECT_GE(*hint, 600u);  // absorb a burst
          EXPECT_LE(*hint, d.deviceClass() == gpu::DeviceClass::AppleTile ? 693u : 1024u);
        }
      }
      if (capacity_only) {
        arm.pages += actual.pages;
        arm.active_pages += actual.active_pages;
        ASSERT_TRUE(actual.linear.empty() && actual.rgba8.empty());
        ASSERT_EQ(actual.width, trace ? width : 3840u);
        ASSERT_EQ(actual.height, trace ? height : 2160u);
        ASSERT_EQ(actual.entity.size(), actual.width * actual.height);
        if (trace) {
          const U marker = (i + 1) * 0x01010101u;
          ASSERT_TRUE(std::ranges::all_of(actual.entity, [marker](U id) { return id == marker; }));
        } else {
          ASSERT_NE(std::ranges::find_if(actual.entity, [](U id) { return id != 0; }), actual.entity.end());
        }
        ASSERT_GT(actual.active_pages, 0u);
        ASSERT_GE(actual.pages, actual.active_pages);
        if (trace && i == 0 && !early_test) {
          // Step 0 has a medium tail even on the first attempt. Its
          // replay is charged only for the schedule that restarts.
          const U small_pages = d.deviceClass() == gpu::DeviceClass::AppleTile ? 2 : 1;
          ASSERT_EQ(actual.active_pages, 1u + U(recycle || compare_policy) + small_pages);
          ASSERT_GT(actual.pages, actual.active_pages);
        }
      }
      ASSERT_EQ(d.errorCount(), 0u);
      ASSERT_EQ(actual.fitted, 255u);
      ASSERT_GE(actual.work.view_triangles, 1u);
      ASSERT_GT(actual.initial_bytes, 0u);
      ASSERT_GE(actual.charge, actual.initial_bytes);
      arm.attempts += actual.attempts;
      arm.recorded += actual.views;
      arm.retried += actual.attempts > 1;
      arm.triangles += actual.work.view_triangles;
      arm.peak = std::max(arm.peak, actual.charge);
      arm.first_bytes += actual.initial_bytes;
      arm.peak_initial = std::max(arm.peak_initial, actual.initial_bytes);
      arm.total_charge += actual.charge;
      if (cold) arm.cold_retries += actual.attempts - 1;
      if (trace && early_test) {
        ASSERT_EQ(actual.attempts, !cold ? 1u : aware ? 2u : 3u);
      } else if (trace && (aware || cold || compare_policy)) {
        ASSERT_EQ(actual.attempts, cold ? 2u : 1u);
      }
      if (compare_policy)
        std::cout << "policy frame=" << first + i << " recycle=" << recycle << " candidate=" << aware
                  << " readmissions=" << actual.readmissions << " views=" << actual.views << "\n";
      std::cout << (compare_policy ? "comparison frame=" : "forecast frame=") << first + i
                << " recycle=" << recycle << arm_field << aware
                << " lag=" << (cold ? 0 : feedback_lag)
                << " retries=" << actual.attempts - 1 << " triangles=" << actual.work.view_triangles
                << " initial=" << actual.initial_bytes << " charge=" << actual.charge << " demand=";
      for (A n : actual.demand) std::cout << n << ",";
      std::cout << "\n";
    }
    for (U j = 1; j < arms.size(); ++j) {
      if (capacity_only) {
        ASSERT_EQ(results[0].entity, results[j].entity);
      } else if (!trace) {
        ASSERT_NO_FATAL_FAILURE(exact(results[0], results[j]));
      }
      ASSERT_EQ(results[0].demand, results[j].demand);
      ASSERT_EQ(results[0].accepted, results[j].accepted);
    }
    // Keep step order for later replay analysis. Equal maxima alone
    // cannot establish where a stored schedule would have to restart.
    std::cout << "accepted frame=" << first + i << " steps=";
    for (const auto& view : results[0].accepted) {
      for (A n : view) std::cout << n << ",";
      std::cout << ";";
    }
    std::cout << "\n";
    if (trace) {
      EXPECT_EQ(results[0].accepted[0][1], 1u);  // non-peak edge count in the prefix
      if (!early_test) EXPECT_EQ(results[0].demand[3], 7 + 32 * i + (i >= feedback_lag ? 300 : 0));
      if (!compare_policy) {
        EXPECT_GT(results[0].attempts, 1u);
        EXPECT_GT(results[1].attempts, 1u);
      }
    }
  }
  for (U i = 0; i < arms.size(); ++i) {
    const auto& arm = arms[i];
    if (capacity_only)
      std::cout << "capacity final recycle=" << (i & 1) << arm_field << (i >> 1)
                << " views=" << arm.recorded << " pages=" << arm.pages << " active=" << arm.active_pages << "\n";
    std::cout << (compare_policy ? "comparison final first=" : "forecast final first=") << first
              << " frames=" << frames << " recycle=" << (i & 1) << arm_field << (i >> 1)
              << " lag=" << feedback_lag << " cold_retries=" << arm.cold_retries
              << " warm_retries=" << arm.attempts - frames - arm.cold_retries
              << " retries=" << arm.attempts - frames << " overflow_frames=" << arm.retried
              << " views=" << arm.recorded << " needed=" << steps * frames
              << " triangles=" << arm.triangles << " peak_frame_charge=" << arm.peak
              << " mean_charge=" << arm.total_charge / frames << " peak_initial=" << arm.peak_initial
              << " mean_initial=" << arm.first_bytes / frames << "\n";
  }
}

void check_forecast(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  // Judge the untouched phase before the one used to evaluate lag.
  ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 217));
  ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 117));
}

// A scale and capacity probe, not an output rate. Keep the picture on
// device. Compare opening IDs and all reports across the four arms.
// 195–210 includes a burst of pressure at 320px; not an unseen sample.
void check_capacity(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 195, true));
}

// Both arms get the same four-position lag and trend. On cold starts
// only the recovery policy can differ. Once reports become available,
// compare queue sizes and count any fresh admissions separately.
void check_policy(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 317, false, true, 100));
  ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 317, true, true, 12));
  ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 195, true, true, 4));
}

void check_requests(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  for (bool large : {false, true}) {
    ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, 317, large, true, 8, true));
    // A separate cold start outside the capacity traces used for sizing.
    if (!trace) ASSERT_NO_FATAL_FAILURE(forecast_phase(d, trace, large ? 245 : 0, large, true, 4, true));
  }
}

// Separate from every memory or cost measurement: a colour readback
// changes both the roots and the budget. Keep at most two pictures live.
void check_large_colour(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  std::array<LocalCapacityTable, 4> tables;
  std::array<std::array<A, 6>, 4> previous{};
  for (U i : {0u, feedback_lag}) {
    ir::Diagnostics diagnostics;
    auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers, 317 + i), diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    Result reference;
    for (U arm = 0; arm < tables.size(); ++arm) {
      SCOPED_TRACE(arm);
      const bool recycle = arm & 1, requested = arm & 2;
      Cycle c{.enabled = recycle, .history = &tables[arm], .previous = &previous[arm],
              .position = i, .horizon = feedback_lag, .compare_policy = true, .candidate = true,
              .early_test = true, .requested = requested, .capture_large = true};
      Result picture;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, picture,
          arm ? Fold::Swept : Fold::Whole, Arithmetic::Pinned, false, false, c));
      ASSERT_EQ(picture.width, trace ? 256u : 3840u);
      ASSERT_EQ(picture.height, trace ? 144u : 2160u);
      const U pixels = picture.width * picture.height;
      ASSERT_EQ(picture.entity.size(), pixels);
      ASSERT_EQ(picture.linear.size(), pixels * 4);
      ASSERT_EQ(picture.rgba8.size(), pixels * 4);
      ASSERT_EQ(picture.fitted, (1u << steps) - 1);
      if (i) {
        ASSERT_EQ(picture.attempts, 1u) << "no first-fit witness";
      } else {
        ASSERT_GT(picture.attempts, 1u) << "no recovery witness";
      }
      if (trace) {
        // Distinct attempts stamp distinct bytes. A stale output from
        // a discarded prefix must not pass by matching another arm.
        const U pick = (i + 1) * 0x01010101u;
        ASSERT_TRUE(std::ranges::all_of(picture.entity, [=](auto v) { return v == pick; }));
        const U marker = 16 * i + picture.attempts;
        ASSERT_TRUE(std::ranges::all_of(picture.rgba8, [=](auto v) { return v == marker; }));
        ASSERT_TRUE(std::ranges::all_of(picture.linear, [=](auto v) { return v == 0x01010101u * marker; }));
      } else {
        ASSERT_TRUE(std::ranges::any_of(picture.entity, [](U v) { return v != 0; }));
        bool varied = false;
        for (U k = 0; k < pixels; ++k) {
          varied |= picture.linear[4 * k] != picture.linear[0];
          if (picture.rgba8[4 * k + 3] != 255) FAIL() << "missing packed output at pixel " << k;
        }
        ASSERT_TRUE(varied) << "flat picture";
      }
      if (arm) {
        ASSERT_EQ(reference.accepted, picture.accepted);
        if (!trace) ASSERT_NO_FATAL_FAILURE(exact(reference, picture));
      } else {
        reference = std::move(picture);
      }
    }
    std::cout << "colour frame=" << 317 + i << " pixels=" << reference.entity.size()
              << " arms=4 lag=" << i << " trace=" << bool(trace) << "\n";
  }
}

using Control = void (*)(gpu::Device&, gpu::trace::TraceDevice*);
void traced(Control check) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    ASSERT_NO_FATAL_FAILURE(check(trace->device(), trace.get()));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

void validated(Control check, bool intervals = false) {
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(), "metal");
#else
  ASSERT_EQ(tk::executor(), "vulkan");
#endif
  auto options = tk::options();
  options.submissionTiming = intervals;
  if (check == check_capacity || check == check_policy || check == check_requests || check == check_large_colour)
    options.reclaimThread = false;
  PLD_GPU_OPEN(d, options);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

// Disocclusion and both sides of the draw-ID tiebreak in the same pixel.
// Only an interior sample moves the wall. A list clipped at the opening,
// an endpoint-only classifier, and a final-pose pick must all fail here.
void check_ties(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const auto shot = testing::pressure(width, height, 1, 1);
  const ResourceFn res = [&](const ir::Hash&) { return std::span<const std::uint8_t>(shot.mesh); };
  TestStore cache(d);
  ShapeCache shapes;
  for (U behind : {1u, 7u, 8u, 14u, 15u, 30u, 31u, 48u}) {
    scene::DescriptionBuilder b;
    b.view(*shot.frame->view);
    auto draw = shot.frame->scene3->draws.front();
    draw.model.front()[0] = draw.model.front()[5] = .125f;
    draw.material.base_color = {1,0,0,.5f};
    for (U i = 0; i < behind; ++i) {
      draw.entity = i + 1;
      b.draw3(draw);
    }
    auto opaque = draw;
    opaque.entity = 70;
    opaque.translucent = false;
    opaque.material.base_color = {0,1,0,1};
    opaque.model.resize(steps, draw.model.front());
    opaque.model[3][12] = 24;
    b.draw3(opaque);
    draw.material.base_color = {0,0,1,.5f};
    draw.entity = 71;
    b.draw3(draw);
    draw.model.resize(steps, draw.model.front());
    for (U k = 1; k < steps; ++k) draw.model[k][12] = 48;
    draw.material.base_color = {1,1,1,.5f};
    draw.entity = 72;
    b.draw3(draw);
    b.overlay_step({});
    const auto source = b.finish();
    ASSERT_FALSE(scene::validate_description(*source, steps).has_errors());
    Result fresh, shared;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, source, res, cache, shapes, {}, fresh, Fold::Whole,
                                      Arithmetic::Pinned, false, false, {.requested = true}));
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, source, res, cache, shapes, {}, shared, Fold::Whole,
                                      Arithmetic::Pinned, false, false,
                                      {.enabled = true, .requested = true, .group_limit = 16, .share = true}));
    EXPECT_EQ(fresh.work.view_draws - shared.work.view_draws, (steps - 1) * (behind + 1));
    if (behind == 15 || behind == 48) {
      Result retry;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, source, res, cache, shapes, {}, retry, Fold::Whole,
                                        Arithmetic::Pinned, false, false,
                                        {.enabled = true, .requested = true, .share = true, .short_capture = true}));
      ASSERT_EQ(retry.attempts, 2u);
      if (!trace) ASSERT_NO_FATAL_FAILURE(exact(fresh, retry));
    }
    if (trace) continue;
    compare_pixels(fresh, shared);
    ASSERT_EQ(fresh.linear, shared.linear);
    const U i = (height / 2) * width + width / 2;
    EXPECT_EQ(shared.entity[i], 72u);
    // Opening: (.5,.75,.75), six steps (0,.5,.5), one reveal (r,0,.5).
    // The half round erases the residual once behind >= 12.
    const float red = behind >= 12 ? .5f : .5f - .5f / float(1u << behind);
    EXPECT_EQ(shared.linear[i*4], std::bit_cast<U>((.5f + red) / steps));
    if (behind >= 8 && behind <= 30) {
      EXPECT_GT(shared.short_tickets, 0u);
      EXPECT_EQ(shared.tail32[0], shared.short_tickets);
      EXPECT_GT(shared.tail32[7], 0u) << "no full-mask stack";
    }
    EXPECT_EQ(shared.linear[i*4+1], std::bit_cast<U>(.46875f));
    EXPECT_EQ(shared.linear[i*4+2], std::bit_cast<U>(.53125f));
  }
}

// The fresh list is empty under the occluder. A static pre-pass sees
// 4097 layers, which our paired resolver must not truncate or publish.
void check_hidden(gpu::Device& d) {
  const auto stack = testing::pressure(width, height, 1, 4097);
  const auto single = testing::pressure(width, height, 1, 1);
  const auto hash = stack.frame->scene3->draws.front().mesh;
  const ResourceFn res = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return h == hash ? stack.mesh : single.mesh;
  };
  scene::DescriptionBuilder b;
  b.view(*single.frame->view);
  auto draw = stack.frame->scene3->draws.front();
  draw.model.front()[0] = draw.model.front()[5] = .03125f;
  draw.model.front()[10] = .125f;
  b.draw3(draw);
  auto wall = single.frame->scene3->draws.front();
  wall.entity = 2;
  wall.translucent = false;
  wall.material.base_color = {0,1,0,1};
  wall.model.front()[14] = 1;
  wall.model.resize(steps, wall.model.front());
  wall.model[4][12] = 1;
  b.draw3(wall);
  b.overlay_step({});
  auto frame = b.finish();
  ASSERT_FALSE(scene::validate_description(*frame, steps).has_errors());
  TestStore cache(d);
  ShapeCache shapes;
  Result reference, candidate;
  const auto check = [&](bool share, Result& result) {
    run_graph(d, nullptr, frame, res, cache, shapes, {}, result, Fold::Whole, Arithmetic::Pinned,
              false, false, {.enabled = true, .requested = true, .share = share});
  };
  ASSERT_NO_FATAL_FAILURE(check(false, reference));
  ASSERT_EQ(reference.view_nodes, 0u);
  ASSERT_NO_FATAL_FAILURE(check(true, candidate));
  ASSERT_TRUE(candidate.paired_limit);
  ASSERT_EQ(candidate.attempts, 2u);
  ASSERT_GT(candidate.work.view_triangles, reference.work.view_triangles);
  ASSERT_NO_FATAL_FAILURE(exact(reference, candidate));
  std::cout << "4097 hidden layers: rejected paired attempt, exact fresh fallback\n";
}

void check_shared(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  if (!trace) ASSERT_NO_FATAL_FAILURE(check_hidden(d));
  ASSERT_NO_FATAL_FAILURE(check_ties(d, trace));
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  ir::Diagnostics diagnostics;
  const auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers), diagnostics);
  ASSERT_TRUE(desc && !scene::validate_description(*desc, steps).has_errors());
  Result fresh, shared;
  for (bool recycle : {false, true}) {
    for (bool share : {false, true}) {
      auto& result = share ? shared : fresh;
      const Cycle cycle{.enabled = recycle, .requested = true, .share = share};
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, result,
                                        Fold::Whole, Arithmetic::Pinned, false, false, cycle));
      ASSERT_EQ(result.attempts, 1u);
    }
    // All opaque meshes remain live. Only the fixed transparent meshes
    // (height field, sphere, dish and coplanar pair) and glyphs leave.
    const A common = 524288 + 65024 + 65280 + 64 + 2 * workload.summary().glyphs;
    EXPECT_EQ(fresh.work.view_triangles - shared.work.view_triangles, (steps - 1) * common);
    EXPECT_EQ(fresh.work.view_draws - shared.work.view_draws, (steps - 1) * 6);
    EXPECT_LT(shared.work.view_stream_bytes, fresh.work.view_stream_bytes)
        << "card payload reached the mover-only uploads";
    Result retried;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, retried, Fold::Whole,
                                      Arithmetic::Pinned, false, false,
                                      {.enabled = recycle, .requested = true, .share = true, .short_capture = true}));
    ASSERT_EQ(retried.attempts, 2u);
    ASSERT_EQ(retried.work.view_triangles, 2 * shared.work.view_triangles);
    if (trace) continue;
    ASSERT_NO_FATAL_FAILURE(exact(fresh, retried));
    ASSERT_GT(shared.retained_nodes, 0u);
    ASSERT_GT(shared.peak_nodes, 0u);
    ASSERT_LT(shared.retained_nodes + shared.view_nodes, fresh.view_nodes);
    for (bool share : {false, true}) {
      const auto& observed = share ? shared : fresh;
      Result fitted;
      const Cycle sized{.enabled = recycle, .requested = true, .share = share,
                        .per_view = observed.peak_nodes, .retained = observed.retained_nodes};
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, fitted, Fold::Whole,
                                        Arithmetic::Pinned, false, false, sized));
      ASSERT_NO_FATAL_FAILURE(exact(fresh, fitted));
      ASSERT_EQ(fitted.retained_nodes, observed.retained_nodes);
      ASSERT_EQ(fitted.view_nodes, observed.view_nodes);
      if (share) {
        // Compare on the same geometric lists: independent of any differences
        // in culling or queue membership between the two raster strategies.
        const auto [tickets, raw, visits, serial, pairs, barriers, syncs, dense] = fitted.tail32;
        std::cout << "tail32 tickets=" << tickets << " dense=" << dense << " fold=" << raw << "/" << visits
                  << " compare=" << serial << "/" << pairs << " group-sync=" << barriers << "/" << syncs << "\n";
        ASSERT_GT(tickets, 0u);
        EXPECT_EQ(tickets, fitted.short_tickets);
        EXPECT_GT(visits, 0u);
        EXPECT_GT(pairs, 0u);
        EXPECT_GT(syncs, 0u);
        EXPECT_LT(visits, raw);
        EXPECT_LT(pairs, serial);
        EXPECT_LT(syncs, barriers);
      }
      std::cout << "fitted recycle=" << recycle << " shared=" << share << " base=" << fitted.retained_nodes
                << " nodes=" << fitted.view_nodes << " peak=" << fitted.peak_nodes << " tails=" << fitted.tail_tickets
                << " reservation=" << fitted.initial_bytes << " stream=" << fitted.work.view_stream_bytes << "\n";
    }
    compare_pixels(fresh, shared);
    ASSERT_EQ(fresh.linear, shared.linear);
    ASSERT_TRUE(std::ranges::any_of(shared.entity, [](U i) { return i > 13; })) << "no opening card picked";
  }
}

TEST(ViewControlTrace, ShareStatic) { traced(check_shared); }
TEST(ViewControl, ShareStatic) { validated(check_shared); }
TEST(ViewSoftware, ShareStatic) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(check_shared(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControlTrace, RecycledViews) { traced(check_cycles); }
TEST(ViewControl, RecycledViews) { validated(check_cycles, true); }
TEST(ViewControlTrace, LearnedViews) { traced(check_learning); }
TEST(ViewControl, LearnedViews) { validated(check_learning); }
TEST(ViewControlTrace, ForecastViews) { traced(check_forecast); }
TEST(ViewControl, ForecastViews) { validated(check_forecast); }
TEST(ViewControlTrace, CapacityViews) { traced(check_capacity); }
TEST(ViewControl, CapacityViews) { validated(check_capacity); }
TEST(ViewControlTrace, PolicyViews) { traced(check_policy); }
TEST(ViewControl, PolicyViews) { validated(check_policy); }
TEST(ViewControlTrace, LargeColour) { traced(check_large_colour); }
TEST(ViewControl, LargeColour) { validated(check_large_colour); }
TEST(ViewControlTrace, RequestedViews) { traced(check_requests); }
TEST(ViewControl, RequestedViews) { validated(check_requests); }

TEST(ViewControl, FourMoversWithFixedCameraAndCards) {
  ASSERT_TRUE(tk::executor() == "metal" || tk::executor() == "vulkan");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check_movers(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

void check_legacy() {
  // Never compare a trace or a software executor with a native reference.
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(), "metal");
#else
  ASSERT_EQ(tk::executor(), "vulkan");
#endif
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(d->validationState().api);
  rhi::DeviceOptions options;
  options.validation = true;
  options.onError = [](const char* error) { ADD_FAILURE() << error; };
#ifdef __APPLE__
  ASSERT_EQ(d->facts().backend, gpu::Backend::Metal);
  ASSERT_TRUE(d->validationState().shader);
  auto dev = rhi::createDevice(rhi::Backend::Metal, options);
#else
  ASSERT_EQ(d->facts().backend, gpu::Backend::Vulkan);
  options.adapter = d->facts().adapter.c_str();
  auto dev = rhi::createDevice(rhi::Backend::Vulkan, options);
#endif
  ASSERT_TRUE(dev && dev->caps().validation);
  ASSERT_EQ(dev->caps().adapter, d->facts().adapter);
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  const auto settings = frame::testing::resolve(workload.preset(width, height, "AgX"), dev->caps(), "abuf_px_cs");
  TestStore cache(*d);
  ShapeCache shapes;
  for (auto shot : {Shot::NoOverlay, Shot::Workload}) {
    SCOPED_TRACE(U(shot));
    const bool with_overlay = shot != Shot::NoOverlay;
    auto bytes = snapshot(workload, shot);
    ir::Diagnostics diagnostics;
    auto desc = scene::describe_snapshot(bytes, diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    Capture capture{*dev};
    frame::FrameRenderer legacy(*dev, settings, {.slots = 1});
    frame::FrameInput input{bytes, resources, true, [&](auto& e, const auto& c) { capture.copy(e, c); }};
    const auto expected = legacy.read(legacy.render(input));
    Overlay y;
    if (with_overlay) {
      ASSERT_NO_FATAL_FAILURE(capture.read(y));
    } else {
      ASSERT_FALSE(capture.records || capture.ids);
    }
    Result control, actual, repeat;
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, control,
                                      Fold::Whole, Arithmetic::Default));
    compare_pixels(expected, control);
    if (::testing::Test::HasFailure()) return;  // no attribution is possible without an exact control
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, actual));
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, repeat));
    compare_pixels(actual, repeat);
    Result sliced;
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, sliced,
                                      Fold::Whole, Arithmetic::Pinned, true));
    compare_pixels(actual, sliced);
    ASSERT_EQ(actual.linear, sliced.linear);
    ASSERT_EQ(actual.entity, sliced.entity);
    ASSERT_EQ(actual.linear, repeat.linear);
    ASSERT_EQ(actual.entity, expected.entity);
    U classified = 0;
    for (U j = 0; j < 4 * count; ++j) {
      const int a = control.rgba8[j], b = actual.rgba8[j];
      if (a == b) continue;
      const U pixel = j / 4;
      std::cout << "contraction toggle at (" << pixel % width << ", " << pixel / width
                << ") channel " << j % 4 << ": default " << a << ", pinned " << b
                << "; linear bits " << std::hex << control.linear[j] << " -> "
                << actual.linear[j] << std::dec << std::endl;
      ASSERT_LT(j % 4, 3u);
      ASSERT_NE(control.linear[j], actual.linear[j]) << "unchanged input to the same encode";
      ASSERT_EQ(std::abs(b - a), 1) << "more than a last-code change";
      ++classified;
    }
    std::cout << "legacy control exact, pinned repeat exact, " << classified
              << " changed channels explained by the composite contraction toggle\n";
  }
  EXPECT_EQ(dev->errorCount(), 0u);
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, LegacyOverlayAfterOverlayFree) { check_legacy(); }

TEST(ViewControlTrace, EveryCapturedStepReachesItsOwnUpload) {
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  const auto bytes = snapshot(workload, Shot::Workload);
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_EQ(desc->overlay.size(), steps);
  Overlay y;
  y.ids.assign(count, 42);
  for (U i = 0; i < steps; ++i) y.records.insert(y.records.end(), count * 4, i + 1);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    TestStore cache(d);
    ShapeCache shapes;
    Result result;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), desc, resources, cache, shapes, y, result));
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), desc, resources, cache, shapes, y, result,
                                      Fold::Whole, Arithmetic::Pinned, true));
    EXPECT_EQ(d.errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

}  // namespace
}  // namespace palladion::render::view3d
