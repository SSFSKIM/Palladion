// Case (f)'s rule, one dispatch at a time (palladion/graph/check/dispatch_timing.h), on the trace device's timestamps:
// the trace device answers a Timestamp pass with its serial and pass index, so a dispatch bracketed on its own measures
// 2 ns, and an estimate is judged against that, on medians over repeated executions (judge_dispatches). The GPU proof
// is graph-check's TimestampsAgainstEstimates (validated: recorded) and graph-cost's (unvalidated: judged).
#include "palladion/graph/check/dispatch_timing.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <functional>
#include <map>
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
  explicit Ran(bool each, bool refuse_stamps = false, const std::function<void(InstanceContext&)>& more = {},
               const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {}, std::size_t blurs = 1) {
    w.td->timestampChecks(false, refuse_stamps);
    std::vector<std::pair<std::string, Params>> mids(blurs, {"t.blur", amount(1)});
    g = chain(*w.snapshot(), mids);
    pr = w.preset(tuning);
    p = plan_of(g, pr, w.r);
    if (!p.plan) {
      ADD_FAILURE() << p.error;
      return;
    }
    res = std::make_unique<FixedResolver>(w.td->device(), Answer::Keep);
    ctx = w.context(g, p.canonical, *p.plan, pr, *res);
    ctx.time_each_dispatch = each;
    if (more) more(ctx);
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

// Under time_each_dispatch with bracket_only choosing all but t.blur, t.blur lies between t.fill's closing stamp and
// t.encode's opening one, which are no pair of its own: kept, it is refused by name and not read; left out, every kept
// dispatch reads its own pair.
TEST(DispatchTiming, EachDispatchIsReadBetweenItsOwnPairOnly) {
  Ran r(true, false, [](InstanceContext& c) {
    c.bracket_only = [](const Work& k) { return k.nodes.empty() || k.nodes.back()->kind->id != "t.blur"; };
  });
  ASSERT_TRUE(r.in.instance);
  const auto blur = [&](const DispatchTime& d) { return r.kind(r.unit().passes[d.pass]) == "t.blur"; };
  const DispatchTimes all = dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "all");
  EXPECT_NE(all.error.find("t.blur"), std::string::npos) << all.error;
  EXPECT_NE(all.error.find("no timestamp pair of its own"), std::string::npos) << all.error;
  std::size_t blurs = 0;
  for (const DispatchTime& d : all.dispatches)
    if (blur(d)) {
      ++blurs;
      EXPECT_FALSE(d.bracketed) << d.label << ": between two pairs' stamps";
      EXPECT_FALSE(d.measured_ns) << d.label;
    }
  EXPECT_EQ(blurs, 1u);
  const DispatchTimes kept =
      dispatch_times(r.device(), *r.in.instance, r.last(), r.recording(), "kept", [&](const PassSite& s) { return r.kind(s) != "t.blur"; });
  EXPECT_EQ(kept.error, "");
  EXPECT_GE(kept.dispatches.size(), 2u);
  for (const DispatchTime& d : kept.dispatches) {
    EXPECT_TRUE(d.bracketed) << d.label;
    EXPECT_EQ(d.measured_ns, std::optional<std::uint64_t>(2)) << d.label;
  }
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

// Per-dispatch (a) is not judged on either backend (judge_runs judges the envelope on stamp-free runs): a Calibrated
// median above its estimate is a calibration finding, printed with its provenance, and fails nothing. The warm-up
// (first) is discarded.
TEST(DispatchTiming, PerDispatchACalibratedMedianAboveItsEstimateIsPrintedAndPasses) {
  Device d;
  const DispatchJudgement over = judge_dispatches(d.device(), "over", series({1, 4, 4, 4, 3, 4, 5, 4}, 3'000, kCalibrated));
  EXPECT_EQ(over.error, "");
  EXPECT_TRUE(over.judged);
  EXPECT_TRUE(over.bound_failures.empty());
  EXPECT_FALSE(over.failed());
  ASSERT_EQ(over.calibration_findings.size(), 1u);
  EXPECT_NE(over.calibration_findings[0].find("t.one#1.main"), std::string::npos) << over.calibration_findings[0];
  EXPECT_NE(over.calibration_findings[0].find("(calibrated)"), std::string::npos) << over.calibration_findings[0];
  const DispatchJudgement at = judge_dispatches(d.device(), "at", series({100, 3, 3, 3, 2, 3, 3, 3}, 3'000, kCalibrated));
  EXPECT_FALSE(at.failed());
  EXPECT_TRUE(at.calibration_findings.empty());
}

// Over an even number of judged executions the median is the mean of the two middle intervals, compared in picoseconds:
// four at 2 ns and four at 3 ns have a median of 2.5 ns, which a bound of 2,500 ps holds and 2,499 does not.
TEST(DispatchTiming, AnEvenCountsMedianIsTheMeanOfItsMiddleTwo) {
  Device d;
  const std::vector<std::uint64_t> ns = {100, 3, 2, 3, 2, 3, 2, 3, 2};
  const DispatchJudgement at = judge_dispatches(d.device(), "at", series(ns, 2'500, kCalibrated));
  EXPECT_EQ(at.error, "");
  EXPECT_FALSE(at.failed());
  ASSERT_EQ(at.dispatches.size(), 1u);
  EXPECT_EQ(at.dispatches[0].median_ps, std::optional<std::uint64_t>(2'500));
  EXPECT_EQ(median_of_ns({3, 2, 3, 2, 3, 2, 3, 2}), 2'500u);
  EXPECT_EQ(judge_dispatches(d.device(), "under", series(ns, 2'499, kCalibrated)).calibration_findings.size(), 1u);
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
    other.measured_ns = 4;  // above its 3 ns estimate: a finding for chunk 1 alone
    if (e % 2) two[e].insert(two[e].begin(), other);
    else two[e].push_back(other);
  }
  const DispatchJudgement j = judge_dispatches(d.device(), "keys", two);
  EXPECT_EQ(j.error, "");
  ASSERT_EQ(j.dispatches.size(), 2u);
  ASSERT_EQ(j.calibration_findings.size(), 1u);
  EXPECT_NE(j.calibration_findings[0].find("chunk 1"), std::string::npos) << j.calibration_findings[0];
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


// ---- (b) for a call of n > 1 recorded dispatches, bracketed whole ---------------------------------------------------

/// One call of two recorded dispatches over the executions, its whole bracket measured `ns`, against a 3 ns bound.
std::vector<std::vector<DispatchTime>> call_of_two(std::vector<std::uint64_t> ns) {
  std::vector<std::vector<DispatchTime>> out = series(std::move(ns), 0, kProvisional, 3'000);
  for (std::vector<DispatchTime>& e : out) e[0].recorded = 2;
  return out;
}

// The whole call at or under the bound passes: each of its dispatches is under it.
TEST(DispatchTiming, AWholeCallOfTwoUnderTheBoundPasses) {
  Device d;
  const DispatchJudgement j = judge_dispatches(d.device(), "under", call_of_two({9, 3, 3, 3, 2, 3, 3, 3}));
  EXPECT_EQ(j.error, "");
  EXPECT_FALSE(j.failed());
}

// Over the bound with no per-dispatch intervals supplied, the call fails, with that reason, its figure and n.
TEST(DispatchTiming, AWholeCallOfTwoOverTheBoundWithNothingSuppliedFails) {
  Device d;
  const DispatchJudgement j = judge_dispatches(d.device(), "over", call_of_two({9, 5, 5, 5, 5, 5, 5, 5}));
  ASSERT_EQ(j.bound_failures.size(), 1u);
  EXPECT_NE(j.bound_failures[0].find("whole call of 2 dispatches over the bound, no per-dispatch intervals supplied"),
            std::string::npos)
      << j.bound_failures[0];
  EXPECT_NE(j.bound_failures[0].find("median 5 ns"), std::string::npos) << j.bound_failures[0];
}

// Over the bound with supplied intervals both under it, the call passes; one of them over it fails on that interval.
TEST(DispatchTiming, AWholeCallOverTheBoundIsJudgedOnItsSuppliedIntervals) {
  Device d;
  const std::vector<std::vector<DispatchTime>> x = call_of_two({9, 5, 5, 5, 5, 5, 5, 5});
  const DispatchKey key = x[0][0].key;
  const DispatchJudgement under = judge_dispatches(d.device(), "under", x, DispatchIntervals{{key, {2, 3}}});
  EXPECT_FALSE(under.failed()) << (under.bound_failures.empty() ? "" : under.bound_failures[0]);
  const DispatchJudgement over = judge_dispatches(d.device(), "over", x, DispatchIntervals{{key, {2, 4}}});
  ASSERT_EQ(over.bound_failures.size(), 1u);
  EXPECT_NE(over.bound_failures[0].find("dispatch 1 of 2: interval 4 ns above the bound"), std::string::npos)
      << over.bound_failures[0];
}

// Supplied intervals that number other than the call's recorded n are not used: the call is judged as if none were
// supplied, and the reason names the mismatch.
TEST(DispatchTiming, IntervalsNumberingOtherThanTheRecordedCountAreNotUsed) {
  Device d;
  const std::vector<std::vector<DispatchTime>> x = call_of_two({9, 5, 5, 5, 5, 5, 5, 5});
  const DispatchJudgement j = judge_dispatches(d.device(), "one", x, DispatchIntervals{{x[0][0].key, {2}}});
  ASSERT_EQ(j.bound_failures.size(), 1u);
  EXPECT_NE(j.bound_failures[0].find("1 intervals supplied for 2 recorded dispatches"), std::string::npos)
      << j.bound_failures[0];
}

// A call whose recorded count differs between judged executions is refused by name before any interval is used:
// otherwise the first execution's 2 would let two supplied intervals pass an over-bound median of 3-dispatch calls.
TEST(DispatchTiming, ARecordedCountChangingAcrossExecutionsIsRefused) {
  Device d;
  std::vector<std::vector<DispatchTime>> x = call_of_two({9, 5, 5, 5, 5, 5, 5, 5});
  for (std::size_t e = 2; e < x.size(); ++e) x[e][0].recorded = 3;
  const DispatchJudgement j = judge_dispatches(d.device(), "shifting", x, DispatchIntervals{{x[0][0].key, {2, 3}}});
  EXPECT_NE(j.error.find("recorded dispatches change across the judged executions (2 in execution 1, 3 in execution 2)"),
            std::string::npos)
      << j.error;
  EXPECT_TRUE(j.dispatches.empty());
}

// ---- (a) on runs: judge_runs ----------------------------------------------------------------------------------

/// One run of `chunks` chunks over kTimingWarmups + kTimingRepeats executions, its bracket measured `run_ns` and its
/// unit's empty bracket `empty_ns` (none: unanswered) in each, its chunks' estimates summing to `estimate_ps`.
std::vector<std::vector<RunTime>> run_series(const std::vector<std::uint64_t>& run_ns,
                                             const std::vector<std::optional<std::uint64_t>>& empty_ns,
                                             std::uint64_t estimate_ps, bool calibrated, std::uint32_t chunks = 1) {
  std::vector<std::vector<RunTime>> out;
  for (std::size_t e = 0; e < run_ns.size(); ++e) {
    RunTime empty;
    empty.empty = true;
    empty.label = "empty bracket";
    empty.measured_ns = e < empty_ns.size() ? empty_ns[e] : std::nullopt;
    RunTime r;
    r.node = 1;
    r.label = "g.run.filter#1";
    r.chunks = chunks;
    r.estimate_ps = estimate_ps;
    r.estimated = true;
    r.calibrated = calibrated;
    r.measured_ns = run_ns[e];
    out.push_back({empty, r});
  }
  return out;
}
std::vector<std::optional<std::uint64_t>> empties(std::uint64_t ns) {
  return std::vector<std::optional<std::uint64_t>>(kTimingWarmups + kTimingRepeats, ns);
}

// A Calibrated run whose median, less the bracket constant, is above its chunks' summed estimate fails (no margin); a
// Provisional run there is a calibration finding, printed, and fails nothing.
TEST(RunTiming, ACalibratedRunOverItsSumFailsAndAProvisionalOneIsOnlyPrinted) {
  Device d;
  const std::vector<std::uint64_t> ns = {90, 30, 31, 30, 30, 29, 30, 30};
  const RunJudgeOptions b{5};
  const RunJudgement over = judge_runs(d.device(), "over", run_series(ns, empties(5), 24'000, true, 4), RunGranularity::Node, b);
  EXPECT_EQ(over.error, "");
  EXPECT_TRUE(over.judged);
  ASSERT_EQ(over.runs.size(), 1u);
  EXPECT_EQ(over.runs[0].median_ps, std::optional<std::uint64_t>(30'000));
  EXPECT_EQ(over.runs[0].subtracted_ps, 5'000u);
  ASSERT_EQ(over.envelope_failures.size(), 1u) << "25 ns against 24 ns";
  EXPECT_NE(over.envelope_failures[0].find("g.run.filter#1"), std::string::npos) << over.envelope_failures[0];
  EXPECT_TRUE(over.failed());
  const RunJudgement at = judge_runs(d.device(), "at", run_series(ns, empties(5), 25'000, true, 4), RunGranularity::Node, b);
  EXPECT_FALSE(at.failed()) << "25 ns against 25 ns: no margin, and at the sum it passes";
  const RunJudgement prov = judge_runs(d.device(), "prov", run_series(ns, empties(5), 24'000, false, 4), RunGranularity::Node, b);
  EXPECT_FALSE(prov.failed());
  ASSERT_EQ(prov.calibration_findings.size(), 1u);
  EXPECT_NE(prov.calibration_findings[0].find("provisional"), std::string::npos) << prov.calibration_findings[0];
}

// An honest one-chunk row: 24 ns measured around a kernel the row prices at 20, with a 5 ns empty bracket. Compared
// whole it fails; with the bracket constant subtracted it passes.
TEST(RunTiming, AnHonestOneChunkRowFailsWithoutTheSubtractionAndPassesWithIt) {
  Device d;
  const std::vector<std::uint64_t> ns = {60, 24, 24, 24, 24, 24, 24, 24};
  const RunJudgement with = judge_runs(d.device(), "with", run_series(ns, empties(5), 20'000, true), RunGranularity::Node,
                                       RunJudgeOptions{5});
  EXPECT_FALSE(with.failed()) << (with.envelope_failures.empty() ? "" : with.envelope_failures[0]);
  ASSERT_EQ(with.runs.size(), 1u);
  EXPECT_TRUE(with.runs[0].verdict);
  const RunJudgement without = judge_runs(d.device(), "without", run_series(ns, empties(5), 20'000, true),
                                          RunGranularity::Node, RunJudgeOptions{0});
  EXPECT_TRUE(without.failed());
  EXPECT_TRUE(run_over_estimate(24'000, 0, 20'000));
  EXPECT_FALSE(run_over_estimate(24'000, 5'000, 20'000));
  EXPECT_FALSE(run_over_estimate(4'000, 5'000, 0)) << "a subtraction past the median leaves 0";
}

// A run whose chunks, summed estimate or calibrated status differ between judged executions is refused by name, not
// judged on the first execution's figures against the others' times.
TEST(RunTiming, ARunThatChangesAcrossExecutionsIsRefused) {
  Device d;
  for (const std::string what : {"chunks", "estimated sum", "calibrated"}) {
    std::vector<std::vector<RunTime>> x = run_series({60, 30, 30, 30, 30, 30, 30, 30}, empties(5), 24'000, true, 4);
    RunTime& r = x[5][1];
    if (what == "chunks") r.chunks = 5;
    else if (what == "estimated sum") r.estimate_ps = 40'000;
    else r.calibrated = false;
    const RunJudgement j = judge_runs(d.device(), "shifting", x, RunGranularity::Node, RunJudgeOptions{5});
    EXPECT_NE(j.error.find("changes across the judged executions"), std::string::npos) << what << ": " << j.error;
    EXPECT_NE(j.error.find(what), std::string::npos) << j.error;
    EXPECT_TRUE(j.runs.empty()) << what;
  }
}

// The empty bracket unanswered in one judged execution: that execution set gives no verdict, by name, and fails nothing.
TEST(RunTiming, AnUnansweredEmptyBracketGivesNoVerdict) {
  Device d;
  std::vector<std::optional<std::uint64_t>> e = empties(5);
  e[3].reset();
  const RunJudgement j = judge_runs(d.device(), "dark", run_series({60, 90, 90, 90, 90, 90, 90, 90}, e, 20'000, true),
                                    RunGranularity::Node, RunJudgeOptions{5});
  EXPECT_EQ(j.error, "");
  EXPECT_FALSE(j.failed());
  ASSERT_EQ(j.runs.size(), 1u);
  EXPECT_FALSE(j.runs[0].verdict);
  ASSERT_EQ(j.no_verdicts.size(), 1u);
  EXPECT_NE(j.no_verdicts[0].find("empty bracket"), std::string::npos) << j.no_verdicts[0];
  EXPECT_NE(j.no_verdicts[0].find("not answered"), std::string::npos) << j.no_verdicts[0];
}

// No B, no verdict: a Calibrated run is never compared with an uncapped sitting median subtracted.
TEST(RunTiming, ACalibratedRunWithoutBGivesNoVerdict) {
  Device d;
  const RunJudgement j = judge_runs(d.device(), "nob", run_series({60, 90, 90, 90, 90, 90, 90, 90}, empties(5), 20'000, true));
  EXPECT_FALSE(j.failed());
  ASSERT_EQ(j.no_verdicts.size(), 1u);
  EXPECT_NE(j.no_verdicts[0].find("a Calibrated run with no calibrated bracket: B not supplied"), std::string::npos)
      << j.no_verdicts[0];
}

// The judge subtracts its sitting's empty median capped at the calibration's B, never more: 26 ns measured, an 8 ns
// empty bracket, B 5 ns, a 20 ns sum: 21 against 20 fails (uncapped, 18 would pass). Both figures are printed.
TEST(RunTiming, TheSubtractionIsCappedAtTheCalibratedB) {
  Device d;
  const RunJudgement j = judge_runs(d.device(), "cap", run_series({60, 26, 26, 26, 26, 26, 26, 26}, empties(8), 20'000, true),
                                    RunGranularity::Node, RunJudgeOptions{5});
  ASSERT_EQ(j.runs.size(), 1u);
  EXPECT_EQ(j.runs[0].subtracted_ps, 5'000u);
  EXPECT_EQ(j.runs[0].empty_median_ps, std::optional<std::uint64_t>(8'000));
  EXPECT_TRUE(j.failed());
  std::string all;
  for (const std::string& l : j.lines) all += l + "\n";
  EXPECT_NE(all.find("empty bracket 8 ns"), std::string::npos) << all;
  EXPECT_NE(all.find("B 5 ns"), std::string::npos) << all;
}

// Under validation nothing is judged, and the first line says so, as for the dispatches.
TEST(RunTiming, UnderValidationNothingIsJudged) {
  Device d;
  d.w.td->setValidationState({true, true, "the trace device, told so"});
  const RunJudgement j = judge_runs(d.device(), "validated", run_series({60, 90, 90, 90, 90, 90, 90, 90}, empties(5), 1'000, true),
                                    RunGranularity::Node, RunJudgeOptions{5});
  d.w.td->setValidationState({});
  EXPECT_FALSE(j.judged);
  EXPECT_FALSE(j.failed());
  ASSERT_FALSE(j.lines.empty());
  EXPECT_NE(j.lines[0].find("not judged: the device validates"), std::string::npos) << j.lines[0];
}

// A run with a chunk priced outside its Calibrated Cost's swept ranges is no Calibrated run (run_times reads the
// chunks' PassSite status): over its sum it is printed with the reason and gets no (a) verdict.
TEST(RunTiming, AnOutsideChunksRunGetsNoVerdict) {
  Device d;
  std::vector<std::vector<RunTime>> x = run_series({90, 30, 30, 30, 30, 30, 30, 30}, empties(5), 1'000, false, 4);
  const std::string why = "outside the row's swept range: taps 239616000 a chunk, swept 320 to 170035200";
  for (std::vector<RunTime>& e : x) e[1].outside = why;
  const RunJudgement j = judge_runs(d.device(), "outside", x, RunGranularity::Node, RunJudgeOptions{5});
  EXPECT_EQ(j.error, "");
  EXPECT_TRUE(j.judged);
  EXPECT_FALSE(j.failed());
  ASSERT_EQ(j.runs.size(), 1u);
  EXPECT_FALSE(j.runs[0].verdict);
  std::string all;
  for (const std::string& l : j.lines) all += l + "\n";
  EXPECT_NE(all.find("(" + why + "): provisional (printed)"), std::string::npos)
      << all;
}

// A Calibrated run of more dispatches than its Costs' swept run range gets no (a) verdict, by name, with its median and
// estimate side by side; at the range's maximum it is judged.
TEST(RunTiming, ARunPastItsSweptDispatchesGetsNoVerdict) {
  Device d;
  const auto with = [](std::uint64_t dispatches) {
    std::vector<std::vector<RunTime>> x = run_series({90, 30, 30, 30, 30, 30, 30, 30}, empties(5), 1'000, true, 4);
    for (std::vector<RunTime>& e : x) e[1].dispatches = dispatches, e[1].swept_run = Cost::RunRange{1, 36};
    return x;
  };
  const RunJudgement past = judge_runs(d.device(), "past", with(37), RunGranularity::Node, RunJudgeOptions{5});
  EXPECT_FALSE(past.failed());
  ASSERT_EQ(past.no_verdicts.size(), 1u);
  EXPECT_NE(past.no_verdicts[0].find("median 30 ns"), std::string::npos) << past.no_verdicts[0];
  EXPECT_NE(past.no_verdicts[0].find("estimated sum 1 ns"), std::string::npos) << past.no_verdicts[0];
  EXPECT_NE(past.no_verdicts[0].find("(outside the row's swept range (dispatches a run): 37 dispatches, swept 1 to 36)"),
            std::string::npos)
      << past.no_verdicts[0];
  EXPECT_NE(past.no_verdicts[0].find(": no verdict: outside the row's swept range (dispatches a run)"), std::string::npos)
      << past.no_verdicts[0];
  const RunJudgement at = judge_runs(d.device(), "at", with(36), RunGranularity::Node, RunJudgeOptions{5});
  EXPECT_TRUE(at.failed()) << "36 dispatches is inside: judged, and 30 ns less 5 ns is above 1 ns";
}

// A run past both limits (a chunk outside its swept ranges, and more dispatches than the swept run range) prints both
// reasons beside its median and estimate, and gets no verdict; validated, the same line says so and nothing is judged.
TEST(RunTiming, ARunPastBothLimitsPrintsBothReasons) {
  Device d;
  const std::string chunk = "outside the row's swept range: taps 239616000 a chunk, swept 320 to 170035200";
  const std::string run = "outside the row's swept range (dispatches a run): 37 dispatches, swept 1 to 36";
  std::vector<std::vector<RunTime>> x = run_series({90, 30, 30, 30, 30, 30, 30, 30}, empties(5), 1'000, false, 37);
  for (std::vector<RunTime>& e : x) e[1].outside = chunk, e[1].dispatches = 37, e[1].swept_run = Cost::RunRange{1, 36};
  for (const bool validated : {false, true}) {
    if (validated) d.w.td->setValidationState({true, true, "the trace device, told so"});
    const RunJudgement j = judge_runs(d.device(), "both", x, RunGranularity::Node, RunJudgeOptions{5});
    d.w.td->setValidationState({});
    EXPECT_EQ(j.judged, !validated);
    EXPECT_FALSE(j.failed());
    ASSERT_EQ(j.runs.size(), 1u);
    EXPECT_FALSE(j.runs[0].verdict);
    std::string all;
    for (const std::string& l : j.lines) all += l + "\n";
    EXPECT_NE(all.find("median 30 ns"), std::string::npos) << all;
    EXPECT_NE(all.find("estimated sum 1 ns"), std::string::npos) << all;
    EXPECT_NE(all.find("(" + chunk + ") (" + run + ")"), std::string::npos) << all;
    EXPECT_NE(all.find(validated ? ": not judged (validation)" : ": provisional (printed)"), std::string::npos) << all;
  }
}

// graph-cost's banner says (a) is print-only, by its reason, even where no run is Calibrated; graph-check's keeps
// "fails (a)".
TEST(RunTiming, GraphCostsBannerSaysAIsPrintOnly) {
  Device d;
  const std::vector<std::vector<RunTime>> x = run_series({90, 30, 30, 30, 30, 30, 30, 30}, empties(5), 1'000, false, 4);
  RunJudgeOptions cost{5};
  cost.print_only = "graph-cost: an unguarded job";
  const RunJudgement printed = judge_runs(d.device(), "cost", x, RunGranularity::Node, cost);
  ASSERT_FALSE(printed.lines.empty());
  EXPECT_NE(printed.lines[0].find("(a) print-only (graph-cost: an unguarded job)"), std::string::npos) << printed.lines[0];
  EXPECT_EQ(printed.lines[0].find("fails (a)"), std::string::npos) << printed.lines[0];
  const RunJudgement checked = judge_runs(d.device(), "check", x, RunGranularity::Node, RunJudgeOptions{5});
  EXPECT_NE(checked.lines[0].find("fails (a) above its chunks' summed estimate"), std::string::npos) << checked.lines[0];
}

// A run of clamped chunks stays Calibrated: run_times reads t.tint's Calibrated row (1 us and 1 ns a row, swept 100 to
// 200 rows) at its 64 rows, carries the clamp, and judge_runs gives it an (a) verdict with the clamp printed.
TEST(RunTiming, AClampedRunIsCalibratedAndJudged) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("tint", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute),
                        use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
      Cost c{1'000'000, 1'000, {}};
      c.provenance = Cost::Provenance::Calibrated;
      c.swept = {{"fixed", 1, 1}, {"unit", 100, 200}};
      c.swept_run = Cost::RunRange{1, 36};
      c.provisional = Cost::Terms{1'000'000, 1'000'000, {}};
      f.passes[0].cost = c;
      return f;
    });
    i.exec.regional = true;
    return i;
  };
  World w(false, gpu::DeviceClass::AppleTile, o);
  const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}});
  const ResolvedPreset pr = w.preset({{"timed", 1}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Keep);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.empty_bracket = true;
  Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  Runner run{*w.td};
  std::string e;
  ASSERT_FALSE(run.run(*in.instance, ctx, &e).empty()) << e;
  const RunTimes t = run_times(w.td->device(), *in.instance, std::uint32_t(in.instance->units.size() - 1),
                               *run.recordings.back(), "clamped");
  run.release();
  ASSERT_EQ(t.error, "");
  const RunTime* tint = nullptr;
  RunTime empty;
  for (const RunTime& r : t.runs) {
    if (r.empty) empty = r;
    else if (r.implementation == "t.tint") tint = &r;
  }
  ASSERT_TRUE(tint);
  EXPECT_TRUE(tint->calibrated);
  EXPECT_EQ(tint->outside, "");
  EXPECT_EQ(tint->clamped, "clamped: unit 64 units a chunk up to 100");
  std::vector<std::vector<RunTime>> x;
  for (std::uint64_t ns : {90, 30, 30, 30, 30, 30, 30, 30}) {
    RunTime r = *tint, z = empty;
    r.measured_ns = ns;
    z.measured_ns = 5;
    x.push_back({z, r});
  }
  const RunJudgement j = judge_runs(w.td->device(), "clamped", x, RunGranularity::Node, RunJudgeOptions{5});
  EXPECT_EQ(j.error, "");
  ASSERT_EQ(j.runs.size(), 1u);
  EXPECT_TRUE(j.runs[0].verdict) << "a clamped run is judged";
  std::string all;
  for (const std::string& l : j.lines) all += l + "\n";
  EXPECT_NE(all.find("(clamped: unit 64 units a chunk up to 100): pass"), std::string::npos) << all;
}

// Where its chunks' counts were not recorded, run_times charges each chunk its stated count (Executable::
// chunk_dispatches; PassSite::stated), not the declared maximum: t.tint replaced by a regional pass of 1 us and 1 us a
// row declaring 3 dispatches a chunk, whose first rectangle states 1 and every later one 2 (its record call makes as
// many), cut under 20 us into rectangles of 19, 19, 19 and 7 rows. Its run, bracketed alone, counts 1 + 2 + 2 + 2
// dispatches, charges the fixed column that many, and sums estimates at the stated counts; counted, the same.
TEST(RunTiming, AnUncountedRunChargesEachChunksStatedCount) {
  ExecOptions o;
  o.replace = [](const std::string& kind) -> std::optional<Implementation> {
    if (kind != "t.tint") return std::nullopt;
    Implementation i = impl("t.tint", "t.tint", "", {"t.rgba16", "", {}}, [](std::span<const NodeShape>, const PlanContext&) {
      Fragment f;
      f.passes = {pass("tint", gpu::PassKind::Compute,
                       {use(SlotRef::input(0), gpu::Access::Read, gpu::kStageCompute),
                        use(SlotRef::output(), gpu::Access::Write, gpu::kStageCompute)})};
      Cost c{1'000'000, 1'000'000, {}};
      c.dispatches = 3;
      f.passes[0].cost = c;
      return f;
    });
    i.exec.regional = true;
    i.exec.record = [](RecordContext& c) {
      gpu::PassEncoder* e = c.open();
      if (!e) return;
      for (std::uint32_t k = 0; k < (c.region.y == 0 ? 1u : 2u); ++k) e->dispatch(c.pipelines[0], nullptr, 0, 1);
      e->end();
    };
    i.exec.chunk_dispatches = [](const ChunkQuery& q) -> std::optional<std::uint32_t> {
      return q.pass == 0 ? std::optional<std::uint32_t>(q.begin == 0 ? 1 : 2) : std::nullopt;
    };
    return i;
  };
  for (const bool counted : {false, true}) {
    SCOPED_TRACE(counted ? "counted" : "not counted");
    World w(false, gpu::DeviceClass::VulkanCore, o);
    const Graph g = chain(*w.snapshot(), {{"t.tint", tint(0.1f)}});
    const ResolvedPreset pr = w.preset({{"band_bytes", 0}, {"dispatch_ns", 20'000}});
    const Planned p = plan_of(g, pr, w.r);
    ASSERT_TRUE(p.plan) << p.error;
    FixedResolver res(w.td->device(), Answer::Keep);
    InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
    ctx.time_each_pass = true;
    std::map<std::uint32_t, std::vector<std::uint32_t>> recorded;  // per unit, per pass
    ctx.count_dispatches = counted;
    if (counted)
      ctx.recorded_dispatches = [&](std::uint32_t unit, std::uint32_t pass, std::uint64_t n) {
        std::vector<std::uint32_t>& v = recorded[unit];
        if (v.size() <= pass) v.resize(pass + 1, 0);
        v[pass] = std::uint32_t(n);
      };
    Instantiated in = instantiate(ctx);
    ASSERT_TRUE(in.instance) << in.error;
    Runner run{*w.td};
    std::string e;
    ASSERT_FALSE(run.run(*in.instance, ctx, &e).empty()) << e;
    const std::uint32_t last = std::uint32_t(in.instance->units.size() - 1);
    const RunTimes t = run_times(w.td->device(), *in.instance, last, *run.recordings.back(), "stated",
                                 RunGranularity::Pass, counted ? &recorded[last] : nullptr);
    run.release();
    ASSERT_EQ(t.error, "");
    const RunTime* tint = nullptr;
    for (const RunTime& r : t.runs)
      if (r.implementation == "t.tint") tint = &r;
    ASSERT_TRUE(tint) << in.instance->print();
    EXPECT_EQ(tint->chunks, 4u) << in.instance->print();
    EXPECT_EQ(tint->recorded, counted);
    EXPECT_EQ(tint->dispatches, 7u);
    EXPECT_EQ(tint->declared_dispatches, 3u);
    ASSERT_FALSE(tint->columns.empty());
    EXPECT_EQ(tint->columns[0], (std::pair<std::string, std::uint64_t>{"fixed", 7}));
    EXPECT_EQ(tint->estimate_ps, 7 * 1'000'000ull + 64 * 1'000'000ull);
  }
}

// graph-cost's placement (RunJudgeOptions::print_only): unvalidated, (a) is printed by name and fails nothing, a run
// over its calibrated sum included; graph-check's (none) fails the same run.
TEST(RunTiming, UnderGraphCostAnUnvalidatedAIsPrintedAndFailsNothing) {
  Device d;
  const std::vector<std::vector<RunTime>> x = run_series({90, 30, 30, 30, 30, 30, 30, 30}, empties(5), 1'000, true, 4);
  RunJudgeOptions cost{5};
  cost.print_only = "graph-cost: an unguarded job";
  const RunJudgement printed = judge_runs(d.device(), "cost", x, RunGranularity::Node, cost);
  EXPECT_TRUE(printed.judged);
  EXPECT_FALSE(printed.failed());
  EXPECT_TRUE(printed.envelope_failures.empty());
  ASSERT_EQ(printed.print_only.size(), 1u);
  EXPECT_NE(printed.print_only[0].find(
                "(a) print-only (graph-cost: an unguarded job): corrected median above its calibrated sum"),
            std::string::npos)
      << printed.print_only[0];
  EXPECT_FALSE(printed.runs[0].verdict);
  EXPECT_TRUE(judge_runs(d.device(), "check", x, RunGranularity::Node, RunJudgeOptions{5}).failed());
}

// The device-read validation rule is the same in both placements: validated, nothing is judged or printed as (a).
TEST(RunTiming, UnderValidationNeitherPlacementJudges) {
  Device d;
  const std::vector<std::vector<RunTime>> x = run_series({60, 90, 90, 90, 90, 90, 90, 90}, empties(5), 1'000, true);
  RunJudgeOptions cost{5};
  cost.print_only = "graph-cost: an unguarded job";
  d.w.td->setValidationState({true, true, "the trace device, told so"});
  for (const RunJudgeOptions& o : {RunJudgeOptions{5}, cost}) {
    const RunJudgement j = judge_runs(d.device(), "validated", x, RunGranularity::Node, o);
    EXPECT_FALSE(j.judged);
    EXPECT_FALSE(j.failed());
    EXPECT_TRUE(j.print_only.empty());
    ASSERT_FALSE(j.lines.empty());
    EXPECT_NE(j.lines[0].find("not judged: the device validates"), std::string::npos) << j.lines[0];
  }
  d.w.td->setValidationState({});
}

// run_times on the trace device (a stamp answers its pass index, so a bracket measures the passes it spans plus one):
// under `timed` with the empty bracket, each node's dispatches in one bracket, the empty one first, measuring 1 ns.
// The 12-commit cap counts stamps alone here, since every pass lies inside a bracket.
TEST(RunTiming, RunTimesReadsEachNodesBracketAndTheEmptyOne) {
  Ran r(false, false, [](InstanceContext& c) { c.empty_bracket = true; }, {{"timed", 1}});
  ASSERT_TRUE(r.in.instance);
  EXPECT_EQ(r.unit().empty_bracket, 0);
  const RunTimes t = run_times(r.device(), *r.in.instance, r.last(), r.recording(), "chain", RunGranularity::Node);
  EXPECT_EQ(t.error, "");
  ASSERT_GE(t.runs.size(), 4u) << "the empty bracket, t.fill, t.blur, t.encode";
  EXPECT_TRUE(t.runs[0].empty);
  EXPECT_EQ(t.runs[0].measured_ns, std::optional<std::uint64_t>(1));
  for (std::size_t k = 1; k < t.runs.size(); ++k) {
    EXPECT_FALSE(t.runs[k].empty);
    EXPECT_EQ(t.runs[k].pass, RunTime::kNone);
    EXPECT_EQ(t.runs[k].chunks, 1u) << t.runs[k].label;
    ASSERT_TRUE(t.runs[k].measured_ns) << t.runs[k].label;
    EXPECT_GE(*t.runs[k].measured_ns, 2u) << t.runs[k].label << ": its dispatch, and any copy or hand-off of its node";
  }
  ASSERT_EQ(t.commits.size(), 1u);
  EXPECT_EQ(t.commits[0], std::uint32_t(2 * t.runs.size())) << "every pass is inside a bracket: the stamps alone";
}

// More than kCalibrationMaxCommits commits in a submission is refused by name, nothing read: 7 nodes under `timed`
// with the empty bracket make 16 stamps.
TEST(RunTiming, MoreThanTwelveCommitsIsRefused) {
  Ran r(false, false, [](InstanceContext& c) { c.empty_bracket = true; }, {{"timed", 1}}, 5);
  ASSERT_TRUE(r.in.instance);
  const RunTimes t = run_times(r.device(), *r.in.instance, r.last(), r.recording(), "long", RunGranularity::Node);
  EXPECT_NE(t.error.find("16 commits"), std::string::npos) << t.error;
  EXPECT_NE(t.error.find("kCalibrationMaxCommits"), std::string::npos) << t.error;
  EXPECT_TRUE(t.runs.empty());
}

// A unit InstanceContext::bracket_only leaves out whole (a producer, where only the frame's t.offset is chosen) yields
// its empty pair alone, no error; the frame unit's run is read beside its own empty pair.
TEST(RunTiming, AUnitBracketOnlyLeavesOutWholeYieldsItsEmptyPairAlone) {
  World w;
  const ResolvedPreset pr = w.preset({{"timed", 1}});
  const Graph g = chain(*w.snapshot(), {{"t.pool_shared", seed(1)}, {"t.offset", amount(0.5f)}});
  const Planned p = plan_of(g, pr, w.r);
  ASSERT_TRUE(p.plan) << p.error;
  FixedResolver res(w.td->device(), Answer::Publish);
  InstanceContext ctx = w.context(g, p.canonical, *p.plan, pr, res);
  ctx.empty_bracket = true;
  ctx.bracket_only = [](const Work& k) {  // the frame's work: t.offset, fused with t.encode
    return std::any_of(k.nodes.begin(), k.nodes.end(), [](const Node* x) { return x->kind->id == "t.offset"; });
  };
  const Instantiated in = instantiate(ctx);
  ASSERT_TRUE(in.instance) << in.error;
  ASSERT_EQ(in.instance->units.size(), 2u);
  Runner run(*w.td);
  std::string e;
  const std::vector<UnitOutcome> out = run.run(*in.instance, ctx, &e);
  ASSERT_EQ(out.size(), 2u) << e;
  const RunTimes producer = run_times(w.td->device(), *in.instance, 0, *run.recordings[0], "producer");
  EXPECT_EQ(producer.error, "");
  ASSERT_EQ(producer.runs.size(), 1u);
  EXPECT_TRUE(producer.runs[0].empty);
  const RunTimes frame = run_times(w.td->device(), *in.instance, 1, *run.recordings[1], "frame");
  EXPECT_EQ(frame.error, "");
  ASSERT_EQ(frame.runs.size(), 2u);
  EXPECT_TRUE(frame.runs[0].empty);
  EXPECT_FALSE(frame.runs[1].empty);
  run.release();
}

// The empty pair alone (empty_bracket, but neither `timed` nor time_each_pass) is no bracket of work: the instance
// holds none, so no unit counts as left out by bracket_only, and it is refused as unbracketed.
TEST(RunTiming, EmptyPairsAloneAreRefusedAsNoBracket) {
  Ran r(false, false, [](InstanceContext& c) { c.empty_bracket = true; });
  ASSERT_TRUE(r.in.instance);
  EXPECT_EQ(r.unit().empty_bracket, 0);
  const RunTimes t = run_times(r.device(), *r.in.instance, r.last(), r.recording(), "empties");
  EXPECT_NE(t.error.find("no bracket"), std::string::npos) << t.error;
  EXPECT_TRUE(t.runs.empty());
}

// A dispatch outside every bracket (an instance with neither `timed` nor time_each_pass) is refused by name.
TEST(RunTiming, AnUnbracketedDispatchIsRefused) {
  Ran plain(false);
  ASSERT_TRUE(plain.in.instance);
  const RunTimes t = run_times(plain.device(), *plain.in.instance, plain.last(), plain.recording(), "plain");
  EXPECT_NE(t.error.find("no bracket"), std::string::npos) << t.error;
  EXPECT_TRUE(t.runs.empty());
}

}  // namespace
}  // namespace palladion::graph::check
