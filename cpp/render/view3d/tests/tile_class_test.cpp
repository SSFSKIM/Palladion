// What a tile of a blurred frame is drawn by, and the lists it is filed in, from the very text that the kernels compile.
#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <vector>

#include "../src/tile_sort.h"

namespace {
using uint = std::uint32_t;
struct uint2 {
  uint x, y;
  uint2(uint x, uint y) : x(x), y(y) {}
};
void InterlockedAdd(uint& to, uint n, uint& before) { before = to, to += n; }
#include "palladion/tile_list.slang"
#include "tile_class.slang"

namespace tile_sort = palladion::render::view3d::tile_sort;
namespace tile_list = palladion::render::regions::tile_list;

TEST(TileClass, OneViewIsEnoughWhereNothingMovesOrAllMovesAsOneInsideIt) {
  EXPECT_EQ(enoughIn(0.f, 0.f, false), kHeld);
  EXPECT_EQ(enoughIn(0.12f, 0.12f, true), kHeld);  // what stands still reads no farther than itself
  EXPECT_EQ(enoughIn(40.f, 0.9f, false), kOne);
  EXPECT_EQ(enoughIn(40.f, 0.9f, true), 0u);
  EXPECT_EQ(enoughIn(40.f, 1.f, false), 0u);
  EXPECT_EQ(enoughIn(kFarthest, 0.f, false), kOne);
  EXPECT_EQ(enoughIn(kFarthest + 1, 0.f, false), 0u);
}

// A picture of 2160 lines is seen at the size that one of 1080 is.
TEST(TileClass, ItsLimitsArePartsOfThePicturesHeight) {
  EXPECT_EQ(enoughIn(0.24f, 0.24f, true, false, 2), kHeld);
  EXPECT_EQ(enoughIn(40.f, 1.9f, false, false, 2), kOne);
  EXPECT_EQ(enoughIn(40.f, 2.f, false, false, 2), 0u);
  EXPECT_EQ(enoughIn(kFarthest, 0.f, false, false, 2), kOne);
  EXPECT_EQ(enoughIn(kFarthest + 1, 0.f, false, false, 2), 0u);
}

TEST(TileClass, AChangingSurfaceCanChangeItsLightEvenWhenItsMotionIsUniform) {
  EXPECT_EQ(enoughIn(0.f, 0.f, false, true), 0u);  // different light at the very same pixel
  EXPECT_EQ(enoughIn(.7f, .1f, false, true), 0u);
  EXPECT_EQ(kindOf(0, true, false), STILL);  // both views, without a search
  EXPECT_EQ(kindOf(0, false, true), PLAIN);
}

TEST(TileClass, AKindFollowsFromTheWordAndFromBothViewsWhereOneIsNotEnough) {
  for (const bool still : {false, true})
    for (const bool alike : {false, true}) {  // not asked where one view is enough
      EXPECT_EQ(kindOf(kHeld, still, alike), STILL);
      EXPECT_EQ(kindOf(kHeld | kSees, still, alike), STILL);
      EXPECT_EQ(kindOf(kOne, still, alike), ALONG);
      EXPECT_EQ(kindOf(kOne | kSees | kSecond, still, alike), ALONG_GLASS);
    }
  EXPECT_EQ(kindOf(0, true, false), STILL);
  EXPECT_EQ(kindOf(0, false, true), PLAIN);
  EXPECT_EQ(kindOf(0, false, false), GENERAL);
  EXPECT_EQ(kindOf(kSees, true, false), GLASS);  // a transparent layer is laid over the samples of what stands still
  EXPECT_EQ(kindOf(kSees, false, false), GLASS);
}

// What lies over a tile at each moment needs its moments.
TEST(TileClass, CardsOverATileLeaveNoneThatIsReadAsAWhole) {
  for (const uint kind : {STILL, ALONG, ALONG_GLASS, GENERAL, GLASS, PLAIN}) {
    EXPECT_EQ(withCards(kind, 0), kind);
    EXPECT_NE(withCards(kind, 1), ALONG);
    EXPECT_NE(withCards(kind, 1), ALONG_GLASS);
    EXPECT_EQ(withCards(kind, 1), kind == ALONG ? PLAIN : kind == ALONG_GLASS ? GLASS : kind);
    EXPECT_EQ(withCards(kind, 2), COVERED);
    EXPECT_EQ(withCards(kind, 3), AMONG_CARDS);
    EXPECT_EQ(withCards(kind, 4), AMONG_STILL);
  }
}

TEST(TileClass, AWordHoldsAllOfItAtOnce) {
  const uint marks = 0xffffu | 0xfu << 16 | kSees | kOne | kHeld | kSecond | kFinished | kOverCards | kOpened;
  for (uint kind = 0; kind < kKinds; ++kind) EXPECT_EQ(kindIn(marks | kind << kKindAt), kind);
  EXPECT_EQ(marks >> kKindAt & 0xfu, 0u);
}

TEST(TileClass, TheListsAreThoseThatTheNodesDrawFrom) {
  EXPECT_EQ(kKinds, tile_sort::kKinds);
  EXPECT_EQ(kTileLists, tile_sort::kTileLists);
  std::set<uint> lists;
  for (const bool cards : {false, true})
    for (const bool bare : {false, true})
      for (uint kind = 0; kind < kKinds; ++kind) {
        if (cards != (kind >= COVERED)) continue;
        lists.insert(listOf(0, kind, bare));
        EXPECT_TRUE(tile_sort::listed(listOf(0, kind, bare) % kKinds, listOf(0, kind, bare) >= kKinds, {.glass = true, .cards = cards})) << kind;
        EXPECT_EQ(listOf(kOverCards, kind, bare), kind);
      }
  EXPECT_EQ(lists.size(), tile_sort::lists({.glass = true, .cards = true}));
  EXPECT_LT(*lists.rbegin(), kCrowdLists);
  // Behind them those of the tiles with copies of flat pictures, which take whatever else such a tile is.
  EXPECT_EQ(kCrowdLists, tile_sort::kCrowdLists);
  for (const bool glass : {false, true}) {
    std::set<uint> crowds;
    for (uint kind = 0; kind < COVERED; ++kind)
      if (glass || (kind != GLASS && kind != ALONG_GLASS)) crowds.insert(crowdListOf(kind));
    EXPECT_EQ(crowds.size(), tile_sort::Has({.glass = glass, .crowd = true}).crowds());
    EXPECT_EQ(*crowds.begin(), kCrowdLists);
    EXPECT_EQ(*crowds.rbegin(), kCrowdLists + crowds.size() - 1);
    EXPECT_LT(*crowds.rbegin(), kTileLists);
  }
  EXPECT_EQ(crowdListOf(STILL), kCrowdLists);
  EXPECT_NE(crowdListOf(ALONG), crowdListOf(STILL));
  // Those that a frame can't have a tile in are not drawn from: without an overlay, or where one keeps a record of every pixel.
  EXPECT_EQ(tile_sort::lists({}), 8u);
  EXPECT_EQ(tile_sort::lists({.laden = false}), 4u);
  EXPECT_EQ(tile_sort::lists({.bare = false}), 4u);
  EXPECT_TRUE(tile_sort::listed(tile_sort::kPlain, false, {.cards = true, .laden = false}));  // for cards that lie over it
  for (const auto& [here, there] : {std::pair{STILL, tile_sort::kStill}, {ALONG, tile_sort::kAlong}, {ALONG_GLASS, tile_sort::kAlongGlass},
                                    {PLAIN, tile_sort::kPlain}, {GENERAL, tile_sort::kGeneral}, {GLASS, tile_sort::kGlass}, {COVERED, tile_sort::kCovered}, {AMONG_CARDS, tile_sort::kAmongCards}, {AMONG_STILL, tile_sort::kAmongStill}})
    EXPECT_EQ(here, there);
}

TEST(TileList, EveryGroupOfAClassFindsItsTile) {
  constexpr uint kClasses = 3, kRoom = 35, kGroups[] = {1, 4, 2};
  std::vector<uint> list(tile_list::bytes(kClasses, kRoom) / 4);
  for (uint t = 0; t < kRoom; ++t) {
    if (t < kClasses) openTileList(list.data(), t, kClasses, kRoom);
    fileTile(list.data(), t % 2 ? 0 : 2, kClasses, kRoom, {t % 7, t / 7}, kGroups[t % 2 ? 0 : 2]);
  }
  std::vector<uint> seen(kRoom);
  for (uint c = 0; c < kClasses; ++c) {
    const uint* arguments = list.data() + tile_list::arguments(c) / 4;
    EXPECT_EQ(arguments[1], 1u);
    EXPECT_EQ(arguments[2], 1u);
    for (uint g = 0; g < arguments[0]; ++g) {
      const uint2 tile = tileOf(list.data(), c, g, kGroups[c]);
      const uint t = tile.y * 7 + tile.x;
      ASSERT_LT(t, kRoom);
      EXPECT_EQ(t % 2 ? 0u : 2u, c);
      ++seen[t];
    }
  }
  for (uint t = 0; t < kRoom; ++t) EXPECT_EQ(seen[t], t % 2 ? 1u : 2u) << t;
}
}  // namespace
