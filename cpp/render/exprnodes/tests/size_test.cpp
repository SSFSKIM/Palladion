// SIZING (scratch, not for landing): the widened calibration design's runs, priced by max(provisional, table).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "calibrate_sweep.h"
#include "palladion/gpu/trace.h"

namespace palladion::render::exprnodes::test {
namespace {

const char* kP[] = {"evaluate", "fixup", "flags"};

TEST(ExprSize, TheWidenedDesign) {
  if (!std::getenv("PLD_EXPRNODES_WIDE")) GTEST_SKIP();
  auto dev = gpu::trace::TraceDevice::running(gpu::DeviceClass::AppleTile);
  const CalDesign d = calibration_design(*dev, {Evaluator::Tape, Evaluator::Kernel});
  ASSERT_EQ(d.error, "");
  for (const auto& l : d.manifest) std::printf("%s\n", l.c_str());
  double total_ps[2][3] = {}, new_ps[2][3] = {};
  std::size_t runs_new = 0, over8 = 0, errors = 0;
  for (const CalRun& r : d.runs) {
    const Evaluator ev = d.sets[r.set].ev;
    const Coefficients rows = max_rows(gpu::DeviceClass::AppleTile, ev);
    const auto counts = counts_of(r.l, r.ops);
    const std::uint64_t units = r.dispatch_ns / 1000;
    const bool added = !r.rows && ((r.u == 2 && r.v > 8192) || r.u >= 512);
    runs_new += added;
    std::uint64_t scan_chunk = 0;
    for (const graph::Count& n : counts)
      if (n.name == kSeamScan) scan_chunk = std::min<std::uint64_t>(n.total, n.worst.value_or(0) * units);
    std::string line;
    double run_ms = 0, largest_ms = 0;
    for (int p = 0; p < 3; ++p) {
      const std::uint64_t e = std::min<std::uint64_t>(units, extent(Pass(p), r.l));
      const double pass_ps = double(estimate_ps(Pass(p), rows, counts, r.l, e));
      const double single = double(single_ps(Pass(p), rows, counts, r.l, e)) / 1e9;
      const double chunks = double((extent(Pass(p), r.l) + e - 1) / e);
      total_ps[int(ev)][p] += pass_ps;
      if (added) new_ps[int(ev)][p] += pass_ps;
      run_ms += pass_ps / 1e9;
      largest_ms = std::max(largest_ms, single);
      char b[160];
      std::snprintf(b, sizeof b, " %s=%.3fms(%.0f chunks, largest %.3fms)", kP[p], pass_ps / 1e9, chunks, single);
      line += b;
    }
    over8 += largest_ms > 8.0;
    const graph::check::RunExecution x = execute_run(*dev, d, r);
    std::string err = x.error;
    for (const auto& u : x.units)
      if (!u.error.empty()) err += u.error;
    errors += !err.empty();
    std::printf("size run=\"%s\"%s units_a_chunk=%llu scan_words_a_chunk=%llu run_ms=%.3f largest_chunk_ms=%.3f%s%s%s\n",
                r.name.c_str(), added ? " NEW" : "", (unsigned long long)units, (unsigned long long)scan_chunk, run_ms,
                largest_ms, line.c_str(), err.empty() ? "" : " ERROR=", err.c_str());
  }
  for (int ev = 0; ev < 2; ++ev)
    std::printf("size total evaluator=%s evaluate_ms=%.3f fixup_ms=%.3f flags_ms=%.3f new_evaluate_ms=%.3f new_fixup_ms=%.3f new_flags_ms=%.3f\n",
                ev ? "kernel" : "tape", total_ps[ev][0] / 1e9, total_ps[ev][1] / 1e9, total_ps[ev][2] / 1e9,
                new_ps[ev][0] / 1e9, new_ps[ev][1] / 1e9, new_ps[ev][2] / 1e9);
  std::printf("size runs=%zu new=%zu over_8ms=%zu errors=%zu\n", d.runs.size(), runs_new, over8, errors);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
