// graph-check's arms on the trace device (a CPU test, in unit and unit-sanitize): every arm's graphs plan,
// instantiate, pass L5, record (lists on threads), submit and complete on each class with no refusal and no error, and
// their structure holds (the fused forms taken, the splits and cuts, the roots read back), so the structure is proved
// before a GPU sees it. The trace device runs no kernel: bytes are graph-check's.
#include <gtest/gtest.h>
#include <gtest/gtest-spi.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <random>
#include <tuple>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>
#include <map>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include "frame_admit.h"
#include "arms.h"
#include "../../gpu/src/core.h"
#include "palladion/graph/check/keep_awake.h"
#include "evidence.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "exact.h"
#include "salt.h"
#include "calibrate_filter.h"
#include "chunk_runs.h"
#include "calibrate_filter_fit.h"
#include "palladion/graph/check/calibrate_io.h"
#include "stamp_gaps.h"
#include "palladion/gpu/trace.h"
#include "palladion/shaders/pld_graph_cost_salt_shaders.h"
#include "palladion/shaders/pld_graph_hw_shaders.h"
#include "palladion/shaders/pld_graph_probe_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"

namespace palladion::graph::check {
namespace {

class Trace : public ::testing::TestWithParam<gpu::DeviceClass> {
 protected:
  void SetUp() override {
    td_ = gpu::trace::TraceDevice::create(GetParam());
    std::string e;
    gpu::trace::TraceDevice* td = td_.get();
    auto x = make_exec(td->device(), false, [td] { td->completeAll(); }, &e);
    ASSERT_TRUE(x) << e;
    ex_ = std::move(*x);
  }
  void TearDown() override {
    EXPECT_EQ(td_->device().errorCount(), 0u);
    EXPECT_EQ(td_->badFrees(), 0u);
    EXPECT_EQ(td_->lifetimeViolations(), 0u) << td_->lastLifetimeViolation();
    ex_ = {};
  }
  std::unique_ptr<gpu::trace::TraceDevice> td_;
  Exec ex_;
};

// g.run.filter's declared estimate of one whole dispatch of `pixels` at `radius` (kinds.cpp, the row): on apple_tile
// the 18245 row rounds once to ps after summing fs; elsewhere the placeholder's 10 us and 500 ps a tap.
std::uint64_t declared_filter_ps(gpu::DeviceClass c, std::uint32_t radius, std::uint64_t pixels) {
  const std::uint64_t taps = filter_taps(radius);
  if (c == gpu::DeviceClass::AppleTile)
    return (4'972'639'227 + 20'977 * taps * pixels + 161'607 * pixels + 132'995'634 * taps + 999) / 1000;
  return 10'000'000 + 500 * taps * pixels;
}

// graph-cost's threaded warming creates the set from declarations of its own: they are exactly what Pipelines::warm
// makes (count, and the same modules and entries in the same order as the warmed set holds them), on each class.
TEST_P(Trace, WarmDeclarationsAreWhatWarmingMakes) {
  const std::vector<PipelineDecl> decls = warm_declarations(*world(), td_->device());
  ASSERT_EQ(decls.size(), ex_.pipelines->size());
  EXPECT_EQ(ex_.pipelines->created() + repeated_pipelines(*world(), td_->device()).size(), decls.size());
  std::vector<std::pair<const gpu::ShaderModule*, std::string>> warmed, declared;
  const auto add = [](auto& to, const std::vector<gpu::Pipeline*>& ps) {
    for (const gpu::Pipeline* p : ps) to.push_back({&p->module(), p->label()});
  };
  for (const auto& i : world()->implementations())
    if (const auto* ps = ex_.pipelines->of(*i)) add(warmed, *ps);
  for (const FusedForm* f : world()->fused_forms())
    if (const auto* ps = ex_.pipelines->of(*f)) add(warmed, *ps);
  for (const PipelineDecl& d : decls)
    std::visit([&](const auto& x) { declared.push_back({x.module.get(), x.label}); }, d);
  EXPECT_EQ(declared, warmed);
  std::set<const gpu::ShaderModule*> modules;
  for (const auto& [m, label] : warmed) modules.insert(m);
  EXPECT_EQ(distinct_modules(decls), modules.size());
  EXPECT_LT(distinct_modules(decls), decls.size());  // modules are shared: the count is not the pipelines'
}

// What warming makes once for two: one pipeline the class names twice, the byte encode's kernel, which g.tobytes and then
// g.encode both declare.
TEST_P(Trace, OnePipelineIsDeclaredTwice) {
  const std::vector<RepeatedPipeline> r = repeated_pipelines(*world(), td_->device());
  ASSERT_EQ(r.size(), 1u);
  EXPECT_EQ(r[0].first, "g.tobytes");
  EXPECT_EQ(r[0].again, "g.encode");
  EXPECT_EQ(r[0].module, palladion::graph::shaders::kinds()->id);
  EXPECT_EQ(r[0].entry, "csToBytes");
}

TEST_P(Trace, Fusion) { fusion_arm(ex_); }
TEST_P(Trace, Insertion) { insertion_arm(ex_); }
TEST_P(Trace, IdentityGroup) { identity_arm(ex_); }
TEST_P(Trace, FitCheck) { fit_arm(ex_); }
TEST_P(Trace, Shutter) { shutter_arm(ex_); }

// Each output does a compute write to its own target and a copy out of it. A second
// target of the same size would introduce a transfer-read -> compute-write dependency.
TEST_P(Trace, CopyReadScratchIsRetiredOnVulkanUntil343) {
  // Equal nodes collapse, so give the second output a distinct kind with the same implementation.
  Registry reg(*world());
  auto kind = *reg.kind("g.encode");
  auto impl = *reg.implementation("g.encode", "g.encode");
  kind.id = impl.kind = impl.id = "g.second";
  ASSERT_TRUE(reg.add_kind(kind));
  ASSERT_TRUE(reg.add_implementation(impl));
  for (auto cls : impl.classes) ASSERT_TRUE(reg.prefer(kind.id, cls, {impl.group_id()}));
  ex_.registry = reg.freeze();
  std::string error;
  ex_.pipelines = Pipelines::warm(*ex_.registry, *ex_.device, ex_.pipelines.get(), &error);
  ASSERT_TRUE(ex_.pipelines) << error;
  check::Run r;
  r.name = "two-encodes";
  r.tuning = {{"target_memory", 0}, {"unfused", 1}};
  r.build = [](const RegistrySnapshot& registry) {
    GraphBuilder b(registry);
    const auto picture = b.add("g.source", {Value::u32(1)});
    b.picture(picture);
    for (auto id : {"g.encode", "g.second"}) b.root(RootKind::Output, b.add(id, {}, {{Input::of(picture)}}));
    return b.build();
  };
  for (bool reuse : {false, true}) {
    r.reuse_scratch = reuse;
    const auto out = execute(ex_, r);
    ASSERT_TRUE(out.error.empty()) << out.error;
    EXPECT_EQ(out.captures.size(), 2u);
    EXPECT_EQ(out.count(".copy_out"), 2u);
    EXPECT_EQ(out.own_byte_slots, reuse && GetParam() == gpu::DeviceClass::AppleTile ? 1u : 2u);
  }
}
TEST_P(Trace, Roots) { roots_arm(ex_); }
TEST_P(Trace, EntityRule) { entity_arm(ex_); }
TEST_P(Trace, Tuning) { tuning_arm(ex_); }
// L8's structure at sizes whose band heights leave a short last band (the bytes are graph-check's, at 1440p and 4K).
TEST_P(Trace, Runs) { runs_arm(ex_, {{200, 150}, {96, 64}}); }
// The timestamp case's plumbing on the trace device (which times nothing): under `timed` every node's passes are
// bracketed, and each single-pass node's bracket carries its pass's estimate: the placeholder's, and the records chain's
// two filters (radius 1, then 2) their class's declared figure (declared_filter_ps).
TEST_P(Trace, TimedBracketsCarryTheEstimates) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  const Outcome o = execute(rx, run_of(run_chains().back(), "timed.records", 200, 150, {{"band_bytes", 0}, {"timed", 1}}));
  ASSERT_EQ(o.error, "");
  std::size_t single = 0;
  std::vector<std::uint64_t> filters;
  for (const TimedNode& t : o.timed) {
    EXPECT_GT(t.passes, 0u) << t.label;
    if (t.passes == 1 && t.estimated == 1) {
      ++single;
      if (t.label.rfind("g.run.filter", 0) == 0)
        filters.push_back(t.estimate_ps);
      else
        EXPECT_EQ(t.estimate_ps, 10'000'000u + 200u * 150u * 500u) << t.label << ": the placeholder at 200 by 150";
    }
  }
  EXPECT_GE(single, 4u) << "g.source and the chain's three stages";
  std::sort(filters.begin(), filters.end());
  EXPECT_EQ(filters, (std::vector<std::uint64_t>{declared_filter_ps(GetParam(), 1, 200 * 150),
                                                 declared_filter_ps(GetParam(), 2, 200 * 150)}));
}
// run_structure checks a run's bands as production makes them: the bytes rule (band_bytes over the run's row bytes)
// clamped by the time rule (each stage's most rows within dispatch_ns). filter2.mad16 at 200 by 150 under band_bytes for
// one band of 150 rows, and dispatch_ns 120 us, where the filter (26 taps a pixel, 2.6 us a row) is held to 42 rows:
// the placeholder form (an explicit 500 ps a tap) on every class, whose figures these are.
TEST_P(Trace, RunStructureChecksTheBandRuleClampedByTheTimeRule) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e, kPlaceholderTexelPs);
  ASSERT_TRUE(rx.pipelines) << e;
  const RunChain& ch = run_chains()[0];
  ASSERT_EQ(ch.name, "filter2.mad16");
  RunConfig cfg;
  for (const RunConfig& c : run_configs(ch, 200, 150, false))
    if (c.name == "bands1.rows150") cfg = c;
  ASSERT_EQ(cfg.bands, 1u);
  cfg.tuning.push_back({"dispatch_ns", 120'000});
  const Outcome o = execute(rx, run_of(ch, "clamped." + cfg.name, 200, 150, cfg.tuning));
  ASSERT_EQ(o.error, "");
  ASSERT_EQ(o.runs.size(), 1u);
  EXPECT_EQ(o.runs[0].band_rows, 42u) << "the time rule binds";
  EXPECT_EQ(run_structure(o, ch, cfg, 200, 150), "");
}
// The last band carries each stage's lag, so it can be taller than a stage's time rule, which cuts it again: at 1440p
// under band_bytes for one band and dispatch_ns 8 ms (apple_tile's default, given on both classes), filter1.lerp16.
// filter2.mad16's bands are clamped to filter2's 240 rows, and filter2's last band (240 rows and its 2-row lag) is two
// rectangles, of 240 and 2 rows. run_structure takes them as contiguous full-width slices within the time rule. The
// placeholder form (an explicit 500 ps a tap) on every class, whose figures these are.
TEST_P(Trace, RunStructureTakesALastBandCutAgainByTheTimeRule) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e, kPlaceholderTexelPs);
  ASSERT_TRUE(rx.pipelines) << e;
  const RunChain& ch = run_chains()[2];
  ASSERT_EQ(ch.name, "filter1.lerp16.filter2.mad16");
  const RunConfig cfg{"bands1.dispatch8ms",
                      {{"band_bytes", run_row_bytes(ch, 2560) * 1440}, {"dispatch_ns", kAppleTileDispatchNs}}, 1440, 1};
  const Outcome o = execute(rx, run_of(ch, "split." + cfg.name, 2560, 1440, cfg.tuning));
  ASSERT_EQ(o.error, "");
  ASSERT_EQ(o.runs.size(), 1u);
  const RunFigure& f = o.runs[0];
  EXPECT_EQ(f.band_rows, 240u) << "filter2's time rule binds";
  ASSERT_EQ(f.rects.size(), 4u);
  ASSERT_GE(f.rects[2].size(), 2u);
  EXPECT_EQ(f.rects[2][f.rects[2].size() - 2].height, 240u);
  EXPECT_EQ(f.rects[2].back().height, 2u) << "filter2's last band, cut again";
  EXPECT_EQ(run_structure(o, ch, cfg, 2560, 1440), "");
}
// The whole-extent oracle stays whole at graph-check's sizes on both classes (apple_tile under its default 8 ms
// bound): every chain at 1440p with band_bytes 0 over the reference fixture lowers no run and no time cut, where the
// tap-priced placeholder (an explicit 500 ps a tap) cuts the filters on apple_tile. Structure only.
TEST_P(Trace, TheWholeExtentOracleIsWholeAt1440p) {
  std::string e;
  const Exec reference = runs_exec(ex_, &e, 500, RunCosts::Reference);
  ASSERT_TRUE(reference.pipelines) << e;
  const Exec taps = runs_exec(ex_, &e, kPlaceholderTexelPs);
  ASSERT_TRUE(taps.pipelines) << e;
  for (const RunChain& ch : run_chains()) {
    const std::string name = "oracle." + ch.name + ".2560x1440";
    const Outcome o = reference_run(reference, ch, 2560, 1440, name);
    ASSERT_EQ(o.error, "") << ch.name;
    EXPECT_TRUE(o.runs.empty()) << ch.name << ": " << o.runs.size() << " run(s)";
    EXPECT_EQ(o.time_cuts, 0u) << ch.name;
    const Outcome priced = execute(taps, run_of(ch, name + ".taps", 2560, 1440, {{"band_bytes", 0}}));
    ASSERT_EQ(priced.error, "") << ch.name;
    if (GetParam() == gpu::DeviceClass::AppleTile) EXPECT_GT(priced.time_cuts, 0u) << ch.name << ": the taps fixture";
  }
}
// g.run.filter's declared estimate scales with its taps (kinds.h, filter_taps): MaxFilter reads its centre and a
// (2r + 1)^2 window, so (2r + 1)^2 + 1 taps a pixel. On apple_tile it is the Calibrated row (fixed, taps, texels, and
// depth, taps a texel, once a dispatch); on every other class the pointwise stages' 500 ps a tap beside their fixed
// 10 us, Provisional. Whole (no bound on vulkan_core; under apple_tile's 8 ms at 200 by 150), each radius against its
// class's formula, and a pointwise stage's placeholder unchanged on both.
TEST_P(Trace, TheFiltersEstimateIsItsClasssRow) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  for (const std::uint32_t radius : {1u, 2u, 3u, 4u}) {
    const RunChain ch{"filter" + std::to_string(radius), {{"g.run.filter", radius}, {"g.run.mad.h16"}}};
    check::Run r = run_of(ch, "estimate." + ch.name, 200, 150, {{"band_bytes", 0}});
    r.time_each_dispatch = true;
    std::map<std::string, std::vector<std::uint64_t>> estimates;  // per implementation
    std::map<std::string, Cost::Provenance> provenance;
    r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
      for (const DispatchTime& t : dispatch_times(d, I, ui, rec, r.name).dispatches)
        if (t.estimate_ps) {
          estimates[I.works[t.work].implementation].push_back(*t.estimate_ps);
          provenance[I.works[t.work].implementation] = t.provenance;
        }
    };
    const Outcome o = execute(rx, r);
    ASSERT_EQ(o.error, "") << r.name;
    const std::uint64_t taps = (2 * radius + 1) * (2 * radius + 1) + 1;
    EXPECT_EQ(filter_taps(radius), taps);
    const bool apple = GetParam() == gpu::DeviceClass::AppleTile;
    EXPECT_EQ(estimates["g.run.filter"], std::vector<std::uint64_t>{declared_filter_ps(GetParam(), radius, 200 * 150)})
        << r.name;
    EXPECT_EQ(estimates["g.run.mad.h16"], std::vector<std::uint64_t>{10'000'000 + 500 * 200 * 150}) << r.name;
    EXPECT_EQ(provenance["g.run.filter"], apple ? Cost::Provenance::Calibrated : Cost::Provenance::Provisional)
        << r.name;
    EXPECT_EQ(provenance["g.run.mad.h16"], Cost::Provenance::Provisional) << r.name;
  }
}

// Count emitted chunks once per lowering, not once per timing repeat. The raised and reference arms
// never use this row. A below-minimum column is clamped by design; an above-maximum one falls back.
TEST_P(Trace, FilterSweptRangeDiagnostic) {
  if (GetParam() != gpu::DeviceClass::AppleTile) GTEST_SKIP() << "no calibrated filter row on this class";
  std::string error;
  const Exec rx = runs_exec(ex_, &error);
  ASSERT_TRUE(rx.pipelines) << error;
  struct Totals {
    std::size_t plans = 0, chunks = 0, outside = 0;
  } graph, probe;
  const auto inspect = [&](Totals& totals, check::Run run) {
    run.inspect_only = [&](const Instance& instance) {
      ++totals.plans;
      for (const auto& unit : instance.units)
        for (const auto& site : unit.passes) {
          if (site.kind != PassSite::Kind::Work || instance.works[site.work].implementation != "g.run.filter") continue;
          ASSERT_TRUE(site.estimated);
          ++totals.chunks;
          if (site.provenance != Cost::Provenance::Calibrated) {
            ++totals.outside;
            if (graph.outside + probe.outside == 1)
              std::printf("g.run.filter apple_tile first outside: %s %ux%u work=%u band=%u y=%u rows=%u: %s\n",
                          run.name.c_str(), run.width, run.height, site.work, site.band, site.region.y, site.region.height,
                          site.cost_note.c_str());
          }
        }
    };
    const auto outcome = execute(rx, run);
    EXPECT_EQ(outcome.error, "") << run.name;
  };
  for (const auto w : {2560u, 3840u}) {
    const auto h = w == 2560 ? 1440u : 2160u;
    for (const auto& ch : run_chains()) {
      for (const auto& cfg : run_configs(ch, w, h, w == 2560 || &ch == &run_chains().front()))
        inspect(graph, run_of(ch, ch.name + "." + cfg.name, w, h, cfg.tuning));
      auto each = run_of(ch, ch.name + ".each", w, h, {{"band_bytes", 0}});
      each.time_each_dispatch = true;
      inspect(graph, std::move(each));
      auto timed = run_of(ch, ch.name + ".timed", w, h, {{"band_bytes", 0}, {"timed", 1}});
      timed.empty_bracket = true;
      timed.bracket_only = [](const Work& work) { return work.implementation.starts_with("g.run."); };
      inspect(graph, std::move(timed));
      inspect(probe, run_of(ch, ch.name, w, h, {{"band_bytes", 0}}));
    }
    for (std::uint32_t r = 0; r <= kFilterMaxRadius; ++r)
      inspect(probe, run_of({"solo", {{"g.run.filter", r}}}, "solo" + std::to_string(r), w, h, {{"band_bytes", 0}}));
  }
  for (const auto& ch : run_chains())
    if (ch.stages.size() >= 4)
      for (auto budget : {std::uint64_t{0}, 19 * run_row_bytes(ch, 128)})
        inspect(graph, run_of(ch, ch.name + ".capture", 128, 128, {{"band_bytes", budget}}));
  EXPECT_GT(graph.chunks, 0u);
  EXPECT_GT(probe.chunks, 0u);
  std::printf("g.run.filter apple_tile swept: graph-check %zu plans %zu/%zu outside; probes %zu plans %zu/%zu outside; "
              "total %zu/%zu outside\n", graph.plans, graph.outside, graph.chunks, probe.plans, probe.outside,
              probe.chunks, graph.outside + probe.outside, graph.chunks + probe.chunks);
}

