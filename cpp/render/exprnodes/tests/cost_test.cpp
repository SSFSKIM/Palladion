// D21's expression half without a GPU: every cut covers each workgroup of each logical dispatch exactly once, fused as
// one dispatch a chunk (its workgroups the chunk's units, kFold wide), separate as few rectangles as the chunk needs
// (one inside a step, at most three across steps per grid), and only a finest chunk past the class's hard
// ceiling is refused, by name.
#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>

#include <algorithm>
#include <map>

#include "palladion/render/exprnodes/cost.h"
#include "palladion/render/exprnodes/kernels.h"

namespace palladion::render::exprnodes {
namespace {

/// Every (seam?, group, step) a list of rectangles covers, with its multiplicity.
std::map<std::tuple<bool, std::uint32_t, std::uint32_t>, int> covered(const std::vector<Rect>& rs) {
  std::map<std::tuple<bool, std::uint32_t, std::uint32_t>, int> m;
  for (const Rect& r : rs)
    for (std::uint32_t s = r.step; s < r.step + r.steps; ++s)
      for (std::uint32_t g = r.group; g < r.group + r.groups; ++g) ++m[{r.seam, g, s}];
  return m;
}

TEST(ExprCut, EveryChunkingCoversEachWorkgroupOnce) {
  for (auto [u, v] : {std::pair{3u, 3u}, {64u, 2u}, {65u, 3u}, {96u, 96u}, {2048u, 16u}})
    for (std::uint32_t steps : {1u, 3u, 8u})
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
        const StreamsLayout l = streams_layout(u, v, steps);
        const std::uint64_t g = (std::uint64_t(l.count) + 63) / 64, sg = l.seam_words;
        const std::uint64_t e = extent(p, l);
        EXPECT_EQ(e, (g + (p == Pass::Evaluate ? 0 : sg)) * steps);
        for (std::uint64_t size : {std::uint64_t(1), std::uint64_t(2), std::uint64_t(5), g, g + 1, e}) {
          SCOPED_TRACE(std::to_string(u) + "x" + std::to_string(v) + " steps " + std::to_string(steps) + " pass " +
                       std::to_string(int(p)) + " chunk " + std::to_string(size));
          std::vector<Rect> all;
          for (std::uint64_t b = 0; b < e; b += size) {
            const auto rs = rects(p, l, b, std::min(e, b + size));
            // One grid's rectangles per chunk: one within a step, at most three (tail, whole steps, head) across.
            for (bool seam : {false, true}) {
              const auto n = std::count_if(rs.begin(), rs.end(), [&](const Rect& r) { return r.seam == seam; });
              EXPECT_LE(n, 3);
            }
            // The declared most a chunk records (evaluate's rectangles: the separate form's evaluate is fused, 1).
            EXPECT_LE(rs.size(), p == Pass::Evaluate ? 3u : kSeparateDispatches[int(p)]);
            all.insert(all.end(), rs.begin(), rs.end());
          }
          const auto m = covered(all);
          EXPECT_EQ(m.size(), e);
          for (const auto& [k, n] : m) {
            EXPECT_EQ(n, 1);
            const auto [seam, grp, step] = k;
            EXPECT_LT(grp, seam ? sg : g);
            EXPECT_LT(step, steps);
            EXPECT_TRUE(!seam || p != Pass::Evaluate);
          }
        }
      }
}

/// Every (pass unit) a fused dispatch's workgroups name, with its multiplicity, and its padding (workgroups past the end).
std::map<std::uint64_t, int> fused_units(const FusedDispatch& d, std::uint64_t& padding) {
  std::map<std::uint64_t, int> m;
  for (std::uint64_t y = 0; y < d.y; ++y)
    for (std::uint64_t x = 0; x < d.x; ++x) {
      const std::uint64_t id = d.begin + y * kFold + x;
      if (id >= d.end) ++padding;
      else ++m[id];
    }
  return m;
}

TEST(ExprCut, AFusedChunkIsOneDispatchOfItsUnits) {
  for (auto [u, v] : {std::pair{3u, 3u}, {64u, 2u}, {96u, 96u}, {2048u, 16u}, {1024u, 512u}})
    for (std::uint32_t steps : {1u, 3u, 8u})
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
        const StreamsLayout l = streams_layout(u, v, steps);
        const std::uint64_t g = (std::uint64_t(l.count) + 63) / 64, e = extent(p, l);
        for (std::uint64_t size : {std::uint64_t(1), std::uint64_t(3), g, g + 1, std::uint64_t(kFold) + 5, e}) {
          SCOPED_TRACE(std::to_string(u) + "x" + std::to_string(v) + " steps " + std::to_string(steps) + " pass " +
                       std::to_string(int(p)) + " chunk " + std::to_string(size));
          std::map<std::uint64_t, int> all;
          for (std::uint64_t b = 0; b < e; b += size) {
            const std::uint64_t end = std::min(e, b + size);
            const FusedDispatch d = fused_dispatch(p, l, b, end);
            EXPECT_EQ(d.begin, b);
            EXPECT_EQ(d.end, end);
            EXPECT_EQ(d.units_a_step, e / steps);
            EXPECT_EQ(d.main_units, g);
            std::uint64_t padding = 0;
            for (const auto& [id, n] : fused_units(d, padding)) all[id] += n;
            EXPECT_EQ(padding, std::uint64_t(d.x) * d.y - (end - b));
            EXPECT_LT(padding, kFold);
            EXPECT_LE(d.x, kFold);
          }
          EXPECT_EQ(all.size(), e);
          for (const auto& [id, n] : all) EXPECT_EQ(n, 1) << id;
        }
      }
  EXPECT_EQ(fused_dispatch(Pass::Fixup, streams_layout(4, 4, 1), 2, 2), FusedDispatch{});  // an empty chunk
}

