// Untimed wiring control only. Legacy supplies the screen overlay, never a 3D pixel.
// Same abuf_px_cs, overlay records, shutter order, sRGB rounding and opening pick.
// Match legacy exactly with its contraction policy. Isolate the production pin
// with the same shader source and an unchanged output pass.
#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>

#include "closedform_render.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "pressure_graph.h"
#include "scratch.h"
#include "store.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/regions/reference.h"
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

struct Result : frame::CpuFrame {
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

std::vector<std::uint8_t> snapshot(const perf::w3d::Workload& scene, Shot shot) {
  auto bytes = scene.snapshot(17);
  if (shot == Shot::Workload) return bytes;
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  if (shot == Shot::Movers || shot == Shot::Frozen) {
    snap->view->steps.resize(1);
    for (auto& card : snap->tier1->cards) card->plane.resize(1);
    if (shot == Shot::Frozen)
      for (auto& draw : snap->tier1->draws) draw->model.resize(1);
  }
  snap->overlay->steps.resize(1);
  snap->overlay->steps.front()->draws.clear();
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
    if (c.width != width || c.height != height) {
      s.error = "control requires the captured extent";
      return s;
    }
    s.counts = {{"rows", height, 1}, {"pixels", count, width}};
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
    Args push{0, 0, 0, width, height, U(c.chunk.begin), U(c.chunk.end - c.chunk.begin), 0, 0};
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
    e->dispatch(c.pipelines.front(), &push, sizeof push, (width + 7) / 8, (push.rows + 7) / 8);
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
    const U report[26] = {0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
    auto b = trace.bytes(rec, j.readbacks.at(0));
    ASSERT_EQ(b.size(), sizeof report);
    std::memcpy(b.data(), report, sizeof report);
  }
}

enum class Fold { Whole, Swept };
enum class Arithmetic { Pinned, Default };

// Under-size one real node pool for one view, not its output or its
// report. The retry must use the GPU's actual demand. Other steps keep
// their own pre-sized bounds, even though the capacity ID is shared.
void register_short_view(Registry& r, U step) {
  Registry source = r;
  register_view3d(source);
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

void overflow_view(gpu::Device& d, gpu::trace::TraceDevice* trace, const InstanceContext& ctx, Instantiated& inst,
                   const std::shared_ptr<gpu::Frame>& frame, Result& result, U step) {
  const auto& u = inst.instance->units.front();
  std::string why;
  ASSERT_TRUE(prepare(*inst.instance, 0, *frame, ctx, &why)) << why;
  auto rec = d.record(frame, u.graph, u.bindings, u.labels);
  ASSERT_TRUE(record(*inst.instance, 0, *rec, d, ctx, &why)) << why;
  if (trace) {
    ASSERT_NO_FATAL_FAILURE(trace_inputs(*trace, *rec, *inst.instance, *ctx.plan, false));
    // Trace executes no shader. Simulate a demand for 101 nodes against
    // the one-record pool; the native case reads only real GPU reports.
    for (const auto& j : u.judged) {
      const auto& w = inst.instance->works[j.work];
      if (w.nodes.front()->params[2].u != step) continue;
      const std::array<U, 4> words{8, 8, 800, 0};
      auto data = trace->bytes(*rec, j.readbacks.at(0));
      ASSERT_GE(data.size(), sizeof words);
      std::memcpy(data.data(), words.data(), sizeof words);
    }
  }
  UnitOutcome out(u.graph.segments.size());
  std::vector<gpu::SegmentRef> refs;
  for (U k = 0; k < out.size(); ++k) refs.push_back({rec, k});
  std::vector<U> ids(count);
  U id_segment = UINT32_MAX;
  rec->onSegment([&](gpu::SegmentEvent& event) {
    const auto k = event.segment();
    out[k].submitted = true;
    out[k].outcome = event.completion().outcome;
    if (out[k].outcome != gpu::Outcome::Completed) return;
    out[k].verdict = judge(*inst.instance, 0, k, *rec);
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& slot = u.slots[i];
      if (slot.role != SlotSite::Role::Product || slot.last_segment != std::int32_t(k) ||
          ctx.plan->products[slot.index].form != regions::kPicking) continue;
      const auto b = rec->readback(i);
      if (b.size() != count * sizeof(U)) continue;
      std::memcpy(ids.data(), b.data(), b.size());
      id_segment = k;
    }
  });
  const auto serial = d.submit(refs);
  ASSERT_NE(serial, 0u) << rec->refusal();
  if (trace) trace->completeAll();
  const auto done = d.wait(serial);
  ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
  ASSERT_EQ(d.errorCount(), 0u);
  const auto failed = cutoff(out);
  ASSERT_TRUE(failed) << "one-node pool did not overflow";
  U bad = 0;
  for (const auto& j : u.judged) {
    const auto& work = inst.instance->works[j.work];
    const auto& verdict = out[j.segment].verdict;
    ASSERT_EQ(out[j.segment].outcome, gpu::Outcome::Completed);
    ASSERT_FALSE(verdict.reject);
    if (!verdict.retry) continue;
    ++bad;
    ASSERT_EQ(j.segment, *failed);
    ASSERT_EQ(work.nodes.front()->params[2].u, step);
    ASSERT_EQ(verdict.count, 1u);
    ASSERT_EQ(verdict.demands[0].first, work.capacities.front());
    ASSERT_GT(verdict.demands[0].second, 1u);
  }
  ASSERT_EQ(bad, 1u);
  auto retrying = retry(*inst.instance, std::span(&out, 1), ctx);
  ASSERT_TRUE(retrying.instance) << retrying.error;
  ASSERT_EQ(retrying.instance->units.size(), 1u);
  const auto& next = retrying.instance->units.front();
  ASSERT_EQ(next.continues, 0u);
  ASSERT_EQ(next.judged.size(), steps);
  A rebuilt = 0;
  for (const auto& j : next.judged) {
    const auto& w = retrying.instance->works.at(j.work);
    if (w.nodes.front()->params[2].u != step) continue;
    const auto& slots = w.fragment->slots;
    const auto nodes = std::ranges::find(slots, "nodes", &SlotTemplate::role);
    ASSERT_NE(nodes, slots.end());
    rebuilt = w.sizes.slots.at(nodes - slots.begin()) / 32;
  }
  ASSERT_EQ(rebuilt, out.at(*failed).verdict.demands[0].second);
  // Never accept an ID result from the condemned suffix. Only an earlier
  // successful segment with a carried pick can survive into this attempt.
  for (U i = 0; i < next.slots.size(); ++i) {
    const auto& slot = next.slots[i];
    if (slot.role != SlotSite::Role::Product || !next.graph.slots[i].carried) continue;
    ASSERT_NE(ctx.plan->products[slot.index].form, kY10);
    if (ctx.plan->products[slot.index].form == regions::kPicking) {
      ASSERT_LT(id_segment, *failed);
      result.entity = std::move(ids);
    }
  }
  refs.clear();
  rec.reset();
  if (const auto more = growth(next, *frame))
    ASSERT_EQ(frame->grow(gpu::kWholeFrame, more, nullptr), gpu::Grow::Granted);
  inst = std::move(retrying);
}

struct Cycle {
  bool enabled = false;
  U fail = UINT32_MAX;
};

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
  if (cycle.enabled)
    ASSERT_TRUE(r.add_tuning({"recycle_views", [](const gpu::DeviceFacts&, gpu::DeviceClass) { return 1ull; }, {0, 1}}));
  if (cycle.fail != UINT32_MAX) {
    ASSERT_TRUE(cycle.enabled && cycle.fail < steps);
    ASSERT_NO_FATAL_FAILURE(register_short_view(r, cycle.fail));
  } else if (control) {
    ASSERT_NE(trace, nullptr);
    ASSERT_NO_FATAL_FAILURE(testing::register_undeclared(r));
  } else {
    register_view3d(r);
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
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = steps;
  s.samples_3d = 4;
  s.view_transform = "AgX";
  s.output_transform = "sRGB";
  std::string why;
  // The real scene, not the deliberately generous pool, now sets
  // the walk count. Force a cut on both classes even for a 320px view.
  constexpr U tight_ns = 100'000;
  if (cut) {
    auto entry = std::make_unique<schema::TuningEntryT>();
    entry->name = "dispatch_ns";
    entry->value = tight_ns;
    preset->tuning->entries.push_back(std::move(entry));
  }
  auto resolved = resolve_preset(*preset, *registry, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(resolved) << why;
  const auto built = build_today(desc, *registry, {{OutputKind::Rgba8}, false, true});
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  const auto plan = lower(canon.shape, *resolved, *registry);
  ASSERT_TRUE(plan.plan) << plan.error;
  LocalResolver resolver(d, d.derivedBudget());
  resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
  LocalCapacityTable capacities;
  // A wiring test, not the overflow test. A non-fitting report fails this control.
  const auto impl = d.deviceClass() == gpu::DeviceClass::AppleTile ? "abuf_px_cs.metal" : "abuf_px_cs";
  capacities.learn({"engine.view3d", impl, "nodes", resolved->key}, count * 16);
  capacities.learn({"engine.view3d", impl, "edges", resolved->key}, count);
  // Pre-size the comparison, as for nodes and edges. Growth and replay
  // are separate tests. No more than one ticket per pixel.
  capacities.learn({"engine.view3d", impl, "tail32", resolved->key}, 4096);
  capacities.learn({"engine.view3d", impl, "tail128", resolved->key}, 512);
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
  ctx.capacities = &capacities;
  ctx.device = &d;
  ctx.frame = view.context();
  ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
  ASSERT_TRUE(ctx.pipelines) << why;
  auto inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  auto a = d.admit(d.frameBudget(), inst.instance->units.front().reservation);
  ASSERT_TRUE(a.frame) << a.what;
  result.entity.clear();
  if (cycle.fail != UINT32_MAX)
    ASSERT_NO_FATAL_FAILURE(overflow_view(d, trace, ctx, inst, a.frame, result, cycle.fail));
  const auto& u = inst.instance->units.front();
  if (cycle.enabled) {
    U pieces = 0;
    for (const auto& slot : u.slots)
      if (slot.role == SlotSite::Role::Product && ctx.plan->products[slot.index].form == kY10) ++pieces;
    ASSERT_EQ(pieces, 5u) << "recycling not selected";
  }
  ASSERT_EQ(u.judged.size(), scene::scene3_steps(desc));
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
    ASSERT_EQ(split, cut ? u.judged.size() : 0u);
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
    EXPECT_LT(runs, count * 32);
  }
  std::cout << "composite: " << view.active() << " active tiles, " << view.run_bytes()
            << " run bytes, unit reservation " << u.reservation.total() << "\n";
  if (trace) ASSERT_NO_FATAL_FAILURE(testing::check_scratch(*inst.instance, control, cycle.fail == UINT32_MAX ? 1u : 2u));
  ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
  auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
  ASSERT_TRUE(record(*inst.instance, 0, *rec, d, ctx, &why)) << why;
  if (trace) {
    ASSERT_NO_FATAL_FAILURE(trace_inputs(*trace, *rec, *inst.instance, *plan.plan, !y.records.empty()));
  }
  result.width = width;
  result.height = height;
  result.rgba8.resize(count * 4);
  result.linear.resize(count * 4);
  U copied = result.entity.empty() ? 0u : 2u, judged = 0;
  result.entity.resize(count);
  bool failed = false;
  rec->onSegment([&](gpu::SegmentEvent& ev) {
    if (ev.completion().outcome != gpu::Outcome::Completed) { failed = true; return; }
    failed |= judge(*inst.instance, 0, ev.segment(), *rec).retry;
    ++judged;
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& slot = u.slots[i];
      if (slot.role != SlotSite::Role::Product || slot.last_segment != std::int32_t(ev.segment())) continue;
      const auto& form = ctx.plan->products[slot.index].form;
      if (form != output && form != regions::kPicking) continue;
      auto b = rec->readback(i);
      if (b.size() != count * (form == output ? 20 : 4)) { failed = true; continue; }
      if (form == output) {
        std::memcpy(result.rgba8.data(), b.data(), count * 4);
        std::memcpy(result.linear.data(), b.data() + count * 4, count * 16);
        copied |= 1;
      } else {
        std::memcpy(result.entity.data(), b.data(), b.size());
        copied |= 2;
      }
    }
  });
  std::vector<gpu::SegmentRef> refs;
  for (U k = 0; k < u.graph.segments.size(); ++k) refs.push_back({rec, k});
  const auto serial = d.submit(refs);
  ASSERT_NE(serial, 0u) << rec->refusal();
  if (trace) trace->completeAll();
  auto done = d.wait(serial);
  a.frame->release();
  ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
  ASSERT_FALSE(failed);
  ASSERT_EQ(judged, refs.size());
  ASSERT_EQ(copied, 3u);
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

TEST(ViewControlTrace, RecycledViews) {
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  const auto bytes = snapshot(workload, Shot::Movers);
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    TestStore cache(d);
    ShapeCache shapes;
    for (U k : {UINT32_MAX, 0u, 1u, 7u}) {
      SCOPED_TRACE(k);
      Result actual;
      ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), desc, resources, cache, shapes, {}, actual,
                                        Fold::Whole, Arithmetic::Pinned, false, false, {true, k}));
    }
    EXPECT_EQ(d.errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

TEST(ViewControl, RecycledViews) {
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(), "metal");
#else
  ASSERT_EQ(tk::executor(), "vulkan");
#endif
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(tk::runsKernels(*d) && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  const perf::w3d::Workload workload;
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> { return workload.resources().at(h); };
  const auto bytes = snapshot(workload, Shot::Movers);
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_EQ(scene::scene3_steps(*desc), steps);
  TestStore cache(*d);
  ShapeCache shapes;
  Result stored;
  ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, {}, stored));
  ASSERT_TRUE(tk::noErrors(*d));
  for (int k = -1; k < int(steps); ++k) {
    SCOPED_TRACE(k);
    Result actual;
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, desc, resources, cache, shapes, {}, actual,
                                      Fold::Whole, Arithmetic::Pinned, false, false, {true, U(k)}));
    ASSERT_TRUE(tk::noErrors(*d));
    ASSERT_EQ(stored.linear, actual.linear);
    ASSERT_EQ(stored.rgba8, actual.rgba8);
    ASSERT_EQ(stored.entity, actual.entity);
  }
}

TEST(ViewControl, FourMoversWithFixedCameraAndCards) {
  ASSERT_TRUE(tk::executor() == "metal" || tk::executor() == "vulkan");
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::options().validation && d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(check_movers(*d, nullptr));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, LegacyOverlayAfterOverlayFree) {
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
  for (bool with_overlay : {false, true}) {
    SCOPED_TRACE(with_overlay ? "moving bar" : "no overlay");
    auto bytes = snapshot(workload, with_overlay ? Shot::Workload : Shot::NoOverlay);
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
    if (HasFailure()) return;  // no attribution is possible without an exact control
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
