// The legacy comparison supplies captured overlays, never a legacy 3D pixel.
// Same abuf_px_cs, overlay records, shutter order, sRGB rounding and opening pick.
// Match legacy exactly with its contraction policy. Isolate the production pin
// with the same shader source and an unchanged output pass.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string_view>

#include "closedform_render.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "plane_proxy.h"
#include "poison.h"
#include "pressure_graph.h"
#include "forecast.h"
#include "breakdown.h"
#include "cold.h"
#include "../src/pool_bounds.h"
#include "scratch.h"
#include "store.h"
#include "tail_control.h"
#include "tail_meter.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/coverage2d/layer.h"
#include "palladion/render/exprnodes/form.h"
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

using Pools = std::array<A, 7>;  // of a view, in the order of its capacities

struct Result : frame::CpuFrame {
  Intervals gpu;
  regions::ProducerCounts work;
  U attempts = 0, fitted = 0, views = 0;
  A initial_bytes = 0, charge = 0;
  regions::Rect middle{};
  A pages = 0, active_pages = 0;
  U readmissions = 0, early_mask = 0;
  std::array<std::array<A, 4>, steps> early_tickets{};
  Pools demand{};  // maxima of accepted views only
  std::array<Pools, steps> accepted{};
  CapacityId node_pool;
  U before_pick = steps;  // the first instance's views_before_pick: a stored retry cut at view k carries min(k, this)
  U node_overflow = 0;    // the last attempt's views whose own judgement reports a node-pool overflow, by step
  std::vector<U> linear;  // compare float bits, including differences hidden by sRGB rounding
};

// Per judged view of a frame's unit, whether its report is written before the pick's last write. graph's L4: no
// segment ends after a Readback root's last write, and the pick is one, so a view whose report is written after it is
// judged in the unit's last segment. Read from the passes' uses alone, not from the segments. Without a pick, all.
std::vector<bool> judged_before_pick(const Instance& inst, const Plan& plan) {
  const auto& u = inst.units.front();
  std::vector<std::int64_t> last(u.graph.slots.size(), -1);
  for (std::size_t p = 0; p < u.graph.passes.size(); ++p)
    for (std::uint32_t k = 0; k < u.graph.passes[p].useCount; ++k) {
      const auto& use = u.graph.uses[u.graph.passes[p].firstUse + k];
      if (use.access != gpu::Access::Read) last[use.slot] = std::int64_t(p);
    }
  std::int64_t pick = -1;
  const auto ids = plan.nodes[plan.picture].ids;
  bool asked = false;
  for (const auto& r : plan.roots) asked |= r.kind == RootKind::Ids && r.node == plan.picture;
  for (std::size_t s = 0; s < u.slots.size() && asked && ids; ++s)
    if (u.slots[s].role == SlotSite::Role::Product && !u.slots[s].shadow && u.slots[s].index == *ids)
      pick = std::max(pick, last[s]);
  std::vector<bool> out;
  for (const auto& j : u.judged) {
    std::int64_t at = -1;
    for (const auto r : j.readbacks) at = std::max(at, last[r]);
    out.push_back(pick < 0 || at < pick);
  }
  return out;
}
/// How many of the frame's views are judged before the pick's last write (judged_before_pick): a stored retry cut at
/// view k carries min(k, this) views.
U views_before_pick(const Instance& inst, const Plan& plan) {
  const auto before = judged_before_pick(inst, plan);
  return U(std::ranges::count(before, true));
}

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

enum class Shot { Workload, NoOverlay, Movers, Frozen, InkMovers, InkStatic };

std::vector<std::uint8_t> snapshot(const perf::w3d::Workload& scene, Shot shot, U frame = 17) {
  auto bytes = scene.snapshot(frame);
  if (shot == Shot::Workload) return bytes;
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (shot != Shot::NoOverlay) {
    snap->view->steps.resize(1);
    for (auto& card : snap->tier1->cards) card->plane.resize(1);
    if (shot == Shot::Frozen || shot == Shot::InkStatic)
      for (auto& draw : snap->tier1->draws) draw->model.resize(1);
  }
  if (shot != Shot::InkMovers && shot != Shot::InkStatic) {
    snap->overlay->steps.resize(1);
    snap->overlay->steps.front()->draws.clear();
  }
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  return {fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()};
}

// `most`: the steps of a code that may lie between them.
void compare_pixels(const frame::CpuFrame& expected, const frame::CpuFrame& actual, U most = 0) {
  ASSERT_EQ(expected.rgba8.size(), count * 4);
  ASSERT_EQ(actual.rgba8.size(), expected.rgba8.size());
  ASSERT_EQ(expected.entity.size(), count);
  ASSERT_EQ(actual.entity.size(), expected.entity.size());
  U changed = 0, worst = 0, first = count, wrong_ids = 0;
  for (U i = 0; i < count; ++i) {
    U delta = 0;
    for (U k = i * 4; k < i * 4 + 4; ++k)
      delta = std::max(delta, U(std::abs(int(expected.rgba8[k]) - int(actual.rgba8[k]))));
    if (delta > most) ++changed;
    worst = std::max(worst, delta);
    if (expected.entity[i] != actual.entity[i]) ++wrong_ids;
    if (delta > most || expected.entity[i] != actual.entity[i]) first = std::min(first, i);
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
    const auto pixel = Cost::Fs::fs(replay ? 400'000 : apple ? 1'000'000 : 24'000'000);
    p.cost = Cost{Cost::Fs::fs(apple ? 6'500'000'000ull : 8'000'000'000ull), {}, {{"pixels", pixel}}};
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

// Keep the synthetic step marker in the real progress-bar strip so the
// recording-only input also respects the locality proof.
constexpr U marker_word = (173 * width + 50) * 4;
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
      std::memcpy(&mark, b.data() + marker_word * sizeof(U), sizeof mark);
      EXPECT_EQ(mark, k + 1);
      ++checked;
    }
    EXPECT_EQ(checked, 1u);
  }
  for (const auto& j : u.judged) {
    const U report[30] = {0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
    auto b = trace.bytes(rec, j.readbacks.at(0));
    if (instance.works[j.work].implementation.ends_with(".opaque")) {
      ASSERT_EQ(b.size(), 6 * sizeof(U));
      std::memcpy(b.data(), report + 4, b.size());
    } else if (instance.works[j.work].implementation.ends_with(".tile")) {
      std::ranges::fill(b, std::byte{});  // its nodes' counters and then the same
      std::memcpy(b.last(6 * sizeof(U)).data(), report + 4, 6 * sizeof(U));
    } else {
      ASSERT_EQ(b.size(), sizeof report);
      std::memcpy(b.data(), report, sizeof report);
    }
  }
}

// A private implementation identity: never publish a changed picture
// under the ordinary view key. Only replace the quad in the CPU upload.
void register_plane_trial(Registry& r) {
  exprnodes::ensure_streams_form(r);
  coverage2d::ensure_layer_form(r);
  Registry base = r;
  register_view3d(base);
  for (const auto& item : base.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
    auto copy = *item;
    copy.id += ".plane";
    copy.exec.cpu = [prepare = item->exec.cpu](const CpuContext& c) {
      prepare(c);
      const auto& frame = regions::FrameContext::from(c.frame);
      const auto& p = frame.producers.view->view3d;
      auto glyphs = plane_trial::plane_boxes(p, frame.width(), frame.height());
      // Slot 2 is the stock glyph stream; check the whole source before
      // replacing it so a layout change cannot corrupt a different slot.
      const auto bytes = p.glyphs.size() * sizeof(CardGlyph);
      if (!glyphs || c.stream.size() <= 2 || c.stream[2].size() != bytes ||
          std::memcmp(c.stream[2].data(), p.glyphs.data(), bytes) != 0)
        throw std::logic_error("unexpected affine card trial input");
      std::memcpy(c.stream[2].data(), glyphs->data(), bytes);
    };
    std::string error;
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
    for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
  }
}

enum class Fold { Whole, Swept, Tier0, Adaptive };
enum class Arithmetic { Pinned, Default };

// Keep the real scissor in both controls. Only the test resolve's poison
// boundary moves, so missing geometry cannot explain the lost column.
void register_poison(Registry& r, bool shrink) {
  exprnodes::ensure_streams_form(r);
  coverage2d::ensure_layer_form(r);
  Registry source = r;
  register_view3d(source, ViewStorage::Recyclable, CountLinks::Granted, TileResolve::Never);  // the box is what it moves
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
    auto copy = *item;
    copy.id += ".poison";
    testing::poison_exterior(copy, shrink);
    std::string error;
    ASSERT_TRUE(r.add_implementation(copy, &error)) << error;
    for (auto cls : copy.classes) ASSERT_TRUE(r.prefer(copy.kind, cls, {copy.id}, &error)) << error;
  }
}

// What of the slot "nodes" comes before the pool.
A place_bytes(const Sizes& s) { return std::ranges::find(s.counts, "place bytes", &Count::name)->total; }

