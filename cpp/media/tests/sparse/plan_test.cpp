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

#include "stage.h"

namespace palladion::sparse {
TEST(Staging, CropLastLumaAndChromaAndNeverCopyOldPatches) {
    // 3 columns x 2 rows of 64x4 tiles. Last column and row are partial.
    constexpr U w = 132, h = 6, bytes = w*h*3/2;
    std::vector<std::byte> base(bytes,std::byte{7});
    constexpr U ids[]{1,5};
    std::vector<std::byte> compact(2*384);
    for (U i=0; i<12; ++i)
        for (U j=0; j<64; ++j) compact[i*64+j] = std::byte(8*i+j);
    auto got = stage(w,h,base,ids,compact);
    ASSERT_EQ(got.size(),bytes);
    // Derive the answer by destination row, including UV rows 6–8.
    for (U y=0; y<9; ++y) for (U x=0; x<w; ++x) {
        U want = 7;
        if (x>=64 && x<128 && (y<4 || y==6 || y==7))
            want = 8*(y<4 ? y : y+2)+x-64;
        if (x>=128 && (y==4 || y==5 || y==8))
            want = 8*(y==8 ? 10 : y)+x-128;
        ASSERT_EQ(got[y*w+x],want) << x << "," << y;
    }
    EXPECT_EQ(stage(w,h,base,{},{}),std::vector<uint8_t>(bytes,7));
    EXPECT_THROW(stage(w,h,base,ids,PlaneBytes(compact).first(767)),std::invalid_argument);
    for (std::vector<U> bad : {std::vector<U>{1,6},{5,1},{1,1}})
        EXPECT_THROW(stage(w,h,base,bad,compact),std::invalid_argument);
    EXPECT_THROW(stage(w,h,PlaneBytes(base).first(bytes-1),ids,compact),std::invalid_argument);
}
}

#include "previous.h"

namespace palladion::sparse {
TEST(RevisionSource, RefuseWrongPositionEvenWithTheRightDimensions) {
    std::vector<uint8_t> a{0,1,2,3}, b{4,5,6,7};
    const ir::Hash hashes[]{ir::blake3(a),ir::blake3(b)};
    std::string raw("\0\1\2\3\4\5\6\7",8);
    ASSERT_TRUE(matches(raw,4,hashes));
    EXPECT_FALSE(matches(raw.substr(4)+raw.substr(0,4),4,hashes));
    EXPECT_FALSE(matches(raw.substr(0,7),4,hashes));
    raw[6]^=1;
    EXPECT_FALSE(matches(raw,4,hashes));
}
}

#include "history.h"

namespace palladion::sparse {
TEST(OldPositions, CheapAdjacentChangesAreRandomReadableAndExhaustionIsAtomic) {
    // Four 64x4 cells. Room for the first four, then two new tiles.
    constexpr U w=128,h=8;
    History book(w,h,5,5*4*4+6*384);
    std::vector<uint8_t> a(w*h*3/2);
    for (size_t i=0;i<a.size();++i) a[i]=uint8_t(i/64);
    auto b=a;
    b[9*w+64]^=1; // chroma only, top right
    auto c=b;
    c[7*w+63]^=1; // bottom left
    ASSERT_TRUE(book.append(a));
    ASSERT_TRUE(book.append(b));
    auto tooMany=c;
    tooMany[0]^=1;
    EXPECT_FALSE(book.append(tooMany)); // do not publish even the first changed tile
    ASSERT_TRUE(book.append(c));
    EXPECT_FALSE(book.append(a));
    ASSERT_TRUE(book.append(c));
    EXPECT_EQ(book.get(2),c);
    EXPECT_EQ(book.get(0),a);
    EXPECT_EQ(book.get(3),c);
    EXPECT_EQ(book.get(1),b);
    EXPECT_THROW(book.get(4),std::out_of_range);
    EXPECT_EQ(book.bytes(),5*4*4+6*384u);
}
}

#include "../../../render/overlay2d/tests/pq_y5/plan.h"

TEST(OldPositions, PaintWithNoCommandRecipeStillDirtiesTheChangedDraw) {
    using namespace palladion::pq;
    palladion::curve::Path box;
    box.move_to({0,0}).line_to({17,0}).line_to({17,8}).line_to({0,8}).close();
    Frame a{{1920,1080,{}},{}};
    for (unsigned x : {8u,256u})
        a.list.draws.push_back({&box,Affine::translate(x,8),{.1f,.1f,.1f,1.f},FillRule::NonZero,x});
    auto b=a;
    b.list.draws.front().color[0]=.9f;
    auto proposal=decide(a,{},b,16384);
    ASSERT_TRUE(proposal);
    EXPECT_EQ(proposal->route,Route::Local);
    EXPECT_EQ(proposal->dirty,(std::vector<unsigned>{60,90,120}));
    EXPECT_EQ(proposal->selected.draws.size(),1u);
    for (auto& d : b.list.draws) d.transform=Affine::translate(5,0)*d.transform;
    EXPECT_FALSE(decide(a,{},b,16384)) << "global movement should take the dense path";
}

namespace palladion::sparse {
TEST(RevisionSource, VisibleEditMustUseThePatchNotJustTheFallback) {
    const auto first=ir::blake3(std::vector<uint8_t>{1,2,3});
    const auto other=ir::blake3(std::vector<uint8_t>{1,2,4});
    const ir::Hash seed[]{first,first,other};
    const ir::Hash changed[]{other,first,other};
    const U patch[]{1,2};
    const U withVisible[]{0,2};
    EXPECT_FALSE(changed_locally(seed,seed,patch));
    EXPECT_FALSE(changed_locally(seed,changed,patch));
    EXPECT_TRUE(changed_locally(seed,changed,withVisible));
}
}

namespace palladion::sparse {
TEST(Staging, RgbaKeepsAlphaAndCropsPartialTiles) {
    // Two columns and two rows, one tile with partial height and width.
    constexpr U w=67,h=5;
    constexpr U ids[]{0,3};
    std::vector<uint8_t> data(4*w*h,209);
    std::vector<std::byte> tiles(2048);
    for (U i=0;i<tiles.size();++i) tiles[i]=std::byte((i*7+i/127)%251);
    patch_rgba(w,h,data,ids,tiles);
    for (U y=0;y<h;++y) for (U x=0;x<w;++x) for (U c=0;c<4;++c) {
        U expected=209;
        if (y<4 && x<64) expected=std::to_integer<U>(tiles[(y*64+x)*4+c]);
        if (y==4 && x>=64) expected=std::to_integer<U>(tiles[1024+(x-64)*4+c]);
        ASSERT_EQ(data[(y*w+x)*4+c],expected) << x << ',' << y << ',' << c;
    }
    EXPECT_THROW(patch_rgba(w,h,data,ids,PlaneBytes(tiles).first(2047)),std::invalid_argument);
}
}
