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
#include <stdexcept>

#include "closedform_render.h"
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"
#include "palladion/shaders/pld_motion_reference_shaders.h"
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
  A composite_ns = 0;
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
  U w, h;
  A out_id, picture;
};
static_assert(sizeof(Args) == 48);

// Only the test registry sees Y5. Select by the node's section hash, not
// traversal order: the graph can reorder and merge producers.
void fixture(Registry& r, const scene::FrameDescription& desc, const Overlay& y, bool replay) {
  using enum gpu::Access;
  constexpr auto stage = gpu::kStageCompute;
  Implementation i;
  i.kind = replay ? "engine.overlay2d" : "engine.encode";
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
  i.exec.plan = [replay](std::span<const NodeShape> nodes, const PlanContext&) {
    Fragment f;
    PassTemplate p;
    p.name = "control";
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
  if (replay) {
    i.exec.sizes = [](const SizeContext& c) {
      Sizes s;
      s.slots = {count * 16};
      if (c.fragment.slots.size() == 2) s.slots.push_back(count * 4);
      return s;
    };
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
    Args push{0, 0, 0, width, height, 0, 0};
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
    e->dispatch(c.pipelines.front(), &push, sizeof push, (width + 7) / 8, (height + 7) / 8);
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
    const U report[] = {0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
    auto b = trace.bytes(rec, j.readbacks.at(0));
    ASSERT_EQ(b.size(), sizeof report);
    std::memcpy(b.data(), report, sizeof report);
  }
}

// Register the same executable, with only its module exchanged. Never
// register this variant in a real preset or a fusion identity group.
void default_contraction(Registry& r) {
  Registry source(*r.freeze());
  regions::register_composite(source);
  for (auto id : {regions::kOverlay, regions::kPicture, regions::kPicking}) {
    ASSERT_NE(source.form(id), nullptr);
    ASSERT_TRUE(r.add_form(*source.form(id)));
  }
  const auto* original = source.implementation("engine.composite", "motion.composite");
  ASSERT_TRUE(original);
  Implementation i = *original;
  i.id = "control.default-contraction";
  const auto m = regions::reference::motion();
  ASSERT_EQ(i.exec.modules.size(), 1u);
  ASSERT_TRUE(i.exec.modules.front()->noContract);
  ASSERT_FALSE(m->noContract);
  i.exec.modules = {m};
  for (auto& pipeline : i.exec.pipelines) std::get<gpu::ComputePipelineDesc>(pipeline).module = m;
  std::string why;
  ASSERT_TRUE(r.add_implementation(i, &why)) << why;
  for (auto cls : i.classes) ASSERT_TRUE(r.prefer(i.kind, cls, {i.id}, &why)) << why;
}

enum class Arithmetic { Pinned, Default };

void run_graph(gpu::Device& d, gpu::trace::TraceDevice* trace, const scene::FrameDescription& desc,
               const ResourceFn& resources, MeshCache& meshes, ShapeCache& shapes, const Overlay& y,
               Result& result, Fold fold = Fold::Whole, Arithmetic arithmetic = Arithmetic::Pinned) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_view3d(r);
  if (arithmetic == Arithmetic::Default) {
    ASSERT_NO_FATAL_FAILURE(default_contraction(r));
  } else {
    regions::register_composite(r);
  }
  ASSERT_NO_FATAL_FAILURE(fixture(r, desc, y, false));
  ASSERT_NO_FATAL_FAILURE(fixture(r, desc, y, true));
  auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto timed = std::make_unique<schema::TuningEntryT>();
  timed->name = "timed";
  timed->value = 1;
  preset->tuning->entries.push_back(std::move(timed));
  auto& s = *preset->settings;
  s.output_width = width;
  s.output_height = height;
  s.shutter_steps = steps;
  s.samples_3d = 4;
  s.view_transform = "AgX";
  s.output_transform = "sRGB";
  std::string why;
  auto resolved = resolve_preset(*preset, *registry, d.deviceClass(), d.facts(), &why);
  ASSERT_TRUE(resolved) << why;
  const auto built = build_today(desc, *registry, {SinkKind::Readback, false, true});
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
  ViewFrame view(desc, s, resources, meshes, shapes, fold);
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
  const auto inst = instantiate(ctx);
  ASSERT_TRUE(inst.instance) << inst.error;
  ASSERT_EQ(inst.instance->units.size(), 1u);
  const auto& u = inst.instance->units.front();
  ASSERT_EQ(u.judged.size(), scene::scene3_steps(desc));
  if (fold == Fold::Swept) {
    ASSERT_TRUE(view.local());
    ASSERT_GT(view.active(), 0u);
    const auto work = std::ranges::find(inst.instance->works, plan.plan->picture, &Work::node);
    ASSERT_NE(work, inst.instance->works.end());
    const auto runs = work->sizes.slots.at(2);
    EXPECT_EQ(runs, view.run_bytes());
    EXPECT_LT(runs, count * 32);
  }
  std::cout << "composite: " << view.active() << " active tiles, " << view.run_bytes()
            << " run bytes, unit reservation " << u.reservation.total() << "\n";
  auto a = d.admit(d.frameBudget(), u.reservation);
  ASSERT_TRUE(a.frame) << a.what;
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
  result.entity.resize(count);
  U copied = 0, judged = 0;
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
  if (!trace) {
    std::vector<A> stamps;
    for (U i=0;i<u.passes.size();++i) {
      const auto& p = u.passes[i];
      if (p.kind!=PassSite::Kind::Timestamp ||
          inst.instance->works.at(p.work).node!=plan.plan->picture) continue;
      auto t = rec->timestamp(i);
      ASSERT_TRUE(t);
      ASSERT_NE(*t,gpu::kTimestampNotYet);
      stamps.push_back(*t);
    }
    ASSERT_EQ(stamps.size(),2u);
    ASSERT_GT(stamps[1],stamps[0]);
    result.composite_ns=stamps[1]-stamps[0];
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
  MeshCache cache(d);
  ShapeCache shapes;
  Result whole, swept;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, *desc, resources, cache, shapes, {}, whole));
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, *desc, resources, cache, shapes, {}, swept, Fold::Swept));
  // The two paths could agree by accidentally repeating the opening pose.
  // Actually broadcast that pose through the same eight-step whole fold.
  const auto frozen_bytes = snapshot(workload, Shot::Frozen);
  auto first = scene::describe_snapshot(frozen_bytes, diagnostics);
  ASSERT_TRUE(first);
  ASSERT_FALSE(scene::validate_description(*first, steps).has_errors());
  ASSERT_EQ(scene::scene3_steps(*first), 1u);
  ASSERT_NE(first->scene3->hash, desc->scene3->hash);
  Result frozen;
  ASSERT_NO_FATAL_FAILURE(run_graph(d, trace, *first, resources, cache, shapes, {}, frozen));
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