// Under-size one real node pool for one view, not its output or its
// report. The retry must use the GPU's actual demand. Other steps keep
// their own pre-sized bounds, even though the capacity ID is shared.
void register_short_view(Registry& r, U step, ViewStorage storage) {
  exprnodes::ensure_streams_form(r);
  coverage2d::ensure_layer_form(r);
  Registry source = r;
  register_view3d(source, storage);
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
    auto copy = *item;
    copy.exec.sizes = [measure = item->exec.sizes, step](const SizeContext& c) {
      auto s = measure(c);
      if (!s.error.empty()) return s;
      const auto& slots = c.fragment.slots;
      const auto nodes = std::ranges::find(slots, "nodes", &SlotTemplate::role);
      auto& bytes = s.slots.at(nodes - slots.begin());
      constexpr A capacity = A(count) * 16;
      if (c.nodes.front()->params[2].u != step) bytes = place_bytes(s) + capacity * 32;
      else if (c.learned[0] == capacity) bytes = place_bytes(s) + 32;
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
  std::array<std::optional<A>, std::tuple_size_v<Pools>> projected;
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
  const auto limits = PoolLimits::for_view(c, apple);
  PoolLimits::Records effective;
  for (U i = 0; i < projected.size(); ++i) effective[i] = projected[i].value_or(0);
  if (!limits.fit(effective)) return calculate(c);
  auto hint = c;
  hint.learned = projected;
  return calculate(hint);
}

void register_projection(Registry& r, ViewStorage storage, CountLinks counts) {
  exprnodes::ensure_streams_form(r);
  coverage2d::ensure_layer_form(r);
  Registry source = r;
  register_view3d(source, storage, counts);
  const bool requested = counts == CountLinks::Requested;
  for (const auto& item : source.implementations()) {
    if (item->kind != "engine.view3d" || item->id != item->group_id()) continue;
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
  Pools* previous = nullptr;
  U position = UINT32_MAX;  // finite only in the first-encounter comparison
  U horizon = 1;
  bool capacity_only = false;
  bool compare_policy = false, candidate = false;
  bool early_test = false, requested = false;
  bool capture_large = false;
  U group_limit = 0;
  bool plane_proxy = false;
  bool restrict_views = false;
  bool poison = false, shrink = false;
  bool region_pair = false;
  U fill = 0;  // InstanceContext::lifetime_fill
  breakdown::Meter* view_profile = nullptr;
  tail_control::Trial tail = tail_control::Trial::Off;
  tail_control::Audit* audit = nullptr;
  tail_control::Meter* meter = nullptr;
  PlanMemo* memo = nullptr;
  bool force_lists = false, expect_opaque = false;
  bool in_tiles = false;  // Layers::TileMemory
};

A node_capacity(const Work& w) {
  const auto& slots = w.fragment->slots;
  const auto nodes = std::ranges::find(slots, "nodes", &SlotTemplate::role);
  return (w.sizes.slots.at(nodes - slots.begin()) - place_bytes(w.sizes)) / 32;
}

// No shaders on the trace device. For the learning control the complete
// list reveals a ticket demand that could not be trusted on the first try.
// Use actual capacities, so both retry growth and next-frame learning matter.
void trace_demand(gpu::trace::TraceDevice& trace, gpu::Recording& rec, const Instance& inst, Cycle cycle) {
  for (const auto& j : inst.units.front().judged) {
    const auto& w = inst.works[j.work];
    const U step = w.nodes.front()->params[2].u;
    const bool prefix = cycle.position != UINT32_MAX && step == 0;
    if (!prefix && step != (cycle.history ? 3 : cycle.fail)) continue;
    const U nodes = U(node_capacity(w)), need = cycle.history ? count + 100 : 101;
    const U tickets = U(w.sizes.counts.at(0).total);
    std::array<U, 30> report{0, 8 * nodes, 0, 0, 0, 16, 0, 0, 0, 0, 0, 2 * tickets};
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
      bump(4, 16, U(w.sizes.output_bytes[0][3] / 64), prefix ? 1 : e);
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
void account_pages(const Work& w, const std::array<U, 30>& report, bool trace, bool suppressed, Result& result) {
  ASSERT_GT(report[1], 0u);
  A reserved = 0, active = 0;
  std::cout << "pages attempt=" << result.attempts << " step=" << w.nodes.front()->params[2].u
            << " capacity/quantum/granted=";
  for (U bucket = 0; bucket < 5; ++bucket) {  // the last, the short lists'
    const auto& size = bucket < 4 ? w.sizes.counts.at(bucket) : *std::ranges::find(w.sizes.counts, "lists", &Count::name);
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
  U grants = 0;
  for (const auto& input : u.needed) {
    if (input.port || input.verdict != NeededInput::Verdict::Granted) continue;
    ASSERT_GT(input.element, 0u);
    ASSERT_LT(input.element, steps - 1);
    const auto& r = result.middle;
    ASSERT_EQ(input.region, (graph::Region{r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0}));
    ++grants;
  }
  const auto& fold = regions::FrameContext::from(ctx.frame);
  const bool partial = result.middle != regions::Rect{0, 0, fold.width(), fold.height()};
  ASSERT_EQ(grants, cycle.enabled && cycle.restrict_views && partial ? steps - 2 : 0u);
  if (cycle.enabled) {
    U pieces = 0;
    for (const auto& slot : u.slots)
      if (slot.role == SlotSite::Role::Product && ctx.plan->products[slot.index].form == kStoredView) ++pieces;
    ASSERT_EQ(pieces, 4u) << "recycling not selected";
  }
  regions::ProducerCounts work;
  regions::CounterScope charging(&work);
  std::string why;
  ASSERT_TRUE(prepare(inst, 0, *frame, ctx, &why)) << why;
  auto rec = d.record(frame, u.graph, u.bindings, u.labels);
  ASSERT_TRUE(record(inst, 0, *rec, d, ctx, &why)) << why;
  const bool proxy = cycle.view_profile && cycle.view_profile->proxy != breakdown::Proxy::None;
  ASSERT_EQ(work.restricted_views, proxy ? steps : grants);
  if (trace) {
    ASSERT_NO_FATAL_FAILURE(trace_inputs(*trace, *rec, inst, *ctx.plan, overlay));
    if (!cycle.memo) ASSERT_NO_FATAL_FAILURE(trace_demand(*trace, *rec, inst, cycle));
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
  if (cycle.view_profile) {
    ASSERT_EQ(u.graph.passes.front().kind, gpu::PassKind::Timestamp);
    ASSERT_EQ(u.graph.passes.back().kind, gpu::PassKind::Timestamp);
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
  result.node_overflow = 0;
  result.entity.resize(pixels);
  result.charge = std::max(result.charge, frame->reserved());
  std::array<std::array<U, 30>, steps> reports{};
  if (cycle.audit) cycle.audit->prepare(inst);
  out.assign(u.graph.segments.size(), {false, gpu::Outcome::Completed, {}});
  rec->onSegment([&](gpu::SegmentEvent& event) {
    const U k = event.segment();
    out[k] = {true, event.completion().outcome, {}};
    if (out[k].outcome != gpu::Outcome::Completed) return;
    out[k].verdict = judge(inst, 0, k, *rec);
    if (cycle.audit) {
      cycle.audit->take(k, *rec);
      for (const auto& j : u.judged) if (j.segment == k) {
        auto b = rec->readback(j.readbacks.front());
        U large = 0;
        if (b.size() == sizeof reports[0]) std::memcpy(&large, b.data() + 22 * sizeof(U), sizeof(U));
        if (b.size() != sizeof reports[0] || large) cycle.audit->intact = false;
      }
    }
    // Each view's own judgement, from its own report: a segment's verdict merges its views' demands by capacity, so it
    // cannot say which of the views judged together overflowed.
    for (const auto& j : u.judged) {
      if (j.segment != k) continue;
      const auto& w = inst.works[j.work];
      if (!w.exec || !w.exec->judge) continue;
      std::vector<std::span<const std::byte>> words;
      for (const auto r : j.readbacks) words.push_back(rec->readback(r));
      const Judgement own = w.exec->judge(j.point, words);
      for (std::uint8_t n = 0; n < own.count; ++n)
        if (own.overflows[n].capacity == 0) result.node_overflow |= 1u << w.nodes.front()->params[2].u;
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
  if (!(cycle.region_pair && cycle.capture_large)) result.gpu.add(done);
  if (cycle.view_profile) {
    std::optional<A> whole;
    if (!trace) whole = result.gpu.first;
    const auto split = breakdown::collect(cycle.view_profile->sites, [&](U p) { return rec->timestamp(p); }, whole);
    ASSERT_TRUE(split) << "incomplete or reversed GPU intervals";
    cycle.view_profile->split = *split;
    if (trace) {
      // The trace clock increments once per pass, including a boundary.
      const auto focus = cycle.view_profile->focus;
      if (focus) {
        ASSERT_LE(cycle.view_profile->sites.size(), 12u);
        ASSERT_GT(split->other, 0u);
        ASSERT_EQ(split->empty, 1u);
      }
      ASSERT_EQ(split->span(), u.passes.size() - 1);
      const bool outer = focus == 0 || focus == steps - 1;
      for (auto stage : {breakdown::Opaque, breakdown::Build, breakdown::Report}) {
        // A pass and its boundary; two passes where the opaque raster's addresses are written first and films blended last.
        const U each = 2 + (stage != breakdown::Report && d.deviceClass() == gpu::DeviceClass::VulkanCore);
        ASSERT_EQ(split->outer.ns[stage], each * (focus ? U(outer) : 2u));
        ASSERT_EQ(split->middle.ns[stage], each * (focus ? U(!outer) : steps - 2));
      }
    }
  }
  if (cycle.meter) ASSERT_NO_FATAL_FAILURE(cycle.meter->collect(inst, *rec));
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
      constexpr U offsets[] = {0, 4, 10, 14, 18, 22, 26}, words[] = {8, 16, 2, 2, 2, 2, 2};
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
            << " restricted=" << work.restricted_views << " raster_pixels=" << work.view_raster_pixels
            << " draws=" << work.view_draws << " triangles=" << work.view_triangles
            << " stream=" << work.view_stream_bytes << " charge=" << frame->reserved()
            << " overflow=" << bool(cutoff(out)) << "\n";
}

void replay(const InstanceContext& ctx, Instantiated& inst, std::shared_ptr<gpu::Frame>& frame,
            const UnitOutcome& out, Cycle cycle, Result& result, U id_segment) {
  const auto failed = *cutoff(out);
  const auto& u = inst.instance->units.front();
  // A verdict is a segment's, shared by every view judged there. The frame asks for the pick, a Readback root whose
  // last write lies in the unit's last segment (graph's L4), so the views judged after it share that segment
  // (views_before_pick). `first` is the first view of the failed segment, the first a stored retry produces again.
  U first = steps;
  bool shrunk = false;
  for (const auto& j : u.judged) {
    const auto& w = inst.instance->works[j.work];
    const auto& verdict = out[j.segment].verdict;
    if (!verdict.retry) continue;
    const U step = w.nodes.front()->params[2].u;
    if (j.segment == failed) first = std::min(first, step);
    if (cycle.history) continue;
    // One segment overflowed: the one judging the view whose node pool the test shrank.
    ASSERT_EQ(j.segment, failed) << "view " << step;
    shrunk |= step == cycle.fail;
    ASSERT_EQ(verdict.count, 1u);
    ASSERT_EQ(verdict.demands[0].first, w.capacities.front());
    ASSERT_GT(verdict.demands[0].second, 1u);
  }
  ASSERT_LT(first, steps);
  if (!cycle.history) ASSERT_TRUE(shrunk) << "the shrunk view " << cycle.fail << " is not judged in the failed segment";
  // Of the views judged there, only the shrunk one overflowed its node pool, by its own judgement.
  if (!cycle.history) ASSERT_EQ(result.node_overflow, 1u << cycle.fail);
  if (!cycle.history) ASSERT_EQ(first, std::min(cycle.fail, views_before_pick(*inst.instance, *ctx.plan)));
  ASSERT_EQ(id_segment, U(u.graph.segments.size() - 1)) << "the pick was not read in the attempt's last segment";
  auto retrying = retry(*inst.instance, std::span(&out, 1), ctx);
  ASSERT_TRUE(retrying.instance) << retrying.error;
  ASSERT_EQ(retrying.instance->units.size(), 1u);
  const auto& next = retrying.instance->units.front();
  ASSERT_EQ(next.continues, 0u);
  const U prefix = cycle.enabled ? 0 : first;
  ASSERT_EQ(next.judged.size(), ctx.preset->table.settings->shutter_steps - prefix);
  std::array<bool, steps> seen{};
  for (const auto& j : next.judged) {
    const auto& w = retrying.instance->works.at(j.work);
    const U k = w.nodes.front()->params[2].u;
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
    if (cycle.enabled) ASSERT_NE(form, kStoredView);
    if (form == regions::kPicking) carry_pick = true;
  }
  // A Readback root is never kept (graph's L4), so no retry carries the pick: each attempt writes it again.
  ASSERT_FALSE(carry_pick);
  result.entity.clear();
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
  const auto proxy = cycle.view_profile ? cycle.view_profile->proxy : breakdown::Proxy::None;
  if (proxy != breakdown::Proxy::None) {
    ASSERT_TRUE(cycle.capacity_only && cycle.enabled && cycle.history && !cycle.restrict_views);
    ASSERT_NO_FATAL_FAILURE(breakdown::register_proxy(r, proxy));
  } else if (cycle.fail != UINT32_MAX) {
    ASSERT_TRUE(!cycle.history && cycle.fail < steps);
    ASSERT_NO_FATAL_FAILURE(register_short_view(r, cycle.fail, storage));
  } else if (cycle.previous && !cycle.history->size()) {
    ASSERT_NO_FATAL_FAILURE(register_projection(r, storage, counts));
  } else if (control) {
    ASSERT_NE(trace, nullptr);
    ASSERT_NO_FATAL_FAILURE(testing::register_undeclared(r));
  } else if (cycle.plane_proxy) {
    ASSERT_NO_FATAL_FAILURE(register_plane_trial(r));
  } else if (cycle.poison) {
    ASSERT_NO_FATAL_FAILURE(register_poison(r, cycle.shrink));
  } else if (cycle.audit) {
    tail_control::register_capture(r, counts);
  } else {
    register_view3d(r, storage, counts, TileResolve::PerFrame, false, cycle.in_tiles ? Layers::TileMemory : Layers::Lists);
  }
  if (cycle.tail != tail_control::Trial::Off) register_other_tail_sort(r, counts);
  if (arithmetic == Arithmetic::Default) {
    regions::testing::default_contraction(r);
  } else {
    regions::register_composite(r, cycle.restrict_views ? regions::ViewReads::ActiveTiles : regions::ViewReads::Whole);
  }
  ASSERT_NO_FATAL_FAILURE(fixture(r, desc, y, false));
  ASSERT_NO_FATAL_FAILURE(fixture(r, desc, y, true));
  auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  // Trace exercises the same roots and counters without allocating a
  // multi-gigabyte host frame. Only native runs supply 4K demand.
  const bool software_pair = cycle.region_pair && d.facts().executor == gpu::Executor::Cpu;
  const bool large = (cycle.capacity_only || cycle.capture_large) && !trace && !software_pair;
  const bool compact_trace = cycle.capture_large || cycle.region_pair;
  s.output_width = large ? 3840 : compact_trace ? 256 : width;
  s.output_height = large ? 2160 : compact_trace ? 144 : height;
  const U pixels = s.output_width * s.output_height;
  s.shutter_steps = cycle.memo ? scene::scene3_steps(desc) : steps;
  s.samples_3d = 4;
  s.view_transform = "AgX";
  s.output_transform = "sRGB";
  std::string why;
  // The real scene, not the deliberately generous pool, now sets
  // the walk count. Force a cut on both classes even for a 320px view.
  const U tight_ns = cycle.memo ? 25'000 : 30'000;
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
  const auto built = build_today(desc, *registry, roots);
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  const auto plan = cycle.memo ? cycle.memo->get(canon.shape, *resolved, *registry)
                               : lower(canon.shape, *resolved, *registry);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(d, d.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  LocalCapacityTable capacities;
  // A wiring test, not the overflow test. A non-fitting report fails this control.
  std::string impl = view_implementation(d.deviceClass(), counts);
  if (cycle.plane_proxy) impl += ".plane";
  if (cycle.poison) impl += ".poison";
  if (cycle.in_tiles) impl += ".tile";
  if (proxy != breakdown::Proxy::None) {
    // Copy the colour run's forecast to this private implementation.
    impl += breakdown::suffix(proxy);
    auto id = cycle.view_profile->source;
    for (const auto* role : {"nodes", "edges", "tail32", "tail128", "tail512", "tail4096", "lists"}) {
      id.role = role;
      if (auto n = cycle.history->get(id)) cycle.history->learn({id.kind, impl, role, resolved->key}, *n);
    }
  }
  if (cycle.tail != tail_control::Trial::Off)
    impl = tail_implementation(d.deviceClass(), counts,
                               cycle.tail == tail_control::Trial::Parallel ? TailSort::Parallel : TailSort::Serial);
  capacities.learn({"engine.view3d", impl, "nodes", resolved->key}, count * 16);
  capacities.learn({"engine.view3d", impl, "edges", resolved->key}, count);
  // Pre-size the comparison, as for nodes and edges. Growth and replay
  // are separate tests. No more than one ticket per pixel.
  // Roughly twice the 8,427–8,468 tickets measured on this 320px W-3d
  // camera on Metal. Classification uses raw links before masks and
  // deduplication, not the visible layer count.
  capacities.learn({"engine.view3d", impl, "tail32", resolved->key}, 16'384);
  capacities.learn({"engine.view3d", impl, "tail128", resolved->key}, 512);
  capacities.learn({"engine.view3d", impl, "lists", resolved->key}, count);
  regions::Producers data;
  {
    regions::WorkerScope scope(nullptr, &shapes);
    data.view = std::make_shared<const FrameData>(source, s, resources, meshes);
  }
  const bool ink = fold == Fold::Tier0;
  const regions::FrameContext view(source, s, resources, data, footprint(data.view), fold != Fold::Whole,
                                   ink ? regions::OverlaySource::Tier0 : regions::OverlaySource::Unknown);
  const auto bounds = view.middle_bounds();
  if (cycle.poison) ASSERT_LT(bounds.x1 - bounds.x0, s.output_width);
  if (ink) {
    ASSERT_EQ(desc.overlay.size(), steps);
    ASSERT_EQ(view.local(), desc.view->steps.size() == 1);
    if (view.local()) {
      if (scene::scene3_steps(desc) == 1) EXPECT_EQ(view.active(), width / 8);
      // Every packed word must actually hold on the tiles the fold skips.
      ASSERT_EQ(y.records.size(), count * 4 * steps);
      for (U pixel = 0; pixel < count; ++pixel) {
        const U tile = (pixel / width / 8) * (width / 8) + pixel % width / 8;
        if (view.tiles()[tile]) continue;
        for (U k = 1; k < steps; ++k)
          if (std::memcmp(y.records.data() + pixel * 4, y.records.data() + (k * count + pixel) * 4, 16))
            FAIL() << "overlay changed outside the union at pixel " << pixel << " step " << k;
      }
    }
  }
  InstanceContext ctx;
  ctx.graph = &*built.graph;
  ctx.canonical = &canon;
  ctx.plan = plan.plan.get();
  ctx.registry = registry;
  ctx.preset = &*resolved;
  ctx.resolver = &resolver;
  if (cycle.expect_opaque && cycle.history && !trace && !cycle.history->size())
    cycle.history->learn({"engine.view3d", impl + ".opaque", "edges", resolved->key}, 1);
  ctx.capacities = cycle.history ? cycle.history : &capacities;
  ctx.device = &d;
  ctx.frame = view.context();
  ctx.lifetime_fill = cycle.fill;
  struct FullLists final : Chooser {
    U choose(std::string_view kind, std::string_view group, std::span<const std::string> members) override {
      if (kind != "engine.view3d") return 0;
      return U(std::ranges::find(members, group) - members.begin());
    }
  } lists;
  if (cycle.force_lists) ctx.chooser = &lists;
  tail_control::Pick pick;
  pick.member = impl;
  if (cycle.tail != tail_control::Trial::Off) ctx.chooser = &pick;
  if (cycle.meter) {
    ctx.time_each_pass = true;
    ctx.bracket_only = [first = cycle.meter->first_step](const Work& w) {
      const auto& n = *w.nodes.front();
      if (n.kind->id != "engine.view3d") return false;
      const auto step = n.params[2].u;
      return first <= step && step < first + tail_control::Meter::views;
    };
  }
  ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
  ASSERT_TRUE(ctx.pipelines) << why;
  regions::WorkerScope worker(nullptr, &shapes);
  auto inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  if (cycle.view_profile) {
    auto& meter = *cycle.view_profile;
    ASSERT_NO_FATAL_FAILURE(breakdown::bracket(*inst.instance, d, meter));
    meter.outer.fold = 2 * A(pixels);
    meter.middle.fold = (steps - 2) * (view.local() ? A(view.active()) * 64 : A(pixels));
  }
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
  result.before_pick = views_before_pick(*inst.instance, *plan.plan);
  result.middle = bounds;
  result.node_pool = {"engine.view3d", impl, "nodes", resolved->key};
  const auto& u = inst.instance->units.front();
  if (cycle.tail != tail_control::Trial::Off) {
    ASSERT_FALSE(u.judged.empty());
    for (const auto& j : u.judged) ASSERT_EQ(inst.instance->works.at(j.work).implementation, impl);
  }
  ASSERT_EQ(u.judged.size(), scene::scene3_steps(desc));
  if (cycle.memo) for (const auto& j : u.judged) {
    const auto& w = inst.instance->works.at(j.work);
    ASSERT_EQ(w.implementation, cycle.expect_opaque ? impl + ".opaque" : impl);
    if (cycle.expect_opaque) {
      EXPECT_EQ(w.fragment->capacities, (std::vector<std::string>{"edges"}));
      for (auto name : {"build", "clear heads", "tail args", "tail"})
        EXPECT_EQ(std::ranges::count(w.fragment->passes, name, &PassTemplate::name), 0);
      for (auto role : {"heads", "nodes", "tail arguments", "extent"})
        EXPECT_EQ(std::ranges::count(w.fragment->slots, role, &SlotTemplate::role), 0);
    }
  }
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
    ASSERT_EQ(split, expect_split ? u.judged.size() : 0u);
  }
  if (fold == Fold::Swept || (ink && view.local())) {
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
    EXPECT_LT(runs, pixels * (ink ? 64u : 32u));
  }
  std::cout << "composite: " << view.active() << " active tiles, " << view.run_bytes()
            << " run bytes, unit reservation " << u.reservation.total() << "\n";
  for (;;) {
    const auto& unit = inst.instance->units.front();
    // Copying counts out for the audit makes heads ineligible for
    // Vulkan's normal scratch aliasing (#343). Check the uninstrumented
    // layout on the retry and large-colour controls, not these copies.
    if (trace && !cycle.audit && !cycle.memo && !cycle.in_tiles) {  // whose passes are others
      const U sizes = cycle.fail != UINT32_MAX && unit.judged.size() > 1 ? 2 : 1;
      ASSERT_NO_FATAL_FAILURE(testing::check_scratch(*inst.instance, control, sizes));
    }
    UnitOutcome out;
    U id_segment = UINT32_MAX;
    ASSERT_NO_FATAL_FAILURE(submit_attempt(d, trace, ctx, *inst.instance, a.frame, !y.records.empty(),
                                          cycle, result, out, id_segment));
    if (!cutoff(out)) break;
    ASSERT_FALSE(cycle.view_profile) << "breakdown requires a warm first-fit submission";
    ASSERT_TRUE(cycle.history || cycle.fail != UINT32_MAX) << "pre-sized control overflowed";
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
      const A page = i < 2 ? 0 : cycle.candidate && i < 6 ? floor[i - 2] : 1;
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

void check_card_support(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  TestStore cache(d);
  ShapeCache shapes;
  const auto desc = plane_trial::squares(width, height);
  ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
  for (bool proxy : {false, true}) {
    Result result;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, {}, cache, shapes, {}, result, Fold::Whole,
                                      Arithmetic::Pinned, false, false, {.plane_proxy = proxy}));
    if (trace) continue;
    constexpr U codes[] = {0, 69, 69, 96, 69};
    constexpr bool picked[] = {false, true, false, true, false};
    for (U i = 0; i < count; ++i) {
      int k = -1;
      if (i / width == height / 2) {
        const int x = int(i % width) - int(width / 2) + 8;
        if (x >= 0 && x <= 16 && x % 4 == 0) k = x / 4;
      }
      const U code = k < 0 ? 0 : proxy ? 96 : codes[k];
      const U id = k >= 0 && (proxy || picked[k]) ? 42u + U(k) : 0u;
      if (result.entity[i] != id || result.rgba8[4*i] != code || result.rgba8[4*i+1] != code ||
          result.rgba8[4*i+2] != code || result.rgba8[4*i+3] != 255)
        FAIL() << "plane=" << proxy << " pixel=" << i << " code=" << U(result.rgba8[4*i])
               << " expected=" << code << " ID=" << result.entity[i] << " expected=" << id;
    }
  }
}

// The producer still renders all eight 3D views. Change only how their
// pixels are combined, and compare before the output transform as well.
void check_movers(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  ASSERT_NO_FATAL_FAILURE(check_card_support(d, trace));
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  const auto bytes = snapshot(workload, Shot::Movers);
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
  int movers = 0;
  desc->scene3->each_draw([&](U, const scene::Draw3& draw) { movers += draw.model.size() == steps; });
  ASSERT_EQ(movers, 4);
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
  // VulkanCore keeps eleven bits of an opacity's root (fragments.slang): 32 layers of a 32nd let through 0.3 % more or less at most.
  if (!trace) ASSERT_TRUE(testing::check_deep_colour(width, height, result.linear, result.rgba8, result.entity, d.deviceClass() == gpu::DeviceClass::VulkanCore ? .0015f : 0.f));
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

// Keep one plan while draw opacity changes. Compare against the same registry
// forced through the list member; only completed frames teach either history.
void check_opacity(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const auto shot = testing::pressure(width, height, 9, 1);
  const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(shot.mesh); };
  TestStore cache(d);
  ShapeCache shapes;
  for (bool motion : {false, true}) {
    PlanMemo memo;
    LocalCapacityTable full, automatic;
    for (U frame = 0; frame < 4; ++frame) {
      SCOPED_TRACE(frame);
      const bool opaque = frame % 2 == 0;
      scene::DescriptionBuilder b;
      b.view(*shot.frame->view);
      b.light({{0, 0, -1}, {1, 1, 1}, 2});
      for (auto draw : shot.frame->scene3->runs.front().run->draws) {
        draw.translucent = !opaque;
        draw.material.base_color[0] = .5f + float(frame) / 8;
        draw.material.base_color[3] = opaque ? 1.f : .25f;
        draw.model.resize(motion ? steps : 1, draw.model.front());
        for (U k = 0; k < draw.model.size(); ++k) draw.model[k].at[0] = .5f + float(k) / 8;
        b.draw3(draw);
      }
      b.overlay_step({});
      const auto desc = b.finish();
      Result reference, got;
      for (bool force : {true, false}) {
        Cycle c{.enabled = motion, .history = force ? &full : &automatic, .requested = motion,
                .group_limit = motion ? 32u : 0u, .restrict_views = motion,
                .memo = &memo, .force_lists = force, .expect_opaque = opaque && !force};
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, force ? reference : got,
            motion ? Fold::Adaptive : Fold::Whole, Arithmetic::Pinned, !motion, false, c));
      }
      ASSERT_EQ(memo.size(), 1u);
      if (opaque) EXPECT_LT(got.initial_bytes, reference.initial_bytes);
      if (trace) continue;
      ASSERT_NO_FATAL_FAILURE(exact(reference, got));
      ASSERT_NE(got.entity[width * (height / 2) + width / 2], 0u);
      if (frame == 0) EXPECT_GT(got.attempts, 1u) << "one edge record must not fit";
      if (frame == 2) EXPECT_EQ(got.attempts, 1u);
      if (!opaque) {
        EXPECT_LE(got.attempts, reference.attempts);
        if (frame == 1) EXPECT_GT(got.attempts, 1u);
        if (frame == 3) EXPECT_EQ(got.attempts, 1u);
      }
    }
    EXPECT_GT(memo.hits(), 0u);
  }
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

// Equality alone could accept matching cleared outputs, or two camera
// controls which both missed a translucent build on an interior step.
void check_w3d_capture(const Result& picture) {
  const U pixels = picture.width * picture.height;
  ASSERT_EQ(picture.entity.size(), pixels);
  ASSERT_EQ(picture.linear.size(), pixels * 4);
  ASSERT_EQ(picture.rgba8.size(), pixels * 4);
  ASSERT_TRUE(std::ranges::any_of(picture.entity, [](U v) { return v != 0; }));
  for (U k = 0; k < steps; ++k) ASSERT_GT(picture.accepted[k][0], 0u) << "no nodes at step " << k;
  bool varied = false;
  for (U k = 0; k < pixels; ++k) {
    varied |= picture.linear[4 * k] != picture.linear[0];
    if (picture.rgba8[4 * k + 3] != 255) FAIL() << "missing packed output at pixel " << k;
  }
  ASSERT_TRUE(varied) << "flat picture";
}

// The moving square is clipped in z, but its projected bounds still select
// two by two tiles within a single triangle of each of nine static sheets.
// Exactly nine fragments, one tail32 ticket and no edges per pixel. Move
// it offscreen in x too to exercise the zero-area grant.
void check_region_pools(gpu::Device& d, gpu::trace::TraceDevice* trace, bool empty) {
  auto shot = testing::pressure(width, height, 9, 1);
  scene::DescriptionBuilder b;
  b.view(*shot.frame->view);
  for (auto draw : shot.frame->scene3->runs.front().run->draws) b.draw3(draw);
  auto mover = shot.frame->scene3->draw(0);
  mover.entity = 10;
  mover.model.resize(steps, mover.model.front());
  for (U k = 0; k < steps; ++k) {
    auto& m = mover.model[k];
    m.turn[0] = m.turn[5] = 1.f / 16;
    m.at = {(empty ? 300.f : 32.f) + float(k) / 8, -30, 10};
  }
  b.draw3(mover);
  b.overlay_step({});
  auto desc = b.finish();
  ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
  const ResourceFn resources = [&](const ir::Hash&) { return std::span<const std::uint8_t>(shot.mesh); };
  TestStore cache(d);
  ShapeCache shapes;
  Result result;
  Cycle c{.enabled = true, .position = trace ? UINT32_MAX : 0u, .restrict_views = true};
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, result,
                                    Fold::Adaptive, Arithmetic::Pinned, false, false, c));
  ASSERT_EQ(result.middle, empty ? regions::Rect{} : (regions::Rect{184, 112, 200, 128}));
  const U area = empty ? 0 : 16 * 16;
  ASSERT_EQ(result.work.view_raster_pixels, 2 * count + (steps - 2) * area);
  if (trace) return;
  ASSERT_EQ(result.accepted.front(), result.accepted.back());
  ASSERT_EQ(result.accepted.front()[2], 112 * 112);
  // Of nine fragments four have places of their own where a kernel shades.
  const U pooled = d.deviceClass() == gpu::DeviceClass::VulkanCore ? 9 - abi::kNear : 9;
  const Pools expected{pooled * area, 0, area, 0, 0, 0, 0};
  for (U k = 1; k + 1 < steps; ++k) ASSERT_EQ(result.accepted[k], expected);
}

void check_regions(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  for (bool empty : {false, true}) ASSERT_NO_FATAL_FAILURE(check_region_pools(d, trace, empty));
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers), diagnostics);
  ASSERT_TRUE(desc);
  TestStore cache(d);
  ShapeCache shapes;
  Cycle c{.enabled = true, .position = trace ? UINT32_MAX : 0u};
  Result whole, restricted;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, whole,
                                    Fold::Swept, Arithmetic::Pinned, false, false, c));
  c.restrict_views = true;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, restricted,
                                    Fold::Swept, Arithmetic::Pinned, false, false, c));
  ASSERT_EQ(whole.initial_bytes, restricted.initial_bytes);
  ASSERT_EQ(whole.work.restricted_views, 0u);
  ASSERT_EQ(restricted.work.restricted_views, steps - 2);
  ASSERT_LT(restricted.work.view_raster_pixels, whole.work.view_raster_pixels);
  // The resolve visits what the scissor admits, which is whole tiles already, or on Vulkan those of it that the fold
  // reads: this shot's movers fill well under two thirds of their box.
  const bool listed = d.deviceClass() == gpu::DeviceClass::VulkanCore;
  ASSERT_EQ(whole.work.view_resolve_pixels, count * steps);
  if (listed) ASSERT_LT(restricted.work.view_resolve_pixels, restricted.work.view_raster_pixels);
  else ASSERT_EQ(restricted.work.view_resolve_pixels, restricted.work.view_raster_pixels);
  // A resolve cut into chunks, some wholly outside the grant, with what it leaves unwritten filled.
  Result cut;
  c.fill = 1;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, cut,
                                    Fold::Swept, Arithmetic::Pinned, true, false, c));
  c.fill = 0;
  // A tile that two chunks share is listed for both.
  ASSERT_GE(cut.work.view_resolve_pixels, restricted.work.view_resolve_pixels);
  if (!listed) ASSERT_EQ(cut.work.view_resolve_pixels, restricted.work.view_resolve_pixels);
  if (!trace) ASSERT_NO_FATAL_FAILURE(exact(whole, cut));
  Result retry;
  c.fail = 3;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, retry,
                                    Fold::Swept, Arithmetic::Pinned, false, false, c));
  ASSERT_EQ(retry.work.restricted_views, 2 * (steps - 2));
  c.fail = UINT32_MAX;
  if (!trace) {
    ASSERT_NO_FATAL_FAILURE(exact(whole, retry));
    ASSERT_EQ(retry.accepted, restricted.accepted);
  }
  if (!trace) ASSERT_NO_FATAL_FAILURE(exact(whole, restricted));
  for (U k = 0; !trace && k < steps; ++k) {
    SCOPED_TRACE(k);
    if (!k || k + 1 == steps) {
      ASSERT_EQ(whole.accepted[k], restricted.accepted[k]);
      continue;
    }
    EXPECT_LT(restricted.accepted[k][0], whole.accepted[k][0]);
    for (U pool = 1; pool < whole.demand.size(); ++pool)
      EXPECT_LE(restricted.accepted[k][pool], whole.accepted[k][pool]);
  }
  Result stored;
  c.enabled = false;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, stored,
                                    Fold::Swept, Arithmetic::Pinned, false, false, c));
  ASSERT_EQ(stored.work.restricted_views, 0u);
  ASSERT_EQ(stored.accepted, whole.accepted);
  if (!trace) ASSERT_NO_FATAL_FAILURE(exact(whole, stored));
  c.enabled = true;
  auto camera = scene::describe_snapshot(snapshot(workload, Shot::NoOverlay), diagnostics);
  ASSERT_TRUE(camera);
  Result orbit, dense;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, camera, resources, cache, shapes, {}, orbit,
                                    Fold::Adaptive, Arithmetic::Pinned, false, false, c));
  // Every draw moves on screen, but the background beyond them holds.
  ASSERT_EQ(orbit.work.restricted_views, steps - 2);
  ASSERT_LT(orbit.work.view_raster_pixels, count * steps);
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, camera, resources, cache, shapes, {}, dense));
  if (!trace) {
    ASSERT_NO_FATAL_FAILURE(check_w3d_capture(orbit));
    ASSERT_NO_FATAL_FAILURE(exact(dense, orbit));
  }
  for (bool shrink : {false, true}) {
    Result poisoned;
    c.poison = true;
    c.shrink = shrink;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, poisoned,
                                      Fold::Swept, Arithmetic::Pinned, false, false, c));
    ASSERT_EQ(poisoned.work.view_raster_pixels, restricted.work.view_raster_pixels);
    ASSERT_EQ(poisoned.work.view_draws, restricted.work.view_draws);
    ASSERT_EQ(poisoned.work.view_triangles, restricted.work.view_triangles);
    if (trace) continue;
    // The resolve can suppress edges or tail tickets, not rasterized nodes.
    for (U k = 0; k < steps; ++k) ASSERT_EQ(poisoned.accepted[k][0], restricted.accepted[k][0]);
    if (!shrink) {
      ASSERT_NO_FATAL_FAILURE(exact(whole, poisoned));
      // The poisoned view resolves the box, where a listed one finds no more edges and no more to defer.
      if (!listed) ASSERT_EQ(restricted.accepted, poisoned.accepted);
      for (U k = 0; k < steps; ++k) for (U pool = 1; pool < whole.demand.size(); ++pool)
        ASSERT_LE(restricted.accepted[k][pool], poisoned.accepted[k][pool]);
    } else {
      ASSERT_EQ(whole.entity, poisoned.entity);
      U changed = 0;
      for (U i = 0; i < count; ++i) {
        if (!std::memcmp(whole.linear.data() + 4*i, poisoned.linear.data() + 4*i, 16)) continue;
        ASSERT_EQ(i % width, restricted.middle.x0);
        // With no overlay, six poisoned OW contributions alone add 24
        // to each linear channel, before the bounded tone-mapped term.
        for (U channel = 0; channel < 3; ++channel) {
          const float value = std::bit_cast<float>(poisoned.linear[4*i + channel]);
          ASSERT_GE(value, 32.f * (steps - 2) / steps);
          ASSERT_LT(value, 26.f);
        }
        ++changed;
      }
      ASSERT_GT(changed, 0u) << "missing one-pixel undercoverage witness";
      std::cout << "poison changed " << changed << " pixels on column " << restricted.middle.x0 << "\n";
    }
  }
}

