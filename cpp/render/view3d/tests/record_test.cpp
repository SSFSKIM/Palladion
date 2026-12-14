#include <flatbuffers/flatbuffers.h>
#include <gtest/gtest.h>

#include <array>
#include <cstring>

#include "palladion/gpu/trace.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/today.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
using U = std::uint32_t;

TEST(View3dRecord, W3dStepsFeedTheCompositeAndRetireOnlyAfterCompletion) {
  // Drop only the screen overlay (N5); keep the actual 3D cards and glyphs.
  const perf::w3d::Workload workload;
  const auto bytes = workload.snapshot(17);
  std::unique_ptr<schema::FrameSnapshotT> snap(flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data())->UnPack());
  snap->overlay->steps.resize(1);
  snap->overlay->steps.front()->draws.clear();
  flatbuffers::FlatBufferBuilder fb;
  fb.ForceDefaults(true);
  fb.Finish(schema::FrameSnapshot::Pack(fb, snap.get()));
  ir::Diagnostics diagnostics;
  auto desc = scene::describe_snapshot({fb.GetBufferPointer(), fb.GetSize()}, diagnostics);
  ASSERT_TRUE(desc);
  ASSERT_FALSE(scene::validate_description(*desc, 8).has_errors());
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return workload.resources().at(h);
  };
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_graph_tuning(r);
  register_view3d(r);
  regions::register_composite(r);
  const auto registry = r.freeze();
  auto preset = builtin_preset("preview", *registry);
  ASSERT_TRUE(preset);
  auto& s = *preset->settings;
  s.output_width = 320;
  s.output_height = 180;
  s.shutter_steps = 8;
  s.view_transform = "AgX";
  const auto built = build_today(*desc, *registry, {.encode = {}, .cache_write = true, .ids = true});
  ASSERT_TRUE(built.graph) << built.errors.front().to_string();
  const auto canon = canonical(*built.graph);
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    auto& d = trace->device();
    MeshCache cache(d);
    ShapeCache shapes;
    auto frame = std::make_unique<ViewFrame>(*desc, s, resources, cache, shapes);
    ASSERT_EQ(frame->view3d.cards.size(), 9u);
    ASSERT_EQ(frame->view3d.steps3d, 8u);
    std::string why;
    auto resolved = resolve_preset(*preset, *registry, cls, d.facts(), &why);
    ASSERT_TRUE(resolved) << why;
    const auto plan = lower(canon.shape, *resolved, *registry);
    ASSERT_TRUE(plan.plan) << plan.error;
    LocalResolver resolver(d, d.derivedBudget());
    resolver.policy = [](const ProductRequest&) { return Answer::Keep; };
    InstanceContext ctx;
    ctx.graph = &*built.graph;
    ctx.canonical = &canon;
    ctx.plan = plan.plan.get();
    ctx.registry = registry;
    ctx.preset = &*resolved;
    ctx.resolver = &resolver;
    ctx.device = &d;
    ctx.frame = frame->context();
    ctx.pipelines = Pipelines::warm(*registry, d, nullptr, &why);
    ASSERT_TRUE(ctx.pipelines) << why;
    const auto inst = instantiate(ctx);
    ASSERT_TRUE(inst.instance) << inst.error;
    ASSERT_EQ(inst.instance->units.size(), 1u);
    const auto& u = inst.instance->units.front();
    ASSERT_EQ(u.judged.size(), 8u);
    auto a = d.admit(d.frameBudget(), u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(*inst.instance, 0, *a.frame, ctx, &why)) << why;
    auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
    ASSERT_TRUE(record(*inst.instance, 0, *rec, d, ctx, &why)) << why;
    // The trace does not execute shaders. Populate only the GPU's verdict readback.
    for (const auto& j : u.judged) {
      ASSERT_EQ(j.readbacks.size(), 1u);
      auto b = trace->bytes(*rec, j.readbacks.front());
      ASSERT_GE(b.size(), 40u);
      std::memset(b.data(), 0, b.size());
      const gpu::BumpCounterWords pool{0, 16, 0, 0};
      for (U pos : {0u, 16u}) std::memcpy(b.data() + pos, &pool, sizeof pool);
    }
    std::vector<gpu::SegmentRef> refs;
    for (U k = 0; k < u.graph.segments.size(); ++k) refs.push_back({rec, k});
    bool retry = false;
    rec->onSegment([&](gpu::SegmentEvent& event) {
      retry |= judge(*inst.instance, 0, event.segment(), *rec).retry;
    });
    auto serial = d.submit(refs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    cache.clear();
    frame.reset();
    EXPECT_GT(d.residentBudget().used(), 0u);
    trace->completeAll();
    d.wait(serial);
    a.frame->release();
    EXPECT_FALSE(retry);
    EXPECT_EQ(trace->lifetimeViolations(), 0u) << trace->lastLifetimeViolation();
    EXPECT_EQ(d.errorCount(), 0u);
  }
}

TEST(View3dRecord, GuardedDemandsAreReportedInRecordsNotWords) {
  Registry r;
  register_today_kinds(r);
  register_engine_forms(r);
  register_view3d(r);
  const auto* impl = r.implementation("engine.view3d", "abuf_px_cs");
  ASSERT_TRUE(impl && impl->exec.judge);
  std::array<U, 10> data{80,80,24,0, 160,160,16,0, 5,0};
  const std::span<const std::byte> words[]{std::as_bytes(std::span(data))};
  auto v = impl->exec.judge(0, words);
  ASSERT_EQ(v.count, 2u);
  EXPECT_EQ(v.overflows[0].demand, 13u);
  EXPECT_EQ(v.overflows[1].demand, 11u);
  data[2] = data[6] = 0;
  EXPECT_TRUE(impl->exec.judge(0, words).fits());
  data[9] = 1;
  EXPECT_FALSE(impl->exec.judge(0, words).fits());  // never accept a truncated list
}

}  // namespace
}  // namespace palladion::render::view3d