// The raised arms keep the placeholder form on every class: an explicit texel_ps (the time-cut arms' 20 ns a tap, the
// chunk runs' derived figure, or 500 itself) prices g.run.filter at that figure a tap and its fixed 10 us, Provisional,
// on apple_tile as on vulkan_core; only the declared table (no texel_ps) takes the Calibrated row.
TEST_P(Trace, TheRaisedArmsKeepThePlaceholder) {
  for (const std::uint64_t texel_ps : {std::uint64_t(500), std::uint64_t(20'000)}) {
    std::string e;
    const Exec rx = runs_exec(ex_, &e, texel_ps);
    ASSERT_TRUE(rx.pipelines) << e;
    const RunChain ch{"filter2", {{"g.run.filter", 2}, {"g.run.mad.h16"}}};
    check::Run r =
        run_of(ch, "raised." + std::to_string(texel_ps), 200, 150, {{"band_bytes", 0}, {"dispatch_ns", 25'000'000}});
    std::vector<std::pair<std::uint64_t, Cost::Provenance>> filters;
    r.waited = [&](const gpu::Device&, const Instance& I, std::uint32_t ui, const gpu::Recording&) {
      for (const PassSite& ps : I.units[ui].passes)
        if (ps.kind == PassSite::Kind::Work && ps.estimated && I.works[ps.work].implementation == "g.run.filter")
          filters.push_back({ps.estimate_ps, ps.provenance});
    };
    const Outcome o = execute(rx, r);
    ASSERT_EQ(o.error, "") << r.name;
    EXPECT_EQ(filters, (std::vector<std::pair<std::uint64_t, Cost::Provenance>>{
                           {10'000'000 + texel_ps * filter_taps(2) * 200 * 150, Cost::Provenance::Provisional}}))
        << r.name;
  }
}
// The timestamps arm judges with its class's B (kinds.h, filter_bracket_ns): on apple_tile the row's 2,833 ns and its
// filter runs calibrated, so judged (the trace device's 2 ns intervals pass); on vulkan_core no B and the filter runs
// provisional, printed.
TEST_P(Trace, TheTimestampArmTakesItsClasssBracket) {
  const bool apple = GetParam() == gpu::DeviceClass::AppleTile;
  EXPECT_EQ(filter_bracket_ns(GetParam()), apple ? std::optional<std::uint64_t>(2'833) : std::nullopt);
  ::testing::internal::CaptureStdout();
  timestamps_arm(ex_, {{200, 150}});
  const std::string out = ::testing::internal::GetCapturedStdout();
  std::size_t filters = 0;
  for (std::size_t at = 0, end; at < out.size(); at = end + 1) {
    end = out.find('\n', at);
    if (end == std::string::npos) end = out.size();
    const std::string line = out.substr(at, end - at);
    if (line.rfind("runs.", 0) != 0 || line.find(" g.run.filter#") == std::string::npos) continue;
    ++filters;
    EXPECT_NE(line.find(apple ? "B 2833 ns" : "B none"), std::string::npos) << line;
    EXPECT_NE(line.find(apple ? "(calibrated)" : "(provisional)"), std::string::npos) << line;
    EXPECT_NE(line.find(apple ? ": pass" : ": provisional (printed)"), std::string::npos) << line;
  }
  EXPECT_GT(filters, 0u) << out.substr(0, 400);
}
// Case (f) per dispatch, on the trace device's timestamps (a dispatch bracketed on its own measures 2 ns there): with
// Run::time_each_dispatch every dispatch of every unit is compared against its own estimate after the unit's wait, each
// band of a run included, where `timed` brackets a run's passes as one interval. And the arm itself runs through.
TEST_P(Trace, EachDispatchIsComparedAgainstItsOwnEstimate) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  for (const RunChain& ch : run_chains())
    for (const std::uint64_t budget : {std::uint64_t(0), 22 * run_row_bytes(ch, 200)}) {
      check::Run r = run_of(ch, "each." + ch.name + "." + std::to_string(budget), 200, 150, {{"band_bytes", budget}});
      r.time_each_dispatch = true;
      std::size_t compared = 0, estimated = 0, units = 0;
      std::map<std::uint32_t, std::size_t> per_work;  // the frame unit's
      r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
        ++units;
        const DispatchTimes t = dispatch_times(d, I, ui, rec, r.name);
        EXPECT_EQ(t.error, "") << r.name;
        compared += t.compared;
        for (const DispatchTime& x : t.dispatches) {
          estimated += x.estimate_ps.has_value();
          EXPECT_EQ(x.measured_ns, std::optional<std::uint64_t>(2)) << x.label;
          if (ui + 1 == I.units.size()) ++per_work[x.work];
        }
      };
      const Outcome o = execute(rx, r);
      ASSERT_EQ(o.error, "") << r.name;
      EXPECT_EQ(units, o.units) << r.name;
      EXPECT_GT(compared, 0u) << r.name;
      EXPECT_EQ(compared, estimated) << r.name;
      std::size_t most = 0;
      for (const auto& [w, n] : per_work) most = std::max(most, n);
      if (budget) EXPECT_GT(most, 1u) << r.name << ": a stage's bands, each compared on its own";
    }
  timestamps_arm(ex_, {{200, 150}});
}

// Case (f)'s arm under validation (read from the device) judges nothing and prints that; with no timestamps it reports
// a vacuous compare by name.
TEST_P(Trace, TheTimestampArmSaysWhenItDidNotJudge) {
  td_->setValidationState({true, true, "the trace device, told so"});
  ::testing::internal::CaptureStdout();
  timestamps_arm(ex_, {{200, 150}});
  const std::string validated = ::testing::internal::GetCapturedStdout();
  td_->setValidationState({});
  EXPECT_NE(validated.find("not judged: the device validates"), std::string::npos) << validated.substr(0, 400);
  gpu::DeviceFacts facts = gpu::trace::factsFor(GetParam());
  facts.timestamps = false;
  std::unique_ptr<gpu::trace::TraceDevice> dark = gpu::trace::TraceDevice::create(GetParam(), facts, gpu::DeviceOptions{});
  std::string e;
  gpu::trace::TraceDevice* td = dark.get();
  auto x = make_exec(td->device(), false, [td] { td->completeAll(); }, &e);
  ASSERT_TRUE(x) << e;
  ::testing::internal::CaptureStdout();
  timestamps_arm(*x, {{200, 150}});
  const std::string vacuous = ::testing::internal::GetCapturedStdout();
  EXPECT_NE(vacuous.find("vacuous: the device reports no timestamps"), std::string::npos) << vacuous;
  x.reset();
}
// Frames that waited for room fail a timed execution by name where the device runs without validation, and fail nothing
// where it validates, since no time is judged there (harness.h, timed_waits): the oracle and a chain's executions, each
// first run against a frame pool full of idle chunks of another kind.
TEST_P(Trace, AWaitForRoomFailsATimedExecutionOnlyWithoutValidation) {
  constexpr std::uint64_t kPool = 32 * 1024 * 1024;
  const RunChain& ch = run_chains()[0];
  for (const bool validates : {false, true})
    for (const bool oracle : {false, true}) {
      SCOPED_TRACE(std::string(oracle ? "the oracle" : "a chain") + (validates ? ", validated" : ", unvalidated"));
      gpu::DeviceOptions o;
      o.budgets.frame = kPool;
      o.reclaimIdleMs = 600'000;
      auto td = gpu::trace::TraceDevice::create(GetParam(), o);
      if (validates) td->setValidationState({true, true, "the trace device, told so"});
      gpu::Device& d = td->device();
      std::string e;
      const auto x = make_exec(d, false, [t = td.get()] { t->completeAll(); }, &e);
      ASSERT_TRUE(x) << e;
      const Exec ex = oracle ? runs_exec(*x, &e, 500, RunCosts::Reference) : runs_exec(*x, &e);
      ASSERT_TRUE(ex.pipelines) << e;
      gpu::Reservation full;
      full.readback = kPool;
      Admitted first = admitWaiting(d, d.frameBudget(), full, "the frame before");
      ASSERT_TRUE(first.frame) << first.error;
      first.frame->release();
      first.frame.reset();
      (void)takeRoomWaits(d);
      const std::string error = oracle ? reference_run(ex, ch, 200, 150, "waited").error
                                       : judge_chain(ex, ch, "waited", 200, 150, {}).error;
      EXPECT_GE(takeRoomWaits(d).waits, 1u) << "nothing waited, so this tests nothing";
      if (validates) EXPECT_EQ(error, "");
      else EXPECT_NE(error.find(" for room, and a sample that waited is no measurement"), std::string::npos) << error;
    }
}
// Case (f) never compares the first dispatches alone: brackets the device leaves unanswered (Vulkan answers 64 stamps
// a list) fail the arm; here the trace device refuses every stamp. Each chain's (b) take fails inside itself by the
// count rule, naming its run and how many; each chain's (a) runs fail by the shared validator's name (run_times,
// take.h); nothing else fails.
TEST_P(Trace, UnansweredBracketsFailTheTimestampArm) {
  td_->timestampChecks(false, true);
  ::testing::TestPartResultArray failures;
  {
    ::testing::ScopedFakeTestPartResultReporter reporter(
        ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &failures);
    timestamps_arm(ex_, {{200, 150}});
  }
  td_->timestampChecks(false, false);
  std::size_t counted = 0, named = 0;
  for (int i = 0; i < failures.size(); ++i) {
    const std::string m = failures.GetTestPartResult(i).message();
    if (m.find("estimates.") != std::string::npos && m.find(": the device did not answer ") != std::string::npos &&
        m.find(" brackets; lower the dispatch count") != std::string::npos)
      ++counted;
    else if (m.find("(empty bracket): a timestamp was not answered") != std::string::npos) ++named;
    else ADD_FAILURE() << "another failure than the unanswered brackets': " << m;
  }
  EXPECT_EQ(counted, run_chains().size()) << "a (b) take that lost stamps was accepted";
  EXPECT_EQ(named, run_chains().size());
}
// GraphCost.CalibrateFilter's arm on the trace device, a small sweep: every point measured (none refused), 1 + 7
// executions each with its empty bracket, its run of K chunks of one recorded dispatch each; both fits refuse the
// trace device's timings as ineligible, and the arm says it is not a measurement.
// Every declaration graph-check lowers (register_check's world, with register_runs' declared table and
// register_shutter) lowers on both trace classes, checked as lowering checks a fragment (check_declared_costs):
// g.run.filter's Calibrated row on apple_tile carries its swept ranges and provisional figure.
TEST(GraphCheck, EveryDeclarationLowersOnEveryTraceClass) {
  Registry reg(*world());
  register_runs(reg);
  register_shutter(reg);
  const std::shared_ptr<const RegistrySnapshot> all = reg.freeze();
  for (const gpu::DeviceClass cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    EXPECT_EQ(check_declared_costs(*all, cls), std::vector<std::string>{}) << gpu::className(cls);
}

// g.run.filter's domain is radius 0 to kFilterMaxRadius (4): radius 4 builds, radius 5 is refused by name (T12).
TEST(GraphCheck, TheFilterRefusesARadiusAbove4) {
  Registry reg(*world());
  register_runs(reg);
  const std::shared_ptr<const RegistrySnapshot> runs = reg.freeze();
  const auto built = [&](std::uint32_t radius) {
    GraphBuilder b(*runs);
    const NodeRef f = b.add("g.run.filter", {Value::enumeration(radius)}, {{Input::of(b.add("g.source", {Value::u32(7)}))}});
    b.picture(f);
    b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(f)}}));
    return b.build();
  };
  for (std::uint32_t r = 0; r <= kFilterMaxRadius; ++r) {
    const BuildResult ok = built(r);
    std::string why;
    for (const GraphError& e : ok.errors) why += e.to_string() + "\n";
    EXPECT_TRUE(ok.graph.has_value()) << "radius " << r << ": " << why;
  }
  const BuildResult five = built(kFilterMaxRadius + 1);
  EXPECT_FALSE(five.graph.has_value());
  std::string said;
  for (const GraphError& e : five.errors) said += e.to_string() + "\n";
  EXPECT_NE(said.find("T12"), std::string::npos) << said;
  EXPECT_NE(said.find("parameter 'radius' holds 5, which is not a listed value"), std::string::npos) << said;
}
// Even-sample median, 48/50 vs 47/50 and the inclusive 20 us boundary. A hand-over of any size is
// report-only; judging the empty pair against the work floor or subtracting the empty pair would change this verdict.
TEST(KeepAwake, PreflightUsesOnlyTheWorkSpreadAndEmptyMedian) {
  std::vector<AwakeSample> xs(50, {82'000, 10'001, 29'000});
  for (int i = 0; i < 25; ++i) xs[i].empty_ns = 9'998;
  xs[49].work_ns = 9'000;
  xs[1].work_ns = xs[8].work_ns = 29'001;
  auto v = judge_preflight(xs);
  EXPECT_EQ(v.verdict, "pass");
  EXPECT_EQ(v.floor_ns, 9'000u);
  EXPECT_EQ(v.within, 48u);
  EXPECT_EQ(v.empty_median_ns, 9'999.5);
  xs[13].work_ns++;
  EXPECT_EQ(judge_preflight(xs).verdict, "work-spread");
  xs[13].work_ns--;
  xs[0].empty_ns++;
  EXPECT_EQ(judge_preflight(xs).verdict, "empty-median");
  xs.pop_back();
  EXPECT_EQ(judge_preflight(xs).verdict, "sample-count");
}

// The trace backend sees an uninterrupted pair of submissions before its first completion. The arm must
// actually run all 50 trials, never use their samples in a fit, and report the wake and submission costs.
TEST_P(Trace, CalibrateFilterQueuesBothBeforeWaitingAndReportsPreflight) {
  if (GetParam() != gpu::DeviceClass::AppleTile) GTEST_SKIP();
  CalibrateFilterConfig cfg;
  cfg.tiny.reset();
  cfg.growing = {{64, 2}};
  cfg.growing_k = {1};
  cfg.radii = {1};
  cfg.split.clear();
  std::vector<std::size_t> groups;
  ex_.settle = [&] {
    if (const auto pending = td_->pending(); !pending.empty()) {
      groups.push_back(pending.size());
      if (pending.size() == 2 && groups.size() == 1) {
        const auto f = td_->submission(pending[0]), m = td_->submission(pending[1]);
        EXPECT_EQ(pending[1], pending[0] + 1);
        EXPECT_EQ(f->queue, m->queue);
        const auto& filler = f->segments.at(0).graph->passes;
        EXPECT_EQ(filler.size(), 1u);
        EXPECT_EQ(filler.at(0).kind, gpu::PassKind::Compute);
        const auto& measured = m->segments.at(0).graph->passes;
        for (int i = 0; i != 4; ++i) EXPECT_EQ(measured.at(i).kind, gpu::PassKind::Timestamp);
        EXPECT_EQ(std::count_if(measured.begin(), measured.end(), [](auto& p) { return p.kind == gpu::PassKind::Timestamp; }), 6);
        EXPECT_NE(measured.back().kind, gpu::PassKind::Timestamp);
      }
    }
    td_->completeAll();
  };
  ::testing::internal::CaptureStdout();
  const auto r = calibrate_filter_arm(ex_, cfg);
  const std::string output = ::testing::internal::GetCapturedStdout();
  EXPECT_EQ(r.points.size(), 2u);
  ASSERT_FALSE(groups.empty());
  EXPECT_EQ(groups.front(), 2u);
  EXPECT_GE(std::count(groups.begin(), groups.end(), 2u), 50 + 2 * 8);
  EXPECT_NE(output.find("preflight verdict=pass"), std::string::npos);
  EXPECT_NE(output.find("hand-over "), std::string::npos);
  EXPECT_NE(output.find("submission-pair segments=2 submissions=2"), std::string::npos);
  EXPECT_NE(output.find("submission-pair segments=2 submissions=1"), std::string::npos);
  cfg.preflight_only = true;
  ::testing::internal::CaptureStdout();
  const auto probe = calibrate_filter_arm(ex_, cfg);
  const auto log = ::testing::internal::GetCapturedStdout();
  EXPECT_TRUE(probe.points.empty());
  EXPECT_TRUE(probe.fits.empty());
  EXPECT_NE(log.find("preflight sample=49 "), std::string::npos);
  EXPECT_EQ(log.find("preflight sample=50 "), std::string::npos);
  EXPECT_NE(log.find("preflight verdict=pass"), std::string::npos);
  EXPECT_NE(log.find("handover_sum_ns=2 empty_sum_ns=2 work_sum_ns=4"), std::string::npos);
  const auto serials = td_->submitted();
  ASSERT_GE(serials.size(), 5u);
  // Last five submissions: filler, A, B, filler, A+B.
  const auto submitted = [&](std::size_t from_end) { return td_->submission(serials[serials.size() - from_end]); };
  EXPECT_EQ(submitted(4)->segments.at(0).segment, 0u);
  EXPECT_EQ(submitted(3)->segments.at(0).segment, 1u);
  EXPECT_EQ(submitted(1)->segments.size(), 2u);
}

// A device that completes every submission cleanly but answers no timestamp: the preflight probe's first sample has a
// hand-over bracket the shared validator refuses (take.h), so the probe fails once, by that name, after the warm-up
// before it has failed by its own; no sample line holds an "na" standing for it, nothing is fitted, and no submission
// pair runs to report an unanswered sum.
TEST_P(Trace, PreflightProbeFailsByNameOnUnreadStamps) {
  if (GetParam() != gpu::DeviceClass::AppleTile) GTEST_SKIP();
  CalibrateFilterConfig cfg;
  cfg.preflight_only = true;
  cfg.growing = {{64, 2}};
  cfg.growing_k = {1};
  cfg.split.clear();
  td_->timestampChecks(false, true);
  ::testing::TestPartResultArray failures;
  std::string log;
  const CalibrateFilterResult r = [&] {
    ::testing::ScopedFakeTestPartResultReporter reporter(
        ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &failures);
    ::testing::internal::CaptureStdout();
    CalibrateFilterResult out = calibrate_filter_arm(ex_, cfg);
    log = ::testing::internal::GetCapturedStdout();
    return out;
  }();
  td_->timestampChecks(false, false);
  ASSERT_EQ(failures.size(), 2) << log;
  const std::string failure = failures.GetTestPartResult(1).message();
  EXPECT_NE(failure.find("preflight: calibrate-filter.preflight: the bracket of passes 0 to 1 (the hand-over): a "
                         "timestamp was not answered"),
            std::string::npos)
      << failure;
  EXPECT_TRUE(r.points.empty());
  EXPECT_TRUE(r.fits.empty());
  EXPECT_NE(log.find("preflight verdict=sample-count"), std::string::npos);
  EXPECT_EQ(log.find("preflight sample=0 "), std::string::npos) << "a sample line from an invalid bracket";
  EXPECT_EQ(log.find("submission-pair segments=2"), std::string::npos) << "a submission pair ran after the failure";
}

// A warm-up execution that is no measurement (here its stamps are not answered; one whose frames waited for room is the
// same to it) fails the arm by name, and no point is measured on a device that was not warmed. On apple_tile the
// preflight, which runs after it, fails on the same stamps.
TEST_P(Trace, AFailedWarmupFailsTheCalibrationByName) {
  CalibrateFilterConfig cfg;
  cfg.growing = {{64, 2}};
  cfg.growing_k = {1};
  cfg.split.clear();
  td_->timestampChecks(false, true);
  ::testing::TestPartResultArray failures;
  CalibrateFilterResult r;
  {
    ::testing::ScopedFakeTestPartResultReporter reporter(
        ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &failures);
    r = calibrate_filter_arm(ex_, cfg);
  }
  td_->timestampChecks(false, false);
  ASSERT_GE(failures.size(), 1);
  if (GetParam() != gpu::DeviceClass::AppleTile) EXPECT_EQ(failures.size(), 1);
  const std::string failure = failures.GetTestPartResult(0).message();
  EXPECT_NE(failure.find("calibrate-filter: the warm-up failed: "), std::string::npos) << failure;
  EXPECT_NE(failure.find("a timestamp was not answered"), std::string::npos) << failure;
  EXPECT_TRUE(r.points.empty());
}

TEST_P(Trace, CalibrateFilterSweepsEveryPointAndFitsNothingFromTraceTimings) {
  CalibrateFilterConfig cfg;
  cfg.radii = {1, 2};
  cfg.tiny = {{64, 2}};
  cfg.tiny_k = {1, 3};
  cfg.tiny_radii = {1, 2};
  cfg.growing = {};
  cfg.split = {{96, 12}};
  cfg.split_k = {2, 4};
  ::testing::internal::CaptureStdout();
  const CalibrateFilterResult r = calibrate_filter_arm(ex_, cfg);
  const std::string out = ::testing::internal::GetCapturedStdout();
  EXPECT_FALSE(r.measured);
  EXPECT_NE(out.find("calibrate-filter: not a measurement (the trace device)"), std::string::npos) << out.substr(0, 400);
  // The warm-up repeats the heaviest run (radius 2, 96 x 12 split 2 ways) until two medians agree; the cold arm times
  // the mid-size run (radius 2, split 4 ways) once, with no idle off a measuring device, and is no point.
  EXPECT_NE(out.find("calibrate-filter warmup shape=split.96x12.r2 K=2 round=2 "), std::string::npos) << out.substr(0, 2000);
  EXPECT_NE(out.find("calibrate-filter warmup settled after 2 rounds"), std::string::npos) << out.substr(0, 2000);
  EXPECT_NE(out.find("calibrate-filter cold shape=split.96x12.r2 K=4 idle_ms=0 first_ns=5 warm_median_ns=5 ratio=1.000 "
                     "(reported, never fitted)"),
            std::string::npos)
      << out;
  // A warm-up whose round ends past its bound cannot settle, and says so.
  cfg.warmup_ms = 0;
  ::testing::internal::CaptureStdout();
  calibrate_filter_arm(ex_, cfg);
  const std::string bounded = ::testing::internal::GetCapturedStdout();
  EXPECT_NE(bounded.find("calibrate-filter warmup not settled (the round ended with "), std::string::npos) << bounded.substr(0, 2000);
  EXPECT_NE(bounded.find(" ms of the budget used, past the 0 ms bound) after 1 rounds, budget used "), std::string::npos)
      << bounded.substr(0, 2000);
  EXPECT_NE(bounded.find("including waits for room (not a timing;"), std::string::npos) << bounded.substr(0, 2000);
  ASSERT_EQ(r.points.size(), 2u * 2u * (2u + 2u));
  for (const SweepPoint& p : r.points) {
    EXPECT_EQ(p.refusal, "") << p.shape;
    EXPECT_EQ(p.samples_ns.size(), kTimingRepeats) << p.shape;
    EXPECT_EQ(p.chunk_dispatches, std::vector<std::uint32_t>(p.chunks, 1)) << p.shape;
    EXPECT_EQ(p.median_ps, std::optional<std::uint64_t>(std::uint64_t(p.chunks + 1) * 1000)) << p.shape << ": K chunks in one bracket";
    EXPECT_EQ(p.empty_median_ps, std::optional<std::uint64_t>(1000)) << p.shape;
    ASSERT_EQ(p.columns.size(), 5u) << "fixed, unit, taps and the sweep form's texels and depth";
    EXPECT_EQ(p.columns[0].second, p.chunks);
    EXPECT_EQ(p.columns[3].first, "texels");
    EXPECT_EQ(p.columns[4].first, "depth");
    EXPECT_EQ(p.per_dispatch_columns, (std::vector<std::string>{"fixed", "depth"})) << "depth is paid again by each dispatch";
  }
  ASSERT_EQ(r.fits.size(), 2u);
  for (const auto& [name, c] : r.fits) {
    EXPECT_TRUE(c.refused) << name;
    EXPECT_NE(c.refusal.find("ineligible timings"), std::string::npos) << c.refusal;
  }
}
TEST_P(Trace, ProductionChainBracketsOnlyFiltersAndReportsHandoverSeparately) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  RunJudgeOptions options;
  options.calibrated_bracket_ns = 3;
  const bool apple = GetParam() == gpu::DeviceClass::AppleTile;
  for (const RunChain& chain : run_chains()) {
    SCOPED_TRACE(chain.name);
    const auto filters = std::count_if(chain.stages.begin(), chain.stages.end(),
                                       [](const RunStage& s) { return s.kind == "g.run.filter"; });
    std::size_t submissions = 0;
    std::optional<KeepAwake> awake;
    if (apple) awake.emplace(td_->device(), [&] {
      const auto pending = td_->pending();
      EXPECT_EQ(pending.size(), 2u);
      if (pending.size() == 2) {
        ++submissions;
        const auto f = td_->submission(pending[0]), m = td_->submission(pending[1]);
        EXPECT_EQ(pending[1], pending[0] + 1);
        EXPECT_EQ(f->queue, m->queue);
        const auto& filler = f->segments.at(0).graph->passes;
        EXPECT_EQ(filler.size(), 1u);
        EXPECT_EQ(filler.at(0).kind, gpu::PassKind::Compute);
        const auto& measured = m->segments.at(0).graph->passes;
        // Two separate controls before any work; the published chain has one filter in each unit.
        for (int i = 0; i != 4; ++i) EXPECT_EQ(measured.at(i).kind, gpu::PassKind::Timestamp);
        const auto stamps = std::count_if(measured.begin(), measured.end(),
                                          [](const auto& p) { return p.kind == gpu::PassKind::Timestamp; });
        EXPECT_EQ(stamps, 4 + 2 * (chain.published ? 1 : filters));
        EXPECT_LE(stamps + (measured.back().kind != gpu::PassKind::Timestamp), kCalibrationMaxCommits);
      }
      td_->completeAll();
    });
    ChainMeasurement timing;
    if (awake) timing.awake = &*awake;
    const auto judged = judge_chain(rx, chain, chain.name, 200, 120, options, &timing);
    ASSERT_EQ(judged.error, "");
    EXPECT_EQ(judged.runs.size(), filters);
    for (const auto& v : judged.runs) EXPECT_EQ(v.run.implementation, "g.run.filter");
    EXPECT_GT(timing.max_commits, 0u);
    EXPECT_LE(timing.max_commits, kCalibrationMaxCommits);
    if (apple) EXPECT_EQ(submissions, (kTimingWarmups + kTimingRepeats) * (chain.published ? 2 : 1));
    EXPECT_EQ(timing.handovers_ns.size(), submissions);
    const auto line = chain_handover_line(chain.name, timing);
    if (apple) EXPECT_NE(line.find("median_ns=1.0 min_ns=1 max_ns=1"), std::string::npos) << line;
    EXPECT_NE(line.find("reported, not judged"), std::string::npos);
    std::printf("%s\n", line.c_str());
  }
  EXPECT_EQ(judge_chain(rx, run_chains()[2], "ordinary", 200, 120, options).runs.size(), 4u);
}

// The trace supplies only the sweep's shapes. Price them synthetically, then lower the candidate on that
// same device: an edit smaller than a ps can leave every site's rounded estimate unchanged but fail the fs check.
TEST_P(Trace, FilterCandidateIsPricedByItsOwnPlanAndCheckedOnEveryChainTwice) {
  CalibrateFilterConfig cfg;
  cfg.growing = {{160, 8}};
  cfg.split = {{200, 120}, {320, 180}};
  cfg.split_k = {1, 2, 4};
  ::testing::internal::CaptureStdout();
  auto points = calibrate_filter_arm(ex_, cfg).points;
  ::testing::internal::GetCapturedStdout();
  const auto spec = calibrate_filter_specs("trace shapes", GetParam()).front().spec;
  for (auto& p : points) {
    p.eligible = p.timestamps = true;
    p.validated = false;
    p.executor = "hardware";
    const auto ns = 6000 + 8000 * p.chunks + p.columns.at(2).second / 20 + p.columns.at(3).second / 5 +
                    140 * p.columns.at(4).second;
    p.samples_ns.assign(kTimingRepeats, ns);
    p.empty_samples_ns.assign(kTimingRepeats, 6000);
    p.median_ps = ns * 1000;
    p.empty_median_ps = 6'000'000;
  }
  auto row = calibrate_cost(points, spec);
  ASSERT_EQ(row.provenance, Cost::Provenance::Calibrated) << row.refusal;
  ASSERT_FALSE(row.charges.empty());
  std::optional<KeepAwake> awake;
  if (GetParam() == gpu::DeviceClass::AppleTile) awake.emplace(td_->device(), ex_.settle);
  const auto check = [&](const CostCalibration& c) {
    ::testing::internal::CaptureStdout();
    auto checks = check_filter_candidate(ex_, c, points, cfg.split, awake ? &*awake : nullptr);
    ::testing::internal::GetCapturedStdout();
    return checks;
  };
  const auto good = check(row);
  ASSERT_TRUE(good.failures.empty()) << good.failures.front();
  std::size_t filters = 0;
  for (const auto& ch : run_chains())
    for (const auto& stage : ch.stages) filters += stage.kind == "g.run.filter";
  EXPECT_EQ(good.judged, filters * cfg.split.size() * 2);
  ASSERT_EQ(good.planned.size(), row.charges.size());
  for (const auto& q : row.charges) EXPECT_EQ(good.planned.at(q.input), q.envelope_fs);
  // The sitting appends both verdicts, but the row is still pending until its wrapper clears
  // the after-run guard. The sweep timings here are synthetic.
  const auto path = (std::filesystem::temp_directory_path() /
                     ("pld-filter-checked-" + std::to_string(::getpid()) + ".txt")).string();
  CalibrationArtifactWriter writer;
  ASSERT_TRUE(writer.open(path, calibrate_filter_specs(spec.run_id, GetParam())));
  for (const auto& point : points) ASSERT_TRUE(writer.add(point));
  ASSERT_TRUE(writer.close());
  CalibrateFilterResult sitting;
  sitting.measured = true;
  sitting.fits.emplace_back(std::string(kFilterRowFit), row);
  sitting.checks = good;
  ::testing::internal::CaptureStdout();
  finish_filter_checks(sitting, &writer);
  ::testing::internal::GetCapturedStdout();
  EXPECT_EQ(calibration_status(path).state, CalibrationState::Pending);
  EXPECT_TRUE(clear_calibration_guard(path));
  const auto artifact = read_calibration_artifact(path);
  std::remove(path.c_str());
  ASSERT_TRUE(artifact);
  EXPECT_EQ(artifact->status.state, CalibrationState::Calibrated) << artifact->status.reason;
  EXPECT_EQ(refit_calibration(*artifact, std::string(kFilterRowFit), spec).provenance, Cost::Provenance::Calibrated);
  // An independently lowered row a femtosecond cheaper per dispatch.
  row.envelope.fixed = Cost::Fs::fs(row.envelope.fixed.value() - 1);
  const auto changed = check(row);
  auto rejected = row;
  const auto errors = check_filter_row(rejected, changed.failures, &changed.planned);
  ASSERT_FALSE(errors.empty());
  EXPECT_NE(errors.front().find("lowered plan differs"), std::string::npos) << errors.front();
  EXPECT_EQ(rejected.provenance, Cost::Provenance::Provisional);
  // Even a trace stamp (2 ns around one dispatch, less the empty pair's 1 ns) exceeds this synthetic price.
  row.envelope.fixed = Cost::Fs::fs(1);
  for (auto& count : row.envelope.counts) count.price = {};
  const auto too_low = check(row);
  ASSERT_FALSE(too_low.failures.empty());
  EXPECT_NE(too_low.failures.front().find("filter2.mad16"), std::string::npos) << too_low.failures.front();
  EXPECT_NE(too_low.failures.front().find("FAIL (a)"), std::string::npos) << too_low.failures.front();
  check_filter_row(row, too_low.failures);
  EXPECT_EQ(row.provenance, Cost::Provenance::Provisional);
  EXPECT_FALSE(row.refused);
}

// The arm's artifact (calibrate_io.h). A head that cannot be written stops the arm before its first measurement. A
// complete sweep ends the artifact, which reads back to the arm's points; a sweep that skips a point (here a split
// that does not divide) leaves it without its end line, so it never reaches a refit as complete.
TEST_P(Trace, CalibrateFilterWritesItsArtifactOnlyWhole) {
  CalibrateFilterConfig cfg;
  cfg.radii = {1};
  cfg.tiny.reset();
  cfg.growing = {{64, 2}};
  cfg.growing_k = {1, 3};
  cfg.split = {{96, 12}};
  cfg.split_k = {2};
  const std::string path = (std::filesystem::temp_directory_path() /
                            ("pld-calibrate-filter-artifact-" + std::to_string(::getpid()) + "-" +
                             gpu::className(GetParam()) + ".txt"))
                               .string();
  std::string log;
  const auto failures = [&](const CalibrateFilterConfig& c, CalibrateFilterResult* r) {
    ::testing::TestPartResultArray results;
    {
      ::testing::ScopedFakeTestPartResultReporter reporter(
          ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &results);
      ::testing::internal::CaptureStdout();
      *r = calibrate_filter_arm(ex_, c);
      log = ::testing::internal::GetCapturedStdout();
    }
    std::string all;
    for (int i = 0; i < results.size(); ++i) all += std::string(results.GetTestPartResult(i).message()) + "\n";
    return all;
  };
  CalibrateFilterResult r;
  cfg.points_file = path;
  bool sealed_at_pair = false;
  ex_.settle = [&] {
    // The separate arm is the only three-submission burst. Even a hang at this point must leave
    // a complete, readable sweep behind.
    if (td_->pending().size() == 3) {
      const auto written = read_calibration_artifact(path);
      sealed_at_pair = written && written->points.size() == planned_points(cfg) &&
                       !written->sweep_verdict_digest.empty() && written->status.state == CalibrationState::Pending;
    }
    td_->completeAll();
  };
  EXPECT_EQ(failures(cfg, &r), "");
  std::size_t pos = 0;
  for (const char* stage : {"row verdict: pending", "calibrate-filter artifact=", "production-chain check",
                            "overcharge check", "row verdict: not measured", "calibrate-filter cold shape="}) {
    pos = log.find(stage, pos);
    ASSERT_NE(pos, std::string::npos) << stage;
    std::printf("calibrate-filter order: %s\n", log.substr(pos, log.find('\n', pos) - pos).c_str());
  }
  if (GetParam() == gpu::DeviceClass::AppleTile) EXPECT_TRUE(sealed_at_pair);
  std::string e;
  // Only the wrapper's quiet after-read exposes the verdict. A trace never passes.
  ASSERT_TRUE(clear_calibration_guard(path, false, &e)) << e;
  const std::optional<CalibrationArtifact> a = read_calibration_artifact(path, &e);
  ASSERT_TRUE(a) << e;
  EXPECT_EQ(a->status.state, CalibrationState::Refused);
  ASSERT_EQ(a->points.size(), r.points.size());
  for (std::size_t i = 0; i < r.points.size(); ++i) {
    EXPECT_EQ(a->points[i].samples_ns, r.points[i].samples_ns);
    EXPECT_EQ(a->points[i].executor, "trace");
    EXPECT_FALSE(a->points[i].eligible);
  }
  // The sitting's notes: the warm-up's rounds before the points, the cold arm's line after the end.
  ASSERT_GE(a->notes.size(), 2u);
  EXPECT_EQ(a->notes.front().rfind("calibrate-filter warmup shape=", 0), 0u) << a->notes.front();
  EXPECT_EQ(a->notes.back().rfind("calibrate-filter cold shape=", 0), 0u) << a->notes.back();
  if (GetParam() == gpu::DeviceClass::AppleTile) {
    EXPECT_EQ(std::count_if(a->notes.begin(), a->notes.end(), [](const auto& n) {
      return n.starts_with("calibrate-filter submission-pair ");
    }), 2);
    // No answer to a preflight stamp: not even a partial sweep or a fit. An explicit refusal, not a
    // truncated artifact, reaches the refit.
    td_->timestampChecks(false, true);
    const auto refused = failures(cfg, &r);
    td_->timestampChecks(false);
    EXPECT_NE(refused.find("refused after preflight"), std::string::npos) << refused;
    EXPECT_TRUE(r.points.empty());
    EXPECT_TRUE(r.fits.empty());
    const auto b = read_calibration_artifact(path, &e);
    ASSERT_TRUE(b) << e;
    ASSERT_TRUE(b->refused);
    EXPECT_EQ(b->refused->rule, "preflight");
    EXPECT_TRUE(b->points.empty());
  }
  // A split that does not divide skips its point: the artifact is left incomplete, by name.
  cfg.split_k = {2, 5};
  std::string said = failures(cfg, &r);
  EXPECT_NE(said.find("12 rows do not split into 5 equal chunks"), std::string::npos) << said;
  EXPECT_NE(said.find("left incomplete: 6 of the 8 planned points attempted"), std::string::npos) << said;
  EXPECT_FALSE(read_calibration_artifact(path, &e));
  EXPECT_NE(e.find("no end line"), std::string::npos) << e;
  std::remove(path.c_str());
  // A head that does not write: nothing is measured.
  cfg.split_k = {2};
  cfg.points_file = path + ".no-such-directory/artifact.txt";
  said = failures(cfg, &r);
  EXPECT_NE(said.find("does not open for writing"), std::string::npos) << said;
  EXPECT_TRUE(r.points.empty()) << r.points.size() << " points measured with no artifact to hold them";
  EXPECT_TRUE(r.fits.empty());
}

// A custom plan with no K=1 point must bracket the largest chunk once, not test the multi-chunk total.
TEST_P(Trace, FilterCeilingCoversEveryShapeEvenWithoutASinglePoint) {
  CalibrateFilterConfig cfg;
  cfg.radii = {1};
  cfg.tiny.reset();
  cfg.growing = {{160, 8}};
  cfg.growing_k = {4, 12};
  cfg.split = {{200, 120}};
  cfg.split_k = {12, 4};  // largest chunk is the 30-row one, not the first
  ::testing::internal::CaptureStdout();
  const auto result = calibrate_filter_arm(ex_, cfg);
  const auto log = ::testing::internal::GetCapturedStdout();
  EXPECT_EQ(result.points.size(), planned_points(cfg)) << "diagnostics never enter the fit";
  for (const char* expected : {"ceiling diagnostic shape=grow.160x8.r1 rows=8", "ceiling diagnostic shape=split.200x120.r1 rows=30"}) {
    const auto at = log.find(expected);
    EXPECT_NE(at, std::string::npos) << expected;
    if (at != std::string::npos) EXPECT_EQ(log.find(expected, at + 1), std::string::npos) << expected;
  }
}

// A slow endpoint has high leverage on the intercept even when its relative error is tiny.
// Replay exactly the same points through the artifact to check that the exclusion survives a CPU refit.
TEST_P(Trace, LongFilterEndpointsExtendThePriceRangeWithoutMovingB) {
  CalibrateFilterConfig cfg;
  cfg.growing = {{160, 8}, {320, 8}};
  cfg.tiny_k.push_back(128);  // a custom tiny plan must not leak the endpoint into either reading of B
  cfg.split.clear();
  ::testing::internal::CaptureStdout();
  auto points = calibrate_filter_arm(ex_, cfg).points;
  const auto log = ::testing::internal::GetCapturedStdout();
  EXPECT_EQ(log.find("ceiling diagnostic"), std::string::npos) << "each shape already has K=1";
  for (auto& p : points) {
    ASSERT_TRUE(p.refusal.empty()) << p.refusal;
    p.eligible = true;
    p.executor = "hardware";
    p.validated = false;
    const auto ns = 6000 + 4000 * p.chunks + p.columns.at(2).second / 20 + p.columns.at(3).second / 5 +
                    140 * p.columns.at(4).second + (p.chunks == 128 ? 4000 : 0);
    p.samples_ns.assign(kTimingRepeats, ns);
    const auto empty_ns = p.chunks == 128 ? 20'000 : 6000;
    p.empty_samples_ns.assign(kTimingRepeats, empty_ns);
    p.median_ps = ns * 1000;
    p.empty_median_ps = empty_ns * 1000;
  }
  auto shorter = points;
  std::erase_if(shorter, [](const auto& p) { return p.chunks == 128; });
  const auto specs = calibrate_filter_specs(cfg.run_id, GetParam());
  const auto before = calibrate_cost(shorter, specs.front().spec);
  ASSERT_EQ(before.bracket_ns, 6000u);
  std::string e;
  const auto artifact = parse_calibration_artifact(format_calibration_artifact(specs, points), &e);
  ASSERT_TRUE(artifact) << e;
  ::testing::internal::CaptureStdout();
  const auto replay = refit_filter_artifact(*artifact);
  ::testing::internal::GetCapturedStdout();
  for (const auto& fit : {calibrate_cost(points, specs.front().spec), replay.front().second}) {
    ASSERT_FALSE(fit.refused) << fit.refusal;
    EXPECT_EQ(fit.bracket_ns, before.bracket_ns);
    EXPECT_EQ(fit.empty_median_ns, before.empty_median_ns);
    ASSERT_EQ(fit.intercepts.size(), before.intercepts.size());
    for (std::size_t i = 0; i < fit.intercepts.size(); ++i)
      EXPECT_EQ(fit.intercepts[i].ks, before.intercepts[i].ks) << fit.intercepts[i].shape;
    EXPECT_EQ(fit.fit.front().run_max, 128u);
  }
}

TEST(CalibrateFilter, DispatchCeilingIsNotARunCeiling) {
  RunTime t;
  t.chunks = t.dispatches = 1;
  t.measured_ns = 25'000'000;
  EXPECT_TRUE(filter_dispatch_refusal(t).empty());
  t.measured_ns = 25'000'001;
  EXPECT_NE(filter_dispatch_refusal(t).find("25 ms"), std::string::npos);
  t.chunks = t.dispatches = 2;
  EXPECT_TRUE(filter_dispatch_refusal(t).empty());
}

TEST_P(Trace, CalibrationRefusesTheDispatchCeilingByName) {
  std::string error;
  const auto k = chunk_kernels(ex_, {"g.run.filter", 4}, 1, &error, RunCosts::Sweep);
  ASSERT_TRUE(k.exec.pipelines) << error;
  const auto too_high = chunk_rows_ceiling(k, 3840) + 1;
  EXPECT_FALSE(chunk_run(k, {1, 3840, too_high}, "over", ChunkBrackets::Once, &error).build);
  EXPECT_NE(error.find("25 ms"), std::string::npos) << error;
}

// The filter's sitting plan passes the plan check (calibrate.h, plan_recovery) before it meets a device: its 158 points
// built by the arm itself (shapes, K, radii, declared D, recorded counts, brackets), given times from a known row
// (fixed 8 us, taps 0.05 ns, texels 0.2 ns, depth 0.14 us; B 6 us). Noise-free, the final row is exactly the truth x 1.10, rounded
// up. Perturbed as a sitting is (each pass's work within +-2%, the empty bracket 1 ns off B, whole-ns medians, fixed
// seeds), and scattered within each pass as well, every term's final figure stays at or above its truth and within 1.5
// times it, the Cost Calibrated. (vulkan_core is not the sitting's class.)
TEST_P(Trace, CalibrateFilterPlanRecoversAKnownRow) {
  if (GetParam() != gpu::DeviceClass::AppleTile)
    GTEST_SKIP() << "the sitting's plan is the mini's (apple_tile); vulkan_core's 65535-group dispatch limit refuses "
                    "graph-cost's g.encode at 3840 x 2160";
  ::testing::internal::CaptureStdout();
  const CalibrateFilterResult r = calibrate_filter_arm(ex_, CalibrateFilterConfig{});
  ::testing::internal::GetCapturedStdout();
  ASSERT_EQ(r.points.size(), 158u);
  for (std::uint32_t pass : {0u, 1u}) {
    bool whole = false, deep = false;
    for (const auto& pt : r.points) {
      if (pt.pass != pass) continue;
      if (pt.shape == "split.3840x2160.r4" && pt.chunks == 1) {
        ASSERT_EQ(pt.chunk_columns.size(), 1u);
        EXPECT_EQ(pt.columns.at(2).second, 680'140'800u);
        EXPECT_EQ(pt.columns.at(3).second, 8'294'400u);
        whole = true;
      }
      if (pt.chunks == 128 && pt.chunk_dispatches == std::vector<std::uint32_t>(128, 1)) deep = true;
    }
    EXPECT_TRUE(whole) << pass;
    EXPECT_TRUE(deep) << pass;
  }
  std::vector<SweepPoint> plan = r.points;
  for (SweepPoint& p : plan) {
    ASSERT_EQ(p.refusal, "") << p.shape;
    p.eligible = true;  // the trace device's timings are replaced by the synthetic sitting's
    p.device_class = GetParam();
  }
  for (const auto& [name, terms, truth] :
       {std::tuple<std::string, std::vector<std::string>, std::map<std::string, double>>{
            std::string(kFilterRowFit), {"fixed", "taps", "texels", "depth"},
            {{"fixed", 8e6}, {"taps", 50}, {"texels", 200}, {"depth", 140e3}}}}) {
    CalibrationSpec spec;
    spec.terms = terms;
    spec.run_id = "plan";
    spec.device_class = GetParam();
    SyntheticSitting exact;
    exact.truth_ps = truth;
    const PlanRecovery e = plan_recovery(plan, spec, exact, 1.10 + 1e-9);
    ASSERT_TRUE(e.ok) << name << ": " << (e.lines.empty() ? "" : e.lines[0]);
    EXPECT_EQ(e.fit.provenance, Cost::Provenance::Calibrated) << name << ": " << e.fit.refusal;
    for (const TermRecovery& t : e.terms) {
      EXPECT_EQ(t.final_fs, std::uint64_t(t.truth_ps * 1100)) << name << " " << t.name;
      std::printf("calibrate-filter plan %s noise-free %s: ratio %.6f (asserted: exactly ceil(truth x 1.10))\n", name.c_str(),
                  t.name.c_str(), t.ratio);
    }
    std::printf("calibrate-filter plan %s noise-free slack %.4f\n", name.c_str(), e.fit.slack);
    // The swept depth is the kind's whole domain, radius 0 to 4: 2 to 82 taps a texel, a dispatch.
    for (const SweptRange& r : e.fit.swept)
      if (r.name == "depth") EXPECT_TRUE(r.per_dispatch && r.min == filter_taps(0) && r.max == filter_taps(kFilterMaxRadius)) << r.min << " to " << r.max;
    EXPECT_LE(e.fit.slack, 1.5) << name;
    std::map<std::string, std::pair<double, double>> worst;  // per term, the least and the largest final ratio
    std::map<std::string, double> amplification;             // per term, the worst |fitted/truth - 1| / the spread
    std::size_t provisional = 0;
    std::mt19937 rng(20261215);
    std::uniform_real_distribution<double> spread(0.98, 1.02);
    for (int seed = 0; seed < 16; ++seed) {
      SyntheticSitting s = exact;
      s.pass_scale = {spread(rng), spread(rng)};
      s.empty_offset_ns = seed % 2 ? 1 : -1;
      const PlanRecovery p = plan_recovery(plan, spec, s, 1.5);
      std::string lines;
      for (const std::string& l : p.lines) lines += l + "\n";
      EXPECT_TRUE(p.ok) << name << " draw " << seed << " (pass scales " << s.pass_scale[0] << ", " << s.pass_scale[1]
                        << ", empty off " << s.empty_offset_ns << " ns):\n" << lines << p.fit.refusal;
      for (const TermRecovery& t : p.terms) {
        auto& [lo, hi] = worst.try_emplace(t.name, t.ratio, t.ratio).first->second;
        lo = std::min(lo, t.ratio), hi = std::max(hi, t.ratio);
      }
      // The targets' relative error: the passes' work off 1, or the bracket's 1 ns against the smallest run.
      const double spread = std::max({std::fabs(s.pass_scale[0] - 1), std::fabs(s.pass_scale[1] - 1), 1e-6});
      for (const TermFit& f : p.fit.fit) {
        const double a = std::fabs(f.fitted_ps / truth.at(f.name) - 1) / spread;
        amplification[f.name] = std::max(amplification[f.name], a);
      }
      if (p.fit.provenance != Cost::Provenance::Calibrated) {
        ++provisional;
        std::printf("calibrate-filter plan %s perturbed draw %d provisional: %s\n", name.c_str(), seed, p.fit.refusal.c_str());
      }
    }
    for (const auto& [term, range] : worst)
      std::printf("calibrate-filter plan %s perturbed %s: final ratio %.6f to %.6f (asserted: 1 to 1.5), amplification %.3f\n",
                  name.c_str(), term.c_str(), range.first, range.second, amplification[term]);
    EXPECT_EQ(provisional, 0u) << name;
    // Scattered within each pass too (each point's work within +-1%): long shapes' intercepts spread past B and do
    // not qualify; the 80 x 2 shape's carry B, and the plan still passes.
    std::map<std::string, std::pair<double, double>> scattered;
    std::set<std::string> qualifying;
    double slack = 0;
    for (int seed = 0; seed < 8; ++seed) {
      SyntheticSitting s = exact;
      s.pass_scale = {spread(rng), spread(rng)};
      s.empty_offset_ns = seed % 2 ? 1 : -1;
      s.point_noise = 0.01;
      s.seed = std::uint32_t(seed + 1);
      const PlanRecovery p = plan_recovery(plan, spec, s, 1.5);
      std::string lines;
      for (const std::string& l : p.lines) lines += l + "\n";
      EXPECT_TRUE(p.ok) << name << " scattered draw " << seed << ":\n" << lines << p.fit.refusal;
      EXPECT_EQ(p.fit.provenance, Cost::Provenance::Calibrated) << name << " scattered draw " << seed << ": " << p.fit.refusal;
      slack = std::max(slack, p.fit.slack);
      for (const BracketReading& b : p.fit.intercepts)
        if (b.qualified) qualifying.insert(b.shape.substr(0, b.shape.rfind('.')));
      for (const TermRecovery& t : p.terms) {
        auto& [lo, hi] = scattered.try_emplace(t.name, t.ratio, t.ratio).first->second;
        lo = std::min(lo, t.ratio), hi = std::max(hi, t.ratio);
      }
    }
    std::string shapes;
    for (const std::string& q : qualifying) shapes += " " + q;
    for (const auto& [term, range] : scattered)
      std::printf("calibrate-filter plan %s scattered %s: final ratio %.6f to %.6f (asserted: 1 to 1.5; qualifying shapes:%s)\n",
                  name.c_str(), term.c_str(), range.first, range.second, shapes.c_str());
    EXPECT_TRUE(qualifying.count("grow.80x2")) << shapes;
    std::printf("calibrate-filter plan %s scattered slack at most %.4f\n", name.c_str(), slack);
  }
}

// GraphCost.StampGaps's arm on the trace device (no commit times there): every chain cut into K chunks of one recording,
// every bracket answered, the stamp-free chain's K chunks inside one bracket; and its lines' fixed form.
TEST_P(Trace, StampGapsChainsHoldTheirShape) {
  StampGapsConfig cfg;
  cfg.short_width = 64, cfg.control_width = 96, cfg.control_rows = 3;
  ::testing::internal::CaptureStdout();
  stamp_gaps_arm(ex_, cfg, {});
  const std::string out = ::testing::internal::GetCapturedStdout();
  const auto count = [&](const std::string& part) {
    std::size_t n = 0;
    for (std::size_t at = out.find(part); at != std::string::npos; at = out.find(part, at + 1)) ++n;
    return n;
  };
  const std::size_t executions = kTimingWarmups + kTimingRepeats;
  EXPECT_EQ(count("stampgaps chain=short repeat="), executions * (60 + 1)) << out.substr(0, 2000);
  EXPECT_EQ(count("stampgaps chain=control repeat="), executions * (60 + 1));
  EXPECT_EQ(count("stampgaps chain=stampfree repeat="), executions * 2);
  EXPECT_EQ(count(" kind=chunk chunk=57 "), executions * 2);
  EXPECT_EQ(count(" stamps=120 commits=na "), executions * 2) << "60 dispatches bracketed: 120 stamps, one submission";
  EXPECT_NE(out.find("stampgaps chain=short repeat=3 warmup=0 index=13 serial="), std::string::npos);
  EXPECT_NE(out.find(" chunks=58 "), std::string::npos);
  EXPECT_NE(out.find("not a measurement (the device runs no kernels)"), std::string::npos);
  std::printf("%s", out.substr(0, out.find('\n', out.find("index=2 ")) + 1).c_str());
}
TEST(StampGaps, CommitMappingAndGaps) {
  EXPECT_EQ(commit_mapping_error(120, 120), "");
  EXPECT_EQ(commit_mapping_error(120, 121), "");
  EXPECT_NE(commit_mapping_error(120, 119), "");
  EXPECT_NE(commit_mapping_error(120, 122), "");
  // Commit 0 ends with stamp 0; the dispatch opened by stamp 0 is commit 1: idle 2 us after commit 0, span 5 us.
  const std::vector<std::pair<double, double>> t{{1.0, 1.000010}, {1.000012, 1.000017}, {1.000017, 1.0000171}};
  CommitGap g = commit_gap(t, 0);
  EXPECT_EQ(g.idle_ns, std::optional<std::int64_t>(2000));
  EXPECT_EQ(g.commit_ns, std::optional<std::int64_t>(5000));
  EXPECT_FALSE(commit_gap(t, 2).idle_ns.has_value()) << "past the submission's commits";
  const std::vector<std::pair<double, double>> unreported{{1.0, 0.0}, {1.000012, 1.000017}};
  g = commit_gap(unreported, 0);
  EXPECT_FALSE(g.idle_ns.has_value()) << "Metal reported no end for the commit before";
  EXPECT_EQ(g.commit_ns, std::optional<std::int64_t>(5000));
}
// What graph-cost's runs arm prints, on the trace device: the elided products against their rings, and a dependency
// per band where the whole lowering has one per stage.
TEST_P(Trace, RunFiguresForTheCostArm) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  const RunChain& ch = run_chains()[2];  // four stages, two filters, binary16 products elided
  const Outcome whole = execute(rx, run_of(ch, "figures.whole", 200, 150, {{"band_bytes", 0}}));
  const Outcome banded = execute(rx, run_of(ch, "figures.n7", 200, 150, {{"band_bytes", 22 * run_row_bytes(ch, 200)}}));
  ASSERT_EQ(whole.error, "");
  ASSERT_EQ(banded.error, "");
  ASSERT_EQ(banded.runs.size(), 1u);
  const RunFigure& f = banded.runs[0];
  EXPECT_EQ(f.bands, 7u);
  EXPECT_EQ(f.elided, 3u) << "every product but the last stage's is kept in run order";
  EXPECT_EQ(f.elided_bytes, 200ull * 150 * (16 + 8 + 16)) << "the filters' binary32, the lerp's binary16";
  // Rings of 22 rows plus twice the reach of the stage reading them: only the second filter's 2 (stage 2 reads stage 1).
  EXPECT_EQ(f.ring_bytes, 200ull * (16 * 22 + 8 * (22 + 4) + 16 * 22));
  EXPECT_GT(banded.dependencies, whole.dependencies) << "a band's stages each wait for the one before";
  EXPECT_GT(banded.record_ms, 0.0);
}
// One-row bands over reaches 4 and 1: the last band flushes every lagged stage to the frame's end, so a ring must hold
// what the final dispatch writes before the next stage reads it, not a steady band's span. Product by product (all
// binary32): the over's 9 rows (1 + 2 * 4, steady and last alike), the first filter's 7 (its flush of 5 rows read
// with the second filter's reach of 1 below), the second filter's 6 (its flush, read by the lerp whole).
TEST_P(Trace, RingsHoldTheLastBandsFlush) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  const RunChain& ch = run_chains()[3];  // over32.filter4.filter1.lerp32
  const Outcome banded = execute(rx, run_of(ch, "rings.onerow", 200, 150, {{"band_bytes", 1}}));
  ASSERT_EQ(banded.error, "");
  ASSERT_EQ(banded.runs.size(), 1u);
  EXPECT_EQ(banded.runs[0].bands, 150u);
  EXPECT_EQ(banded.runs[0].ring_bytes, 200ull * 16 * (9 + 7 + 6));
}
// The oracle's structure check reads the passes the unit emitted, not only their total: one full-raster pass per stage
// under an unchanged multi-band site covers every row once, and is refused; so is a band's pass moved to another band.
TEST_P(Trace, RunStructureRefusesPassesOffTheSchedule) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  const RunChain& ch = run_chains()[2];
  const RunConfig cfg = run_configs(ch, 200, 150, false)[3];  // 7 bands of 22 rows
  ASSERT_EQ(cfg.bands, 7u);
  const Outcome o = execute(rx, run_of(ch, "structure." + cfg.name, 200, 150, cfg.tuning));
  ASSERT_EQ(o.error, "");
  ASSERT_EQ(run_structure(o, ch, cfg, 200, 150), "");
  Outcome whole_passes = o;
  for (auto& stage : whole_passes.runs[0].rects) stage = {{0, 0, 0, 200, 150}};
  EXPECT_NE(run_structure(whole_passes, ch, cfg, 200, 150), "") << "one pass per stage over the whole raster";
  Outcome moved = o;
  moved.runs[0].rects[1].back().band -= 1;
  EXPECT_NE(run_structure(moved, ch, cfg, 200, 150), "") << "the last band's pass taken as the band before's";
  // A band the time rule lets whole, emitted as two full-width halves: every row covered once, one dispatch too many.
  Outcome split = o;
  auto& first = split.runs[0].rects[0];
  ASSERT_FALSE(first.empty());
  RunFigure::Rect& r = first.front();
  ASSERT_GE(r.height, 2u);
  const RunFigure::Rect lower{r.band, r.x, r.y + r.height / 2, r.width, r.height - r.height / 2};
  r.height /= 2;
  first.insert(first.begin() + 1, lower);
  EXPECT_NE(run_structure(split, ch, cfg, 200, 150), "") << "a band split where the time rule takes it whole";
}
// The published chain: the Producer unit's run divides band_bytes by its own stages' row bytes (a binary32 filter and
// the binary16 shared mad: 24 bytes a pixel), the frame's by its own (two binary32 stages: 32), and its passes count
// in the per-frame total.
TEST_P(Trace, PublishedRunsTakeEachUnitsOwnRows) {
  std::string e;
  const Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  const RunChain& ch = run_chains()[4];
  ASSERT_TRUE(ch.published);
  const std::uint64_t budget = 200ull * 96 * 10;  // 40 rows of the head's, 30 of the tail's
  const RunConfig cfg{"published", {{"band_bytes", budget}}, 0, 0};
  const Outcome o = execute(rx, run_of(ch, "published.rows", 200, 150, cfg.tuning));
  ASSERT_EQ(o.error, "");
  EXPECT_EQ(run_structure(o, ch, cfg, 200, 150), "");
  ASSERT_EQ(o.runs.size(), 2u);
  EXPECT_EQ(o.runs[0].band_rows, 40u);
  EXPECT_EQ(o.runs[1].band_rows, 30u);
  EXPECT_GE(o.all_passes, o.passes.size() + o.runs[0].passes) << "the Producer unit's run is in the total";
  EXPECT_EQ(o.segments_timed, 0u) << "the trace device times nothing";
  EXPECT_GT(o.segments_run, 0u);
}
// The GPU time is each submission's interval from the Completion its wait returns, not the segment hook's, which
// carries none: a waited Completion given an interval (the trace device times nothing) is summed, every segment counted
// as timed, and the span runs from the first start to the last end.
TEST_P(Trace, TheGpuIntervalIsTheWaitedCompletions) {
  std::string e;
  Exec rx = runs_exec(ex_, &e);
  ASSERT_TRUE(rx.pipelines) << e;
  gpu::Device* dev = rx.device;
  std::vector<gpu::Serial> asked;
  rx.completion = [dev, &asked](gpu::Serial s) {
    gpu::Completion c = dev->wait(s);
    asked.push_back(s);
    c.gpuStartNs = 1000 * s, c.gpuEndNs = 1000 * s + 250;
    return c;
  };
  const RunChain& ch = run_chains()[4];  // the published chain: two units, so more than one submission
  const Outcome o = execute(rx, run_of(ch, "published.waited", 200, 150, {{"band_bytes", 200ull * 96 * 10}}));
  ASSERT_EQ(o.error, "");
  ASSERT_GT(o.segments_run, 1u);
  EXPECT_EQ(asked.size(), o.segments_run) << "each submission's Completion is asked for by its serial";
  EXPECT_EQ(o.segments_timed, o.segments_run);
  EXPECT_EQ(o.gpu_ns, 250ull * o.segments_run);
  if (!asked.empty()) EXPECT_EQ(o.gpu_span_ns, 1000 * (asked.back() - asked.front()) + 250);
}
// The recorded hardware rounding runs its graphs; the trace device runs no kernel, so nothing is compared or printed.
TEST_P(Trace, HardwareRoundingRecorded) {
  const std::string report = hardware_rounding_record(ex_);
  EXPECT_EQ(report, "");  // the trace device runs no kernel: nothing is compared, on either class
}
// The probe of the pin's evidence plans, records, completes and lets its frame go (the trace device runs no kernel, so
// its words say nothing here: the classification is tested on CPU-made words below).
TEST_P(Trace, PinEvidenceProbeRuns) {
  const std::uint64_t before = td_->device().frameBudget().used();
  std::string e;
  gpu::trace::TraceDevice* td = td_.get();
  const std::vector<std::uint32_t> w =
      run_probe(td_->device(), palladion::graph::probe::probe(), [td] { td->completeAll(); }, &e);
  EXPECT_EQ(e, "");
  EXPECT_EQ(w.size(), 8u);
  EXPECT_EQ(td_->device().frameBudget().used(), before);
}
// The store probe the same way: its two passes plan, record, complete, and its frame is let go.
TEST_P(Trace, StoreProbeRuns) {
  const std::uint64_t before = td_->device().frameBudget().used();
  std::string e;
  gpu::trace::TraceDevice* td = td_.get();
  const std::vector<std::uint32_t> w =
      run_store_probe(td_->device(), palladion::graph::probe::store_probe(), [td] { td->completeAll(); }, &e);
  EXPECT_EQ(e, "");
  EXPECT_EQ(w.size(), 32u);
  EXPECT_EQ(td_->device().frameBudget().used(), before);
}
// The fragment probe: its render pass and the load after it plan, record, complete, and its frame is let go.
TEST_P(Trace, FragmentProbeRuns) {
  const std::uint64_t before = td_->device().frameBudget().used();
  std::string e;
  gpu::trace::TraceDevice* td = td_.get();
  const std::vector<std::uint32_t> w =
      run_fragment_probe(td_->device(), palladion::graph::probe::store_probe(), [td] { td->completeAll(); }, &e);
  EXPECT_EQ(e, "");
  EXPECT_EQ(w.size(), 16u);
  EXPECT_EQ(td_->device().frameBudget().used(), before);
}
// The 8-bit probe the same way: its dispatches plan, record, complete, its words come back two per input, and its frame
// is let go.
TEST_P(Trace, Unorm8ProbeRuns) {
  const std::uint64_t before = td_->device().frameBudget().used();
  std::string e;
  gpu::trace::TraceDevice* td = td_.get();
  const std::vector<float> in = unorm8_boundary_inputs();
  const std::vector<std::uint32_t> w =
      run_unorm8_probe(td_->device(), palladion::graph::shaders::unorm8_check(), in, [td] { td->completeAll(); }, &e);
  EXPECT_EQ(e, "");
  EXPECT_EQ(w.size(), in.size() * 2);
  EXPECT_EQ(td_->device().frameBudget().used(), before);
}
TEST_P(Trace, TheWholeJobRuns) {
  const auto pooled = job_captures(ex_);
  ASSERT_FALSE(pooled.empty());
  ex_.reuse_scratch = false;
  const auto separate = job_captures(ex_);
  ASSERT_EQ(separate.size(), pooled.size());
  for (std::size_t i = 0; i < pooled.size(); ++i) EXPECT_EQ(separate[i].size(), pooled[i].size()) << i;
}