TEST(ViewControlSoftware, ViewRegions) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(check_regions(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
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
        // A stored retry carries the views before the cut that are judged before the pick (views_before_pick).
        const U views = steps + (k < 0 ? 0 : recycle ? steps : steps - std::min(U(k), actual.before_pick));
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
    Pools previous{};  // preceding observation, not preceding ring occupant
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

// Neither pointer order nor unused sample capacity is part of Y10.
void compare_tail_views(const tail_control::Audit& a, const tail_control::Audit& b, U target) {
  using namespace tail_control;
  ASSERT_TRUE(a.complete() && b.complete() && a.intact && b.intact);
  ASSERT_EQ(a.views.size(), b.views.size());
  A nonempty = 0, singles = 0, tickets = 0, total = 0;
  for (U k = 0; k < a.views.size(); ++k) {
    SCOPED_TRACE(k);
    const auto& x = a.views[k];
    const auto& y = b.views[k];
    for (auto p : {Ow, S, Counts}) ASSERT_EQ(x[p], y[p]) << "plane " << p;
    ASSERT_EQ(x[Edge].size(), count);
    ASSERT_EQ(y[Edge].size(), count);
    ASSERT_EQ(x[Counts].size(), count);
    if (target) ASSERT_NE(std::ranges::find(x[Counts], target), x[Counts].end());
    for (U i = 0; i < count; ++i) {
      const U n = x[Counts][i];
      nonempty += n != 0;
      singles += n == 1;
      tickets += n > 8 && n <= 32;
      total += n;
      const U e = x[Edge][i], f = y[Edge][i];
      if (!e && !f) continue;
      ASSERT_TRUE(e && f) << "edge " << i;
      ASSERT_LE(A(e) * 16, x[Store].size());
      ASSERT_LE(A(f) * 16, y[Store].size());
      ASSERT_EQ(std::memcmp(x[Store].data() + (e - 1) * 16, y[Store].data() + (f - 1) * 16, 64), 0)
          << "sample record for pixel " << i;
    }
  }
  if (!target) {
    ASSERT_GT(tickets, 0u);
    std::cout << "W-3d frame=17 full camera 320x180 pixel_views=" << count * a.views.size()
              << " nonempty=" << nonempty << " single=" << singles << " tail32=" << tickets
              << " nodes=" << total << "\n";
  }
}

void check_tail(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  using tail_control::Trial;
  TestStore cache(d);
  ShapeCache shapes;
  const auto pair = [&](const auto& source, const ResourceFn& resources, U target) {
    Result first, second;
    tail_control::Audit a, b;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, source, resources, cache, shapes, {}, first,
        Fold::Whole, Arithmetic::Pinned, false, false, {.tail = Trial::Serial, .audit = &a}));
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, source, resources, cache, shapes, {}, second,
        Fold::Whole, Arithmetic::Pinned, false, false, {.tail = Trial::Parallel, .audit = &b}));
    ASSERT_EQ(first.node_pool.preset, second.node_pool.preset);
    ASSERT_EQ(first.charge, second.charge);
    ASSERT_TRUE(a.complete() && b.complete());
    if (trace) return;
    ASSERT_NO_FATAL_FAILURE(exact(first, second));
    ASSERT_NO_FATAL_FAILURE(compare_tail_views(a, b, target));
  };
  // Off the quad diagonal exactly n links arrive. Partial masks at its
  // diagonal, and oppositely sloping planes whose order flips within a pixel.
  for (U n : {8, 9, 16, 17, 32, 33}) {
    SCOPED_TRACE(n);
    auto shot = testing::pressure(width, height, n, 1);
    scene::DescriptionBuilder builder;
    builder.view(*shot.frame->view);
    for (auto draw : shot.frame->scene3->runs.front().run->draws) {
      auto& m = draw.model.front();
      m.turn[0] = m.turn[5] = .125f;
      m.turn[2] = draw.entity % 2 ? .01f : -.01f;
      m.at[2] = -.5f * m.turn[2] / m.turn[0];
      draw.material.base_color = {float(draw.entity) / 64, .5f, float(draw.entity % 3) / 4, .125f};
      builder.draw3(draw);
    }
    builder.overlay_step({});
    ASSERT_NO_FATAL_FAILURE(pair(builder.finish(), [&](const ir::Hash&) {
      return std::span<const std::uint8_t>(shot.mesh);
    }, n));
  }
  const perf::w3d::Workload scene;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return scene.resources().at(h); };
  ir::Diagnostics diagnostics;
  const auto camera = scene::describe_snapshot(snapshot(scene, Shot::NoOverlay), diagnostics);
  ASSERT_TRUE(camera);
  ASSERT_NO_FATAL_FAILURE(pair(camera, resources, 0));
  const auto movers = scene::describe_snapshot(snapshot(scene, Shot::Movers), diagnostics);
  ASSERT_TRUE(movers);
  Result first, second;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, movers, resources, cache, shapes, {}, first,
      Fold::Swept, Arithmetic::Pinned, false, false, {.enabled = true, .fail = 3, .tail = Trial::Serial}));
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, movers, resources, cache, shapes, {}, second,
      Fold::Swept, Arithmetic::Pinned, false, false, {.enabled = true, .fail = 3, .tail = Trial::Parallel}));
  ASSERT_EQ(second.attempts, 2u);
  if (!trace) ASSERT_NO_FATAL_FAILURE(exact(first, second));
}

// Separate from every memory or cost measurement: a colour readback
// changes both the roots and the budget. Keep at most two pictures live.
void large_colour(gpu::Device& d, gpu::trace::TraceDevice* trace, bool tails) {
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  // The existing four whole-raster controls, then both counting modes
  // with the same recycling and swept fold but a smaller view producer.
  // The sort's comparison needs only the first four.
  std::array<LocalCapacityTable, 6> tables;
  const U arms = tails ? 4 : 6;
  std::array<Pools, 6> previous{};
  for (U i : {0u, feedback_lag}) {
    ir::Diagnostics diagnostics;
    auto desc = scene::describe_snapshot(snapshot(workload, Shot::Movers, 317 + i), diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    Result reference;
    decltype(reference.accepted) reduced{};
    for (U arm = 0; arm < arms; ++arm) {
      SCOPED_TRACE(arm);
      const bool regional = !tails && arm >= 4;
      const bool recycle = tails || regional || (arm & 1), requested = regional ? arm == 5 : (arm & 2);
      Cycle c{.enabled = recycle, .history = &tables[arm], .previous = &previous[arm],
              .position = i, .horizon = feedback_lag, .compare_policy = true, .candidate = true,
              .early_test = true, .requested = requested, .capture_large = true, .restrict_views = regional};
      if (tails) c.tail = arm & 1 ? tail_control::Trial::Parallel : tail_control::Trial::Serial;
      Result picture;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, picture,
          tails || arm ? Fold::Swept : Fold::Whole, Arithmetic::Pinned, false, false, c));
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
        ASSERT_NO_FATAL_FAILURE(check_w3d_capture(picture));
      }
      if (tails && !trace) ASSERT_GT(picture.demand[2], 0u);
      if (arm) {
        if (!regional) {
          ASSERT_EQ(reference.accepted, picture.accepted);
        } else {
          ASSERT_EQ(picture.work.restricted_views, (steps - 2) * picture.attempts);
          ASSERT_EQ(reference.accepted.front(), picture.accepted.front());
          ASSERT_EQ(reference.accepted.back(), picture.accepted.back());
          for (U k = 1; k + 1 < steps; ++k)
            for (U p = 0; p < picture.demand.size(); ++p)
              ASSERT_LE(picture.accepted[k][p], reference.accepted[k][p]);
          if (!requested) reduced = picture.accepted;
          else ASSERT_EQ(reduced, picture.accepted);
        }
        if (!trace) ASSERT_NO_FATAL_FAILURE(exact(reference, picture));
      } else {
        reference = std::move(picture);
      }
    }
    std::cout << "colour frame=" << 317 + i << " pixels=" << reference.entity.size()
              << " arms=" << arms << " lag=" << i << " trace=" << bool(trace) << "\n";
  }
}

