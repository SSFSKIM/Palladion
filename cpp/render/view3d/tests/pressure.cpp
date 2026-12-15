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
enum class Sweep { None, Resolve, Empty };

void pressure_run(gpu::Device& d, Mode mode, U draws, gpu::trace::TraceDevice* trace = nullptr,
                  Sweep kind = Sweep::None) {
  const bool sweep = kind != Sweep::None;
  const bool idle = kind == Sweep::Empty;
  constexpr std::array<U, 3> empty_pages{8, 128, 512};
  ASSERT_EQ(mode == Mode::Trace, trace != nullptr);
  // The trace records the same view in a smaller raster with storage for
  // the patch. No timing or rendered result can come from that device.
  const U width = trace ? 320 : 3840, height = trace ? 180 : 2160;
  ASSERT_TRUE(draws == 64 || draws == 1);
  auto run = [&](InstanceContext& ctx, const Instance& instance, U setting, int round) {
    std::string why;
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
    const auto& sizes = instance.works[verdict.work].sizes;
    ASSERT_EQ(pages, sizes.bands);
    if (idle) {
      ASSERT_EQ(writers, 1u);
      ASSERT_EQ(sizes.counts.at(0).total, 32768u);
      ASSERT_EQ(sizes.counts.at(0).worst, 32768u / setting);
      ASSERT_EQ(pages, setting + (d.deviceClass() == gpu::DeviceClass::AppleTile ? 19u : 4u) + 2u);
    }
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
    if (sweep) {
      ASSERT_EQ(stamps, 4u);  // view and composite
    } else {
      ASSERT_GE(stamps, 2 * dispatches);
    }
    ASSERT_LE(stamps, d.facts().limits.timestampsPerSubmission);
    ASSERT_LE(stamps, d.facts().limits.timestampsInFlight);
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
    const auto charge = a.frame->reserved();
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
    if (sweep) {
      // Exactly one bracket over the *entire* 3D node. In particular
      // no timestamp ends the encoder between consecutive resolve chunks.
      ASSERT_EQ(u.passes.front().kind, PassSite::Kind::Timestamp);
      U end = 1;
      while (end < u.passes.size() && u.passes[end].kind == PassSite::Kind::Work) {
        ASSERT_EQ(u.passes[end].work, verdict.work);
        ++end;
      }
      ASSERT_LT(end, u.passes.size());
      ASSERT_EQ(u.passes[end].kind, PassSite::Kind::Timestamp);
      ASSERT_GT(end, dispatches);
      auto begin_ns = rec->timestamp(0);
      auto end_ns = rec->timestamp(end);
      ASSERT_TRUE(begin_ns && end_ns);
      ASSERT_NE(*end_ns, gpu::kTimestampNotYet);
      ASSERT_GT(*end_ns, *begin_ns);
      if (mode == Mode::Timing && round >= 0)
        std::cout << (idle ? "page-sweep" : "node-sweep") << " round=" << round
                  << (idle ? " empty32=" : " scale=") << setting << " chunks=" << chunks
                  << " nodes=" << evidence.nodes << " pages=" << pages << " lists=" << u.graph.lists.size()
                  << " charge=" << charge << " frame_bytes=" << u.reservation.total() << " gpu_ns=" << *end_ns - *begin_ns
                  << " " << tk::validationTag(d) << "\n";
      return;
    }
    if (mode == Mode::Validate) return;

    // The trace only tests coverage of the brackets, never device speed.
    // Keep the judged view, not the picking composite that consumes it.
    const auto times = graph::check::dispatch_times(d, u, *rec, "view3d draws=" + std::to_string(draws),
        [&](const PassSite& site) { return site.work == verdict.work; });
    if (!trace)
      for (const auto& line : times.lines) std::cout << line << " " << tk::validationTag(d) << "\n";
    ASSERT_TRUE(times.error.empty()) << times.error;
    ASSERT_TRUE(times.timestamps);
    ASSERT_EQ(times.unanswered, 0u) << "missing GPU intervals; reduce the number of brackets";
    ASSERT_EQ(times.compared, dispatches);
    ASSERT_EQ(times.dispatches.size(), times.compared);
    for (const auto& failure : times.failures) ADD_FAILURE() << failure;
  };

  // Keep the three plans, pipelines, meshes and CPU inputs alive in their
  // with_pressure scopes. Warm each before rotating and reversing triples.
  std::array<InstanceContext*, 3> contexts{};
  std::array<const Instance*, 3> instances{};
  auto build = [&](auto& self, U index) -> void {
    const U scale = idle ? 1 : sweep ? 1u << index : 0;
    testing::with_pressure(d, width, height, draws, 64 / draws, trace != nullptr, sweep ? 8'000'000 : 0,
                           [&](InstanceContext& ctx) {
      std::string why;
      ctx.pipelines = Pipelines::warm(*ctx.registry, d, nullptr, &why);
      ASSERT_TRUE(ctx.pipelines) << why;
      const auto built = instantiate(ctx);
      ASSERT_TRUE(built.instance) << built.error;
      if (!sweep) return run(ctx, *built.instance, 0, 0);
      contexts[index] = &ctx;
      instances[index] = &*built.instance;
      if (index + 1 < contexts.size()) return self(self, index + 1);
      for (int round = mode == Mode::Timing ? -3 : 0; round < (mode == Mode::Timing ? 12 : 1); ++round) {
        for (U j = 0; j < 3; ++j) {
          const U arm = (U(round + 3) + (round < 6 ? j : 2 - j)) % 3;
          ASSERT_NO_FATAL_FAILURE(run(*contexts[arm], *instances[arm], idle ? empty_pages[arm] : 1u << arm, round));
          ASSERT_EQ(d.errorCount(), 0u);
        }
      }
    }, false, scale, idle ? empty_pages[index] : 0);
  };
  build(build, 0);
}

void native_pressure(Mode mode, U draws, Sweep sweep = Sweep::None) {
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
  ASSERT_NO_FATAL_FAILURE(pressure_run(*d, mode, draws, nullptr, sweep));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, PressureManyDraws) { native_pressure(Mode::Validate, 64); }
TEST(ViewControl, PressureOneMesh) { native_pressure(Mode::Validate, 1); }

TEST(ViewControl, PressureChunkSweep) { native_pressure(Mode::Validate, 1, Sweep::Resolve); }
TEST(ViewTiming, PressureChunkSweep) { native_pressure(Mode::Timing, 1, Sweep::Resolve); }

TEST(ViewControl, PressureEmptyPages) { native_pressure(Mode::Validate, 1, Sweep::Empty); }
TEST(ViewTiming, PressureEmptyPages) { native_pressure(Mode::Timing, 1, Sweep::Empty); }

TEST(ViewTiming, PressureManyDraws) { native_pressure(Mode::Timing, 64); }
TEST(ViewTiming, PressureOneMesh) { native_pressure(Mode::Timing, 1); }

TEST(ViewControlTrace, PressureReadsBothJudgementAndOpeningPick) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U draws : {64u, 1u}) ASSERT_NO_FATAL_FAILURE(pressure_run(trace->device(), Mode::Trace, draws, trace.get()));
    for (auto kind : {Sweep::Resolve, Sweep::Empty})
      ASSERT_NO_FATAL_FAILURE(pressure_run(trace->device(), Mode::Trace, 1, trace.get(), kind));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}
}  // namespace
}  // namespace palladion::render::view3d
