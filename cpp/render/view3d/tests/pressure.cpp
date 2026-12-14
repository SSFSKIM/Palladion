#include "pressure_graph.h"

#include <array>
#include <cstring>
#include <iostream>

#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
using U = std::uint32_t;

void pressure_run(gpu::Device& d, gpu::trace::TraceDevice* trace, U draws) {
  // The trace records the same view in a smaller raster with storage for
  // the patch. No timing or rendered result can come from that device.
  const U width = trace ? 320 : 3840, height = trace ? 180 : 2160;
  ASSERT_TRUE(draws == 64 || draws == 1);
  testing::with_pressure(d, width, height, draws, 64 / draws, trace != nullptr, 0, [&](InstanceContext& ctx) {
    std::string why;
    ctx.pipelines = Pipelines::warm(*ctx.registry, d, nullptr, &why);
    ASSERT_TRUE(ctx.pipelines) << why;
    const auto built = instantiate(ctx);
    ASSERT_TRUE(built.instance) << built.error;
    const Instance& instance = *built.instance;
    ASSERT_EQ(instance.units.size(), 1u);
    const Unit& u = instance.units.front();
    ASSERT_EQ(u.judged.size(), 1u);
    const auto& verdict = u.judged.front();
    ASSERT_EQ(verdict.readbacks.size(), 1u);
    U row = 0, chunks = 0, picking = UINT32_MAX;
    for (const auto& site : u.passes) {
      if (site.kind != PassSite::Kind::Work || site.work != verdict.work) continue;
      const auto& pass = instance.works[site.work].fragment->passes.at(site.tmpl);
      if (pass.kind != gpu::PassKind::Compute) continue;
      ASSERT_EQ(pass.name, "resolve");
      ASSERT_TRUE(site.estimated);
      ASSERT_EQ(site.chunk.begin, row);
      ASSERT_GT(site.chunk.end, row);
      row = U(site.chunk.end);
      ++chunks;
    }
    ASSERT_EQ(row, height);
    if (d.deviceClass() == gpu::DeviceClass::AppleTile) ASSERT_GT(chunks, 1u);
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& slot = u.slots[i];
      if (slot.role == SlotSite::Role::Product && ctx.plan->products[slot.index].form == regions::kPicking) {
        ASSERT_EQ(picking, UINT32_MAX);
        picking = i;
      }
    }
    ASSERT_NE(picking, UINT32_MAX);
    auto a = d.admit(d.frameBudget(), u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(instance, 0, *a.frame, ctx, &why)) << why;
    auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
    ASSERT_TRUE(record(instance, 0, *rec, d, ctx, &why)) << why;
    if (trace) {
      const std::array<U, 10> header{0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
      auto b = trace->bytes(*rec, verdict.readbacks.front());
      ASSERT_EQ(b.size(), sizeof header);
      std::memcpy(b.data(), header.data(), sizeof header);
    }
    testing::PressureEvidence evidence;
    bool failed = false, reported = false, picked = false;
    rec->onSegment([&](gpu::SegmentEvent& event) {
      if (event.completion().outcome != gpu::Outcome::Completed) { failed = true; return; }
      const auto segment = event.segment();
      if (segment == verdict.segment) {
        const auto result = judge(instance, 0, segment, *rec);
        failed |= result.retry || result.reject;
        std::array<U, 10> report{};
        auto b = rec->readback(verdict.readbacks.front());
        if (b.size() != sizeof report) { failed = true; return; }
        std::memcpy(report.data(), b.data(), sizeof report);
        evidence.nodes = report[0] / 8;  // words -> fragments
        evidence.layers = report[8];
        reported = true;
      }
      if (u.slots[picking].last_segment == std::int32_t(segment)) {
        const auto ids = rec->readback(picking);
        if (ids.size() != width * height * sizeof(U)) { failed = true; return; }
        if (!trace) {
          const U center = (height / 2) * width + width / 2;
          std::memcpy(&evidence.inside, ids.data() + center * sizeof(U), sizeof(U));
          std::memcpy(&evidence.outside, ids.data(), sizeof(U));
        }
        picked = true;
      }
    });
    std::vector<gpu::SegmentRef> refs;
    for (U i = 0; i < u.graph.segments.size(); ++i) refs.push_back({rec, i});
    const auto serial = d.submit(refs);
    ASSERT_NE(serial, 0u) << rec->refusal();
    if (trace) trace->completeAll();
    const auto done = d.wait(serial);
    a.frame->release();
    ASSERT_EQ(done.outcome, gpu::Outcome::Completed) << done.what;
    ASSERT_FALSE(failed);
    ASSERT_TRUE(reported && picked);
    if (trace) return;
    std::cout << "pressure 4K draws=" << draws << " chunks=" << chunks << " nodes=" << evidence.nodes
              << " layers=" << evidence.layers << " picks=" << evidence.inside << "/" << evidence.outside
              << " " << tk::validationTag(d) << "\n";
    ASSERT_TRUE(evidence.matches(draws));
  });
}

void validate_pressure(U draws) {
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(), "metal");
#else
  ASSERT_EQ(tk::executor(), "vulkan");
#endif
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::runsKernels(*d));
  ASSERT_TRUE(d->validationState().api);
  if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  ASSERT_NO_FATAL_FAILURE(pressure_run(*d, nullptr, draws));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, PressureManyDraws) { validate_pressure(64); }
TEST(ViewControl, PressureOneMesh) { validate_pressure(1); }

TEST(ViewControlTrace, PressureReadsBothJudgementAndOpeningPick) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U draws : {64u, 1u}) ASSERT_NO_FATAL_FAILURE(pressure_run(trace->device(), trace.get(), draws));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}
}  // namespace
}  // namespace palladion::render::view3d
