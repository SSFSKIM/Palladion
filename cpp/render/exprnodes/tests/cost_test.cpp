// D21's expression half without a GPU: what a node's surfaces count for, and what N3's lowering makes of it.
#include <gtest/gtest.h>

#include "world.h"

namespace palladion::render::exprnodes::test {
namespace {

using Fs = graph::Cost::Fs;

// The axes and the work of a node are its surfaces' together; the bound on one dispatch is the deepest surface's.
TEST(ExprCost, ANodeCountsAllOfItsSurfacesAndTheWorstOfThem) {
  // 512 x 512, one step: 4,096 main groups and 16 of the seam. 2 x 10,000, four steps: 313 and 157 a step.
  const std::vector<Work> surfaces = {{streams_layout(512, 512, 1), 100}, {streams_layout(2, 10'000, 4), 7}};
  EXPECT_EQ(counts_of(surfaces),
            (std::vector<graph::Count>{{kGroups, 4'096 + 4 * 313, std::nullopt},
                                       {kGroupsSeam, 4'096 + 16 + 4 * (313 + 157), std::nullopt},
                                       {kGroupsFolds, 4'096 + 16 + 4 * (313 + 157), std::nullopt},
                                       {kEvaluations, 512 * 512 * 100 + 4 * 20'000 * 7, 64 * 100},
                                       {kSeamScan, 64 * 16 * 16 + 4 * 64 * 157 * 157, 64 * 157},
                                       {kDepth, 100, 100, true}}));
  EXPECT_EQ(axis_of(Pass::Evaluate).extent, kGroups);
  EXPECT_EQ(axis_of(Pass::Fixup).extent, kGroupsSeam);
  EXPECT_EQ(axis_of(Pass::Flags).extent, kGroupsFolds);
}

// A folded surface is evaluated once more for each side; the other passes meet it once, and the flags pass its folds after all.
TEST(ExprCost, ASideIsEvaluatedAndNoMore) {
  const StreamsLayout l = streams_layout(512, 512, 2, false, 2);
  EXPECT_EQ(counts_of(std::vector<Work>{{l, 100}, {l, 100, 1}, {l, 100, 2}}),
            (std::vector<graph::Count>{{kGroups, 3 * 2 * 4'096, std::nullopt},
                                       {kGroupsSeam, 2 * (4'096 + 16), std::nullopt},
                                       {kGroupsFolds, 2 * (4'096 + 16) + 2 * 4'096, std::nullopt},
                                       {kEvaluations, 3 * 2 * 512 * 512 * 100, 64 * 100},
                                       {kSeamScan, 64 * 16 * (2 * 16 + 2 * 2 * 16) + 64 * 2 * 4'096 * 2, 64 * (16 + 2)},
                                       {kDepth, 100, 100, true}}));
}

TEST(ExprCost, TheDeclarationIsTheEstimateN3Reads) {
  const std::vector<Work> one = {{streams_layout(512, 512, 1), 100}};
  Coefficients c;
  c.dispatch_fs[0] = Fs::fs(1'000'000);
  c.group_fs[0] = Fs::fs(10'000);
  c.operation_fs = Fs::fs(2'000);
  c.latency_fs = Fs::fs(5'000);
  // One workgroup: fixed, a unit, 64 samples' operations, and the deepest thread's.
  EXPECT_EQ(priced(Pass::Evaluate, c, one).single(1), 1'000u + 10u + 2u * 64 * 100 + 500u);
  EXPECT_EQ(priced(Pass::Evaluate, c, one).single(4'096), 1'000u + 10u * 4'096 + 2u * 512 * 512 * 100 + 500u);
  // The fixture forcing the finest chunk: one unit within the bound, two over it.
  for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
    const graph::PassCut cut = priced(p, finest_fixture(1000), one);
    EXPECT_LE(cut.single(1), 1000u * 1000u);
    EXPECT_GT(cut.single(2), 1000u * 1000u);
  }
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