// The per-lifetime fill's runs (register_lifetime), which graph-check compares on a GPU: g.lifetime and its negative
// control g.lifetime.false each plan, instantiate, record and complete under reuse off, and under reuse with no fill
// and with each of two fills, the two staging slots sharing one under reuse (the trace device runs no kernel: where
// the fills land is instance_test's
// LifetimeLocal.TheLifetimeFillGoesBeforeEachLifetimesFirstWrite).
TEST_P(Trace, TheLifetimeRunsRunUnderEveryFill) {
  std::string error;
  Exec ex = lifetime_exec(ex_, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  for (const bool lie : {false, true}) {
    std::uint32_t separate = 0;
    for (const auto& [reuse, fill] : {std::pair{false, 0u}, std::pair{true, 0u}, std::pair{true, 1u}, std::pair{true, 2u}}) {
      ex.reuse_scratch = reuse;
      ex.lifetime_fill = fill;
      const check::Run r = lifetime_run(lie);
      const Outcome o = execute(ex, r);
      EXPECT_EQ(o.error, "") << r.name << " reuse " << reuse << " fill " << fill;
      EXPECT_FALSE(o.captures.empty()) << r.name;
      // Reuse puts both nodes' staging in one slot, whose two lifetimes each begin with a fill under a fill.
      if (!reuse) separate = o.own_byte_slots;
      EXPECT_EQ(o.own_byte_slots + (reuse ? 1 : 0), separate) << r.name << " reuse " << reuse;
      EXPECT_EQ(o.fills(".staging"), fill ? 2u : 0u) << r.name << " fill " << fill;
    }
  }
}

// GraphCheck.Runs' cut-Write arm on the trace device: its structure (each g.cutstage's stage cut into chunks, the two
// staging slots shared under reuse, a fill per lifetime) and its runs complete; its bytes are a GPU's.
TEST_P(Trace, TheCutWriteArmRuns) { cut_write_arm(ex_); }

// GraphCheck.ChunksAsLongAsTheirWorkAllows' arm on the trace device: its chunks' lengths, and its runs complete.
TEST_P(Trace, TheUnevenArmRuns) { uneven_arm(ex_); }

// GraphCheck.DefinedByAnother's arm on the trace device: its runs complete, and a fill goes before each ink's pixels.
TEST_P(Trace, TheDefinedArmRuns) { defined_arm(ex_); }

// GraphCheck.TableAPassWritesAsItIsRecorded's arm on the trace device: its runs complete, the sum cut into chunks.
TEST_P(Trace, TheTableArmRuns) { table_arm(ex_); }

// GraphCheck.ProductsMadeAheadOfTheirFrame's arm on the trace device: the pack is one unit that captures nothing, and the
// frame after it reads what it made.
TEST_P(Trace, TheOnlyArmRuns) { only_arm(ex_); }

// GraphCheck.AFrameWithoutAnOwnSlot's arm on the trace device: its runs complete, with the passes and slots of the member
// that declares none.
TEST_P(Trace, TheAbsentArmRuns) { absent_arm(ex_); }

// GraphCheck.WhatIsFoundThroughAnAddress's arm on the trace device: its runs complete, and the last pass reads the list it
// finds through the table only where the table says what it holds.
TEST_P(Trace, TheHoldsArmRuns) { holds_arm(ex_); }

// GraphCheck.Recycle's arm on the trace device: every gpu_subset() cell of the class plans, instantiates, records and
// completes recycled and staged, recycling every view of the recycled run in one group in each attempt, and an
// overflow cell is retried once. The trace device runs no kernel, so the hook writes what a view's resolve writes on a
// GPU, by the same rule as its record callback (kinds.cpp, register_recycle): into the judged report, the view's
// `demand` where it exceeds the records of the store bound to that resolve pass, else 0. The bytes are a GPU's.
RecycleHook recycle_hook(gpu::trace::TraceDevice& td) {
  return [&td](const Instance& I, std::uint32_t unit, std::uint32_t segment, gpu::Recording& rec, std::uint32_t) {
    const Unit& u = I.units[unit];
    for (const JudgedSegment& j : u.judged) {
      if (j.segment != segment) continue;
      // The store the work's resolve (its template 1) writes: its template use 0, y10.v1's fifth component.
      std::uint64_t records = 0;
      for (std::uint32_t p = 0; p < u.passes.size(); ++p) {
        const PassSite& site = u.passes[p];
        if (site.kind != PassSite::Kind::Work || site.work != j.work || site.tmpl != 1 || site.uses.empty()) continue;
        for (std::uint32_t k : site.uses[0])
          records = u.graph.slots[u.graph.uses[u.graph.passes[p].firstUse + k].slot].bytes / 64;
      }
      const std::uint32_t asked = I.works[j.work].nodes.front()->params[1].u;
      const std::uint32_t demand = asked > records ? asked : 0;
      for (std::uint32_t r : j.readbacks) {
        std::span<std::byte> b = td.bytes(rec, r);
        std::memset(b.data(), 0, b.size());
        if (b.size() >= 4) std::memcpy(b.data(), &demand, 4);
      }
    }
  };
}

// The eight steps share a learned id, not a judgment. Only step 7 overflows; the fold must
// still see the original stores of the seven accepted steps, and the grown store of the eighth.
TEST_P(Trace, OnlyTheFailedViewGrowsAndTheFoldReadsTheWrittenSizes) {
  std::string error;
  const auto ex = recycle_exec(ex_, false, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  const auto simulate = recycle_hook(*td_);
  for (const auto& g : recycle::gpu_subset()) {
    if (g.cell.cls != GetParam() || g.overflow != 7) continue;
    std::map<std::uint32_t, std::uint32_t> steps;
    std::set<std::uint32_t> reads;
    const auto observe = [&](const Instance& in, std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec,
                             std::uint32_t attempt) {
      simulate(in, ui, seg, rec, attempt);
      if (seg || attempt > 1) return;
      const auto& u = in.units[ui];
      if (!attempt) {
        ASSERT_EQ(u.judged.size(), 8u);
        for (const auto& j : u.judged) {
          const auto& w = in.works[j.work];
          steps.emplace(w.node, w.nodes.front()->params[0].u);
        }
        ASSERT_EQ(in.capacities.size(), 1u);
        return;
      }
      ASSERT_EQ(in.demands.size(), 1u);
      EXPECT_EQ(in.demands.begin()->first.role, "store");
      EXPECT_EQ(in.demands.begin()->second, 356u);
      ASSERT_EQ(u.judged.size(), 1u);
      EXPECT_EQ(steps.at(in.works[u.judged.front().work].node), 7u);
      for (std::size_t p = 0; p < u.passes.size(); ++p) {
        const auto& site = u.passes[p];
        if (site.kind != PassSite::Kind::Work || in.works[site.work].implementation != "g.rfold") continue;
        ASSERT_GE(site.uses.size(), 5u);
        for (std::size_t i = 0; i < 5; ++i) {
          ASSERT_EQ(site.uses[i].size(), 1u);
          const auto& use = u.graph.uses[u.graph.passes[p].firstUse + site.uses[i][0]];
          EXPECT_EQ(use.access, gpu::Access::Read);
          const auto step = steps.at(u.slots[use.slot].node);
          EXPECT_EQ(step, site.tmpl);
          const auto& d = u.graph.slots[use.slot];
          EXPECT_EQ(d.carried, step < 7) << step << ":" << i;
          if (i == 4) {
            EXPECT_EQ(d.bytes, (step < 7 ? 256u : 356u) * 64) << step;
            reads.insert(step);
          }
        }
      }
    };
    const auto result = recycle_run(ex, g.cell, g.overflow, observe, {});
    ASSERT_EQ(result.error, "") << g.cell.name();
    ASSERT_EQ(result.cutoffs.size(), 2u);
    EXPECT_EQ(reads.size(), 8u);
    return;
  }
  FAIL() << "no streamed step-7 overflow cell";
}

// Only the recycle arm asks for retries. Each view here is a single work and its five product
// pieces are consumed by the fold. Count the previously reusable prefix in bytes of product data,
// not backend allocation sizes. The plan probe only inspects first instances.
TEST_P(Trace, JudgedCarryDiagnostic) {
  std::size_t attempts = 0, losses = 0, replay_works = 0;
  std::uint64_t replay_bytes = 0;
  for (bool recycled : {false, true}) {
    std::string error;
    const auto ex = recycle_exec(ex_, recycled, &error);
    ASSERT_TRUE(ex.pipelines) << error;
    for (const auto& g : recycle::gpu_subset()) {
      if (g.cell.cls != GetParam() || g.overflow < 0) continue;
      const auto simulate = recycle_hook(*td_);
      const Unit* first = nullptr;
      std::map<std::uint32_t, std::uint64_t> prefix;
      std::uint64_t bytes = 0, carried_bytes = 0;
      std::size_t works = 0;
      const auto observe = [&](const Instance& in, std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec,
                               std::uint32_t attempt) {
        simulate(in, ui, seg, rec, attempt);
        const auto& u = in.units[ui];
        if (!attempt) first = &u;
        if (attempt != 1 || seg) return;
        for (auto w : u.works)
          if (const auto it = prefix.find(in.works[w].node); it != prefix.end()) {
            ++works;
            bytes += it->second;
          }
        for (std::size_t s = 0; s < u.slots.size(); ++s)
          if (const auto& d = u.graph.slots[s]; d.carried)
            carried_bytes += d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) : d.bytes;
      };
      const auto before = [&](const std::vector<UnitOutcome>& outcomes) {
        const auto c = cutoff(outcomes.back());
        if (!first || !c) return;
        for (std::size_t s = 0; s < first->slots.size(); ++s) {
          const auto& site = first->slots[s];
          const auto& d = first->graph.slots[s];
          if (site.role != SlotSite::Role::Product || site.shadow || !d.kept || d.own != gpu::Ownership::FrameLocal ||
              site.last_segment < 0 || site.last_segment >= std::int32_t(*c)) continue;
          prefix[site.node] += d.kind == gpu::SlotKind::Texture ? gpu::textureBytes(d.texture) : d.bytes;
        }
      };
      const auto result = recycle_run(ex, g.cell, g.overflow, observe, before);
      ASSERT_EQ(result.error, "") << g.cell.name();
      ASSERT_EQ(result.cutoffs.size(), 2u);
      ++attempts;
      if (works) ++losses;
      replay_works += works;
      replay_bytes += bytes;
      std::printf("carry diagnostic: %s %s overflow=%d earlier_works=%zu retained_bytes=%llu replay_works=%zu replay_bytes=%llu\n",
                  g.cell.name().c_str(), recycled ? "recycled" : "staged", g.overflow, prefix.size(),
                  (unsigned long long)carried_bytes, works, (unsigned long long)bytes);
    }
  }
  std::printf("carry diagnostic: %s lost=%zu retries=%zu replay_works=%zu replay_bytes=%llu plan_probe_retries=0\n",
              gpu::className(GetParam()), losses, attempts, replay_works, (unsigned long long)replay_bytes);
}

TEST_P(Trace, TheRecycleArmRuns) { recycle_arm(ex_, recycle_hook(*td_)); }

TEST_P(Trace, TheHostedArmRuns) { hosted_arm(ex_, recycle_hook(*td_)); }

// GraphCheck.NeededAndALyingReader's arm on the trace device: the grants of every attempt and the fills; its bytes are a
// GPU's.
TEST_P(Trace, TheNeededArmRuns) { needed_arm(ex_, recycle_hook(*td_)); }

// The hook writes what the GPU's resolve writes, so a retry that did not grow the overflowing view's store overflows
// again, as on a GPU: with the verdicts' demands dropped before each retry (the store stays 256 records for a demand of
// 356), the cell's run never fits; with them, it fits at its second attempt.
TEST_P(Trace, AnOverflowWhoseStoreDidNotGrowOverflowsAgain) {
  std::string error;
  const Exec ex = recycle_exec(ex_, true, &error);
  ASSERT_TRUE(ex.pipelines) << error;
  for (const recycle::GpuCase& g : recycle::gpu_subset()) {
    if (g.cell.cls != GetParam() || g.overflow < 0) continue;
    const Recycled grown = recycle_run(ex, g.cell, g.overflow, recycle_hook(*td_));
    EXPECT_EQ(grown.error, "") << g.cell.name();
    EXPECT_EQ(grown.recycling.size(), 2u) << g.cell.name();
    const Recycled held = recycle_run(ex, g.cell, g.overflow, recycle_hook(*td_), [](std::vector<UnitOutcome>& o) {
      for (UnitOutcome& u : o)
        for (SegmentOutcome& s : u) s.verdict.demands.clear();
    });
    EXPECT_NE(held.error.find("still overflowing"), std::string::npos)
        << g.cell.name() << ": a retry on the store it overflowed fit (" << held.recycling.size() << " attempts) "
        << held.error;
  }
}

// The arm's negative control: with the recycled run's world declaring nothing, the arm fails, in every attempt of every
// cell of the class (5 cells, 2 of them retried, on apple_tile; 4, 2 retried, on vulkan_core), by recycling's names and
// nothing else.
TEST_P(Trace, TheRecycleArmFailsWhenNothingIsRecycled) {
  ::testing::TestPartResultArray failures;
  {
    ::testing::ScopedFakeTestPartResultReporter reporter(
        ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &failures);
    recycle_arm(ex_, recycle_hook(*td_), true);
  }
  std::size_t applied = 0, groups = 0;
  for (int i = 0; i < failures.size(); ++i) {
    const std::string m = failures.GetTestPartResult(i).message();
    if (m.find("recycling did not apply") != std::string::npos) ++applied;
    else if (m.find("recycling's groups") != std::string::npos) ++groups;
    else ADD_FAILURE() << "another failure than recycling's: " << m;
  }
  const std::size_t attempts = GetParam() == gpu::DeviceClass::AppleTile ? 7 : 6;
  EXPECT_EQ(applied, attempts);
  EXPECT_EQ(groups, attempts);
}

// The pointwise kinds alone: nine runs among the acceptance runs// The pointwise kinds alone: nine runs among the acceptance runs (so the oracle and poison passes cross-check them),
// each planned, run and captured, g.lerp.u8 and g.over.h16 among them. Their words against the model are a GPU's.
TEST_P(Trace, ThePointwiseKindsAloneRunAmongTheAcceptanceRuns) {
  std::set<std::string> names;
  for (const check::Run& r : acceptance_runs()) names.insert(r.name);
  for (const char* k : {"g.mad.h16", "g.mad.u8", "g.mad.f32", "g.over.h16", "g.over.u8", "g.over.f32", "g.lerp.h16",
                        "g.lerp.u8", "g.lerp.f32"})
    EXPECT_TRUE(names.count(std::string("coverage.") + k)) << k;
  const std::map<std::string, bool> model = pointwise_against_model(ex_, "trace");
  EXPECT_EQ(model.size(), 9u);
}

// A frame let go: after a run no frame memory stays charged, so no handle outlived it (the first part's third
// condition).
TEST_P(Trace, EachRunLetsItsFrameGo) {
  const std::uint64_t before = td_->device().frameBudget().used();
  for (const check::Run& r : acceptance_runs()) {
    const Outcome o = execute(ex_, r);
    EXPECT_EQ(o.error, "");
    EXPECT_EQ(td_->device().frameBudget().used(), before) << r.name;
  }
}

// A record callback that throws on a list's worker thread: the worker is joined, its exception reaches the run as its
// list's error, and the run's frame is let go after its submissions completed (without the join guard the exception
// ends the process).
TEST_P(Trace, AWorkerThatThrowsIsJoinedAndReported) {
  const std::uint64_t before = td_->device().frameBudget().used();
  check::Run r;
  r.name = "throws";
  r.build = [](const RegistrySnapshot& s) {
    GraphBuilder b(s);
    const NodeRef src = b.add("g.source", {Value::u32(1)});
    const NodeRef t = b.add("g.throws", {}, {{Input::of(src)}});
    b.picture(t);
    b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(t)}}));
    return b.build();
  };
  r.tuning = {{"lists_per_frame", 2}};
  const Outcome o = execute(ex_, r);
  EXPECT_NE(o.error.find("threw: g.throws' record callback"), std::string::npos) << o.error;
  EXPECT_EQ(td_->device().frameBudget().used(), before);
}

