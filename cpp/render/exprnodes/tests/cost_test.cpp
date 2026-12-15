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
  const auto counts = counts_of(l, 30);
  const CutPlan none = cut(Pass::Fixup, l, counts, Cut::None, {}, 0);
  ASSERT_EQ(none.chunks.size(), 1u);
  const auto rs = rects(Pass::Fixup, l, none.chunks[0].begin, none.chunks[0].end);
  ASSERT_EQ(rs.size(), 2u);
  EXPECT_EQ(rs[0], (Rect{false, 0, 144, 0, 4}));  // abi.h: (ceil(count / 64), steps)
  EXPECT_EQ(rs[1], (Rect{true, 0, 3, 0, 4}));     // the seam: (ceil((u + v) / 64), steps)
  const CutPlan finest = cut(Pass::Fixup, l, counts, Cut::Finest, {}, 0);
  EXPECT_EQ(finest.chunks.size(), (144u + 3u) * 4u);
  for (const auto& c : finest.chunks)
    for (const Rect& r : rects(Pass::Fixup, l, c.begin, c.end)) EXPECT_EQ(r.groups * r.steps, 1u);
}

TEST(ExprCut, TheBoundCutsToTheFewestChunksWithinItAndRefusesAnOverlongFinestChunk) {
  const StreamsLayout l = streams_layout(512, 512, 1);
  const auto counts = counts_of(l, 100);
  Coefficients c;
  c.fixed_ps = 1000;
  c.group_ps[0] = 10;
  c.operation_ps = 2;
  const bound::Cost k = cost_of(Pass::Evaluate, c);
  const std::uint64_t e = extent(Pass::Evaluate, l);
  // One workgroup: fixed + 10 + 2 x 64 x 100 ps.
  EXPECT_EQ(bound::estimate_ps(k, counts, e, 1), 1000u + 10u + 12800u);
  const std::uint64_t bound = bound::estimate_ps(k, counts, e, 37);
  const CutPlan p = cut(Pass::Evaluate, l, counts, Cut::Bound, c, bound);
  ASSERT_TRUE(p.error.empty()) << p.error;
  EXPECT_EQ(p.chunks.front().end - p.chunks.front().begin, 37u);
  EXPECT_EQ(p.chunks.size(), (e + 36) / 37);
  for (const auto& ch : p.chunks) EXPECT_LE(bound::estimate_ps(k, counts, e, ch.end - ch.begin), bound);
  const CutPlan refused = cut(Pass::Evaluate, l, counts, Cut::Bound, c, 1000u + 10u + 12800u - 1);
  EXPECT_TRUE(refused.chunks.empty());
  EXPECT_NE(refused.error.find("evaluate"), std::string::npos) << refused.error;
  EXPECT_NE(refused.error.find("finest chunk"), std::string::npos) << refused.error;
}

}  // namespace
}  // namespace palladion::render::exprnodes