// Alternate the order of the whole round, including which of a pair
// gets stamps first. Never subtract two separately aggregated timings.
void breakdown_round(U frame_number, bool camera, U round, bool timed, auto run,
                     std::optional<U> focus = {}) {
  SCOPED_TRACE(frame_number);
  SCOPED_TRACE(camera);
  using breakdown::Proxy;
  enum Arm : U { Raw, Whole, RawRestricted, Restricted, Pixel, Empty, Arms };
  std::array<breakdown::Meter, Arms> meters;
  meters[Pixel].proxy = Proxy::Pixel;
  meters[Empty].proxy = Proxy::Empty;
  std::array<A, Arms> times{};
  A bytes = 0;
  for (U i = 0; i < Arms; ++i) {
    const U arm = round % 2 ? Arms - 1 - i : i;
    SCOPED_TRACE(arm);
    auto& meter = meters[arm];
    const bool raw = arm == Raw || arm == RawRestricted;
    if (focus && raw) continue;
    meter.focus = focus;
    Result f;
    ASSERT_NO_FATAL_FAILURE(run(f, arm == Restricted || arm == RawRestricted, raw ? nullptr : &meter));
    if (!bytes) bytes = f.initial_bytes;
    ASSERT_EQ(f.initial_bytes, bytes);
    if (timed) ASSERT_TRUE(f.gpu.complete(1));
    times[arm] = f.gpu.first;
    if (raw) continue;
    const auto& o = meter.outer;
    const auto& m = meter.middle;
    ASSERT_EQ(o.resolve, 2 * A(f.width) * f.height);
    ASSERT_EQ(o.resolve + m.resolve, f.work.view_resolve_pixels);
    ASSERT_EQ(m.resolve < (steps - 2) * A(f.width) * f.height, arm == Restricted);
    ASSERT_EQ(f.work.view_triangles, o.opaque + o.transparent + m.opaque + m.transparent);
    ASSERT_EQ(f.work.view_raster_pixels, o.raster + m.raster);
    ASSERT_EQ(f.work.view_triangles == 0, arm == Empty);
    for (U k = 0; k < steps; ++k)
      for (U j = 0; j < f.demand.size(); ++j) meter.work(k).demand[j] += f.accepted[k][j];
    if (arm == Pixel || arm == Empty) {
      ASSERT_EQ(f.work.view_raster_pixels, arm == Pixel ? steps : 0u);
      ASSERT_EQ(f.work.restricted_views, steps);
      ASSERT_EQ(f.work.view_draws == 0, arm == Empty);
    }
  }
  for (auto arm : {Whole, Restricted, Pixel}) {
    ASSERT_EQ(meters[arm].outer.opaque, meters[Whole].outer.opaque);
    ASSERT_EQ(meters[arm].middle.opaque, meters[Whole].middle.opaque);
    ASSERT_EQ(meters[arm].outer.transparent, meters[Whole].outer.transparent);
    ASSERT_EQ(meters[arm].middle.transparent, meters[Whole].middle.transparent);
  }
  if (!timed) return;
  constexpr const char* names[] = {"raw", "whole", "raw_restricted", "restricted", "pixel", "empty"};
  for (auto arm : {Whole, Restricted, Pixel, Empty}) {
    const auto& meter = meters[arm];
    const auto& split = meter.split;
    auto prefix = [&](const char* row) {
      std::cout << row << " frame=" << frame_number << " camera=" << camera << " round=" << round
                << " reverse=" << round % 2 << " arm=" << names[arm];
    };
    if (focus) {
      prefix("view_sparse");
      std::cout << " step=" << *focus << " stamps=" << meter.sites.size() << " empty_ns=" << split.empty;
      breakdown::print_times(*focus == 0 || *focus == steps - 1 ? split.outer : split.middle);
      std::cout << "\n";
      continue;
    }
    prefix("view_split");
    std::cout << " group=outer";
    breakdown::print_group(split.outer, meter.outer);
    prefix("view_split");
    std::cout << " group=middle";
    breakdown::print_group(split.middle, meter.middle);
    prefix("view_closure");
    std::cout << " stamps=" << meter.sites.size() << " span_ns=" << split.span()
              << " residual_ns=" << split.edges << " closed=" << split.closed()
              << " instrumented_ns=" << times[arm];
    if (arm == Whole || arm == Restricted) {
      const A raw = times[arm == Whole ? Raw : RawRestricted];
      std::cout << " raw_ns=" << raw << " perturbation_ns=" << std::int64_t(times[arm]) - std::int64_t(raw);
    }
    std::cout << "\n";
  }
}