// ---- The forms' rounding on the CPU: the oracle (exact.h) -------------------------------------------------------------

float host_half(float x) { return float(static_cast<_Float16>(x)); }  // the host's conversion: round to nearest even
std::uint32_t word(float f) { return std::bit_cast<std::uint32_t>(f); }

// roundHalf's integer steps equal the host's float to half to float conversion on every finite value up to the clamp:
// a dense sweep of both signs, and every value near the subnormal range's two ends.
TEST(Forms, RoundHalfIsRoundToNearestEven) {
  std::uint64_t checked = 0;
  const auto check = [&](std::uint32_t u) {
    for (std::uint32_t sign : {0u, 0x80000000u}) {
      const float x = std::bit_cast<float>(u | sign);
      ASSERT_EQ(word(round_half(x)), word(host_half(x))) << std::hexfloat << x;
      ++checked;
    }
  };
  for (std::uint32_t u = 0; u <= 0x477FE000u; u += 61) check(u);  // up to 65504
  for (std::uint32_t c : {0x33000000u, 0x33800000u, 0x387FC000u, 0x38800000u})  // 2^-25, 2^-24, the subnormal ends
    for (std::uint32_t u = c - 70000; u <= c + 70000; ++u) check(u);
  EXPECT_GT(checked, 30000000u);
}

