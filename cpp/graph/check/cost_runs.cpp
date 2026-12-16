// L8's timed arms (GraphCostRuns.*, PALLADION_GRAPH_COST=1, without validation, like GraphCost.*): each of the oracle
// arm's chains (arms.h, runs) lowered whole (band_bytes 0, over the reference fixture: reference_run) and under each
// of band_bytes' registered sweep values and its default, through the harness as N4 will run a frame, the lowerings
// alternating kRounds times; per lowering, the medians and the schedule's figures, one line each:
//   GPU          GPU time: each submitted segment's measured interval, summed over every unit (DeviceOptions::
//                submissionTiming; a segment without one fails the case by name); for the published chain also the
//                elapsed span, first segment's start to last one's end, which takes in the runner's work between units
//   record       CPU wall time of the record_list calls (the Recording role), lists on threads as the harness runs them
//   passes       every unit's passes (the published chain's Producer unit included)
//   deps         dependencies modelled from the pass graphs (harness.h, modelled_dependencies): the layer's derived
//                count is internal to cpp/gpu, and its one public counter (testkit::fullBarriers) counts only the
//                oracle mode's full dependencies, zero under derived synchronisation
//   redundancy   rows computed over rows needed, every stage of every run: exactly 1 for the lagged schedule (required)
//   elided       the products a run keeps in run order: their full-size bytes, against a ring of the most rows live
//                at once over the bands as emitted, the last band's flush included (harness.h, RunFigure)
// Indicative, not a timed row (no tools/measure; the GPU possibly shared); every line names the validation the device
// reports, and the case refuses a validated device. The halo-recompute form is not timed: it is no lowering the graph
// has, and making one is not cheap (a schedule of its own in cpp/graph/src).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "arms.h"
#include "calibrate_filter.h"
#include "stamp_gaps.h"
#include "palladion/gpu/testkit.h"