// Anchor both arms to colour-checked demand on this device. Only the
// subsequent pairs use CapacityViews' roots (no colour readback). Alternate
// order and require one submission with the same whole-frame forecast.
void paired_frames(gpu::Device& d, gpu::trace::TraceDevice* trace, bool profile) {
  const perf::w3d::Workload workload({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  constexpr U samples = 8;
  const bool timed = !trace && !d.validationState().api;
  for (auto [shot, i] : {std::pair{Shot::Movers, 0u}, std::pair{Shot::Movers, feedback_lag},
                         std::pair{Shot::NoOverlay, 0u}}) {
    const bool camera = shot == Shot::NoOverlay;
    const Fold fold = camera ? Fold::Adaptive : Fold::Swept;
    ir::Diagnostics diagnostics;
    auto desc = scene::describe_snapshot(snapshot(workload, shot, 317 + i), diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_EQ(desc->view->steps.size(), camera ? steps : 1u);
    LocalCapacityTable hints;
    Cycle c{.enabled = true, .position = i, .horizon = feedback_lag, .compare_policy = true,
            .candidate = true, .early_test = true, .region_pair = true};
    std::array<decltype(Result::accepted), 2> reports;
    CapacityId source_pool;
    std::vector<U> ids;
    regions::Rect r;
    double fraction;
    {
      auto capture = c;
      capture.capture_large = true;
      capture.history = &hints;
      Pools previous{};
      capture.previous = &previous;
      Result seed, regional;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, seed,
                                        fold, Arithmetic::Pinned, false, false, capture));
      ASSERT_GT(hints.size(), 0u);
      auto capacities = hints;
      capture.history = &capacities;
      capture.previous = nullptr;
      capture.restrict_views = true;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, regional,
                                        fold, Arithmetic::Pinned, false, false, capture));
      ASSERT_EQ(regional.attempts, 1u);
      ASSERT_EQ(regional.fitted, (1u << steps) - 1);
      ASSERT_EQ(regional.middle, seed.middle);
      if (!trace) ASSERT_NO_FATAL_FAILURE(check_w3d_capture(seed));
      // Trace stamps colour by attempt number; the cold seed can retry.
      if (trace && seed.attempts != regional.attempts) {
        ASSERT_EQ(seed.entity, regional.entity);
      } else {
        ASSERT_NO_FATAL_FAILURE(exact(seed, regional));
      }
      if (trace) {
        ASSERT_EQ(seed.accepted, regional.accepted);
      } else {
        ASSERT_EQ(seed.accepted.front(), regional.accepted.front());
        ASSERT_EQ(seed.accepted.back(), regional.accepted.back());
        bool saved_nodes = false;
        for (U k = 1; k + 1 < steps; ++k) {
          SCOPED_TRACE(k);
          ASSERT_GT(regional.accepted[k][0], 0u);
          ASSERT_LE(regional.accepted[k][0], seed.accepted[k][0]);
          saved_nodes |= regional.accepted[k][0] < seed.accepted[k][0];
        }
        // Under a moving camera the grant encloses every draw: only background is left out.
        ASSERT_EQ(saved_nodes, !camera) << "fragment reduction in the six middle views";
      }
      r = seed.middle;
      fraction = double(r.x1 - r.x0) * (r.y1 - r.y0) / (double(seed.width) * seed.height);
      ASSERT_LT(fraction, 1.);
      reports = {seed.accepted, regional.accepted};
      source_pool = seed.node_pool;
      ids = std::move(seed.entity);
    }  // Release both 4K colour captures before the pairs.
    c.capacity_only = true;
    if (profile) {
      auto run = [&](Result& f, bool restrict_views, breakdown::Meter* meter) {
        auto capacities = hints;
        c.history = &capacities;
        c.restrict_views = restrict_views;
        c.view_profile = meter;
        if (meter) meter->source = source_pool;
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, f,
                                          fold, Arithmetic::Pinned, false, false, c));
        ASSERT_EQ(f.attempts, 1u);
        ASSERT_EQ(f.fitted, (1u << steps) - 1);
        ASSERT_EQ(f.middle, r);
        if (meter && meter->proxy != breakdown::Proxy::None) {
          if (!trace) {
            for (U k = 0; k < steps; ++k) {
              ASSERT_LT(f.accepted[k][0], reports[0][k][0]);
              if (meter->proxy == breakdown::Proxy::Empty) ASSERT_EQ(f.accepted[k][0], 0u);
            }
          }
          return;
        }
        ASSERT_EQ(f.entity, ids);
        ASSERT_EQ(f.accepted, reports[restrict_views]);
        ASSERT_EQ(f.work.restricted_views, restrict_views ? steps - 2 : 0u);
      };
      for (U n = 0; n < (timed ? 4u : 1u); ++n) {
        ASSERT_NO_FATAL_FAILURE(breakdown_round(317 + i, camera, n, timed, run));
      }
      if (d.deviceClass() == gpu::DeviceClass::AppleTile) {
        // A different submission for each step: cross-check short stages
        // without the commit-position bias of the full Metal split.
        for (U k = 0; k < (timed || trace ? steps : 2u); ++k)
          ASSERT_NO_FATAL_FAILURE(breakdown_round(317 + i, camera, k % 2, timed, run, k));
      }
      continue;
    }
    std::array<double, samples> whole{}, selected{}, saved{};
    for (U pair = 0; pair < (timed ? samples : 2u); ++pair) {
      A bytes = 0;
      for (U turn : {0u, 1u}) {
        auto capacities = hints;
        c.history = &capacities;
        c.restrict_views = (pair + turn) % 2;
        Result frame;
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, frame,
                                          fold, Arithmetic::Pinned, false, false, c));
        ASSERT_EQ(frame.attempts, 1u);
        ASSERT_TRUE(frame.linear.empty() && frame.rgba8.empty());
        ASSERT_EQ(frame.entity, ids);
        ASSERT_EQ(frame.middle, r);
        ASSERT_EQ(frame.work.restricted_views, c.restrict_views ? steps - 2 : 0u);
        ASSERT_EQ(frame.fitted, (1u << steps) - 1);
        ASSERT_EQ(frame.accepted, reports[c.restrict_views]);
        if (!turn) bytes = frame.initial_bytes;
        ASSERT_EQ(frame.initial_bytes, bytes);
        if (!timed) continue;
        ASSERT_TRUE(frame.gpu.complete(1));
        (c.restrict_views ? selected : whole)[pair] = double(frame.gpu.first) / 1e6;
        std::cout << "view_pair frame=" << 317 + i << " camera=" << camera << " pair=" << pair << " turn=" << turn
                  << " selected=" << c.restrict_views << " granted=" << frame.work.restricted_views
                  << " rect_share=" << (c.restrict_views ? fraction : 1.) << " raster_pixels=" << frame.work.view_raster_pixels
                  << " bytes=" << bytes << " charge=" << frame.charge << " gpu_ns=" << frame.gpu.first << "\n";
      }
      saved[pair] = whole[pair] - selected[pair];
    }
    if (timed) {
      // Difference first, then median and range. Positive saves GPU time.
      auto median = [](auto& values) {
        std::ranges::sort(values);
        return (values[samples / 2 - 1] + values[samples / 2]) / 2;
      };
      std::cout << "view_summary frame=" << 317 + i << " camera=" << camera << " pairs=" << samples
                << " granted=" << steps - 2 << " rect_share=" << fraction
                << " whole_median_ms=" << median(whole) << " selected_median_ms=" << median(selected)
                << " saved_median_ms=" << median(saved) << " saved_min_ms=" << saved.front()
                << " saved_max_ms=" << saved.back() << "\n";
    }
  }
}

