#include "plan.h"
#include <gtest/gtest.h>

namespace palladion::sparse {
constexpr gpu::DeviceLimits limits{1ull << 32, 16384, {65535,65535,65535}};
constexpr U tiles[]{0, 31, 32, 63, 80};

TEST(SparsePlan, PaddedCornerAndBit31) {
    const auto p = plan(limits, 516, 34, 544, tiles);
    ASSERT_EQ(p.route, Route::Patch);
    ASSERT_EQ(p.rank.size(), 3u);
    EXPECT_EQ(p.rank[0].mask, 0x80000001u);
    EXPECT_EQ(p.rank[1].mask, 0x80000001u);
    EXPECT_EQ(p.rank[1].before, 2u);
    EXPECT_EQ(p.rank[2].mask, 0x10000u);
    EXPECT_EQ(p.rank[2].before, 4u);
    EXPECT_TRUE(plan(limits, 516, 34, 544, {}).rank.empty());
    EXPECT_EQ(plan(limits, 516, 34, 544, {}).route, Route::Dense);
}

TEST(SparsePlan, DeclinesInvalidCellsAndBadDirectories) {
    EXPECT_EQ(plan(limits, 514, 34, 544, tiles).route, Route::Invalid);
    EXPECT_EQ(plan(limits, 516, 33, 544, tiles).route, Route::Invalid);
    EXPECT_EQ(plan(limits, 516, 34, 512, tiles).route, Route::Invalid);
    EXPECT_EQ(plan(limits, 516, 34, 519, tiles).route, Route::Invalid);
    EXPECT_EQ(plan(limits, 516, 34, 1u << 30, tiles).route, Route::Invalid);
    for (std::vector<U> ids : {std::vector<U>{81}, {0,0}, {2,1}})
        EXPECT_EQ(plan(limits, 516, 34, 544, ids).route, Route::Invalid);
}

TEST(SparsePlan, DoesNotAllocateAnOversizedPatch) {
    auto l = limits;
    l.maxTextureExtent = 128;
    std::vector<U> ids;
    for (U i = 0; i < 32; ++i) ids.push_back(i);
    EXPECT_EQ(plan(l, 128, 128, 128, ids).route, Route::Patch);
    l.maxDispatch[1] = 16; // paint needs 16 groups, word scatter needs 32
    EXPECT_EQ(route(l, 128, 128, 128, ids, Sink::Scatter), Route::Dense);
    EXPECT_EQ(plan(l, 128, 128, 128, ids).route, Route::Patch);
    l.maxDispatch[1] = 65535;
    ids.push_back(32);
    EXPECT_EQ(plan(l, 128, 128, 128, ids).route, Route::Dense);
    l.maxTextureExtent = 127;
    EXPECT_EQ(plan(l, 128, 128, 128, ids).route, Route::Invalid);
    l = limits;
    l.maxDispatch[0] = 32;
    EXPECT_EQ(plan(l, 516, 34, 544, tiles).route, Route::Invalid);
    l = limits;
    l.maxSlotBytes = 544 * 51 - 1;
    EXPECT_EQ(plan(l, 516, 34, 544, tiles).route, Route::Invalid);
}
}
