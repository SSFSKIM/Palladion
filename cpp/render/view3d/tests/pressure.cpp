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

// Paired depths stay in the same queue with the same bitonic extents:
// 64 entries off diagonal and 128 where both triangles touch the pixel.
constexpr std::array<U, 3> depths{34, 49, 64};

void pressure_run(gpu::Device& d, Mode mode, U draws, gpu::trace::TraceDevice* trace = nullptr, bool slope = false) {
  ASSERT_EQ(mode == Mode::Trace, trace != nullptr);
  // The trace records the same view in a smaller raster with storage for
  // the patch. No timing or rendered result can come from that device.
  const U width = trace ? 320 : 3840, height = trace ? 180 : 2160;
  ASSERT_TRUE(draws == 64 || draws == 1);
  const auto label = "view3d draws=" + std::to_string(draws);
  std::vector<std::vector<graph::check::DispatchTime>> dispatch_rows;
  std::vector<std::vector<graph::check::RunTime>> node_rows;
  constexpr auto granularity = graph::check::RunGranularity::Node;
  auto run = [&](InstanceContext& ctx, const Instance& instance, U depth, CountLinks count, int round) {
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
    if (slope) {
      ASSERT_EQ(stamps, 4u);  // view + composite
      ASSERT_EQ(instance.works.at(verdict.work).implementation, view_implementation(d.deviceClass(), count));
    } else if (ctx.empty_bracket) {
      ASSERT_EQ(stamps, 4u);  // empty + whole view, including report
    } else {
      ASSERT_GE(stamps, 2 * dispatches);
    }
    ASSERT_LE(stamps, d.facts().limits.timestampsPerSubmission);
    ASSERT_LE(stamps, d.facts().limits.timestampsInFlight);
    auto a = d.admit(d.frameBudget(), u.reservation);
    ASSERT_TRUE(a.frame) << a.what;
    ASSERT_TRUE(prepare(instance, 0, *a.frame, ctx, &why)) << why;
    auto rec = d.record(a.frame, u.graph, u.bindings, u.labels);
    std::vector<U> recorded(u.passes.size());
    auto recording = ctx;
    recording.recorded_dispatches = [&](U unit, U pass, std::uint64_t n) {
      if (unit == 0) recorded.at(pass) = U(n);
    };
    ASSERT_TRUE(record(instance, 0, *rec, d, recording, &why)) << why;
    U checked = 0;
    for (U k = 0; k < u.passes.size(); ++k) {
      const auto& site = u.passes[k];
      if (site.kind != PassSite::Kind::Work || site.work != verdict.work ||
          u.graph.passes[k].kind != gpu::PassKind::Compute) continue;
      ASSERT_EQ(recorded[k], 1u);
      ++checked;
    }
    ASSERT_EQ(checked, chunks + pages + writers);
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
      ASSERT_TRUE(evidence.matches(picks, width, height, draws, depth));
      if (slope) ASSERT_EQ(evidence.nodes, 112 * 113 * depth);
      std::cout << "pressure 4K draws=" << draws << " chunks=" << chunks << " nodes=" << evidence.nodes
                << " layers=" << evidence.layers << " picks=" << width * height << " exact"
                << " pages=" << pages << " stamps=" << stamps << " " << tk::validationTag(d) << "\n";
    }
    if (slope) {
      // No timestamp may end a Metal encoder inside the node.
      ASSERT_EQ(u.passes.front().kind, PassSite::Kind::Timestamp);
      U end = 1;
      while (end < u.passes.size() && u.passes[end].kind == PassSite::Kind::Work) {
        ASSERT_EQ(u.passes[end].work, verdict.work);
        ++end;
      }
      ASSERT_LT(end, u.passes.size());
      ASSERT_EQ(u.passes[end].kind, PassSite::Kind::Timestamp);
      ASSERT_GT(end, dispatches);
      auto start = rec->timestamp(0), stop = rec->timestamp(end);
      ASSERT_TRUE(start && stop);
      ASSERT_NE(*stop, gpu::kTimestampNotYet);
      ASSERT_GT(*stop, *start);
      if (!trace && round >= 0) {
        std::cout << "request-slope round=" << round << " requested=" << (count == CountLinks::Requested)
                  << " depth=" << depth << " nodes=" << evidence.nodes << " chunks=" << chunks
                  << " pages=" << pages << " lists=" << u.graph.lists.size() << " charge=" << charge
                  << " frame_bytes=" << u.reservation.total();
        if (mode == Mode::Timing) std::cout << " gpu_ns=" << *stop - *start;
        std::cout << " " << tk::validationTag(d) << "\n";
      }
      return;
    }
    if (round < 0) return;  // preconditioning only, never a sample
    // Five pass pairs, the empty pair and the report would cost 13
    // commits. Measure the uninterrupted view, including its report.
    if (ctx.empty_bracket) {
      auto times = graph::check::run_times(d, instance, 0, *rec, label, granularity, &recorded);
      ASSERT_TRUE(times.error.empty()) << times.error;
      ASSERT_TRUE(times.timestamps);
      ASSERT_EQ(times.unanswered, 0u);
      ASSERT_EQ(times.runs.size(), 2u);
      ASSERT_TRUE(times.runs.front().empty);
      const auto& view = times.runs.back();
      ASSERT_EQ(view.node, instance.works[verdict.work].node);
      ASSERT_EQ(view.chunks, dispatches);
      node_rows.push_back(std::move(times.runs));
      return;
    }
    auto times = graph::check::dispatch_times(d, instance, 0, *rec, label,
        [&](const PassSite& site) { return site.work == verdict.work; }, &recorded);
    ASSERT_TRUE(times.error.empty()) << times.error;
    ASSERT_TRUE(times.timestamps);
    ASSERT_EQ(times.unanswered, 0u) << "missing GPU intervals; reduce the number of brackets";
    ASSERT_EQ(times.compared, dispatches);
    ASSERT_EQ(times.dispatches.size(), times.compared);
    dispatch_rows.push_back(std::move(times.dispatches));
  };

  if (!slope) {
    using testing::PressureBracket;
    for (auto bracket : {PressureBracket::Dispatch, PressureBracket::WholeView}) {
      ASSERT_NO_FATAL_FAILURE(testing::with_pressure(d, width, height, draws, 64 / draws, trace != nullptr, 0,
          [&](InstanceContext& ctx) {
        std::string why;
        ctx.pipelines = Pipelines::warm(*ctx.registry, d, nullptr, &why);
        ASSERT_TRUE(ctx.pipelines) << why;
        const auto built = instantiate(ctx);
        ASSERT_TRUE(built.instance) << built.error;
        // The mini's filter sweep showed a cold first dozen points.
        // Like the six-arm slope run, precondition with twelve full
        // views before the job's own warmup. No samples are selected by time.
        if (mode == Mode::Timing && bracket == PressureBracket::Dispatch) {
          std::cout << "pressure preconditioning: 12 unjudged 4K views\n";
          for (int j = -12; j < 0; ++j)
            ASSERT_NO_FATAL_FAILURE(run(ctx, *built.instance, 64, CountLinks::Granted, j));
        }
        constexpr auto repeats = graph::check::kTimingWarmups + graph::check::kTimingRepeats;
        for (size_t j = 0; j < repeats; ++j)
          ASSERT_NO_FATAL_FAILURE(run(ctx, *built.instance, 64, CountLinks::Granted, 0));
      }, false, {}, bracket));
    }
    const auto bounds = graph::check::judge_dispatches(d, label, dispatch_rows);
    ASSERT_TRUE(bounds.error.empty()) << bounds.error;
    ASSERT_EQ(bounds.unanswered, 0u);
    ASSERT_EQ(bounds.compared, dispatch_rows.front().size());
    ASSERT_EQ(bounds.bracketed, graph::check::kTimingRepeats * bounds.compared);
    const auto envelope = graph::check::judge_runs(d, label, node_rows, granularity);
    ASSERT_TRUE(envelope.error.empty()) << envelope.error;
    ASSERT_EQ(envelope.unanswered, 0u);
    ASSERT_EQ(envelope.compared, 1u);
    ASSERT_EQ(envelope.runs.front().run.chunks, bounds.compared);
    if (trace) return;  // no hardware verdict on a command trace
    for (const auto& line : bounds.lines) std::cout << line << "\n";
    for (const auto& line : envelope.lines) std::cout << line << "\n";
    ASSERT_EQ(bounds.judged, mode == Mode::Timing);
    ASSERT_EQ(envelope.judged, mode == Mode::Timing);
    for (const auto& failure : bounds.bound_failures) ADD_FAILURE() << failure;
    for (const auto& failure : envelope.envelope_failures) ADD_FAILURE() << failure;
    // No calibrated row at this pin. A calibrated row must supply
    // its own measured bracket constant before accepting a verdict.
    if (mode == Mode::Timing)
      for (const auto& missing : envelope.no_verdicts) ADD_FAILURE() << missing;
    return;
  }

  // Keep all six warmed plans alive. In six rounds each arm visits
  // each position once. Within rounds, every ordered pair occurs once.
  // Round boundaries add one same-variant transition each.
  constexpr std::array<U, 6> order{0, 1, 5, 2, 4, 3};
  std::array<InstanceContext*, order.size()> contexts{};
  std::array<const Instance*, order.size()> instances{};
  auto variant = [](U i) { return i % 2 ? CountLinks::Requested : CountLinks::Granted; };
  auto build = [&](auto& self, U index) -> void {
    const auto count = variant(index);
    const U depth = depths[index / 2];
    testing::with_pressure(d, width, height, draws, depth / draws, trace != nullptr, 8'000'000,
                           [&](InstanceContext& ctx) {
      std::string why;
      ctx.pipelines = Pipelines::warm(*ctx.registry, d, nullptr, &why);
      ASSERT_TRUE(ctx.pipelines) << why;
      const auto built = instantiate(ctx);
      ASSERT_TRUE(built.instance) << built.error;
      contexts[index] = &ctx;
      instances[index] = &*built.instance;
      if (index + 1 < order.size()) return self(self, index + 1);
      for (int round = mode == Mode::Timing ? -2 : 0; round < (mode == Mode::Timing ? 12 : 1); ++round) {
        for (U j : order) {
          const U arm = (j + U(round + 6)) % order.size();
          SCOPED_TRACE(arm);
          ASSERT_NO_FATAL_FAILURE(run(*contexts[arm], *instances[arm], depths[arm / 2], variant(arm), round));
          ASSERT_EQ(d.errorCount(), 0u);
        }
      }
    }, false, count);
  };
  build(build, 0);
}