namespace palladion::graph::check {
namespace {

namespace testkit = palladion::gpu::testkit;

constexpr std::uint32_t kRounds = 7;

bool wanted() {
  const char* v = std::getenv("PALLADION_GRAPH_COST");
  return v && std::string(v) == "1";
}

template <class T>
T median(std::vector<T> v) {
  if (v.empty()) return T{};
  std::sort(v.begin(), v.end());
  return v[v.size() / 2];
}

struct Lowering {
  std::string name;
  std::vector<std::pair<std::string, std::uint64_t>> tuning;
  Outcome first;
  std::vector<std::uint64_t> gpu, span;
  std::vector<double> record;
};

class GraphCostRuns : public ::testing::TestWithParam<std::pair<std::uint32_t, std::uint32_t>> {
 protected:
  void SetUp() override {
    if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  }
};

TEST_P(GraphCostRuns, BandedAgainstWhole) {
  gpu::DeviceOptions o = testkit::options();
  o.submissionTiming = true;
  PLD_GPU_OPEN(d, o);
  ASSERT_TRUE(testkit::unvalidated(*d));
  if (!d->facts().timestamps) GTEST_SKIP() << "the device reports no timestamps";
  const std::uint32_t w = GetParam().first, h = GetParam().second;
  {
    std::string e;
    const std::optional<Exec> base = make_exec(*d, true, {}, &e);
    ASSERT_TRUE(base) << e;
    const Exec ex = runs_exec(*base, &e);
    ASSERT_TRUE(ex.pipelines) << e;
    // The whole lowering over the reference fixture: the same kernels, never cut (kinds.cpp, RunCosts), so no lowering
    // is compared with a baseline that was itself cut.
    const Exec reference = runs_exec(*base, &e, 500, RunCosts::Reference);
    ASSERT_TRUE(reference.pipelines) << e;
    std::vector<std::uint64_t> sweep;
    for (const TuningField* f : world()->tuning_fields())
      if (f->name == "band_bytes") sweep = f->sweep;
    ASSERT_FALSE(sweep.empty()) << "band_bytes has no sweep";
    for (const RunChain& ch : run_chains()) {
      // The oracle once with each dispatch bracketed: whole, and (unvalidated) no dispatch above the 25 ms ceiling.
      const Outcome checked = reference_run(reference, ch, w, h, "cost.runs." + ch.name + ".whole.checked");
      ASSERT_EQ(checked.error, "") << ch.name;
      std::vector<Lowering> ls{{"whole", {{"band_bytes", 0}}, {}, {}, {}}, {"default", {}, {}, {}, {}}};
      for (std::uint64_t v : sweep)
        if (v) ls.push_back({"band_bytes=" + std::to_string(v), {{"band_bytes", v}}, {}, {}, {}});
      for (std::uint32_t round = 0; round < kRounds; ++round)
        for (Lowering& l : ls) {
          const check::Run r = run_of(ch, "cost.runs." + ch.name + "." + l.name, w, h, l.tuning);
          Outcome out = execute(&l == &ls[0] ? reference : ex, r);
          ASSERT_EQ(out.error, "") << r.name;
          if (&l == &ls[0]) {
            EXPECT_TRUE(out.runs.empty() && !out.time_cuts) << r.name << ": the whole lowering was cut";
          }
          ASSERT_GT(out.segments_run, 0u) << r.name;
          ASSERT_EQ(out.segments_timed, out.segments_run)
              << r.name << ": " << out.segments_run - out.segments_timed << " submitted segment(s) without a GPU interval";
          l.gpu.push_back(out.gpu_ns);
          l.span.push_back(out.gpu_span_ns);
          l.record.push_back(out.record_ms);
          if (round == 0) l.first = std::move(out);
        }
      const Outcome& whole = ls[0].first;
      const std::vector<std::uint8_t>* oracle = whole.find(RootKind::Output);
      ASSERT_TRUE(oracle && !oracle->empty()) << ch.name << ": the whole lowering read back no picture";
      const double whole_us = double(median(ls[0].gpu)) / 1e3, whole_ms = median(ls[0].record);
      for (const Lowering& l : ls) {
        const Outcome& x = l.first;
        const std::vector<std::uint8_t>* pic = x.find(RootKind::Output);
        EXPECT_TRUE(pic && !pic->empty() && differing(*pic, *oracle) == 0) << ch.name << " " << l.name << ": bytes differ from whole";
        std::uint64_t covered = 0, needed = 0, elided_bytes = 0, ring_bytes = 0;
        std::uint32_t elided = 0, bands = 0, rows = 0;
        for (const RunFigure& f : x.runs) {
          for (std::uint64_t c : f.covered) covered += c;
          needed += std::uint64_t(f.stages) * f.width * f.height;
          elided += f.elided, elided_bytes += f.elided_bytes, ring_bytes += f.ring_bytes;
          bands = std::max(bands, f.bands);
          rows = rows ? std::min(rows, f.band_rows) : f.band_rows;
        }
        EXPECT_EQ(covered, needed) << ch.name << " " << l.name << ": the lagged schedule computes each row once";
        const double us = double(median(l.gpu)) / 1e3, ms = median(l.record);
        char elapsed[96] = "";
        if (ch.published)
          std::snprintf(elapsed, sizeof elapsed, " (elapsed first-to-last %.1f us, whole %.1f)",
                        double(median(l.span)) / 1e3, double(median(ls[0].span)) / 1e3);
        std::printf("graph-cost %s runs %s %ux%u %s: GPU %.1f us summed over %u submission(s)%s (whole %.1f, %+.1f%%), "
                    "record %.3f ms (whole %.3f), passes %llu (whole %llu), deps modelled %llu (whole %llu), %u run(s), %u band(s) of %u row(s), "
                    "redundancy %s, elided %u product(s) %.2f MiB full-size, %.2f MiB as rings of the rows live at once; %s; "
                    "median of %u\n",
                    testkit::executor().c_str(), ch.name.c_str(), w, h, l.name.c_str(), us, x.segments_run, elapsed,
                    whole_us, whole_us > 0 ? (us / whole_us - 1) * 100 : 0.0, ms, whole_ms,
                    (unsigned long long)x.all_passes, (unsigned long long)whole.all_passes,
                    (unsigned long long)x.dependencies, (unsigned long long)whole.dependencies, unsigned(x.runs.size()),
                    bands, rows, x.runs.empty() ? "- (no run)" : covered == needed ? "1 exactly" : "NOT 1",
                    elided, double(elided_bytes) / (1 << 20), double(ring_bytes) / (1 << 20),
                    testkit::validationTag(*d).c_str(), kRounds);
      }
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Case (f)'s judged form (dispatch_timing.h, judge_dispatches): the timestamps arm on an unvalidated device, where a
// dispatch fails on its median above the bound in force ((b)); (a), each run against its summed calibrated estimates,
// is print-only here and says so by name (TimingPlacement::GraphCost: this job is unguarded). graph-check's
// TimestampsAgainstEstimates runs the same arm under validation, where it only records.
TEST(GraphCost, TimestampsAgainstEstimates) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  PLD_GPU_OPEN(d, testkit::options());
  ASSERT_TRUE(testkit::unvalidated(*d));
  {
    std::string e;
    const std::optional<Exec> base = make_exec(*d, true, {}, &e);
    ASSERT_TRUE(base) << e;
    timestamps_arm(*base, {{2560, 1440}, {3840, 2160}}, TimingPlacement::GraphCost);
  }
}

// Where a per-dispatch bracket's time goes on Metal (stamp_gaps.h), single samples: selected only by its exact filter
// (cpp/graph/check/run_stamp_gaps.sh, the on-demand job graph-cost-stamp-gaps on the mini), never by graph-cost's or
// graph-check's launches. Unvalidated it is the measurement; validated it runs the same integrity checks and says it
// is not one. No new GPU code path: register_runs' g.run.filter kernel, the instance's Timestamp passes
// (time_each_dispatch, `timed`), dispatch_times, and Metal's per-commit feedback times through testkit::commitTimes.
TEST(GraphCost, StampGaps) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  PLD_GPU_OPEN(d, testkit::options());
  {
    std::string e;
    const std::optional<Exec> base = make_exec(*d, true, {}, &e);
    ASSERT_TRUE(base) << e;
    StampGapsConfig cfg;
    cfg.require_commit_times = testkit::executor() == "metal";
    std::printf("stampgaps device executor=%s %s\n", testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    gpu::Device* dev = d.get();
    stamp_gaps_arm(*base, cfg, [dev](gpu::Serial s) { return testkit::commitTimes(*dev, s); });
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// The test filter's calibration sweep (calibrate_filter.h), stamp-free: selected only by its exact filter
// (cpp/graph/check/run_calibrate_filter.sh, the on-demand job graph-cost-calibrate-filter on the mini), never by
// graph-cost's or graph-check's launches. Unvalidated it is the measurement and prints both fits; validated it exercises
// the two submission forms. The diagnostic job runs no sweep or fit. It writes no Cost: the coordinator names the run kinds.cpp takes.
TEST(GraphCost, CalibrateFilter) {
  if (!wanted()) GTEST_SKIP() << "PALLADION_GRAPH_COST=1 runs the cost cases";
  PLD_GPU_OPEN(d, testkit::options());
  {
    std::string e;
    const std::optional<Exec> base = make_exec(*d, true, {}, &e);
    ASSERT_TRUE(base) << e;
    CalibrateFilterConfig cfg;
    const auto on = [](const char* name) {
      const char* v = std::getenv(name);
      return v && std::string(v) == "1";
    };
    cfg.validate_only = on("PLD_CALIBRATE_VALIDATE");
    cfg.preflight_only = on("PLD_CALIBRATE_PREFLIGHT");
    ASSERT_EQ(d->validationState().on(), cfg.validate_only) << "calibration launch did not get the requested validation";
    ASSERT_TRUE(d->facts().timestamps);
    ASSERT_EQ(d->deviceClass(), gpu::DeviceClass::AppleTile);
    if (const char* id = std::getenv("PALLADION_GATE_RUN_ID"); id && *id) cfg.run_id = id;
    if (const char* dir = std::getenv("PALLADION_GPU_ARTIFACTS"); dir && *dir && !cfg.validate_only && !cfg.preflight_only)
      cfg.points_file = std::string(dir) + "/calibrate-filter-points.txt";
    std::printf("calibrate-filter device executor=%s %s\n", testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    const CalibrateFilterResult r = calibrate_filter_arm(*base, cfg);
    if (!cfg.validate_only && !cfg.preflight_only) EXPECT_EQ(r.points.size(), planned_points(cfg));
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

// Separate job: check the price this head actually registers, not a freshly fitted substitute.
TEST(GraphCost, CalibrateFilterChain) {
  const char* path = std::getenv("PALLADION_CALIBRATION_ARTIFACT");
  if (!path || !*path) GTEST_SKIP() << "run_calibrate_chain.sh supplies the checked sweep copy";
  constexpr auto cls = gpu::DeviceClass::AppleTile;
  Registry reg(*world());
  register_runs(reg);
  const auto* impl = reg.implementation("g.run.filter", "g.run.filter");
  ASSERT_NE(impl, nullptr);
  ASSERT_EQ(impl->exec.calibrations.size(), 1u);
  const auto& declared = impl->exec.calibrations.front();
  ASSERT_EQ(declared.device_class, cls);
  const auto fragment = impl->exec.plan(std::array<NodeShape, 1>{}, PlanContext{cls});
  ASSERT_EQ(fragment.passes.size(), 1u);
  ASSERT_TRUE(fragment.passes.front().cost);
  ASSERT_EQ(*fragment.passes.front().cost, declared.production_cost()) << "registered and lowered costs differ";
  CalibrationChainWriter job;
  std::string error;
  ASSERT_TRUE(job.open(path, kFilterRowFit, declared, &error)) << error;
  const auto& a = job.sweep();
  const auto spec = calibrate_filter_specs(a.run_id, cls).front().spec;
  ASSERT_EQ(calibration_spec_mismatch(a.specs.front().spec, spec), "");
  const auto fit = calibrate_cost(a.points, spec);
  ASSERT_EQ(fit.provenance, Cost::Provenance::Calibrated) << fit.refusal;
  ASSERT_EQ(calibration_row_digest(fit.envelope), a.row_digest) << "refit differs from the registered price";
  PLD_GPU_OPEN(d, testkit::options());
  ASSERT_EQ(d->deviceClass(), cls);
  ASSERT_FALSE(d->validationState().on());
  ASSERT_TRUE(d->facts().timestamps);
  ASSERT_EQ(d->facts().executor, gpu::Executor::Hardware);
  {
    const auto base = make_exec(*d, true, {}, &error);
    ASSERT_TRUE(base) << error;
    KeepAwake awake(*d);
    constexpr std::pair<std::uint32_t, std::uint32_t> sizes[] = {{2560, 1440}, {3840, 2160}};
    const auto result = check_filter_candidate(*base, fit, a.points, sizes, &awake, path, &declared);
    std::string failure;
    if (!result.failures.empty()) failure = result.failures.front();
    else if (!result.judged) failure = "no production filter judged";
    ASSERT_TRUE(job.verdict(failure, &error)) << error;
    EXPECT_TRUE(failure.empty()) << failure;
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

INSTANTIATE_TEST_SUITE_P(Sizes, GraphCostRuns, ::testing::Values(std::pair{2560u, 1440u}, std::pair{3840u, 2160u}),
                         [](const auto& i) { return std::to_string(i.param.first) + "x" + std::to_string(i.param.second); });

}  // namespace
}  // namespace palladion::graph::check
