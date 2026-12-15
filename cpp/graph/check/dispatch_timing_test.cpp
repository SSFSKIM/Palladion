// Case (f)'s rule, one dispatch at a time (palladion/graph/check/dispatch_timing.h), on the trace device's timestamps:
// the trace device answers a Timestamp pass with its serial and pass index, so a dispatch bracketed on its own measures
// 2 ns, and an estimate is judged against that, on medians over repeated executions (judge_dispatches). The GPU proof
// is graph-check's TimestampsAgainstEstimates (validated: recorded) and graph-cost's (unvalidated: judged).
#include "palladion/graph/check/dispatch_timing.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "../tests/support.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check {
namespace {

using namespace test;

/// A chain of t.blur over t.fill into t.encode, instantiated with or without per-dispatch brackets and run on the trace
/// device: the frame unit and its completed recording.
struct Ran {
  World w;
  Graph g;
  ResolvedPreset pr;
  Planned p;
  std::unique_ptr<FixedResolver> res;
  InstanceContext ctx;
  Instantiated in;
  Runner run{*w.td};
  explicit Ran(bool each, bool refuse_stamps = false) {
    w.td->timestampChecks(false, refuse_stamps);
    g = chain(*w.snapshot(), {{"t.blur", amount(1)}});
    pr = w.preset();
    p = plan_of(g, pr, w.r);
    if (!p.plan) {
      ADD_FAILURE() << p.error;
      return;
    }
    res = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
    ctx = w.context(g, p.canonical, *p.plan, pr, *res);
    ctx.time_each_dispatch = each;
    in = instantiate(ctx);
    if (!in.instance) {
      ADD_FAILURE() << in.error;
      return;
    }
    std::string e;
    const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
    if (out.empty()) ADD_FAILURE() << e;
  }
  ~Ran() { run.release(); }
  const Unit& unit() const { return in.instance->units.back(); }
  std::uint32_t last() const { return std::uint32_t(in.instance->units.size() - 1); }
  const gpu::Recording& recording() const { return *run.recordings.back(); }
  const gpu::Device& device() const { return w.td->device(); }
  std::string kind(const PassSite& s) const { return p.plan->nodes[in.instance->works[s.work].node].shape.kind; }
};

std::size_t dispatches_of(const Unit& u) {
  std::size_t n = 0;
  for (std::size_t k = 0; k < u.passes.size(); ++k)
    n += u.passes[k].kind == PassSite::Kind::Work && u.graph.passes[k].kind != gpu::PassKind::Copy &&
         u.graph.passes[k].kind != gpu::PassKind::Fill;
  return n;
}

TEST(DispatchTiming, EachDispatchIsComparedOnItsOwnAndAHighEstimateIsNoFailure) {
  Ran r(true);
  ASSERT_TRUE(r.in.instance);
  ASSERT_TRUE(r.device().facts().timestamps) << "the trace device answers timestamps";
  const DispatchTimes t = dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "chain");
  EXPECT_TRUE(t.timestamps);
  EXPECT_EQ(t.error, "");
  ASSERT_EQ(t.dispatches.size(), dispatches_of(r.unit()));
  ASSERT_GE(t.dispatches.size(), 3u) << "t.fill, t.blur and t.encode";
  EXPECT_EQ(t.lines.size(), t.dispatches.size());
  std::size_t estimated = 0;
  for (const DispatchTime& d : t.dispatches) {
    EXPECT_EQ(d.measured_ns, std::optional<std::uint64_t>(2)) << d.label << ": its two stamps, two passes apart";
    EXPECT_TRUE(d.bracketed) << d.label;
    estimated += d.estimate_ps.has_value();
    EXPECT_EQ(d.label, r.unit().labels.passes[d.pass]);
    EXPECT_EQ(d.key.node, r.in.instance->works[d.work].node) << d.label;
    EXPECT_EQ(d.bound_ps, 0u) << d.label << ": vulkan_core holds no bound by default";
  }
  EXPECT_EQ(t.compared, estimated);
  EXPECT_GT(t.compared, 0u);
  // The blur's estimate is the placeholder's, 10 us and 0.5 ns a texel at 64 by 64.
  const DispatchTimes blur =
      dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "blur", [&](const PassSite& s) { return r.kind(s) == "t.blur"; });
  ASSERT_EQ(blur.dispatches.size(), 1u);
  EXPECT_EQ(blur.dispatches[0].estimate_ps, std::optional<std::uint64_t>(10'000'000 + 64 * 64 * 500));
  EXPECT_EQ(blur.compared, 1u);
  EXPECT_EQ(blur.lines.size(), 1u);
  EXPECT_EQ(blur.lines[0].rfind("blur ", 0), 0u) << blur.lines[0];
  EXPECT_NE(blur.lines[0].find("(provisional)"), std::string::npos) << blur.lines[0];
}

