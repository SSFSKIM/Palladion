// D21's expression half without a GPU: every cut covers each workgroup of each logical dispatch exactly once, as few
// rectangles as the chunk needs (one inside a step, at most three across steps per grid), and the bound refuses by name
// only where its finest chunk is over it.
#include <gtest/gtest.h>

#include <algorithm>
#include <map>

#include "palladion/render/exprnodes/cost.h"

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
            EXPECT_LE(rs.size(), kDispatches[int(p)]);  // the declared most a chunk records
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
  Coefficients c;
  c.dispatch_ps[0] = 1000;
  c.group_ps[0] = 10;
  c.operation_ps = 2;
  const graph::Cost k = cost_of(Pass::Evaluate, c);
  EXPECT_EQ(k.dispatches, 3u);  // kDispatches: a chunk's record call makes at most three
  EXPECT_EQ(k.fixed_ps, 1000u);
  EXPECT_EQ(cost_of(Pass::Fixup, c).dispatches, 6u);
  EXPECT_EQ(cost_of(Pass::Flags, c).dispatches, 6u);
  EXPECT_EQ(k.unit_ps, 10u);
  ASSERT_EQ(k.counts.size(), 2u);
  EXPECT_EQ(k.counts[0].first, kEvaluations);
  EXPECT_EQ(k.counts[1].first, kDepth);
  EXPECT_EQ(axis_of(Pass::Evaluate).extent, kGroups);
  EXPECT_EQ(axis_of(Pass::Fixup).extent, kGroupsSeam);
  // One workgroup: fixed + 10 + 2 x 64 x 100 ps (the count's worst unit is 64 samples' operations).
  EXPECT_EQ(estimate_ps(Pass::Evaluate, c, counts, l, 1), 3000u + 10u + 12800u);
  // The whole pass: every sample's operations.
  const std::uint64_t e = extent(Pass::Evaluate, l);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, c, counts, l, e), 3000u + 10u * e + 2u * 512u * 512u * 100u);
  // The deepest thread's term: one depth (the operations a sample) at every chunk size, the finest and the whole.
  Coefficients d = c;
  d.latency_ps = 5;
  EXPECT_EQ(estimate_ps(Pass::Evaluate, d, counts, l, 1), estimate_ps(Pass::Evaluate, c, counts, l, 1) + 500u);
  EXPECT_EQ(estimate_ps(Pass::Evaluate, d, counts, l, e), estimate_ps(Pass::Evaluate, c, counts, l, e) + 500u);
  // The fixture forcing the finest chunk: one unit within the bound, two over it.
  const Coefficients f = finest_fixture(1000);
  for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
    EXPECT_LE(estimate_ps(p, f, counts, l, 1), 1000u * 1000u);
    EXPECT_GT(estimate_ps(p, f, counts, l, 2), 1000u * 1000u);
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes
