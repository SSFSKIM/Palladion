// L8's timed arms (GraphCostRuns.*, PALLADION_GRAPH_COST=1, without validation, like GraphCost.*): each of the oracle
// arm's chains (arms.h, runs) lowered whole (band_bytes 0) and under each of band_bytes' registered sweep values and
// its default, through the harness as N4 will run a frame, the lowerings alternating kRounds times; per lowering, the
// medians and the schedule's figures, one line each:
//   GPU          the frame's GPU interval, first segment's start to last segment's end (DeviceOptions::submissionTiming)
//   record       CPU wall time of the record_list calls (the Recording role), lists on threads as the harness runs them
//   passes       the frame unit's passes (a Producer unit's are not among them)
//   deps         dependencies modelled from the pass graphs (harness.h, modelled_dependencies): the layer's derived
//                count is internal to cpp/gpu, and its one public counter (testkit::fullBarriers) counts only the
//                oracle mode's full dependencies, zero under derived synchronisation
//   redundancy   rows computed over rows needed, every stage of every run: exactly 1 for the lagged schedule (required)
//   elided       the products a run keeps in run order: their full-size bytes, against a ring of band-plus-reach rows
// Indicative, not a timed row (no tools/measure; the GPU possibly shared); every line names the validation the device
// reports, and the case refuses a validated device. The halo-recompute form is not timed: it is no lowering the graph
// has, and making one is not cheap (a schedule of its own in cpp/graph/src).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "arms.h"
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
  std::vector<std::uint64_t> gpu;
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
    const std::optional<Exec> ex = make_exec(*d, true, {}, &e);
    ASSERT_TRUE(ex) << e;
    std::vector<std::uint64_t> sweep;
    for (const TuningField* f : world()->tuning_fields())
      if (f->name == "band_bytes") sweep = f->sweep;
    ASSERT_FALSE(sweep.empty()) << "band_bytes has no sweep";
    for (const RunChain& ch : run_chains()) {
      std::vector<Lowering> ls{{"whole", {{"band_bytes", 0}}, {}, {}, {}}, {"default", {}, {}, {}, {}}};
      for (std::uint64_t v : sweep)
        if (v) ls.push_back({"band_bytes=" + std::to_string(v), {{"band_bytes", v}}, {}, {}, {}});
      for (std::uint32_t round = 0; round < kRounds; ++round)
        for (Lowering& l : ls) {
          const check::Run r = run_of(ch, "cost.runs." + ch.name + "." + l.name, w, h, l.tuning);
          Outcome out = execute(*ex, r);
          ASSERT_EQ(out.error, "") << r.name;
          EXPECT_GT(out.gpu_ns, 0u) << r.name << ": no GPU interval";
          l.gpu.push_back(out.gpu_ns);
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
        std::printf("graph-cost %s runs %s %ux%u %s: GPU %.1f us (whole %.1f, %+.1f%%), record %.3f ms (whole %.3f), "
                    "passes %zu (whole %zu), deps modelled %llu (whole %llu), %u run(s), %u band(s) of %u row(s), "
                    "redundancy %s, elided %u product(s) %.2f MiB full-size, %.2f MiB as band-plus-reach rings; %s; "
                    "median of %u\n",
                    testkit::executor().c_str(), ch.name.c_str(), w, h, l.name.c_str(), us, whole_us,
                    whole_us > 0 ? (us / whole_us - 1) * 100 : 0.0, ms, whole_ms, x.passes.size(), whole.passes.size(),
                    (unsigned long long)x.dependencies, (unsigned long long)whole.dependencies, unsigned(x.runs.size()),
                    bands, rows, x.runs.empty() ? "- (no run)" : covered == needed ? "1 exactly" : "NOT 1",
                    elided, double(elided_bytes) / (1 << 20), double(ring_bytes) / (1 << 20),
                    testkit::validationTag(*d).c_str(), kRounds);
      }
    }
  }
  EXPECT_TRUE(testkit::noErrors(*d));
}

INSTANTIATE_TEST_SUITE_P(Sizes, GraphCostRuns, ::testing::Values(std::pair{2560u, 1440u}, std::pair{3840u, 2160u}),
                         [](const auto& i) { return std::to_string(i.param.first) + "x" + std::to_string(i.param.second); });

}  // namespace
}  // namespace palladion::graph::check