void native_pressure(Mode mode, U draws, bool slope = false) {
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
  ASSERT_NO_FATAL_FAILURE(pressure_run(*d, mode, draws, nullptr, slope));
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(ViewControl, PressureManyDraws) { native_pressure(Mode::Validate, 64); }
TEST(ViewControl, PressureOneMesh) { native_pressure(Mode::Validate, 1); }

TEST(ViewControl, RequestSlope) { native_pressure(Mode::Validate, 1, true); }
TEST(ViewTiming, RequestSlope) { native_pressure(Mode::Timing, 1, true); }

TEST(ViewTiming, PressureManyDraws) { native_pressure(Mode::Timing, 64); }
TEST(ViewTiming, PressureOneMesh) { native_pressure(Mode::Timing, 1); }

TEST(ViewControlTrace, PressureReadsBothJudgementAndOpeningPick) {
  for (auto cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore}) {
    auto trace = gpu::trace::TraceDevice::create(cls);
    for (U draws : {64u, 1u}) ASSERT_NO_FATAL_FAILURE(pressure_run(trace->device(), Mode::Trace, draws, trace.get()));
    ASSERT_NO_FATAL_FAILURE(pressure_run(trace->device(), Mode::Trace, 1, trace.get(), true));
    EXPECT_EQ(trace->device().errorCount(), 0u);
    EXPECT_EQ(trace->lifetimeViolations(), 0u);
  }
}
}  // namespace
}  // namespace palladion::render::view3d
