// The calibration sitting's plan on the CPU (calibrate_plan.h): what N3's calibrate_cost needs of it, checked before
// any device runs, and the judge's run-level bound rule.
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>

#include "calibrate_plan.h"
#include "palladion/graph/check/calibrate.h"

namespace palladion::render::overlay2d::test {
namespace {

struct Planned {
  CalPoint point;
  CpuPoint cpu;
  double build_ms = 0;  // its strips built on this CPU (the sweep's setup builds them once a point)
};
const std::vector<Planned>& planned() {
  static const std::vector<Planned> all = [] {
    std::vector<Planned> v;
    for (const CalPoint& p : calibration_plan()) {
      const auto t0 = std::chrono::steady_clock::now();
      CpuPoint c = cpu_point(p);
      v.push_back({p, std::move(c),
                   std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count()});
    }
    return v;
  }();
  return all;
}

// Each growing shape is a chunk of fixed content repeated K times: the frame holds K x g groups, cut into K chunks of
// g, every chunk's charged columns the same and recorded as one dispatch (one list), at three K or more.
TEST(Overlay2dCalibratePlan, EveryGrowingShapeTilesFixedContentAtThreeKs) {
  std::map<std::string, std::set<std::uint32_t>> ks;
  for (const Planned& p : planned()) {
    if (!p.point.growing) continue;
    const std::string at = p.point.shape + " K" + std::to_string(p.point.k);
    ASSERT_EQ(p.cpu.error, "") << at;
    ks[p.point.shape].insert(p.point.k);
    EXPECT_EQ(p.cpu.extent, std::uint64_t(p.point.k) * p.point.chunk_groups) << at << ": groups";
    EXPECT_EQ(p.cpu.chunks, p.point.k) << at;
    for (std::size_t c = 0; c < p.cpu.chunks; ++c) {
      EXPECT_EQ(p.cpu.chunk_dispatches[c], 1u) << at << " chunk " << c << ": not one list";
      EXPECT_EQ(p.cpu.chunk_columns[c], p.cpu.chunk_columns[0]) << at << " chunk " << c << ": not the same content";
    }
    // Every group alike: the totals are the groups times the heaviest group's.
    const ListWork& l = p.cpu.work.simple.groups ? p.cpu.work.simple : p.cpu.work.complex;
    EXPECT_EQ(l.commands, std::uint64_t(l.groups) * l.worst_commands) << at;
    EXPECT_EQ(l.data_words, std::uint64_t(l.groups) * l.worst_data_words) << at;
  }
  EXPECT_GE(ks.size(), 12u);
  for (const auto& [shape, k] : ks) EXPECT_GE(k.size(), 3u) << shape;
}

// calibrate_cost's single check: the per-dispatch terms (fixed, both depths) stay Provisional, and the Cost with
// them, without K = 1 runs recording one dispatch. They exist on each list at several depths, and on crossing at
// several n.
TEST(Overlay2dCalibratePlan, OneDispatchRunsCoverBothListsAtSeveralDepths) {
  std::set<std::pair<std::uint64_t, std::uint64_t>> simple, complex;
  std::set<std::uint32_t> crossing;
  bool whole_mixed = false;
  for (const Planned& p : planned()) {
    ASSERT_EQ(p.cpu.error, "") << p.point.shape;
    if (p.point.pattern == "crossing_full") crossing.insert(p.point.n);
    for (std::uint32_t n : p.cpu.chunk_dispatches) EXPECT_LE(n, 2u) << p.point.shape << ": above the declared 2";
    if (p.point.kind == "mixed-whole") EXPECT_EQ(p.cpu.chunk_dispatches, std::vector<std::uint32_t>{2}) << p.point.shape;
    if (p.cpu.chunks != 1) continue;
    if (p.cpu.chunk_dispatches[0] == 2) whole_mixed |= p.point.kind == "mixed-whole";
    if (p.cpu.chunk_dispatches[0] != 1) continue;
    const std::pair depth{p.cpu.work.thread_commands, p.cpu.work.thread_data_words};
    (p.cpu.work.complex.groups ? complex : simple).insert(depth);
  }
  std::printf("{\"one_dispatch_depths\": {\"simple\": %zu, \"complex\": %zu}, \"crossing_n\": %zu}\n", simple.size(),
              complex.size(), crossing.size());
  EXPECT_GE(simple.size(), 3u) << "one-dispatch K = 1 runs on the simple list";
  EXPECT_GE(complex.size(), 3u) << "one-dispatch K = 1 runs on the complex list";
  EXPECT_GE(crossing.size(), 3u) << "crossing at several n";
  EXPECT_TRUE(whole_mixed) << "a mixed frame whole (K = 1, two dispatches)";
}

// Each fitted term's column varies independently over the sitting: the run-sum columns have full rank, over every
// point and over the growing shapes alone, and dropping any one point kind leaves it whole except where that kind is
// what separates a term.
TEST(Overlay2dCalibratePlan, TheRunSumColumnsHaveFullRank) {
  const std::size_t terms = calibration_terms().size();
  std::vector<std::vector<std::uint64_t>> all, growing;
  for (const Planned& p : planned()) {
    ASSERT_EQ(p.cpu.error, "") << p.point.shape;
    all.push_back(p.cpu.run);
    if (p.point.growing) growing.push_back(p.cpu.run);
    std::string cols;
    for (std::size_t j = 0; j < terms; ++j)
      cols += (j ? ", " : "") + ("\"" + calibration_terms()[j] + "\": ") + std::to_string(p.cpu.run[j]);
    std::printf("{\"plan\": \"%s\", \"kind\": \"%s\", \"size\": \"%ux%u\", \"chunk_groups\": %llu, \"chunks\": %u, "
                "\"lists\": \"%s%s\", \"depth\": [%llu, %llu], \"dispatches\": %u, \"build_ms\": %.1f, %s}\n",
                p.point.shape.c_str(), p.point.kind.c_str(), p.point.width, p.point.height,
                (unsigned long long)p.point.chunk_groups, p.cpu.chunks, p.cpu.work.simple.groups ? "S" : "",
                p.cpu.work.complex.groups ? "C" : "", (unsigned long long)p.cpu.work.thread_commands,
                (unsigned long long)p.cpu.work.thread_data_words, unsigned(p.cpu.run[0]), p.build_ms, cols.c_str());
  }
  EXPECT_EQ(column_rank(all), terms);
  EXPECT_EQ(column_rank(growing), terms);
  // Each term on its own leaves the rest short: no column is in the span of the others.
  for (std::size_t drop = 0; drop < terms; ++drop) {
    std::vector<std::vector<std::uint64_t>> rest;
    for (const auto& r : all) {
      std::vector<std::uint64_t> x;
      for (std::size_t j = 0; j < terms; ++j)
        if (j != drop) x.push_back(r[j]);
      rest.push_back(x);
    }
    EXPECT_EQ(column_rank(rest), terms - 1) << calibration_terms()[drop];
  }
  std::printf("{\"rank\": %zu, \"rank_growing\": %zu, \"terms\": %zu, \"points\": %zu}\n", column_rank(all),
              column_rank(growing), terms, all.size());
}

// The fixed term is identified apart from the volume terms where it is most of a run: growing shapes of a few groups a
// chunk (single charges it once, a run once a dispatch), on both lists, besides the shape of one.
TEST(Overlay2dCalibratePlan, SmallChunksIdentifyTheFixedTerm) {
  std::set<std::string> simple, complex;
  for (const Planned& p : planned()) {
    if (!p.point.growing || p.point.chunk_groups > 4) continue;
    (p.cpu.work.complex.groups ? complex : simple).insert(p.point.shape);
  }
  EXPECT_GE(simple.size(), 2u);
  EXPECT_GE(complex.size(), 2u);
  // Among them the per-dispatch columns (fixed and both depths, what single charges once) separate: a depth term
  // cannot stand in for the fixed one where every run's fixed share is largest. Over the whole sitting, fixed is in no
  // span of the other columns (TheRunSumColumnsHaveFullRank).
  std::vector<std::vector<std::uint64_t>> per_dispatch;
  const auto& t = calibration_terms();
  const auto col = [&](const std::string& name) { return std::size_t(std::find(t.begin(), t.end(), name) - t.begin()); };
  for (const Planned& p : planned())
    if (p.point.growing && p.point.chunk_groups <= 4)
      per_dispatch.push_back({p.cpu.run[col("fixed")], p.cpu.run[col(kDepthThreadCommands)],
                              p.cpu.run[col(kDepthThreadDataWords)]});
  EXPECT_EQ(column_rank(per_dispatch), 3u);
}

// The plan is enough for N3's fit: synthetic times over it (a known row on its charged columns, plus a bracket
// constant), two passes, every point as measure_point would hand it, give a Calibrated Cost, every term calibrated,
// B read as the constant, the single check on its one-dispatch form in each pass, and no target under the envelope.
TEST(Overlay2dCalibratePlan, SyntheticTimesOverThePlanCalibrateEveryTerm) {
  namespace check = graph::check;
  const auto& names = calibration_terms();
  // Picoseconds per unit of each column (fixed, unit, commands, data words, depth commands, depth words): the order of
  // the mini's figures (about 5 us a dispatch, tens of ns a group), and the bracket constant, 6 us.
  const std::vector<double> truth{5e6, 3e4, 5e3, 2e2, 6e5, 4e6};
  constexpr std::uint64_t kB = 6000;
  std::vector<check::SweepPoint> points;
  for (std::uint32_t pass = 0; pass < 2; ++pass)
    for (const Planned& pl : planned()) {
      ASSERT_EQ(pl.cpu.error, "") << pl.point.shape;
      check::SweepPoint p;
      p.shape = pl.point.shape;
      p.growing = pl.point.growing;
      p.granularity = check::RunGranularity::Pass;
      p.extent = pl.cpu.extent;
      p.chunks = pl.cpu.chunks;
      p.chunk_units = p.growing ? pl.point.chunk_groups : 0;
      p.pass = pass;
      for (std::size_t j = 0; j < names.size(); ++j) p.columns.push_back({names[j], pl.cpu.run[j]});
      p.per_dispatch_columns = {"fixed", kDepthThreadCommands, kDepthThreadDataWords};
      p.chunk_dispatches = pl.cpu.chunk_dispatches;
      p.declared_dispatches = 2;
      p.chunk_columns = pl.cpu.chunk_single;
      p.eligible = true;
      p.device_class = gpu::DeviceClass::AppleTile;
      p.device = "apple_tile hardware, validation off (synthetic)";
      double ps = 0;
      for (std::size_t j = 0; j < names.size(); ++j) ps += truth[j] * double(pl.cpu.run[j]);
      // The second pass reads 1% slower: the envelope covers both.
      const std::uint64_t ns = std::uint64_t(std::llround((ps / 1000.0 + double(kB)) * (pass ? 1.01 : 1.0)));
      p.samples_ns.assign(check::kTimingRepeats, ns);
      p.median_ps = check::median_of_ns(p.samples_ns);
      p.empty_samples_ns.assign(check::kTimingRepeats, kB);
      p.empty_median_ps = check::median_of_ns(p.empty_samples_ns);
      points.push_back(std::move(p));
    }
  check::CalibrationSpec spec;
  spec.terms = names;
  spec.dispatches = 2;
  spec.run_id = "synthetic";
  spec.device_class = gpu::DeviceClass::AppleTile;
  const check::CostCalibration c = check::calibrate_cost(points, spec);
  for (const std::string& l : c.lines) std::printf("%s\n", l.c_str());
  EXPECT_EQ(c.refusal, "");
  EXPECT_EQ(c.provenance, graph::Cost::Provenance::Calibrated);
  EXPECT_NEAR(double(c.bracket_ns), double(kB), 1.0) << c.bracket_source;  // medians in whole ns
  for (const check::TermFit& t : c.fit) EXPECT_TRUE(t.calibrated) << t.name << ": " << t.note;
  for (std::uint32_t pass : {0u, 1u}) {
    ASSERT_TRUE(c.single_forms.count(pass)) << pass;
    EXPECT_EQ(c.single_forms.at(pass), check::SingleForm::OneDispatchRun) << pass;
  }
}

// The rank check sees collinear columns.
TEST(Overlay2dCalibratePlan, TheRankCheckSeesCollinearColumns) {
  EXPECT_EQ(column_rank({{1, 2, 3}, {2, 4, 6}, {3, 6, 9}}), 1u);
  EXPECT_EQ(column_rank({{1, 0, 1}, {0, 1, 1}, {1, 1, 2}}), 2u);
  EXPECT_EQ(column_rank({{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}), 3u);
  EXPECT_EQ(column_rank({{5, 5}, {7, 7}}), 1u);  // a constant ratio: collinear whatever the scale
}

TEST(Overlay2dCalibratePlan, TheBoundAtRunLevel) {
  const std::uint64_t bound = 8'000'000'000;
  EXPECT_EQ(run_bound(bound, 0, 10, bound).verdict, RunBound::Within);  // at the bound: within
  EXPECT_EQ(run_bound(bound + 1, 0, 1, bound).verdict, RunBound::Breach);
  const RunBoundVerdict v = run_bound(80'000'000'000, 6'000'000, 20, bound);  // 4 ms a chunk on average
  EXPECT_EQ(v.verdict, RunBound::BySingleCheck);
  EXPECT_EQ(v.mean_chunk_ps, (80'000'000'000 - 6'000'000) / 20);
  EXPECT_EQ(run_bound(80'000'000'000, 0, 9, bound).verdict, RunBound::Breach);  // 8.9 ms a chunk: some chunk over
  EXPECT_EQ(run_bound(bound + 5, bound, 1, bound).verdict, RunBound::BySingleCheck);  // the subtraction brings it under
  EXPECT_EQ(run_bound(1, 0, 0, 0).verdict, RunBound::Within);  // no bound held
}

}  // namespace
}  // namespace palladion::render::overlay2d::test