/// One dispatch over kTimingWarmups + kTimingRepeats executions, measured `ns` in each (the warm-up first), with an
/// estimate of `estimate_ps` (none: 0), its provenance and the bound in force.
std::vector<std::vector<DispatchTime>> series(std::vector<std::uint64_t> ns, std::uint64_t estimate_ps,
                                              Cost::Provenance provenance, std::uint64_t bound_ps = 0) {
  std::vector<std::vector<DispatchTime>> out;
  for (std::uint64_t v : ns) {
    DispatchTime d;
    d.key = {1, false, 0, 0, 0, 0, 0};
    d.label = "t.one#1.main";
    if (estimate_ps) d.estimate_ps = estimate_ps;
    d.provenance = provenance;
    d.bound_ps = bound_ps;
    d.bracketed = true;
    d.measured_ns = v;
    out.push_back({d});
  }
  return out;
}

constexpr Cost::Provenance kProvisional = Cost::Provenance::Provisional, kCalibrated = Cost::Provenance::Calibrated;

/// The trace device as cpp/graph sees it (Ran's), unvalidated unless told otherwise.
struct Device {
  World w;
  const gpu::Device& device() const { return w.td->device(); }
};

// (a) the envelope: a Calibrated Cost fails when its median exceeds its estimate, with no margin; at its estimate it
// passes. The warm-up (first) is discarded.
TEST(DispatchTiming, ACalibratedMedianAboveItsEstimateFails) {
  Device d;
  const DispatchJudgement over = judge_dispatches(d.device(), "over", series({1, 4, 4, 4, 3, 4, 5, 4}, 3'000, kCalibrated));
  EXPECT_EQ(over.error, "");
  EXPECT_TRUE(over.judged);
  ASSERT_EQ(over.envelope_failures.size(), 1u);
  EXPECT_NE(over.envelope_failures[0].find("t.one#1.main"), std::string::npos) << over.envelope_failures[0];
  EXPECT_TRUE(over.bound_failures.empty());
  EXPECT_TRUE(over.failed());
  const DispatchJudgement at = judge_dispatches(d.device(), "at", series({100, 3, 3, 3, 2, 3, 3, 3}, 3'000, kCalibrated));
  EXPECT_FALSE(at.failed()) << (at.envelope_failures.empty() ? "" : at.envelope_failures[0]);
}

// Over an even number of judged executions the median is the mean of the two middle intervals, compared in picoseconds:
// four at 2 ns and four at 3 ns have a median of 2.5 ns, which a Calibrated estimate of 2,500 ps holds and 2,499 does not.
TEST(DispatchTiming, AnEvenCountsMedianIsTheMeanOfItsMiddleTwo) {
  Device d;
  const std::vector<std::uint64_t> ns = {100, 3, 2, 3, 2, 3, 2, 3, 2};
  const DispatchJudgement at = judge_dispatches(d.device(), "at", series(ns, 2'500, kCalibrated));
  EXPECT_EQ(at.error, "");
  EXPECT_FALSE(at.failed()) << (at.envelope_failures.empty() ? "" : at.envelope_failures[0]);
  ASSERT_EQ(at.dispatches.size(), 1u);
  EXPECT_EQ(at.dispatches[0].median_ps, std::optional<std::uint64_t>(2'500));
  const DispatchJudgement under = judge_dispatches(d.device(), "under", series(ns, 2'499, kCalibrated));
  EXPECT_EQ(under.envelope_failures.size(), 1u);
  EXPECT_FALSE(judge_dispatches(d.device(), "bound", series(ns, 0, kCalibrated, 2'500)).failed());
  EXPECT_TRUE(judge_dispatches(d.device(), "bound", series(ns, 0, kCalibrated, 2'499)).failed());
}

// The warm-up is discarded before matching: a dispatch only the warm-up made (a shared product made once), or one it
// lacks, is no error when the judged executions agree.
TEST(DispatchTiming, TheWarmUpsKeysAreNotMatched) {
  Device d;
  std::vector<std::vector<DispatchTime>> extra = series({9, 2, 2, 2, 2, 2, 2, 2}, 3'000, kCalibrated);
  DispatchTime once = extra[0][0];
  once.key.node = 7;
  once.label = "t.shared#7.main";
  extra[0].push_back(once);
  const DispatchJudgement j = judge_dispatches(d.device(), "extra", extra);
  EXPECT_EQ(j.error, "");
  ASSERT_EQ(j.dispatches.size(), 1u);
  EXPECT_EQ(j.dispatches[0].label, "t.one#1.main");
  EXPECT_FALSE(j.failed());
  std::vector<std::vector<DispatchTime>> lacking = series({9, 2, 2, 2, 2, 2, 2, 2}, 3'000, kCalibrated);
  lacking[0].clear();
  EXPECT_EQ(judge_dispatches(d.device(), "lacking", lacking).error, "");
}

// A Provisional Cost whose median exceeds its estimate is a calibration finding, printed with its provenance; it fails
// nothing.
TEST(DispatchTiming, AProvisionalMedianAboveItsEstimateIsPrintedAndPasses) {
  Device d;
  const DispatchJudgement j = judge_dispatches(d.device(), "prov", series({1, 4, 4, 4, 3, 4, 5, 4}, 3'000, kProvisional));
  EXPECT_EQ(j.error, "");
  EXPECT_FALSE(j.failed());
  ASSERT_EQ(j.calibration_findings.size(), 1u);
  EXPECT_NE(j.calibration_findings[0].find("provisional"), std::string::npos) << j.calibration_findings[0];
  EXPECT_NE(j.calibration_findings[0].find("t.one#1.main"), std::string::npos) << j.calibration_findings[0];
}

// (b) the bound: a median above the bound in force fails, whatever the provenance, and with no estimate at all.
TEST(DispatchTiming, AMedianAboveTheBoundFailsWhateverItsProvenance) {
  Device d;
  for (const auto& [estimate, provenance] : {std::pair{std::uint64_t(10'000), kCalibrated},
                                             std::pair{std::uint64_t(10'000), kProvisional},
                                             std::pair{std::uint64_t(0), kProvisional}}) {
    const DispatchJudgement j =
        judge_dispatches(d.device(), "bound", series({1, 4, 4, 4, 3, 4, 5, 4}, estimate, provenance, 3'000));
    EXPECT_EQ(j.error, "");
    ASSERT_EQ(j.bound_failures.size(), 1u) << estimate;
    EXPECT_TRUE(j.envelope_failures.empty());
    EXPECT_TRUE(j.failed());
  }
  // At the bound, nothing fails.
  EXPECT_FALSE(judge_dispatches(d.device(), "at", series({1, 3, 3, 3, 3, 3, 3, 3}, 10'000, kCalibrated, 3'000)).failed());
}

// A single sample above its estimate and the bound, its median under both, is printed by name with its ratio and passes;
// the discarded warm-up is not among the samples.
TEST(DispatchTiming, ASingleHighSampleIsPrintedAndPasses) {
  Device d;
  const DispatchJudgement j =
      judge_dispatches(d.device(), "one", series({100, 2, 2, 9, 2, 2, 2, 2}, 3'000, kCalibrated, 5'000));
  EXPECT_EQ(j.error, "");
  EXPECT_FALSE(j.failed());
  ASSERT_EQ(j.dispatches.size(), 1u);
  EXPECT_EQ(j.dispatches[0].median_ps, std::optional<std::uint64_t>(2'000));
  EXPECT_EQ(j.dispatches[0].min_ns, std::optional<std::uint64_t>(2));
  EXPECT_EQ(j.dispatches[0].max_ns, std::optional<std::uint64_t>(9));
  ASSERT_EQ(j.samples_over.size(), 1u);
  EXPECT_NE(j.samples_over[0].find("t.one#1.main"), std::string::npos) << j.samples_over[0];
  EXPECT_NE(j.samples_over[0].find("measured 9 ns"), std::string::npos) << j.samples_over[0];
  EXPECT_NE(j.samples_over[0].find("estimate/measured 0.333"), std::string::npos) << j.samples_over[0];
  EXPECT_NE(j.samples_over[0].find("above the bound"), std::string::npos) << j.samples_over[0];
}

// Under validation (read from the device) nothing is judged, and the first line says so; the figures are still printed.
TEST(DispatchTiming, UnderValidationNothingIsJudged) {
  Device d;
  d.w.td->setValidationState({true, true, "the trace device, told so"});
  const DispatchJudgement j =
      judge_dispatches(d.device(), "validated", series({1, 4, 4, 4, 3, 4, 5, 4}, 1'000, kCalibrated, 1'000));
  d.w.td->setValidationState({});
  EXPECT_EQ(j.error, "");
  EXPECT_TRUE(j.timestamps);
  EXPECT_FALSE(j.judged);
  EXPECT_FALSE(j.failed());
  ASSERT_FALSE(j.lines.empty());
  EXPECT_NE(j.lines[0].find("not judged: the device validates"), std::string::npos) << j.lines[0];
  EXPECT_NE(j.lines[0].find("the trace device, told so"), std::string::npos) << j.lines[0];
  ASSERT_GE(j.lines.size(), 2u);
  EXPECT_NE(j.lines[1].find("median 4 ns (min 3 ns, max 5 ns, 7 executions)"), std::string::npos) << j.lines[1];
  EXPECT_NE(j.lines[1].find("not judged"), std::string::npos) << j.lines[1];
  EXPECT_EQ(j.samples_over.size(), 7u) << "each judged sample is above the 1 ns estimate: printed, not failed";
}

// A device that reports no timestamps gives a vacuous compare, by name, never a silent pass.
TEST(DispatchTiming, NoTimestampsIsAVacuousCompareByName) {
  gpu::DeviceFacts facts = gpu::trace::factsFor(gpu::DeviceClass::VulkanCore);
  facts.timestamps = false;
  const std::unique_ptr<gpu::trace::TraceDevice> td =
      gpu::trace::TraceDevice::create(gpu::DeviceClass::VulkanCore, facts, gpu::DeviceOptions{});
  const DispatchJudgement j = judge_dispatches(td->device(), "dark", {});
  EXPECT_FALSE(j.timestamps);
  EXPECT_FALSE(j.judged);
  ASSERT_EQ(j.lines.size(), 1u);
  EXPECT_NE(j.lines[0].find("dark: vacuous: the device reports no timestamps"), std::string::npos) << j.lines[0];
  EXPECT_FALSE(j.failed());
  EXPECT_EQ(j.error, "");
}

// Dispatches are matched across the repeats by their key, not their order; at least kTimingRepeats executions after
// the warm-up are judged (more are taken); fewer, or a key one execution lacks, is an error and nothing is judged.
TEST(DispatchTiming, DispatchesAreMatchedAcrossRepeatsByTheirKey) {
  Device d;
  std::vector<std::vector<DispatchTime>> two = series({1, 2, 2, 2, 2, 2, 2, 2, 2}, 3'000, kCalibrated);
  for (std::size_t e = 0; e < two.size(); ++e) {
    DispatchTime other = two[e][0];
    other.key.chunk = 1;
    other.label = "t.one#1.main chunk 1";
    other.measured_ns = 4;  // above its 3 ns estimate: (a) for chunk 1 alone
    if (e % 2) two[e].insert(two[e].begin(), other);
    else two[e].push_back(other);
  }
  const DispatchJudgement j = judge_dispatches(d.device(), "keys", two);
  EXPECT_EQ(j.error, "");
  ASSERT_EQ(j.dispatches.size(), 2u);
  ASSERT_EQ(j.envelope_failures.size(), 1u);
  EXPECT_NE(j.envelope_failures[0].find("chunk 1"), std::string::npos) << j.envelope_failures[0];
  for (const DispatchVerdict& v : j.dispatches) EXPECT_EQ(v.measured_ns.size(), 8u) << v.label;
  std::vector<std::vector<DispatchTime>> lacking = two;
  lacking[3].pop_back();
  EXPECT_NE(judge_dispatches(d.device(), "lacking", lacking).error, "");
  const DispatchJudgement few = judge_dispatches(d.device(), "few", series({2, 2, 2}, 3'000, kCalibrated));
  EXPECT_NE(few.error, "");
  EXPECT_FALSE(few.failed());
}

// A bracket the device did not answer (Vulkan answers 64 stamps a list) is counted apart from the failures, so a caller
// can fail its arm rather than compare the first dispatches alone; on the trace device, its stamps refused.
TEST(DispatchTiming, AnUnansweredBracketIsCountedApartFromTheFailures) {
  Ran r(true);
  ASSERT_TRUE(r.in.instance);
  const DispatchTimes answered = dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "answered");
  EXPECT_EQ(answered.unanswered, 0u);
  Ran refused(true, true);
  ASSERT_TRUE(refused.in.instance);
  const DispatchTimes t = dispatch_times(refused.device(), *refused.in.instance, refused.last(), refused.recording(), "refused");
  EXPECT_EQ(t.error, "");
  EXPECT_EQ(t.compared, 0u);
  EXPECT_EQ(t.unanswered, t.dispatches.size());
  EXPECT_GE(t.unanswered, 3u);
  // Judged, every judged interval is counted unanswered, and none is compared or failed.
  const DispatchJudgement j = judge_dispatches(refused.device(), "refused",
                                               std::vector<std::vector<DispatchTime>>(kTimingWarmups + kTimingRepeats,
                                                                                      t.dispatches));
  EXPECT_EQ(j.unanswered, t.dispatches.size() * kTimingRepeats);
  EXPECT_EQ(j.bracketed, j.unanswered);
  EXPECT_EQ(j.compared, 0u);
  EXPECT_FALSE(j.failed());
}

// Without per-dispatch brackets nothing is compared silently: a kept dispatch with no bracket of its own is an error.
TEST(DispatchTiming, AnInstanceWithoutPerDispatchBracketsIsAnError) {
  Ran r(false);
  ASSERT_TRUE(r.in.instance);
  const DispatchTimes t = dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "plain");
  EXPECT_NE(t.error, "");
  EXPECT_EQ(t.compared, 0u);
  // A filter that keeps nothing asks for no bracket.
  const DispatchTimes none = dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "none", [](const PassSite&) { return false; });
  EXPECT_EQ(none.error, "");
  EXPECT_TRUE(none.dispatches.empty());
}

}  // namespace
}  // namespace palladion::graph::check