TEST(Forms, RoundHalfAtItsBoundaries) {
  const auto ldx = [](float m, int e) { return std::ldexp(m, e); };
  EXPECT_EQ(round_half(1.0f + ldx(1, -11)), 1.0f);                 // a tie, down to the even neighbour
  EXPECT_EQ(round_half(1.0f + 3 * ldx(1, -11)), 1.0f + ldx(1, -9));  // a tie, up to the even neighbour
  EXPECT_EQ(round_half(-(1.0f + 3 * ldx(1, -11))), -(1.0f + ldx(1, -9)));
  EXPECT_EQ(round_half(ldx(1023, -24)), ldx(1023, -24));            // the largest subnormal half
  EXPECT_EQ(round_half(ldx(1, -14)), ldx(1, -14));                  // the smallest normal half
  EXPECT_EQ(round_half(ldx(2047, -25)), ldx(1, -14));               // their tie, to the even (normal) one
  EXPECT_EQ(round_half(ldx(1, -24)), ldx(1, -24));                  // the smallest subnormal half
  EXPECT_EQ(word(round_half(ldx(1, -25))), 0u);                     // half of it: a tie, to zero (even)
  EXPECT_EQ(round_half(ldx(3, -26)), ldx(1, -24));                  // above that tie
  EXPECT_EQ(word(round_half(ldx(1, -26))), 0u);                     // below every half
  EXPECT_EQ(word(round_half(-ldx(1, -26))), 0x80000000u);           // keeps its sign: -0
  EXPECT_EQ(word(round_half(std::bit_cast<float>(1u))), 0u);        // a binary32 subnormal
  EXPECT_EQ(word(round_half(0.0f)), 0u);
  EXPECT_EQ(word(round_half(-0.0f)), 0x80000000u);
  // The clamp, a decision: no infinity enters a later pass. 65504 and everything above it give 65504.
  EXPECT_EQ(round_half(65504.0f), 65504.0f);
  EXPECT_EQ(round_half(65519.0f), 65504.0f);
  EXPECT_EQ(round_half(65520.0f), 65504.0f);  // the host's conversion gives infinity here
  EXPECT_EQ(round_half(1e30f), 65504.0f);
  EXPECT_EQ(round_half(-INFINITY), -65504.0f);
}