TEST(ExprCut, UncutIsTodaysTwoDispatchesAndFinestIsOneWorkgroupEach) {
  const StreamsLayout l = streams_layout(96, 96, 4);
  const std::uint64_t e = extent(Pass::Fixup, l);
  const auto rs = rects(Pass::Fixup, l, 0, e);
  ASSERT_EQ(rs.size(), 2u);
  EXPECT_EQ(rs[0], (Rect{false, 0, 144, 0, 4}));  // abi.h: (ceil(count / 64), steps)
  EXPECT_EQ(rs[1], (Rect{true, 0, 3, 0, 4}));     // the seam: (ceil((u + v) / 64), steps)
  EXPECT_EQ(e, (144u + 3u) * 4u);
  for (std::uint64_t b = 0; b < e; ++b)
    for (const Rect& r : rects(Pass::Fixup, l, b, b + 1)) EXPECT_EQ(r.groups * r.steps, 1u);
}

TEST(ExprCut, TheDeclarationIsTheEstimateN3Reads) {
  const StreamsLayout l = streams_layout(512, 512, 1);
  const auto counts = counts_of(l, 100);
  using Fs = graph::Cost::Fs;
  Coefficients c;
  c.dispatch_fs[0] = Fs::fs(1'000'000);
  c.group_fs[0] = Fs::fs(10'000);
  c.operation_fs = Fs::fs(2'000);
  const graph::Cost k = cost_of(Pass::Evaluate, c);
  EXPECT_EQ(k.dispatches, 1u);  // kDispatches: fused, a chunk's record call makes exactly one
  EXPECT_EQ(k.fixed, Fs::fs(1'000'000));
  EXPECT_EQ(cost_of(Pass::Fixup, c).dispatches, 1u);
  EXPECT_EQ(cost_of(Pass::Flags, c).dispatches, 1u);
  EXPECT_EQ(cost_of(Pass::Evaluate, c, Form::Separate).dispatches, 1u);  // evaluate is fused in both forms
  EXPECT_EQ(cost_of(Pass::Fixup, c, Form::Separate).dispatches, 6u);
  EXPECT_EQ(cost_of(Pass::Flags, c, Form::Separate).dispatches, 6u);
  EXPECT_EQ(k.unit, Fs::fs(10'000));
  ASSERT_EQ(k.counts.size(), 2u);
  EXPECT_EQ(k.counts[0].name, kEvaluations);
  EXPECT_EQ(k.counts[0].price, Fs::fs(2'000));
  EXPECT_EQ(k.counts[1].name, kDepth);
  EXPECT_EQ(axis_of(Pass::Evaluate).extent, kGroups);
  EXPECT_EQ(axis_of(Pass::Fixup).extent, kGroupsSeam);
  // One workgroup: fixed + 10 + 2 x 64 x 100 ps (the count's worst unit is 64 samples' operations).
  EXPECT_EQ(estimate_ps(Pass::Evaluate, c, counts, l, 1), 1000u + 10u + 12800u);
  // The whole pass: every sample's operations.
  const std::uint64_t e = extent(Pass::Evaluate, l);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, c, counts, l, e), 1000u + 10u * e + 2u * 512u * 512u * 100u);
  // The separate form's fix-up totals charge the fixed term its 6 declared dispatches.
  Coefficients x;
  x.dispatch_fs[1] = Fs::fs(1'000'000);
  EXPECT_EQ(estimate_ps(Pass::Fixup, x, counts, l, 1, Form::Separate), 6000u);
  EXPECT_EQ(estimate_ps(Pass::Fixup, x, counts, l, 1), 1000u);
  // The deepest thread's term (per_dispatch): one depth (the operations a sample) a dispatch at every chunk size, the
  // finest and the whole: once in what the bound holds, and once (kDispatches) in the totals.
  Coefficients d = c;
  d.latency_fs = Fs::fs(5'000);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, d, counts, l, 1), estimate_ps(Pass::Evaluate, c, counts, l, 1) + 500u);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, d, counts, l, e), estimate_ps(Pass::Evaluate, c, counts, l, e) + 500u);
  EXPECT_EQ(single_ps(Pass::Evaluate, d, counts, l, 1), single_ps(Pass::Evaluate, c, counts, l, 1) + 500u);
  EXPECT_EQ(single_ps(Pass::Evaluate, c, counts, l, 1), 1000u + 10u + 12800u);
  // A price under a picosecond keeps its own value: only the chunk's sum is ceiled to whole picoseconds (N3's
  // PassCut::at). 1,262 fs an operation over one workgroup's 6,400 operations is 8,076.8 ps, ceiled once to 8,077.
  Coefficients small;
  small.operation_fs = Fs::fs(1'262);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, small, counts, l, 1), 8'077u);
  EXPECT_EQ(single_ps(Pass::Evaluate, small, counts, l, 1), 8'077u);
  // The fixture forcing the finest chunk: one unit within the bound, two over it.
  const Coefficients f = finest_fixture(1000);
  for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
    EXPECT_LE(single_ps(p, f, counts, l, 1), 1000u * 1000u);
    EXPECT_GT(single_ps(p, f, counts, l, 2), 1000u * 1000u);
  }
}

// The offline refit (tools/expr_refit.py) checks a row against every median through its own copy of these formulas; the
// cases file pins the two: each line's totals estimate (PassCut::at) and one-dispatch estimate (PassCut::single) are
// what both compute.
TEST(ExprCut, TheRefitsEstimateIsTheRuntimes) {
  std::ifstream in(std::string(PLD_SOURCE_DIR) + "/cpp/render/exprnodes/tools/estimate_cases.txt");
  ASSERT_TRUE(in) << "tools/estimate_cases.txt is missing";
  std::string line;
  std::size_t cases = 0;
  while (std::getline(in, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::istringstream f(line);
    int p = 0;
    std::uint32_t u = 0, v = 0, steps = 0;
    std::uint64_t seam = 0, ops = 0, d = 0, g = 0, op = 0, lat = 0, scan = 0, k = 0, expected = 0, single = 0;
    ASSERT_TRUE(f >> p >> u >> v >> steps >> seam >> ops >> d >> g >> op >> lat >> scan >> k >> expected >> single)
        << line;
    const StreamsLayout l = streams_layout(u, v, steps);
    ASSERT_EQ(l.seam_words, seam) << line;
    // The cases' coefficients are written in whole picoseconds; the row holds them in femtoseconds, exactly.
    using Fs = graph::Cost::Fs;
    Coefficients c;
    c.dispatch_fs[p] = Fs::fs(d * 1000), c.group_fs[p] = Fs::fs(g * 1000), c.operation_fs = Fs::fs(op * 1000);
    c.latency_fs = Fs::fs(lat * 1000), c.scan_fs = Fs::fs(scan * 1000);
    EXPECT_EQ(estimate_ps(Pass(p), c, counts_of(l, ops), l, k), expected) << line;
    EXPECT_EQ(single_ps(Pass(p), c, counts_of(l, ops), l, k), single) << line;
    ++cases;
  }
  EXPECT_GT(cases, 100u);
}

}  // namespace
}  // namespace palladion::render::exprnodes