TEST(ViewControlTrace, FourMoversWithFixedCameraAndCards) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    ASSERT_NO_FATAL_FAILURE(check_movers(trace->device(), trace.get()));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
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
  MeshCache cache(*d);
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
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, *desc, resources, cache, shapes, y, control,
                                      Fold::Whole, Arithmetic::Default));
    compare_pixels(expected, control);
    if (HasFailure()) return;  // no attribution is possible without an exact control
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, *desc, resources, cache, shapes, y, actual));
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, *desc, resources, cache, shapes, y, repeat));
    compare_pixels(actual, repeat);
    ASSERT_EQ(actual.linear, repeat.linear);
    ASSERT_EQ(actual.entity, expected.entity);
    // Discard the three warmups. Four ABBA blocks, alternating the leader.
    for (int block=0;block<4;++block) for (int i=0;i<4;++i) {
      bool pinned=(i==0 || i==3) != bool(block%2);
      Result measured;
      ASSERT_NO_FATAL_FAILURE(run_graph(*d,nullptr,*desc,resources,cache,shapes,y,measured,
                               Fold::Whole,pinned?Arithmetic::Pinned:Arithmetic::Default));
      const auto& ref=pinned?actual:control;
      compare_pixels(ref,measured);
      ASSERT_EQ(ref.linear,measured.linear);
      std::cout<<"SAMPLE overlay="<<with_overlay<<" block="<<block<<" pinned="<<pinned
               <<" ns="<<measured.composite_ns<<std::endl;
    }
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
    MeshCache cache(d);
    ShapeCache shapes;
    Result result;
    ASSERT_NO_FATAL_FAILURE(run_graph(d, trace.get(), *desc, resources, cache, shapes, y, result));
    EXPECT_EQ(d.errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}

}  // namespace
}  // namespace palladion::render::view3d
