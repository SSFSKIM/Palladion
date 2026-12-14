// Case (f)'s rule, one dispatch at a time (palladion/graph/check/dispatch_timing.h), on the trace device's timestamps:
// the trace device answers a Timestamp pass with its serial and pass index, so a dispatch bracketed on its own measures
// 2 ns, and an estimate is checked against that. The GPU proof is graph-check's TimestampsAgainstEstimates.
#include "palladion/graph/check/dispatch_timing.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "../tests/support.h"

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
  const DispatchTimes t = dispatch_times(r.device(), r.unit(), r.recording(), "chain");
  EXPECT_TRUE(t.timestamps);
  EXPECT_EQ(t.error, "");
  EXPECT_TRUE(t.failures.empty()) << t.failures[0];
  ASSERT_EQ(t.dispatches.size(), dispatches_of(r.unit()));
  ASSERT_GE(t.dispatches.size(), 3u) << "t.fill, t.blur and t.encode";
  EXPECT_EQ(t.lines.size(), t.dispatches.size());
  std::size_t estimated = 0;
  for (const DispatchTime& d : t.dispatches) {
    EXPECT_EQ(d.measured_ns, std::optional<std::uint64_t>(2)) << d.label << ": its two stamps, two passes apart";
    EXPECT_FALSE(d.underestimate) << d.label;
    estimated += d.estimate_ps.has_value();
    EXPECT_EQ(d.label, r.unit().labels.passes[d.pass]);
  }
  EXPECT_EQ(t.compared, estimated);
  EXPECT_GT(t.compared, 0u);
  // The blur's estimate is the placeholder's, 10 us and 0.5 ns a texel at 64 by 64.
  const DispatchTimes blur =
      dispatch_times(r.device(), r.unit(), r.recording(), "blur", [&](const PassSite& s) { return r.kind(s) == "t.blur"; });
  ASSERT_EQ(blur.dispatches.size(), 1u);
  EXPECT_EQ(blur.dispatches[0].estimate_ps, std::optional<std::uint64_t>(10'000'000 + 64 * 64 * 500));
  EXPECT_EQ(blur.compared, 1u);
  EXPECT_EQ(blur.lines.size(), 1u);
  EXPECT_EQ(blur.lines[0].rfind("blur ", 0), 0u) << blur.lines[0];
}

// The rule fails on an underestimate alone, one dispatch at a time: an estimate below the measured 2 ns fails and names
// the dispatch; one equal to it does not; a dispatch with no estimate is a line, never a failure.
TEST(DispatchTiming, OnlyAnUnderestimateFails) {
  Ran r(true);
  ASSERT_TRUE(r.in.instance);
  const auto blur_pass = [&]() -> std::size_t {
    for (std::size_t k = 0; k < r.unit().passes.size(); ++k)
      if (r.unit().passes[k].kind == PassSite::Kind::Work && r.kind(r.unit().passes[k]) == "t.blur") return k;
    return r.unit().passes.size();
  }();
  ASSERT_LT(blur_pass, r.unit().passes.size());
  for (const auto& [estimate, fails] : {std::pair{std::uint64_t(1'999), true}, std::pair{std::uint64_t(2'000), false}}) {
    Unit u = r.unit();
    u.passes[blur_pass].estimate_ps = estimate;
    const DispatchTimes t = dispatch_times(r.device(), u, r.recording(), "low");
    EXPECT_EQ(t.error, "");
    ASSERT_EQ(t.failures.size(), fails ? 1u : 0u) << estimate;
    if (fails) EXPECT_NE(t.failures[0].find(u.labels.passes[blur_pass]), std::string::npos) << t.failures[0];
    std::size_t under = 0;
    for (const DispatchTime& d : t.dispatches) under += d.underestimate;
    EXPECT_EQ(under, fails ? 1u : 0u);
  }
  Unit bare = r.unit();
  bare.passes[blur_pass].estimated = false;
  bare.passes[blur_pass].estimate_ps = 1;
  const DispatchTimes t = dispatch_times(r.device(), bare, r.recording(), "bare");
  EXPECT_TRUE(t.failures.empty());
  EXPECT_EQ(t.error, "");
  EXPECT_EQ(t.lines.size(), t.dispatches.size());
  EXPECT_EQ(t.compared, dispatch_times(r.device(), r.unit(), r.recording(), "all").compared - 1);
}

// A bracket the device did not answer (Vulkan answers 64 stamps a list) is counted apart from the failures, so a caller
// can fail its arm rather than compare the first dispatches alone; on the trace device, its stamps refused.
TEST(DispatchTiming, AnUnansweredBracketIsCountedApartFromTheFailures) {
  Ran r(true);
  ASSERT_TRUE(r.in.instance);
  const DispatchTimes answered = dispatch_times(r.device(), r.unit(), r.recording(), "answered");
  EXPECT_EQ(answered.unanswered, 0u);
  Ran refused(true, true);
  ASSERT_TRUE(refused.in.instance);
  const DispatchTimes t = dispatch_times(refused.device(), refused.unit(), refused.recording(), "refused");
  EXPECT_EQ(t.error, "");
  EXPECT_TRUE(t.failures.empty());
  EXPECT_EQ(t.compared, 0u);
  EXPECT_EQ(t.unanswered, t.dispatches.size());
  EXPECT_GE(t.unanswered, 3u);
}

// Without per-dispatch brackets nothing is compared silently: a kept dispatch with no bracket of its own is an error.
TEST(DispatchTiming, AnInstanceWithoutPerDispatchBracketsIsAnError) {
  Ran r(false);
  ASSERT_TRUE(r.in.instance);
  const DispatchTimes t = dispatch_times(r.device(), r.unit(), r.recording(), "plain");
  EXPECT_NE(t.error, "");
  EXPECT_EQ(t.compared, 0u);
  EXPECT_TRUE(t.failures.empty());
  // A filter that keeps nothing asks for no bracket.
  const DispatchTimes none = dispatch_times(r.device(), r.unit(), r.recording(), "none", [](const PassSite&) { return false; });
  EXPECT_EQ(none.error, "");
  EXPECT_TRUE(none.dispatches.empty());
}

}  // namespace
}  // namespace palladion::graph::check