void check_large_colour(gpu::Device& d, gpu::trace::TraceDevice* trace) { large_colour(d, trace, false); }
void check_large_tail(gpu::Device& d, gpu::trace::TraceDevice* trace) { large_colour(d, trace, true); }
void region_pairs(gpu::Device& d, gpu::trace::TraceDevice* trace) { paired_frames(d, trace, false); }
void check_breakdown(gpu::Device& d, gpu::trace::TraceDevice* trace) { paired_frames(d, trace, true); }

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
  if (check == check_capacity || check == check_policy || check == check_requests ||
      check == check_large_colour || check == region_pairs || check == check_breakdown || check == check_large_tail) {
    options.reclaimThread = false;
    options.reclaimIdleMs = 0;  // an arm's reclaim trims its chunks away from the next arm
  }
  PLD_GPU_OPEN(d, options);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControlTrace, RecycledViews) { traced(check_cycles); }
TEST(ViewControlTrace, ViewRegions) { traced(check_regions); }
TEST(ViewControl, ViewRegions) { validated(check_regions); }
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
TEST(ViewControlTrace, RegionPairs) { traced(region_pairs); }
TEST(ViewControlTrace, Breakdown) { traced(check_breakdown); }
TEST(ViewControlSoftware, Breakdown) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  auto options = tk::options();
  options.reclaimThread = false;
  options.reclaimIdleMs = 0;  // an arm's reclaim trims its chunks away from the next arm
  options.submissionTiming = true;
  PLD_GPU_OPEN(d, options);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(check_breakdown(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}
TEST(ViewControlTrace, BreakdownClock) {
  // Two adjacent passes, with 5 ns of submission work outside their stamps.
  using namespace breakdown;
  const std::array<Boundary, 3> sites{{{0, 0, Opaque}, {2, 4, Build}, {6, 0, End}}};
  const auto sample = [&](std::optional<A> mid, A whole) {
    return collect(sites, [mid](U p) -> std::optional<A> {
      if (p == 0) return 100;
      if (p == 6) return 180;
      if (p == 2) return mid;
      return {};
    }, whole);
  };
  const auto split = sample(120, 85);
  ASSERT_TRUE(split);
  EXPECT_EQ(split->outer.ns[Opaque], 20u);
  EXPECT_EQ(split->middle.ns[Build], 60u);
  EXPECT_EQ(split->edges, 5);
  EXPECT_FALSE(split->closed());
  EXPECT_TRUE(sample(120, 80)->closed());
  EXPECT_FALSE(sample(120, 70)->closed());
  EXPECT_FALSE(sample({}, 85));
  EXPECT_FALSE(sample(gpu::kTimestampNotYet, 85));
  EXPECT_FALSE(sample(190, 85));
  EXPECT_FALSE(sample(120, 0));
}
TEST(ViewControl, RegionPairs) { validated(region_pairs); }
TEST(ViewControl, Breakdown) { validated(check_breakdown, true); }
void timed_pairs(Control check) {
  if (!std::getenv("PALLADION_VIEW_TIMING")) GTEST_SKIP() << "run the validated gate first";
  auto options = tk::options();
  ASSERT_FALSE(options.validation);
  options.reclaimThread = false;
  options.reclaimIdleMs = 0;  // an arm's reclaim trims its chunks away from the next arm
  options.submissionTiming = true;
  PLD_GPU_OPEN(d, options);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_FALSE(d->validationState().api || d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}
TEST(ViewTiming, LargeColour) { timed_pairs(region_pairs); }
TEST(ViewTiming, Breakdown) { timed_pairs(check_breakdown); }
TEST(ViewControlTrace, Opacity) { traced(check_opacity); }
TEST(ViewControl, Opacity) { validated(check_opacity); }
TEST(ViewControlSoftware, Opacity) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(check_opacity(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}
TEST(ViewControlTrace, ParallelTail) { traced(check_tail); traced(check_large_tail); }
TEST(ViewControl, ParallelTail) { validated(check_tail); }
TEST(ViewControl, ParallelTailLarge) { validated(check_large_tail); }
TEST(ViewControlSoftware, ParallelTail) {
  ASSERT_EQ(tk::executor(), "lavapipe");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  ASSERT_NO_FATAL_FAILURE(check_tail(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}
TEST(ViewControlTrace, RequestedViews) { traced(check_requests); }
TEST(ViewControl, RequestedViews) { validated(check_requests); }

// GPU intervals run from submission through the device-resident picture
// and opening IDs, never the CPU readback of colour. Keep the separate
// bracketed rows out of the paired totals: timestamps break encoder runs.
void tail_pairs(gpu::Device& d, gpu::trace::TraceDevice* trace) {
  const perf::w3d::Workload scene({.frames = 417});
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return scene.resources().at(h); };
  TestStore cache(d);
  ShapeCache shapes;
  for (U pos : {0u, feedback_lag}) {
    ir::Diagnostics diag;
    const auto desc = scene::describe_snapshot(snapshot(scene, Shot::Movers, 317 + pos), diag);
    ASSERT_TRUE(desc);
    std::array<LocalCapacityTable, 2> history;
    // Each half gets four order-balanced pairs; never scale one half to the frame.
    constexpr U warm = 2, whole = 6, per_half = 4, bracketed = 2 * per_half;
    static_assert(steps == 2 * tail_control::Meter::views);
    for (U lap = 0; lap < warm + whole + bracketed; ++lap) {
      const bool split = lap >= warm + whole;
      if (trace && lap > 0 && lap != warm && lap != warm + whole && lap != warm + whole + per_half) continue;
      const U first = (lap + (pos != 0)) % 2;
      std::array<Result, 2> runs;
      std::array<tail_control::Meter, 2> meters;
      for (U arm : {first, 1u - first}) {
        auto& r = runs[arm];
        auto& meter = meters[arm];
        if (lap >= warm + whole + per_half) meter.first_step = meter.views;
        Cycle cycle{.enabled = true, .history = &history[arm], .position = pos, .capacity_only = true,
                    .compare_policy = true, .candidate = true, .early_test = true,
                    .tail = arm ? tail_control::Trial::Parallel : tail_control::Trial::Serial,
                    .meter = split ? &meter : nullptr};
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, {}, r, Fold::Swept,
                                          Arithmetic::Pinned, false, false, cycle));
        ASSERT_EQ(r.fitted, (1u << steps) - 1);
        ASSERT_GT(r.demand[2], 0u);
        if (split) {
          ASSERT_EQ(r.attempts, 1u);
          ASSERT_EQ(meter.stamps, (d.deviceClass() == gpu::DeviceClass::VulkanCore ? 14 : 10) * meter.views);  // two a pass
          for (auto name : {"opaque", "build", "resolve", "tail args", "tail"})
            ASSERT_TRUE(meter.ns.contains(name)) << name;
        }
        if (trace) continue;
        ASSERT_EQ(r.width, 3840u);
        ASSERT_EQ(r.height, 2160u);
        ASSERT_TRUE(r.gpu.complete(r.attempts));
      }
      const auto& a = runs[0];
      const auto& b = runs[1];
      ASSERT_EQ(a.node_pool.preset, b.node_pool.preset);
      ASSERT_EQ(a.accepted, b.accepted);
      ASSERT_EQ(a.entity, b.entity);
      ASSERT_EQ(a.charge, b.charge);
      ASSERT_EQ(a.pages, b.pages);
      if (trace) continue;
      const auto total = [](const Result& r) { return r.gpu.first + r.gpu.retry; };
      A tickets = 0;
      for (const auto& view : a.accepted) tickets += view[2];
      std::cout << "tailPair frame=" << 317 + pos << " lap=" << lap << " first=" << first
                << " phase=" << (lap < warm ? "warm" : split ? "split" : "whole")
                << " tail32=" << tickets << " peak_B=" << a.charge
                << " serial_ns=" << total(a) << " parallel_ns=" << total(b)
                << " serial_retry_ns=" << a.gpu.retry << " parallel_retry_ns=" << b.gpu.retry
                << " saved_ns=" << std::int64_t(total(a)) - std::int64_t(total(b)) << "\n";
      if (split) for (U arm : {0u, 1u}) {
        const auto& m = meters[arm];
        std::cout << "tailSplit frame=" << 317 + pos << " lap=" << lap << " parallel=" << arm
                  << " first_step=" << m.first_step << " steps=" << m.views
                  << " stamps=" << m.stamps << " build_ns=" << m.ns.at("build")
                  << " shallow_ns=" << m.ns.at("resolve") << " args_ns=" << m.ns.at("tail args")
                  << " all_tails_ns=" << m.ns.at("tail") << "\n";
      }
    }
  }
}

TEST(ViewControlTrace, TailPairs) { traced(tail_pairs); }
TEST(ViewCost, ParallelTail) {
  ASSERT_NE(std::getenv("PALLADION_MEASURE_LOCK_FILE"), nullptr);
  ASSERT_NE(std::getenv("PALLADION_VIEW_TIMING"), nullptr);
  auto options = tk::options();
  ASSERT_FALSE(options.validation);
  options.submissionTiming = true;
  options.reclaimThread = false;
  options.reclaimIdleMs = 0;  // an arm's reclaim trims its chunks away from the next arm
  PLD_GPU_OPEN(d, options);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d) && d->facts().timestamps);
  ASSERT_FALSE(d->validationState().on());
  ASSERT_NO_FATAL_FAILURE(tail_pairs(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, FourMoversWithFixedCameraAndCards) {
  ASSERT_TRUE(tk::executor() == "metal" || tk::executor() == "vulkan");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check_movers(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

// The camera and card variants change only the backdrop. Verify the
// captured Tier 0 sections still correspond to every replayed step.
void check_ink(gpu::Device& d, gpu::trace::TraceDevice* trace, const perf::w3d::Workload& workload,
               const scene::FrameDescription& original, const ResourceFn& resources,
               TestStore& cache, ShapeCache& shapes, const Overlay& y) {
  for (const auto shot : {Shot::InkStatic, Shot::InkMovers}) {
    SCOPED_TRACE(U(shot));
    ir::Diagnostics diagnostics;
    const auto bytes = snapshot(workload, shot);
    const auto desc = scene::describe_snapshot(bytes, diagnostics);
    ASSERT_TRUE(desc);
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    ASSERT_EQ(scene::scene3_steps(*desc), shot == Shot::InkStatic ? 1u : steps);
    ASSERT_EQ(desc->view->frame_size, original.view->frame_size);
    ASSERT_EQ(desc->overlay.size(), steps);
    ASSERT_EQ(original.overlay.size(), steps);
    for (U k = 0; k < steps; ++k) ASSERT_EQ(desc->overlay[k]->hash, original.overlay[k]->hash);
    Result whole, local;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, y, whole));
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, y, local, Fold::Tier0));
    if (!trace) ASSERT_NO_FATAL_FAILURE(exact(whole, local));
    if (shot == Shot::InkMovers) {
      Result restricted;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, desc, resources, cache, shapes, y, restricted,
          Fold::Tier0, Arithmetic::Pinned, false, false, {.enabled = true, .restrict_views = true}));
      // The progress bar reaches beyond the 3D movers. Its changing strip
      // requires the entire tile row even where the view alone holds.
      EXPECT_EQ(restricted.middle.x0, 0u);
      EXPECT_EQ(restricted.middle.x1, width);
      if (!trace) ASSERT_NO_FATAL_FAILURE(exact(whole, restricted));
    }
  }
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
    // Where a see-through fragment keeps its colour in 32 bits, a code can fall on the other side of a step.
    compare_pixels(expected, control, d->deviceClass() == gpu::DeviceClass::VulkanCore ? 1 : 0);
    if (::testing::Test::HasFailure()) return;  // no attribution is possible without such a control
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, actual));
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, repeat));
    compare_pixels(actual, repeat);
