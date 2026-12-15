// The stamp-free calibration's design on the trace device (calibrate_sweep.h): every run of the design executes through
// N3's real column path (time_each_pass, run_times, measure_point), its brackets replaced by synthetic times from a
// known row, and N3's calibrate_cost fits them. What it shows before any GPU time is spent: every run is cut as the
// design says (K chunks over its extent, the counts recorded and within the declaration), every spec term's column
// varies independently over the points (rank), the evaluate row recovers the known row and is Calibrated, the fix-up
// row stays Provisional by N3's single check alone (no one-dispatch chunk) with its unit term recovered, and the flags
// row stays Provisional (see its case below).
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <map>

#include "calibrate_sweep.h"
#include "palladion/gpu/trace.h"

namespace palladion::render::exprnodes::test {
namespace {

namespace check = graph::check;

constexpr std::uint64_t kB = 6'000;  // ns: the synthetic bracket constant

/// The known rows, per pass: picoseconds per column.
double truth(Pass p, const std::string& column) {
  static const std::map<std::string, double> evaluate = {
      {"fixed", 4e6}, {"unit", 2e5}, {kEvaluations, 300}, {kDepth, 8e5}};
  static const std::map<std::string, double> fixup = {{"fixed", 4e6}, {"unit", 1e5}};
  static const std::map<std::string, double> flags = {{"fixed", 4e6}, {"unit", 1e5}, {kSeamScan, 1500}};
  const auto& m = p == Pass::Evaluate ? evaluate : p == Pass::Fixup ? fixup : flags;
  const auto it = m.find(column);
  return it == m.end() ? 0 : it->second;
}

std::string shape_of(const CalRun& r) { return r.name.substr(0, r.name.rfind(".K")); }

bool ours(const check::RunTime& t) {
  return !t.empty && (t.implementation == kTapeImplementation || t.implementation == kKernelImplementation);
}

TEST(ExprCalibrate, TheDesignHasRankAndRecoversAKnownEvaluateRow) {
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  for (const std::string& l : d.manifest) std::printf("%s\n", l.c_str());
  ASSERT_FALSE(d.runs.empty());

  // One trace execution a run, the structure checked: each point's template is K chunks over the pass's extent, every
  // count recorded, within the declared dispatches, and (one-step chunks) the evaluate chunks one dispatch each, the
  // fix-up and flags chunks two (main and seam).
  std::map<std::string, check::RunExecution> once;
  // Per shape and template, the K = 1 run's synthetic time over the bracket constant, in picoseconds.
  std::map<std::pair<std::string, Pass>, double> per_chunk;
  for (const CalRun& r : d.runs) {
    check::RunExecution x = execute_run(*dev, d, r);
    ASSERT_EQ(x.error, "") << r.name;
    for (const check::RunTimes& u : x.units) {
      ASSERT_EQ(u.error, "") << r.name;
      for (const check::RunTime& t : u.runs) {
        if (!ours(t)) continue;
        ASSERT_LT(t.pass, 3u) << r.name;
        const Pass p = Pass(t.pass);
        ASSERT_TRUE(t.recorded) << r.name << " " << pass_name(p);
        for (std::uint32_t n : t.chunk_dispatches) EXPECT_LE(n, kDispatches[t.pass]) << r.name << " " << pass_name(p);
        bool point = false;
        for (const auto& [q, shape] : r.points) point = point || q == p;
        if (!point) continue;
        EXPECT_EQ(t.chunks, r.K) << r.name << " " << pass_name(p);
        EXPECT_EQ(t.units, extent(p, r.l)) << r.name << " " << pass_name(p);
        for (std::uint32_t n : t.chunk_dispatches)
          EXPECT_EQ(n, p == Pass::Evaluate ? 1u : 2u) << r.name << " " << pass_name(p);
        if (r.K != 1) continue;
        double ps = 0;
        for (const auto& [name, v] : t.columns) ps += truth(p, name) * double(v);
        per_chunk[{shape_of(r), p}] = ps;
      }
    }
    once.emplace(r.name, std::move(x));
  }
  // Synthetic times: a growing shape's run is K times its K = 1 run (the GPU's work is linear in K; the charged columns
  // need not be: the seam scan's min(total, worst x units) grows past K times at K > 1), plus the bracket constant.
  const ExecuteRun synthetic = [&](const CalRun& r) {
    check::RunExecution x = once.at(r.name);
    for (check::RunTimes& u : x.units)
      for (check::RunTime& t : u.runs) {
        if (t.empty) {
          t.measured_ns = kB;
          continue;
        }
        if (!ours(t)) continue;
        const auto it = per_chunk.find({shape_of(r), Pass(t.pass)});
        if (it != per_chunk.end()) t.measured_ns = kB + std::uint64_t(std::llround(double(r.K) * it->second / 1000));
      }
    return x;
  };
  std::vector<CalPoint> points = measure_design(*dev, d, 2, synthetic);
  for (CalPoint& p : points) {
    EXPECT_EQ(p.point.refusal, "");
    EXPECT_FALSE(p.point.eligible) << "a trace device's point is never eligible";
    p.point.eligible = true;  // the synthetic times stand in for a hardware device's
  }
  const std::vector<CalFit> fits = fit_design(points, gpu::DeviceClass::AppleTile, "synthetic");
  ASSERT_EQ(fits.size(), 6u);
  for (const CalFit& f : fits) {
    SCOPED_TRACE(std::string(evaluator_name(f.ev)) + " " + pass_name(f.pass));
    ASSERT_FALSE(f.c.refused) << f.c.refusal;
    EXPECT_LE(f.c.bracket_ns, kB);
    EXPECT_GE(f.c.bracket_ns, kB - 1);
    for (const check::TermFit& t : f.c.fit) {
      EXPECT_TRUE(t.fitted) << t.name << ": " << t.note;
      if (t.name != "fixed" && f.pass != Pass::Flags) EXPECT_TRUE(t.calibrated) << t.name << ": " << t.note;
    }
    if (f.pass == Pass::Evaluate) {
      EXPECT_EQ(f.c.provenance, graph::Cost::Provenance::Calibrated) << f.c.refusal;
      // The known row back, with the headroom: the columns are the model's.
      for (const check::TermFit& t : f.c.fit) {
        const double want = truth(f.pass, t.name);
        EXPECT_GE(double(t.envelope_ps), 1.0 * want) << t.name;
        EXPECT_LE(double(t.envelope_ps), 1.2 * want + 1) << t.name;
      }
    } else if (f.pass == Pass::Fixup) {
      EXPECT_EQ(f.c.provenance, graph::Cost::Provenance::Provisional);
      EXPECT_NE(f.c.refusal.find("no K=1 one-dispatch run"), std::string::npos) << f.c.refusal;
      for (const check::TermFit& t : f.c.fit)
        if (t.name == "unit") EXPECT_LE(double(t.envelope_ps), 1.2 * truth(f.pass, t.name) + 1);
    } else {
      // Flags: Provisional. Its seam-scan count charges a chunk min(the node's total, 64 x seam words x the chunk's
      // units), main units included, so a one-step chunk of a K-step node is charged up to min(K, units a step / seam
      // groups) times its scan while its time is K times one step's: the envelope may price the scan at 0 and carry it
      // on the unit term (printed; the row is the coordinator's read).
      EXPECT_EQ(f.c.provenance, graph::Cost::Provenance::Provisional);
    }
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