// roundUnorm8 gives each 8-bit code's value exactly: k / 255 correctly rounded to binary32 for all 256 codes, and a
// value already a code's comes back unchanged (carried from 6f13d4d42).
TEST(Forms, RoundUnorm8GivesEachCodeExactly) {
  for (std::uint32_t k = 0; k <= 255; ++k) {
    const float v = round_unorm8(float(k) / 255.0f);
    EXPECT_EQ(v, float(k) / 255.0f) << k;  // k / 255 correctly rounded
    EXPECT_EQ(round_unorm8(v), v) << k;
  }
  EXPECT_EQ(round_unorm8(-1.0f), 0.0f);  // clamped
  EXPECT_EQ(round_unorm8(2.0f), 1.0f);
}

// The 8-bit encode at its decision boundaries: the binary32 neighbours of every half-code point (k + 1/2) / 255, two on
// each side. The model (unorm8_code: c * 255 rounded, + 0.5 rounded, floor) is forms.slang's unorm8Code as the kernels
// compute it. Against the code over the reals (round half up, unorm8_code_exact) it differs at a recorded set of values,
// named and counted here: at each, the sum c * 255 + 0.5 lies within half a binary32 step below the next integer and
// rounds up to it. The same expression with one rounding (fma, what contraction would give) gives the model's code at
// every one of them, and at every binary32 value of [0, 1]: the contraction mark does not decide the 8-bit code.
TEST(Forms, Unorm8EncodeAtEveryHalfCodePoint) {
  const std::vector<float> in = unorm8_boundary_inputs();
  ASSERT_EQ(in.size(), 1020u);
  std::vector<std::string> off;
  for (std::size_t j = 0; j < in.size(); ++j) {
    const float x = in[j];
    const std::uint32_t k = std::uint32_t(j / 4);
    // The inputs straddle (k + 1/2) / 255: two below, two at or above (k = 127's point is 1/2 itself).
    ASSERT_EQ(j % 4 < 2, double(x) * 510.0 < double(2 * k + 1)) << j;
    ASSERT_EQ(unorm8_code_exact(x), j % 4 < 2 ? k : k + 1) << j;
    EXPECT_EQ(unorm8_code_fused(x), unorm8_code(x)) << std::hex << word(x);
    // A deviation exactly at the immediate binary32 predecessor of the point (j % 4 == 1) for k = 0 and k = 128 to 254,
    // and nowhere else.
    const bool deviates_here = j % 4 == 1 && (k == 0 || k >= 128);
    EXPECT_EQ(unorm8_code(x) != unorm8_code_exact(x), deviates_here) << "k " << k << ", input " << j % 4 << ", "
                                                                    << std::hex << word(x);
    if (unorm8_code(x) != unorm8_code_exact(x)) {
      EXPECT_EQ(unorm8_code(x), unorm8_code_exact(x) + 1) << std::hex << word(x);
      char s[48];
      std::snprintf(s, sizeof s, "%08x (k %u: %u, not %u)", word(x), k, unorm8_code(x), unorm8_code_exact(x));
      off.push_back(s);
    }
  }
  std::string names;
  std::vector<std::uint32_t> off_words;
  for (const std::string& o : off) {
    names += (names.empty() ? "" : ", ") + o;
    off_words.push_back(std::uint32_t(std::stoul(o.substr(0, 8), nullptr, 16)));
  }
  std::printf("unorm8Code differs from exact round-half-up at %zu of %zu half-code neighbours: %s\n", off.size(), in.size(),
              names.c_str());
  ASSERT_EQ(off.size(), 128u);
  EXPECT_EQ(off.front().substr(0, 8), "3b008080");
  EXPECT_NE(names.find("3f010101 (k 128: 129, not 128)"), std::string::npos);  // the reviewer's example
  // A code can differ only where c * 255 + 0.5 is within a binary32 step of an integer, which is near a half-code
  // point: every value within 4096 steps of each point (the neighbourhoods do not overlap) gives the same 128, and a
  // strided sweep of all of [0, 1] (every 61st value) finds no other. Contraction changes no code anywhere.
  std::uint64_t off_near = 0, off_strided = 0, fused_differs = 0, checked = 0;
  for (std::size_t j = 1; j < in.size(); j += 4)
    for (std::uint32_t u = word(in[j]) - 4096; u <= word(in[j]) + 4096; ++u) {
      const float x = std::bit_cast<float>(u);
      off_near += unorm8_code(x) != unorm8_code_exact(x);
      fused_differs += unorm8_code_fused(x) != unorm8_code(x);
      ++checked;
    }
  std::uint64_t strided_expected = 0;
  for (std::uint32_t u : off_words) strided_expected += u % 61 == 0;
  for (std::uint32_t u = 0; u <= 0x3F800000u; u += 61) {
    const float x = std::bit_cast<float>(u);
    off_strided += unorm8_code(x) != unorm8_code_exact(x);
    fused_differs += unorm8_code_fused(x) != unorm8_code(x);
    ++checked;
  }
  std::printf("over %llu binary32 values of [0, 1]: %llu off exact round-half-up near the half-code points, %llu on the "
              "stride; %llu where one rounding (fma) gives another code\n",
              (unsigned long long)checked, (unsigned long long)off_near, (unsigned long long)off_strided,
              (unsigned long long)fused_differs);
  EXPECT_EQ(off_near, 128u);
  EXPECT_EQ(off_strided, strided_expected);
  EXPECT_EQ(fused_differs, 0u);
}

// A store whose rounding near a half deviates (NVIDIA's 8-bit store sends a value one binary32 step above a half down)
// cannot reach the 8-bit form: every code's value, scaled back by 255 in binary32 and in binary16-precision
// arithmetic, is within a quarter of its code, far from any half.
TEST(Forms, Unorm8ValuesAreFarFromEveryHalf) {
  for (std::uint32_t k = 0; k <= 255; ++k) {
    const float v = unorm8_value(k);
    const float s32 = v * 255.0f;
    EXPECT_LE(std::fabs(double(s32) - double(k)), 0.25) << k;
    const _Float16 h = static_cast<_Float16>(v);
    const _Float16 s16 = static_cast<_Float16>(h * static_cast<_Float16>(255.0f));
    EXPECT_LE(std::fabs(double(float(s16)) - double(k)), 0.25) << k;
  }
}

// unorm8Value builds k / 255 without a division (k / 255 is the byte k repeated in binary). It gives the same bits as
// the division form it replaced (kept here as it was) and as k / 255 computed wide and rounded once, at every code and
// past 255 (clamped to 1).
float unorm8_value_by_division(std::uint32_t k) {
  if (k == 0) return 0.0f;
  if (k >= 255) return 1.0f;
  const std::uint32_t s = 8u - std::uint32_t(std::bit_width(k) - 1);
  const std::uint32_t n = (k << s) << 23;
  const std::uint32_t q = n / 255u;
  const std::uint32_t r = n - q * 255u;
  const std::uint32_t m = q + (2u * r > 255u ? 1u : 0u);
  return std::bit_cast<float>(((127u - s) << 23) | (m - (1u << 23)));
}
TEST(Forms, Unorm8ValueWithoutTheDivisionGivesTheSameBits) {
  for (std::uint32_t k = 0; k <= 300; ++k) {
    const std::uint32_t c = std::min(k, 255u);
    // k / 255 in long double (at least binary64), then to binary32: the second rounding cannot differ from one, since
    // that needs a run of 28 zeros in the expansion, and the byte k repeated has none.
    const float wide = float(static_cast<long double>(c) / 255.0L);
    EXPECT_EQ(std::bit_cast<std::uint32_t>(unorm8_value(k)), std::bit_cast<std::uint32_t>(unorm8_value_by_division(k)))
        << k;
    EXPECT_EQ(std::bit_cast<std::uint32_t>(unorm8_value(k)), std::bit_cast<std::uint32_t>(wide)) << k;
  }
}

// 3840 x 2160 records on 64 threads a group (graph-cost's encodes take 128) are 129,600 groups, past Vulkan's guaranteed
// 65,535 in x. The ranges cover every record once, in order, each within the limit and filling its groups but the last.
TEST(CostDispatch, RecordRangesStayWithinTheGroupLimit) {
  const std::uint32_t n = 3840u * 2160u;
  const std::vector<RecordRange> r = record_ranges(n, 64, 65535);
  ASSERT_EQ(r.size(), 2u);
  std::uint32_t next = 0;
  for (std::size_t i = 0; i < r.size(); ++i) {
    EXPECT_EQ(r[i].first, next);
    EXPECT_LE(r[i].groups, 65535u);
    EXPECT_EQ(r[i].groups, (r[i].count + 63) / 64);
    if (i + 1 < r.size()) EXPECT_EQ(r[i].count, r[i].groups * 64u);
    next += r[i].count;
  }
  EXPECT_EQ(next, n);
  EXPECT_EQ(r[0].count, 65535u * 64u);
  // A device whose limit one dispatch fits (Metal's): one range, the whole of it.
  const std::vector<RecordRange> one = record_ranges(n, 64, 0xFFFFFFFFu);
  ASSERT_EQ(one.size(), 1u);
  EXPECT_EQ(one[0].first, 0u);
  EXPECT_EQ(one[0].count, n);
  EXPECT_EQ(one[0].groups, 129600u);
  // A partial last group, and nothing to dispatch.
  const std::vector<RecordRange> odd = record_ranges(65u * 4u + 3u, 4, 65);
  ASSERT_EQ(odd.size(), 2u);
  EXPECT_EQ(odd[1].first, 260u);
  EXPECT_EQ(odd[1].count, 3u);
  EXPECT_EQ(odd[1].groups, 1u);
  EXPECT_TRUE(record_ranges(0, 64, 65535).empty());
  EXPECT_TRUE(record_ranges(n, 0, 65535).empty());
  EXPECT_TRUE(record_ranges(n, 64, 0).empty());
}

// ---- Runs A and B (34e3c543b): the explanation of the Vulkan failures, kept as a test --------------------------------