#ifdef __APPLE__
    Result in_tiles;
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, in_tiles,
                                      Fold::Whole, Arithmetic::Pinned, false, false, {.in_tiles = true}));
    ASSERT_NO_FATAL_FAILURE(exact(actual, in_tiles));
#endif
    if (with_overlay) {
      Result orbit;
      ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, y, orbit, Fold::Tier0));
      ASSERT_NO_FATAL_FAILURE(exact(actual, orbit));
      ASSERT_NO_FATAL_FAILURE(check_ink(*d, nullptr, workload, *desc, resources, cache, shapes, y));
    }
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
  y.records.resize(steps * count * 4);
  for (U i = 0; i < steps; ++i) y.records[i * count * 4 + marker_word] = i + 1;
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    TestStore cache(d);
    ShapeCache shapes;
    Result result;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), desc, resources, cache, shapes, y, result));
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), desc, resources, cache, shapes, y, result,
                                      Fold::Whole, Arithmetic::Pinned, true));
    if (cls == gpu::DeviceClass::AppleTile)
      for (const bool recycled : {false, true})
        ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), desc, resources, cache, shapes, y, result, Fold::Whole, Arithmetic::Pinned,
                                          false, false, {.enabled = recycled, .in_tiles = true}));
    ASSERT_NO_FATAL_FAILURE(check_ink(d, trace.get(), workload, *desc, resources, cache, shapes, y));
    EXPECT_EQ(d.errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

}  // namespace
}  // namespace palladion::render::view3d
