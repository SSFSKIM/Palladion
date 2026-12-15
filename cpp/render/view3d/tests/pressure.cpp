#include "pressure_graph.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/check/dispatch_timing.h"

namespace palladion::render::view3d {
namespace {
using namespace graph;
namespace tk = gpu::testkit;
using U = std::uint32_t;

enum class Mode { Validate, Timing, Trace };

void pressure_run(gpu::Device& d, Mode mode, U draws, gpu::trace::TraceDevice* trace = nullptr) {
  ASSERT_EQ(mode == Mode::Trace, trace != nullptr);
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
    U row = 0, chunks = 0, pages = 0, writers = 0, picking = UINT32_MAX;
    for (const auto& site : u.passes) {
      if (site.kind != PassSite::Kind::Work || site.work != verdict.work) continue;
      const auto& pass = instance.works[site.work].fragment->passes.at(site.tmpl);
      if (pass.kind != gpu::PassKind::Compute) continue;
      ASSERT_TRUE(site.estimated);
      if (pass.name == "tail args") {
        ASSERT_EQ(row, height);
        ++writers;
        continue;
      }
      if (pass.name == "tail") {
        ASSERT_GT(writers, 0u);
        ASSERT_EQ(site.repetition, pages++);
        continue;
      }
      ASSERT_EQ(pass.name, "resolve");
      ASSERT_EQ(site.chunk.begin, row);
      ASSERT_GT(site.chunk.end, row);
      row = U(site.chunk.end);
      ++chunks;
    }
    ASSERT_EQ(row, height);
    ASSERT_GT(writers, 0u);
    ASSERT_EQ(pages, instance.works[verdict.work].sizes.bands);
    if (d.deviceClass() == gpu::DeviceClass::AppleTile && !trace) ASSERT_GT(chunks, 1u);
    const U dispatches = chunks + writers + pages + 2;  // includes the two raster passes
    for (U i = 0; i < u.slots.size(); ++i) {
      const auto& slot = u.slots[i];
      if (slot.role == SlotSite::Role::Product && ctx.plan->products[slot.index].form == regions::kPicking) {
        ASSERT_EQ(picking, UINT32_MAX);
        picking = i;
      }
    }
    ASSERT_NE(picking, UINT32_MAX);
    const U stamps = U(std::ranges::count(u.passes, PassSite::Kind::Timestamp, &PassSite::kind));
    ASSERT_GE(stamps, 2 * dispatches);
    ASSERT_LE(stamps, d.facts().limits.timestampsPerSubmission);
    ASSERT_LE(stamps, d.facts().limits.timestampsInFlight);
    const auto name = "view3d draws=" + std::to_string(draws);
    std::vector<std::vector<graph::check::DispatchTime>> executions;
    auto measure = [&] {
      auto a = d.admit(d.frameBudget(), u.reservation);
      ASSERT_TRUE(a.frame) << a.what;
      ASSERT_TRUE(prepare(instance, 0, *a.frame, ctx, &why)) << why;
      auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
      ASSERT_TRUE(record(instance, 0, *rec, d, ctx, &why)) << why;
      if (trace) {
        const std::array<U, 26> header{0, 8, 0, 0, 0, 16, 0, 0, 0, 0};
        auto b = trace->bytes(*rec, verdict.readbacks.front());
        ASSERT_EQ(b.size(), sizeof header);
        std::memcpy(b.data(), header.data(), sizeof header);
      }
      testing::PressureEvidence evidence;
      std::vector<U> picks(trace ? 0 : width * height);
      std::array<U, 4> queued{};
      bool failed = false, reported = false, picked = false;
      rec->onSegment([&](gpu::SegmentEvent& event) {
        if (event.completion().outcome != gpu::Outcome::Completed) { failed = true; return; }
        const auto segment = event.segment();
        if (segment == verdict.segment) {
          const auto result = judge(instance, 0, segment, *rec);
          failed |= result.retry || result.reject;
          std::array<U, 26> report{};
          auto b = rec->readback(verdict.readbacks.front());
          if (b.size() != sizeof report) { failed = true; return; }
          std::memcpy(report.data(), b.data(), sizeof report);
          evidence.nodes = report[0] / 8;  // words -> fragments
          evidence.layers = report[8];
          for (U k = 0; k < 4; ++k) queued[k] = report[10 + 4 * k];
          reported = true;
        }
        if (u.slots[picking].last_segment == std::int32_t(segment)) {
          const auto ids = rec->readback(picking);
          if (ids.size() != width * height * sizeof(U)) { failed = true; return; }
          if (!trace) std::memcpy(picks.data(), ids.data(), ids.size());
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
      if (!trace) {
        ASSERT_EQ(queued, (std::array<U, 4>{0, 2 * 112 * 112, 0, 0}));  // words
        ASSERT_TRUE(evidence.matches(picks, width, height, draws));
        std::cout << "pressure 4K draws=" << draws << " chunks=" << chunks << " nodes=" << evidence.nodes
                  << " layers=" << evidence.layers << " picks=" << width * height << " exact"
                  << " pages=" << pages << " stamps=" << stamps << " " << tk::validationTag(d) << "\n";
      }
      // The trace only tests coverage of the brackets, never device speed.
      // Keep the judged view, not the picking composite that consumes it.
      auto times = graph::check::dispatch_times(d, instance, 0, *rec, name + " run=" + std::to_string(executions.size()),
          [&](const PassSite& site) { return site.work == verdict.work; });
      if (mode == Mode::Timing)
        for (const auto& line : times.lines) std::cout << line << " " << tk::validationTag(d) << "\n";
      ASSERT_TRUE(times.error.empty()) << times.error;
      ASSERT_TRUE(times.timestamps);
      ASSERT_EQ(times.unanswered, 0u) << "missing GPU intervals; reduce the number of brackets";
      ASSERT_EQ(times.compared, dispatches);
      ASSERT_EQ(times.dispatches.size(), times.compared);
      executions.push_back(std::move(times.dispatches));
    };
    constexpr auto n = graph::check::kTimingWarmups + graph::check::kTimingRepeats;
    for (std::size_t run = 0; run < n; ++run) {
      ASSERT_NO_FATAL_FAILURE(measure());
      ASSERT_EQ(d.errorCount(), 0u);
    }
    // Trace validates only that every execution captured the full key set.
    const auto decision = graph::check::judge_dispatches(d, name, executions);
    if (!trace)
      for (const auto& line : decision.lines) std::cout << line << "\n";
    ASSERT_TRUE(decision.error.empty()) << decision.error;
    ASSERT_TRUE(decision.timestamps);
    ASSERT_EQ(decision.unanswered, 0u);
    ASSERT_EQ(decision.compared, dispatches);
    ASSERT_EQ(decision.bracketed, graph::check::kTimingRepeats * dispatches);
    if (trace) return;
    ASSERT_EQ(decision.judged, mode == Mode::Timing);
    for (const auto& failure : decision.bound_failures) ADD_FAILURE() << failure;
    for (const auto& failure : decision.envelope_failures) ADD_FAILURE() << failure;
  });
}

void native_pressure(Mode mode, U draws) {
  if (mode == Mode::Timing) {
    const char* selected = std::getenv("PALLADION_VIEW_TIMING");
    if (!selected || std::string_view(selected) != "1") GTEST_SKIP() << "requires the separate pressure timing job";
    ASSERT_FALSE(tk::options().validation);
  } else {
    ASSERT_TRUE(tk::options().validation);
  }
#ifdef __APPLE__
  ASSERT_EQ(tk::executor(), "metal");
#else
  ASSERT_EQ(tk::executor(), "vulkan");
#endif
  PLD_GPU_OPEN(d, tk::options());
  ASSERT_TRUE(tk::runsKernels(*d));
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  ASSERT_TRUE(d->facts().timestamps);
  if (mode == Mode::Timing) {
    ASSERT_TRUE(tk::unvalidated(*d));
  } else {
    ASSERT_TRUE(d->validationState().api);
    if (d->facts().backend == gpu::Backend::Metal) ASSERT_TRUE(d->validationState().shader);
  }
  ASSERT_NO_FATAL_FAILURE(pressure_run(*d, mode, draws));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, PressureManyDraws) { native_pressure(Mode::Validate, 64); }
TEST(ViewControl, PressureOneMesh) { native_pressure(Mode::Validate, 1); }

TEST(ViewTiming, PressureManyDraws) { native_pressure(Mode::Timing, 64); }
TEST(ViewTiming, PressureOneMesh) { native_pressure(Mode::Timing, 1); }

TEST(ViewControlTrace, PressureReadsBothJudgementAndOpeningPick) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U draws : {64u, 1u}) ASSERT_NO_FATAL_FAILURE(pressure_run(trace->device(), Mode::Trace, draws, trace.get()));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}
}  // namespace
}  // namespace palladion::render::view3d