// On both Vulkan executors (NVIDIA on the L4, KosmicKrisp on the mini) the fused kernel's binary16 rounding was the cast
// round trip UnpackHalf2x16(PackHalf2x16(v)), which both drivers dropped (it is in the shipped SPIR-V), while the
// unfused chain's store to the binary16 texture rounded toward zero. That store rounds toward zero on Metal as well
// (graph-check's store evidence): only the dropped round trip is Vulkan's, and Metal passed because it keeps the round
// trip in the kernel. The pairing "unfused toward zero, fused none"
// reproduces every count those runs logged, seed by seed; every other pairing misses (exact.h's Half). With the
// integer roundHalf, the fused and unfused chains are the same function: equal by construction.
TEST(Binary16CastDroppedOnVulkan, ReproducesRunsAAndB) {
  const std::uint64_t logged[4][3] = {{65497, 65503, 65462}, {0, 0, 0}, {505, 653, 1153}, {65536, 65536, 65536}};
  std::uint64_t hw8_texels = 0;
  for (std::size_t c = 0; c < chains().size(); ++c) {
    const Chain& ch = chains()[c];
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const auto p = chain_params(ch, seed);
      std::uint64_t words = 0;
      for (std::uint32_t y = 0; y < 128; ++y)
        for (std::uint32_t x = 0; x < 128; ++x) {
          const auto u = chain_texel(ch, p, x, y, seed, Half::TowardZero), f = chain_texel(ch, p, x, y, seed, Half::None);
          bool texel = false;
          for (int i = 0; i < 4; ++i) {
            words += word(u[i]) != word(f[i]);
            texel |= word(u[i]) != word(f[i]);
          }
          if (!ch.hw8.empty()) hw8_texels += texel;  // the 8-bit record's chains: F2, F3, F4
          const auto a = chain_texel(ch, p, x, y, seed), b = chain_texel(ch, p, x, y, seed);
          ASSERT_EQ(std::memcmp(a.data(), b.data(), 16), 0);  // with the fix: one function on both sides
        }
      EXPECT_EQ(words, logged[c][seed - 1]) << ch.fused << " seed " << seed;
    }
  }
  EXPECT_EQ(hw8_texels, 51420u) << "KosmicKrisp's hardware 8-bit record";
  std::uint64_t effect = 0, tuning = 0;
  const Chain tuned{"tuning", {"g.mad.h16", "g.over.f32"}, "", ""};
  const std::array<std::array<float, 8>, 2> tp{link_params("g.mad.h16", 51), link_params("g.over.f32", 52)};
  for (std::uint32_t y = 0; y < 128; ++y)
    for (std::uint32_t x = 0; x < 128; ++x) {
      const auto es = effect_texel(x, y, Half::TowardZero), ef = effect_texel(x, y, Half::None);
      const auto ts = chain_texel(tuned, tp, x, y, 11, Half::TowardZero), tf = chain_texel(tuned, tp, x, y, 11, Half::None);
      for (int i = 0; i < 4; ++i) effect += word(es[i]) != word(ef[i]), tuning += word(ts[i]) != word(tf[i]);
    }
  EXPECT_EQ(effect, 65524u) << "insertion: the effect separate (stored to binary16) against specialised";
  EXPECT_EQ(tuning, 65504u) << "tuning: unfused=1 against the default";

  // After the fix (07acca634), KosmicKrisp's hardware binary16 record: the fused_hw16 kernels' cast pair dropped (no
  // rounding at the elided products) against the unfused chain rounded by the forms' function, the last link's store
  // exact (RGBA32F). The mini's run gave 99562 of 147456 texels, the first g.hw16.F1 seed 1 texel (0, 0).
  std::uint64_t hw16_texels = 0;
  bool first = true;
  for (const Chain& ch : chains()) {
    if (ch.hw16.empty()) continue;
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const auto p = chain_params(ch, seed);
      for (std::uint32_t y = 0; y < 128; ++y)
        for (std::uint32_t x = 0; x < 128; ++x) {
          const auto u = chain_texel(ch, p, x, y, seed), h = chain_texel(ch, p, x, y, seed, Half::None);
          if (std::memcmp(u.data(), h.data(), 16) == 0) continue;
          ++hw16_texels;
          if (!first) continue;
          first = false;
          EXPECT_EQ(ch.hw16 + " " + std::to_string(seed) + " " + std::to_string(x) + " " + std::to_string(y),
                    "g.hw16.F1 1 0 0");
          const std::array<std::uint32_t, 8> logged_words{0x3efa078e, 0x3e5b2944, 0x3efd819d, 0x3eabb414,
                                                          0x3efa0a3a, 0x3e5b2a9a, 0x3efd81be, 0x3eabb7c6};
          for (int i = 0; i < 4; ++i) {
            EXPECT_EQ(word(u[i]), logged_words[std::size_t(i)]) << "unfused, component " << i;
            EXPECT_EQ(word(h[i]), logged_words[std::size_t(i) + 4]) << "hardware, component " << i;
          }
        }
    }
  }
  EXPECT_EQ(hw16_texels, 99562u) << "KosmicKrisp's hardware binary16 record after the fix";
}

// ---- The fusion control's proof: it differs by construction ---------------------------------------------------------

// Link 0 of every chain writes a binary16 or 8-bit product: the control's one-ulp difference must pass that rounding.
TEST(Control, ItsLinkWritesAnElidedRoundedProduct) {
  for (const Chain& ch : chains()) {
    const std::string& k = ch.links[kControlLink];
    EXPECT_TRUE(k.ends_with(".h16") || k.ends_with(".u8")) << ch.fused << ": " << k;
    EXPECT_GT(ch.links.size(), kControlLink + 1) << ch.fused << ": link 0's product is elided by the fused form";
  }
}

// On every chain and seed the fusion arm runs, the control (link 0's multiply operand one ulp off) over its straddling
// inputs stores a different binary16 or 8-bit word at link 0, and a different last word, than the chain does, computed
// with every binary32 operation rounded on its own (exact.cpp): so the control can never reach a GPU unable to differ,
// and the difference it shows has passed an elided rounding. The counts are printed for the record.
TEST(Control, DiffersByConstructionThroughTheElidedRounding) {
  for (const Chain& ch : chains())
    for (std::uint32_t seed : {1u, 2u, 3u}) {
      const ControlProof p = control_proof(ch, seed, 128, 128);
      std::printf("control %s seed %u: link 0's %s word differs in %llu, the last word in %llu, of %llu words\n",
                  ch.fused.c_str(), seed, ch.links[kControlLink].ends_with(".h16") ? "binary16" : "8-bit",
                  (unsigned long long)p.intermediate, (unsigned long long)p.last, (unsigned long long)p.words);
      EXPECT_GT(p.intermediate, 0u) << ch.fused << " seed " << seed;
      EXPECT_GT(p.last, 0u) << ch.fused << " seed " << seed;
      // The control picture is the chain's under the control's parameters, and differs from the chain's where the
      // proof says.
      const auto a = control_picture(ch, seed, 128, 128, false), b = control_picture(ch, seed, 128, 128, true);
      std::uint64_t d = 0;
      for (std::size_t t = 0; t < a.size(); ++t)
        for (int i = 0; i < 4; ++i) d += word(a[t][std::size_t(i)]) != word(b[t][std::size_t(i)]);
      EXPECT_EQ(d, p.last);
    }
}

// The control's inputs are in [0, 1] and deterministic.
TEST(Control, InputsAreFixed) {
  for (const Chain& ch : chains()) {
    const auto a = control_inputs(ch, 2), b = control_inputs(ch, 2);
    ASSERT_EQ(a.size(), std::size_t(kControlInputs));
    EXPECT_EQ(std::memcmp(a.data(), b.data(), a.size() * 16), 0);
    for (const auto& t : a)
      for (float v : t) EXPECT_TRUE(v >= 0.0f && v <= 1.0f) << v;
  }
}

// ---- The package kernels' CPU models -------------------------------------------------------------------------------

// The 8-bit probe's comparison: the model's own words are equal, one changed word is named.
TEST(Unorm8Probe, MismatchesAreCountedAndNamed) {
  const std::vector<float> in = unorm8_boundary_inputs();
  std::vector<std::uint32_t> w;
  for (float x : in) w.push_back(unorm8_code(x)), w.push_back(word(round_unorm8(x)));
  EXPECT_EQ(unorm8_mismatches(in, w), "");
  w[2 * 513] += 1;
  const std::string m = unorm8_mismatches(in, w);
  EXPECT_EQ(m.find("1 of 1020 inputs differ from the model; first: input "), 0u) << m;
  EXPECT_NE(unorm8_mismatches(in, std::vector<std::uint32_t>(w.begin(), w.end() - 2)), "");
}

// The wrapper's binary16 rounding is not the store's: on the binary16 data texel's values, roundHalf and rounding
// toward zero (what a compute store to RGBA16Float was measured to do) disagree, so the insertion arm sees the wrapper.
TEST(Package, Texel16RoundingIsVisible) {
  std::uint64_t differ = 0;
  for (std::uint32_t y = 0; y < 128; ++y)
    for (std::uint32_t x = 0; x < 128; ++x)
      for (std::uint32_t i = 0; i < 4; ++i) {
        const float raw = unit(mix(x, y, 91 + i, 0x1234u));
        differ += word(round_half(raw)) != word(round_half_toward_zero(raw));
        EXPECT_EQ(word(field_texel_h16(x, y, 91, 0x1234u)[i]), word(round_half(raw)));
      }
  EXPECT_GT(differ, 10000u);
}

// The grain draws on the seed alone: another seed, another picture.
TEST(Package, GrainVariesWithTheSeed) {
  std::uint64_t differ = 0;
  for (std::uint32_t y = 0; y < 32; ++y)
    for (std::uint32_t x = 0; x < 32; ++x) {
      const auto a = grain_texel(x, y, 1, {0.25f, 0.125f, 0.5f, 0.0625f}), b = grain_texel(x, y, 2, {0.25f, 0.125f, 0.5f, 0.0625f});
      for (int i = 0; i < 4; ++i) differ += word(a[std::size_t(i)]) != word(b[std::size_t(i)]);
    }
  EXPECT_GT(differ, 1000u);
}

// ---- The pin's evidence: the probe's triples and the classification on CPU-made words --------------------------------

TEST(Evidence, TriplesSeparateTheTwoRoundings) {
  for (const ProbeTriple& t : probe_triples()) EXPECT_NE(t.once, t.twice) << t.a << " " << t.b << " " << t.c;
}

std::vector<std::uint32_t> words(bool fused_mad, bool fused_fma, int broken = -1) {
  std::vector<std::uint32_t> w;
  for (const ProbeTriple& t : probe_triples()) {
    w.push_back(fused_mad ? t.once : t.twice);
    w.push_back(fused_fma ? t.once : t.twice);
  }
  if (broken >= 0) w[std::size_t(broken)] ^= 0x10u;
  return w;
}

TEST(Evidence, ClassifiesFusedTwiceRoundedNeitherAndMixed) {
  const auto& t = probe_triples();
  std::vector<std::uint32_t> once, twice;
  for (const ProbeTriple& p : t) once.push_back(p.once), twice.push_back(p.twice);
  EXPECT_EQ(classify(t, once).rounding, Rounding::Once);
  EXPECT_EQ(classify(t, twice).rounding, Rounding::Twice);
  std::vector<std::uint32_t> mixed = twice;
  mixed[2] = once[2];
  EXPECT_EQ(classify(t, mixed).rounding, Rounding::Mixed);
  std::vector<std::uint32_t> neither = once;
  neither[1] ^= 1u;
  const Reading r = classify(t, neither);
  EXPECT_EQ(r.rounding, Rounding::Neither);
  EXPECT_NE(r.first.find("triple 1"), std::string::npos) << r.first;
  EXPECT_EQ(classify(t, std::vector<std::uint32_t>(once.begin(), once.begin() + 3)).rounding, Rounding::Neither);
}

TEST(Evidence, RecordNamesEachFinding) {
  // A device that contracts the unmarked a*b+c and fuses fma, with the pin holding.
  std::string s = pin_evidence("x", "vulkan_core", false, words(false, true), words(true, true));
  EXPECT_NE(s.find("graph-check pin evidence, x (vulkan_core): pinned a*b+c: the twice-rounded word, as pinned; words "),
            std::string::npos) << s;
  EXPECT_NE(s.find("unmarked a*b+c (the unpinned build): this driver contracts it (single rounding)"), std::string::npos)
      << s;
  EXPECT_NE(s.find("fma (undecorated) in the pinned build: single rounding"), std::string::npos) << s;
  // One that contracts nothing and splits fma.
  s = pin_evidence("x", "apple_tile", true, words(false, false), words(false, false));
  EXPECT_NE(s.find("x (apple_tile): unmarked a*b+c (the unpinned build): this driver does not contract it"),
            std::string::npos) << s;
  EXPECT_NE(s.find("metal fma in the unpinned build: two roundings"), std::string::npos) << s;
  // A pinned a*b+c that is not the twice-rounded word: fused, then neither.
  s = pin_evidence("x", "vulkan_core", false, words(true, true), words(true, true));
  EXPECT_NE(s.find("pinned a*b+c: NOT the twice-rounded word (single rounding)"), std::string::npos) << s;
  s = pin_evidence("x", "vulkan_core", false, words(false, true, 4), words(true, true));
  EXPECT_NE(s.find("pinned a*b+c: NOT the twice-rounded word (neither word: triple 2"), std::string::npos) << s;
  // Every line reads on its own: four, each naming the executor and the class.
  std::size_t lines = 0;
  for (std::size_t at = 0; (at = s.find("graph-check pin evidence, x (vulkan_core): ", at)) != std::string::npos; ++at)
    ++lines;
  EXPECT_EQ(lines, 4u);
}

// The build-time reading finds the explicit fma, and a record names it by the one form N2's tool gives it.
TEST(Evidence, FmaFoundAndNamed) {
  std::vector<std::uint32_t> w = {0x07230203u, 0x00010600u, 0, 100, 0};
  w.insert(w.end(), {(6u << 16) | 11u, 1, 0, 0, 0, 0});  // OpExtInstImport %1 "GLSL.std.450"
  std::memcpy(&w[w.size() - 4], "GLSL.std.450", 12);
  w.insert(w.end(), {(8u << 16) | 12u, 2, 9, 1, 50, 3, 4, 5});  // %9 = OpExtInst %2 %1 Fma %3 %4 %5
  std::vector<std::uint8_t> bytes(w.size() * 4);
  std::memcpy(bytes.data(), w.data(), bytes.size());
  const SpirvReading r = read_spirv(bytes);
  EXPECT_TRUE(r.valid);
  EXPECT_EQ(r.fma, 1u);
  EXPECT_EQ(fma_form(false), "fma (undecorated)");
  EXPECT_EQ(fma_form(true), "metal fma");
}

// ---- The store probes' classifiers, on CPU-made words ----------------------------------------------------------------

/// What each direction gives for the probe's binary16 values, worked by hand (an oracle apart from the classifier):
/// 1 + 2^-11 (a tie, lower neighbour even), 1 + 3 * 2^-11 (a tie, upper neighbour even), 1 + 2^-12, 1 + 3 * 2^-12.
std::vector<std::uint32_t> half_words(int pos_ulps0, int pos_ulps1, int pos_ulps2, int pos_ulps3, int neg_ulps0,
                                      int neg_ulps1, int neg_ulps2, int neg_ulps3) {
  const int u[8] = {pos_ulps0, pos_ulps1, pos_ulps2, pos_ulps3, neg_ulps0, neg_ulps1, neg_ulps2, neg_ulps3};
  std::vector<std::uint32_t> w;
  for (int i = 0; i < 8; ++i) w.push_back(word((i < 4 ? 1.0f : -1.0f) * (1.0f + std::ldexp(float(u[i]), -10))));
  return w;
}

TEST(Evidence, HalfStoreDirections) {
  const auto dir = [](const std::vector<std::uint32_t>& w) {
    const std::string s = half_direction(w);
    return s.substr(0, s.find(';'));
  };
  EXPECT_EQ(dir(half_words(0, 2, 0, 1, 0, 2, 0, 1)), "nearest even");
  EXPECT_EQ(dir(half_words(1, 2, 0, 1, 1, 2, 0, 1)), "nearest, ties away");
  EXPECT_EQ(dir(half_words(0, 1, 0, 0, 0, 1, 0, 0)), "toward zero");
  EXPECT_EQ(dir(half_words(1, 2, 1, 1, 1, 2, 1, 1)), "away from zero");
  EXPECT_EQ(dir(half_words(0, 1, 0, 0, 1, 2, 1, 1)), "toward -inf");
  EXPECT_EQ(dir(half_words(1, 2, 1, 1, 0, 1, 0, 0)), "toward +inf");
  std::vector<std::uint32_t> unrounded;
  for (float f : store_values().half) unrounded.push_back(word(f));
  EXPECT_EQ(dir(unrounded), "none of these");
  // The host's own conversion (round to nearest even) and the forms' roundHalf are named as such.
  std::vector<std::uint32_t> host, forms;
  for (float f : store_values().half) host.push_back(word(host_half(f))), forms.push_back(word(round_half(f)));
  EXPECT_EQ(dir(host), "nearest even");
  EXPECT_EQ(dir(forms), "nearest even");
  // The words in and out are on the line.
  EXPECT_NE(half_direction(host).find("in 3f801000 3f803000"), std::string::npos) << half_direction(host);
}

TEST(Evidence, UnormStoreDirections) {
  const auto loaded = [](std::array<std::uint32_t, 4> c0, std::array<std::uint32_t, 4> c1) {
    std::vector<std::uint32_t> w;
    for (std::uint32_t c : c0) w.push_back(word(float(c) / 255.0f));
    for (std::uint32_t c : c1) w.push_back(word(float(c) / 255.0f));
    return w;
  };
  const auto dir = [](const std::vector<std::uint32_t>& w) {
    const std::string s = unorm_direction(w);
    return s.substr(0, s.find(';'));
  };
  EXPECT_EQ(dir(loaded({100, 101, 100, 101}, {101, 102, 101, 102})), "nearest");
  EXPECT_EQ(dir(loaded({100, 100, 100, 100}, {101, 101, 101, 101})), "toward zero (down)");
  EXPECT_EQ(dir(loaded({101, 101, 101, 101}, {102, 102, 102, 102})), "away from zero (up)");
  EXPECT_EQ(dir(loaded({100, 101, 101, 101}, {101, 102, 102, 102})), "none of these");  // half-way rounded up
  // The values straddle the half-way points, which no binary32 value is.
  const auto& v = store_values().unorm;
  EXPECT_LT(double(v[2]) * 255.0, 100.5);
  EXPECT_GT(double(v[3]) * 255.0, 100.5);
  EXPECT_EQ(std::nextafter(v[2], 1.0f), v[3]);
  EXPECT_LT(double(v[6]) * 255.0, 101.5);
  EXPECT_GT(double(v[7]) * 255.0, 101.5);
}

TEST(Evidence, CastPairKeptOrDropped) {
  std::vector<std::uint32_t> in, forms, toward;
  for (float f : store_values().half)
    in.push_back(word(f)), forms.push_back(word(round_half(f))), toward.push_back(word(round_half_toward_zero(f)));
  EXPECT_EQ(pair_finding(forms, forms).find("kept (it gives the forms' roundHalf's words on every value); the forms' "
                                            "roundHalf on this device: the CPU model's words (nearest even)"),
            0u) << pair_finding(forms, forms);
  EXPECT_EQ(pair_finding(in, forms).find("dropped (its result is its input, unrounded)"), 0u) << pair_finding(in, forms);
  EXPECT_EQ(pair_finding(toward, forms).find("kept, but rounding toward zero, not as the forms' roundHalf"), 0u)
      << pair_finding(toward, forms);
  EXPECT_NE(pair_finding(forms, toward).find("the forms' roundHalf on this device: NOT the CPU model's words"),
            std::string::npos);
}

TEST(Evidence, StoreRecordNamesEachProbe) {
  std::vector<std::uint32_t> loaded = half_words(0, 2, 0, 1, 0, 2, 0, 1), pair, forms;
  for (std::uint32_t c : {100u, 101u, 100u, 101u, 101u, 102u, 101u, 102u}) loaded.push_back(word(float(c) / 255.0f));
  std::vector<std::uint32_t> fragment = half_words(0, 1, 0, 0, 0, 1, 0, 0);
  for (std::uint32_t c : {100u, 100u, 100u, 100u, 101u, 101u, 101u, 101u}) fragment.push_back(word(float(c) / 255.0f));
  for (float f : store_values().half) pair.push_back(word(f)), forms.push_back(word(round_half(f)));
  pair.insert(pair.end(), forms.begin(), forms.end());
  std::string s = store_evidence("kosmickrisp", "vulkan_core", false, loaded, pair, fragment);
  const std::string head = "graph-check store evidence, kosmickrisp (vulkan_core): ";
  EXPECT_NE(s.find(head + "a compute kernel's image store to RGBA16Float rounds nearest even; in "), std::string::npos)
      << s;
  EXPECT_NE(s.find(head + "a compute kernel's image store to RGBA8Unorm rounds nearest; in "), std::string::npos) << s;
  EXPECT_NE(s.find(head + "a fragment store (a render pass's colour attachment) to RGBA16Float rounds toward zero; in "),
            std::string::npos) << s;
  EXPECT_NE(s.find(head + "a fragment store (a render pass's colour attachment) to RGBA8Unorm rounds toward zero (down); "
                          "in "),
            std::string::npos) << s;
  EXPECT_NE(s.find(head + "the binary16 cast pair UnpackHalf2x16(PackHalf2x16(v)).x (the same pair as "
                          "shaders/tier1/half16.slang's, not that file's function): dropped"),
            std::string::npos) << s;
  EXPECT_EQ(s.find("not probed"), std::string::npos) << s;
  std::size_t lines = 0;
  for (char c : s) lines += c == '\n';
  EXPECT_EQ(lines, 5u) << s;
  s = store_evidence("metal", "apple_tile", true, loaded, pair, fragment);
  EXPECT_NE(s.find("the binary16 cast pair float(half(v))"), std::string::npos) << s;
  // Words missing: each line says so and still reads.
  s = store_evidence("metal", "apple_tile", true, {}, {}, {});
  EXPECT_NE(s.find("a compute kernel's image store to RGBA16Float rounds no words"), std::string::npos) << s;
  EXPECT_NE(s.find("a fragment store (a render pass's colour attachment) to RGBA8Unorm rounds no words"),
            std::string::npos) << s;
}

// ---- graph-cost's salt (salt.h) --------------------------------------------------------------------------------------

// The salted copy holds the sentinel once in each module's SPIR-V and in its Metal text; no shipped module holds it.
TEST(Salt, TheCopyHoldsTheSentinelAndTheShippedModulesDoNot) {
  namespace cs = palladion::graph::cost_salt;
  for (const auto& m : {cs::kinds(), cs::ops(), cs::fused(), cs::fused_hw8(), cs::fused_hw16(), cs::pkg_texel(),
                        cs::pkg_texel_h16(), cs::pkg_effect(), cs::pkg_grain(), cs::pkg_filter(), cs::effect_encode(),
                        cs::grain_encode()}) {
    EXPECT_EQ(sentinels(m->spirv), 1u) << m->id;
    EXPECT_EQ(sentinels(m->msl), 1u) << m->id;
  }
  namespace sh = palladion::graph::shaders;
  namespace hw = palladion::graph::hw;
  for (const auto& m : {sh::kinds(), sh::ops(), sh::fused(), hw::fused_hw8(), hw::fused_hw16(), sh::pkg_texel(),
                        sh::pkg_texel_h16(), sh::pkg_effect(), sh::pkg_grain(), sh::pkg_filter(), sh::effect_encode(),
                        sh::grain_encode()}) {
    EXPECT_EQ(sentinels(m->spirv), 0u) << m->id;
    EXPECT_EQ(sentinels(m->msl), 0u) << m->id;
  }
}

// A salt replaces the sentinel and nothing else: one SPIR-V word, the Metal literal; the id names the salt. A salt a
// dispatch could reach is refused.
TEST(Salt, ASaltReplacesTheSentinelAlone) {
  const auto copy = palladion::graph::cost_salt::fused();
  std::string e;
  const auto m = salted(*copy, 0xF1234567u, &e);
  ASSERT_TRUE(m) << e;
  ASSERT_EQ(m->spirv.size(), copy->spirv.size());
  std::size_t differ = 0;
  for (std::size_t i = 0; i + 4 <= m->spirv.size(); i += 4) {
    std::uint32_t a, b;
    std::memcpy(&a, copy->spirv.data() + i, 4);
    std::memcpy(&b, m->spirv.data() + i, 4);
    if (a == b) continue;
    ++differ;
    EXPECT_EQ(a, kSaltSentinel);
    EXPECT_EQ(b, 0xF1234567u);
  }
  EXPECT_EQ(differ, 1u);
  EXPECT_EQ(sentinels(m->spirv), 0u);
  EXPECT_EQ(sentinels(m->msl), 0u);
  EXPECT_NE(m->msl.find(std::to_string(0xF1234567u) + "U"), std::string::npos);
  EXPECT_EQ(m->id, copy->id + "~saltf1234567");
  EXPECT_FALSE(salted(*copy, 0x1234u, &e));
  EXPECT_NE(e.find("0xF0000000"), std::string::npos) << e;
  // Refused, naming the module, rather than patched by a guess: no sentinel constant (the shipped module); the Metal
  // literal twice; a word of the sentinel's value that is no OpConstant's operand.
  EXPECT_FALSE(salted(*palladion::graph::shaders::fused(), 0xF1234567u, &e));
  EXPECT_NE(e.find("palladion::graph::shaders::fused': 0 sentinel constants"), std::string::npos) << e;
  gpu::ShaderModule twice = *copy;
  twice.msl += "\n// " + std::to_string(kSaltSentinel) + "U\n";
  EXPECT_FALSE(salted(twice, 0xF1234567u, &e));
  EXPECT_NE(e.find("2 sentinel literals"), std::string::npos) << e;
  gpu::ShaderModule textless = *copy;  // no Metal text: refused, not salted in its SPIR-V alone
  textless.msl.clear();
  EXPECT_FALSE(salted(textless, 0xF1234567u, &e));
  EXPECT_NE(e.find("0 sentinel literals"), std::string::npos) << e;
  gpu::ShaderModule stray = *palladion::graph::shaders::fused();
  const std::uint32_t source_word = kSaltSentinel;  // a raw word of the value, appended past the module's last instruction
  stray.spirv.insert(stray.spirv.end(), reinterpret_cast<const std::uint8_t*>(&source_word),
                     reinterpret_cast<const std::uint8_t*>(&source_word) + 4);
  EXPECT_EQ(sentinels(stray.spirv), 0u);
  EXPECT_FALSE(salted(stray, 0xF1234567u, &e));
}

// The archive arm's read-back names files relative to the cache directory resolved physically: a directory reached
// through a linked parent (as /var is /private/var on macOS) still gives "<cache dir>/<rest>" for the files this
// process holds open under it, the arm's folder and the shared one alike, and nothing else.
// The offline route's files: the writer puts each salted module's Metal text in <stem>.metal, its stem the id without
// namespaces or salt; the reader takes <stem>.metallib per module in order, and names the module whose file is absent
// or empty.
TEST(Salt, OfflineFilesAreNamedByStem) {
  EXPECT_EQ(module_stem("palladion::graph::cost_salt::kinds~saltf0c0ffee"), "kinds");
  EXPECT_EQ(module_stem("kinds"), "kinds");
  char base[] = "/tmp/pld-offline-XXXXXX";
  ASSERT_TRUE(mkdtemp(base));
  const std::string b = base;
  std::string e;
  const auto mods = salted_modules(0xF0C0FFEEu, &e);
  ASSERT_EQ(mods.size(), 12u) << e;
  ASSERT_TRUE(write_msl(b, mods, &e)) << e;
  for (const auto& m : mods) {
    const std::string metal = b + "/" + module_stem(m->id) + ".metal";
    std::FILE* f = std::fopen(metal.c_str(), "rb");
    ASSERT_TRUE(f) << metal;
    std::string text(m->msl.size() + 1, '\0');
    text.resize(std::fread(text.data(), 1, text.size(), f));
    std::fclose(f);
    EXPECT_EQ(text, m->msl) << m->id;
    EXPECT_NE(text.find("4039180270U"), std::string::npos) << m->id << ": not the salted text";  // 0xF0C0FFEE
    ASSERT_EQ(std::system(("cp '" + metal + "' '" + b + "/" + module_stem(m->id) + ".metallib'").c_str()), 0);
  }
  const auto bytes = read_metallibs(b, mods, &e);
  ASSERT_EQ(bytes.size(), mods.size()) << e;
  EXPECT_EQ(std::string(bytes[3].begin(), bytes[3].end()), mods[3]->msl);
  ASSERT_EQ(std::system(("rm '" + b + "/" + module_stem(mods[5]->id) + ".metallib'").c_str()), 0);
  e.clear();
  EXPECT_TRUE(read_metallibs(b, mods, &e).empty());
  EXPECT_NE(e.find(mods[5]->id), std::string::npos) << e;
  ASSERT_EQ(std::system(("rm -rf '" + b + "'").c_str()), 0);
}

TEST(Salt, OpenCacheFilesAreNamedRelativeToTheResolvedDirectory) {
  char base[] = "/tmp/pld-salt-XXXXXX";
  ASSERT_TRUE(mkdtemp(base));
  const std::string b = base, real = b + "/real", link = b + "/link";
  ASSERT_EQ(std::system(("mkdir -p '" + real + "/cache/com.apple.metal' '" + real +
                         "/cache/org.palladion.graph-cost-cold/com.apple.metal'").c_str()), 0);
  ASSERT_EQ(symlink(real.c_str(), link.c_str()), 0);
  const int shared = open((link + "/cache/com.apple.metal/x").c_str(), O_CREAT | O_RDWR, 0600);
  const int mine = open((link + "/cache/org.palladion.graph-cost-cold/com.apple.metal/y").c_str(), O_CREAT | O_RDWR, 0600);
  ASSERT_GE(shared, 0);
  ASSERT_GE(mine, 0);
  const std::string dir = physical(link + "/cache");
  EXPECT_EQ(dir, physical(real + "/cache"));
  std::set<std::string> named;
  for (const std::string& f : open_files_containing("/com.apple.metal/"))
    if (f.rfind(dir + "/", 0) == 0) named.insert(cache_relative(dir, f));
  EXPECT_EQ(named, (std::set<std::string>{"<cache dir>/com.apple.metal/x",
                                          "<cache dir>/org.palladion.graph-cost-cold/com.apple.metal/y"}));
  EXPECT_EQ(cache_relative(dir, "/elsewhere/com.apple.metal/z"), "a file outside the cache directory");
  EXPECT_EQ(cache_relative(dir, dir + "x/com.apple.metal/z"), "a file outside the cache directory");
  close(shared);
  close(mine);
  std::system(("rm -rf '" + b + "'").c_str());
}

// Apple's cache entries as the script names them: exact names only, no glob, prefix or path.
TEST(Salt, AppleCacheEntriesAreExactNames) {
  std::string e;
  EXPECT_EQ(apple_parts("com.apple.metal com.apple.metalfe  com.apple.gpuarchiver", &e),
            (std::vector<std::string>{"com.apple.metal", "com.apple.metalfe", "com.apple.gpuarchiver"}));
  for (const char* bad : {"", "com.apple.metal*", "com.apple.", "com.apple.metal/x", "../com.apple.metal",
                          "com.apple.Metal", "org.apple.metal"}) {
    e.clear();
    EXPECT_TRUE(apple_parts(bad, &e).empty()) << bad;
    EXPECT_NE(e, "") << bad;
  }
  EXPECT_TRUE(apple_parts(nullptr, &e).empty());
}

// The open-file scan: a file under one of the entries in the arm's folder is inside, counted under its entry and once
// however many descriptors hold it; one under the shared root's same entries or another identifier's is outside; one
// under no entry, or not under the cache directory, is not Apple's cache.
TEST(Salt, AppleCacheFilesOpenAreClassifiedByEntry) {
  const std::string dir = "/c", id = "org.palladion.graph-cost-cold";
  const std::vector<std::string> parts = {"com.apple.metal", "com.apple.metalfe", "com.apple.gpuarchiver"};
  const AppleOpen a = apple_open(dir, id, parts,
                                 {"/c/" + id + "/com.apple.metal/1/functions.data",
                                  "/c/" + id + "/com.apple.metal/1/functions.data",
                                  "/c/" + id + "/com.apple.metalfe/X/modules.idx",
                                  "/c/" + id + "/com.apple.metalfe.old/x",
                                  "/c/" + id + "/other/y",
                                  "/elsewhere/" + id + "/com.apple.metal/z",
                                  "/cx/" + id + "/com.apple.metal/z"});
  EXPECT_EQ(a.inside, (std::vector<std::size_t>{1, 1, 0}));
  EXPECT_EQ(a.outside, 0u);
  EXPECT_EQ(a.inside_files, (std::vector<std::string>{"<cache dir>/" + id + "/com.apple.metal/1/functions.data",
                                                      "<cache dir>/" + id + "/com.apple.metalfe/X/modules.idx"}));
  const AppleOpen b = apple_open(dir, id, parts,
                                 {"/c/com.apple.gpuarchiver/g/PersistentState", "/c/com.example.app/com.apple.metal/q",
                                  "/c/com.apple.gpuarchiver/g/PersistentState",
                                  "/c/" + id + "/com.apple.gpuarchiver/s/descriptor"});
  EXPECT_EQ(b.inside, (std::vector<std::size_t>{0, 0, 1}));
  EXPECT_EQ(b.outside, 2u);
  EXPECT_EQ(b.first_outside, "<cache dir>/com.apple.gpuarchiver/g/PersistentState");
}

// The shipped modules' text hash (salt.h's kShippedText), per class: the warm set is the same twelve modules
// on both.
TEST_P(Trace, TheShippedTextHash) {
  const std::uint64_t h = text_hash(warm_declarations(*world(), td_->device()));
  std::printf("shipped text hash %016llx\n", (unsigned long long)h);
  EXPECT_EQ(h, kShippedText);
}

// The salted world declares what the world declares, pipeline for pipeline, each from the salted copy of its module;
// the job's runs and the coverage runs dispatch every pipeline of either on each class, with the same implementations.
TEST_P(Trace, TheSaltedWorldIsTheWorldOnSaltedCode) {
  std::string e;
  const auto salted_snapshot = salted_world(0xF00D0001u, &e);
  ASSERT_TRUE(salted_snapshot) << e;
  const std::vector<PipelineDecl> plain = warm_declarations(*world(), td_->device());
  const std::vector<PipelineDecl> salt = warm_declarations(*salted_snapshot, td_->device());
  ASSERT_EQ(salt.size(), plain.size());
  EXPECT_EQ(distinct_modules(salt), distinct_modules(plain));
  for (std::size_t i = 0; i < salt.size(); ++i) {
    const auto& p = std::get<gpu::ComputePipelineDesc>(plain[i]);
    const auto& s = std::get<gpu::ComputePipelineDesc>(salt[i]);
    EXPECT_EQ(s.entry, p.entry);
    const std::string stem = p.module->id.substr(p.module->id.rfind("::") + 2);
    EXPECT_EQ(s.module->id, "palladion::graph::cost_salt::" + stem + "~saltf00d0001");
    EXPECT_EQ(sentinels(s.module->spirv), 0u) << s.module->id;
  }
  const Dispatched u = dispatch_every(ex_);
  EXPECT_EQ(u.error, "");
  EXPECT_EQ(u.distinct, ex_.pipelines->created());
  EXPECT_EQ(u.by_all, u.held);
  std::string missing;
  for (const std::string& l : u.undispatched) missing += " " + l;
  EXPECT_TRUE(u.undispatched.empty()) << "undispatched:" << missing;
  std::string we;
  Exec sx;
  sx.device = &td_->device();
  sx.settle = ex_.settle;
  sx.registry = salted_snapshot;
  sx.pipelines = Pipelines::warm(*salted_snapshot, td_->device(), nullptr, &we);
  ASSERT_TRUE(sx.pipelines) << we;
  const Dispatched v = dispatch_every(sx);
  EXPECT_EQ(v.error, "");
  EXPECT_EQ(v.held, u.held);
  EXPECT_EQ(v.by_job, u.by_job);
  EXPECT_EQ(v.by_all, u.by_all);
  EXPECT_TRUE(v.undispatched.empty());
  // The per-run digests: every run once, acceptance then coverage, in order, with its kinds; only the hardware-rounding
  // kinds' runs are tagged hardware. (The trace device's captures are not the same bytes from pass to pass, so equal
  // digests, salted against shipped, are graph-check's to show, on a GPU.)
  const std::vector<::palladion::graph::check::Run> acc = acceptance_runs(), cov = coverage_runs();
  ASSERT_EQ(u.runs.size(), acc.size() + cov.size());
  ASSERT_EQ(v.runs.size(), u.runs.size());
  for (std::size_t i = 0; i < u.runs.size(); ++i) {
    const std::string& name = i < acc.size() ? acc[i].name : cov[i - acc.size()].name;
    EXPECT_EQ(u.runs[i].name, name);
    EXPECT_EQ(u.runs[i].coverage, i >= acc.size()) << name;
    EXPECT_EQ(v.runs[i].name, name);
    EXPECT_EQ(v.runs[i].kinds, u.runs[i].kinds) << name;
    EXPECT_FALSE(u.runs[i].kinds.empty()) << name;
    const bool hw = name.find(".hw8.") != std::string::npos || name.find(".hw16.") != std::string::npos;
    if (u.runs[i].coverage) EXPECT_EQ(u.runs[i].hardware, hw) << name;
  }
  // The kinds only the coverage runs dispatch: the six hardware-rounding kinds and nothing else (the pointwise kinds
  // alone are acceptance runs, compared with the CPU's model in PointwiseKindsEqualTheModel).
  std::set<std::string> by_job, only;
  for (const auto& r : u.runs)
    if (!r.coverage) by_job.insert(r.kinds.begin(), r.kinds.end());
  for (const auto& r : u.runs)
    for (const std::string& k : r.kinds)
      if (r.coverage && !by_job.count(k)) only.insert(k);
  EXPECT_EQ(only, (std::set<std::string>{"g.hw16.F1", "g.hw16.F3", "g.hw16.F4", "g.hw8.F2", "g.hw8.F3", "g.hw8.F4"}));
  std::string list;
  for (const std::string& k : only) list += " " + k;
  std::printf("kinds no acceptance run dispatches:%s\n", list.c_str());
}

// The cost arm's pool (salt.h's create_on_pool), which graph-check meets under validation: on 4 and 8 threads every
// pipeline of the salted class is made, none refused, all distinct; then the snapshot warms and dispatches cleanly.
TEST_P(Trace, TheSaltedClassOnAPool) {
  for (const auto& [threads, salt] : {std::pair<std::uint32_t, std::uint32_t>{4, 0xF0C0FFE4u}, {8, 0xF0C0FFE8u}}) {
    std::string e;
    const auto snapshot = salted_world(salt, &e);
    ASSERT_TRUE(snapshot) << e;
    const std::vector<PipelineDecl> decls = warm_declarations(*snapshot, td_->device());
    const Pool pool = create_on_pool(td_->device(), decls, threads);
    EXPECT_EQ(pool.refused, 0u) << threads;
    EXPECT_EQ(pool.distinct, decls.size()) << threads;
    EXPECT_EQ(pool.made.size(), decls.size()) << threads;
    Exec sx;
    sx.device = &td_->device();
    sx.settle = ex_.settle;
    sx.registry = snapshot;
    sx.pipelines = Pipelines::warm(*snapshot, td_->device(), nullptr, &e);
    ASSERT_TRUE(sx.pipelines) << e;
    const Dispatched v = dispatch_every(sx);
    EXPECT_EQ(v.error, "") << threads;
    EXPECT_TRUE(v.undispatched.empty()) << threads;
  }
}

INSTANTIATE_TEST_SUITE_P(Classes, Trace, ::testing::Values(gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore),
                         [](const auto& i) { return std::string(i.param == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"); });

}  // namespace
}  // namespace palladion::graph::check
