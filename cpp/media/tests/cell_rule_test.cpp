// When a stream is encoded in cells and in which: the fit against every other way to cut the picture, and the rule over
// pictures given as the hashes of their places.
#include "../src/cell_rule.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <string>

using namespace palladion::media;
using palladion::render::loop::RowHashes;

namespace {

constexpr uint32_t kPlaces = 30, kBands = 135;  // of a picture at 4K

// A stream at 4K whose pictures are told by the places that differ from the picture before. Its plan as text: a letter for
// each picture, W for a whole one or C, and k or c where it is a key frame.
struct Stream {
    CellRule<uint32_t> rule{3840, 2160, 12, 8, 7};
    std::vector<CellRule<uint32_t>::Planned> out;
    std::vector<uint64_t> places = std::vector<uint64_t>(kPlaces * kBands);
    uint32_t at = 0, key = 0;
    size_t most = 0;

    struct Box {
        uint32_t from, to;  // bands
        uint32_t left = 0, right = kPlaces;
    };
    void add(std::vector<Box> boxes, uint32_t times = 1, bool ends = false, bool known = true, uint32_t interval = 60) {
        for (; times; --times, ++at) {
            for (const Box& box : boxes)
                for (uint32_t b = box.from; b < box.to; ++b)
                    for (uint32_t x = box.left; x < box.right; ++x) ++places[b * kPlaces + x];
            const bool due = !at || at - key >= interval;
            if (rule.add(at, known ? std::make_shared<const RowHashes>(places) : nullptr, due, ends && times == 1, out)) key = at;
            most = std::max(most, rule.held());
        }
    }
    std::string text() {
        rule.decide(out);
        std::string s;
        for (size_t i = 0; i < out.size(); ++i) {
            EXPECT_EQ(out[i].picture, i) << "out of order";
            s += out[i].cells ? out[i].key ? 'c' : 'C' : out[i].key ? 'k' : 'W';
        }
        return s;
    }
};
const std::vector<Stream::Box> kRows = {{40, 50}}, kAll = {{0, kBands}}, kNothing = {};
std::vector<HevcCell> changedCells(const CellRule<uint32_t>::Planned& p) {
    std::vector<HevcCell> out;
    for (size_t i = 0; p.cells && i < p.cells->size(); ++i)
        if (p.changed >> i & 1) out.push_back((*p.cells)[i]);
    return out;
}
std::string run(char key, char rest, size_t n) { return key + std::string(n - 1, rest); }

}  // namespace

// By the definition, over every way to cut a small picture: nothing costs less than what the fit takes.
TEST(CellFit, NoOtherCellsCostLess) {
    constexpr uint32_t kW = 700, kH = 180, kMost = 5;  // 6 places, 6 rows of blocks, a last one of 20 px
    const CellFit fit(kW, kH, kMost);
    ASSERT_EQ(CellFit::cuts(kW), (std::vector<uint32_t>{256, 384}));

    const auto cutRows = [&](uint32_t left, uint32_t width) {
        std::vector<std::vector<HevcCell>> all;
        for (uint32_t edges = 0; edges < 32; ++edges) {  // a bit for each edge between rows of blocks
            std::vector<HevcCell> cells;
            uint32_t from = 0;
            bool good = true;
            for (uint32_t y = 1; y <= 6; ++y) {
                if (y < 6 && !(edges >> (y - 1) & 1)) continue;
                good = good && y - from >= 2;
                cells.push_back({left, from * 32, width, std::min(y * 32, kH) - from * 32});
                from = y;
            }
            if (good) all.push_back(cells);
        }
        return all;
    };
    std::vector<std::vector<HevcCell>> every = cutRows(0, kW);
    for (const uint32_t at : {256u, 384u})
        for (const auto& a : cutRows(0, at))
            for (const auto& b : cutRows(at, kW - at)) {
                every.push_back(a);
                every.back().insert(every.back().end(), b.begin(), b.end());
            }
    std::erase_if(every, [](const auto& cells) { return cells.size() > kMost; });
    ASSERT_GT(every.size(), 50u);
    std::mt19937 random(7);
    size_t cut = 0, split = 0;
    for (int round = 0; round < 300; ++round) {
        std::vector<Moved> pictures(1 + random() % 8, Moved(6));
        for (Moved& m : pictures)
            for (uint32_t n = random() % 4; n; --n) m[random() % 6] |= uint64_t(1) << random() % 6;
        const auto cost = [&](const std::vector<HevcCell>& cells) {
            uint64_t sum = 0;
            for (size_t i = 0; i < cells.size(); ++i) {
                uint64_t times = 1;
                for (const Moved& m : pictures) times += fit.changed(m, cells) >> i & 1;
                const uint64_t area = uint64_t(cells[i].width) * cells[i].height, one = encodingCost(cells[i].width, cells[i].height);
                sum += times * one + 8 * area * one / (kW * kH);
            }
            return sum;
        };
        const auto got = fit.cells(pictures);
        uint64_t least = ~uint64_t(0);
        // Independently reject every partition touching a changed place at an internal edge.
        const auto safe = [&](const std::vector<HevcCell>& cells) {
            for (const auto& c : cells)
                for (const auto& m : pictures)
                    for (uint32_t y = 0; y < 6; ++y)
                        for (uint32_t x = 0; x < 6; ++x) {
                            if (!(m[y] >> x & 1)) continue;
                            if (c.left && x * 128 <= c.left && (x + 1) * 128 >= c.left) return false;
                            if (c.top && x * 128 >= c.left && x * 128 < c.left + c.width &&
                                y * 32 <= c.top && (y + 1) * 32 >= c.top) return false;
                        }
            return true;
        };
        ASSERT_TRUE(safe(got)) << round;
        for (const auto& cells : every)
            if (safe(cells)) least = std::min(least, cost(cells));
        ASSERT_EQ(cost(got), least) << round;
        ASSERT_NE(std::ranges::find(every, got), every.end()) << "no way to cut the picture";
        cut += got.back().left != 0, split += got.size() > 1;
    }
    EXPECT_GT(cut, 20u);
    EXPECT_GT(split, cut);
}

TEST(CellFit, APicturesMovesAreItsPlacesAndUnknownOnesAreAll) {
    const CellFit fit(1920, 1080, 12);
    RowHashes a(15 * 68), b = a;
    b[15 * 3 + 7] = 1, b[15 * 67 + 14] = 1;
    Moved want(34);
    want[1] = 1u << 7, want[33] = 1u << 14;
    EXPECT_EQ(fit.moved(&a, &b), want);
    EXPECT_EQ(fit.least(want), 160000u + 128 * 32 + 128 * 24);
    EXPECT_EQ(fit.least(Moved(34)), 0u);
    const Moved all(34, (1u << 15) - 1);
    EXPECT_EQ(fit.least(all), encodingCost(1920, 1080));
    const RowHashes other(68);
    for (const auto& [x, y] : {std::pair<const RowHashes*, const RowHashes*>{nullptr, &b}, {&a, nullptr}, {&a, &other}, {&other, &other}})
        EXPECT_EQ(fit.moved(x, y), all);
    EXPECT_EQ(CellFit::cuts(1920).size(), 12u);
    EXPECT_EQ(CellFit::cuts(3840).size(), 14u);
    EXPECT_EQ(CellFit::cuts(CellFit::kWidest).size(), 31u);
    EXPECT_EQ(CellFit::cuts(1080), (std::vector<uint32_t>{256, 384, 512, 640, 768}));
    EXPECT_TRUE(CellFit::cuts(500).empty());
}

TEST(CellRule, AFewRowsThatMoveAreACellFromTheFirstKeyFrame) {
    Stream s;
    s.add(kRows, 130);
    EXPECT_EQ(s.text(), run('c', 'C', 60) + run('c', 'C', 60) + run('c', 'C', 10));
    EXPECT_EQ(changedCells(s.out[1]), (std::vector<HevcCell>{{0, 512, 3840, 416}})) << "room to move on each side";
    EXPECT_LE(s.out[0].cells->size(), 12u);
    EXPECT_EQ(changedCells(s.out[0]), *s.out[0].cells) << "a key frame has every one";
    EXPECT_EQ(s.out[59].cells, s.out[0].cells) << "a part has one set of them";
    EXPECT_EQ(changedCells(s.out[60]), *s.out[60].cells);
    EXPECT_EQ(s.most, 8u);
}

TEST(CellRule, WhatMovesAtOneSideIsCutFromTheOther) {
    Stream s;
    s.add({{40, 50, 20, 25}}, 20);
    EXPECT_EQ(s.text(), run('c', 'C', 20));
    EXPECT_EQ(changedCells(s.out[1]), (std::vector<HevcCell>{{2304, 512, 1536, 416}}));
    // Two that move by turns, side by side, are a cell each.
    Stream two;
    for (int n = 0; n < 10; ++n) two.add({{40, 50, 0, 9}}), two.add({{44, 60, 20, 30}});
    EXPECT_EQ(two.text(), run('c', 'C', 20));
    EXPECT_EQ(changedCells(two.out[1]), (std::vector<HevcCell>{{2304, 576, 1536, 512}}));
    EXPECT_EQ(changedCells(two.out[2]), (std::vector<HevcCell>{{0, 512, 2304, 416}}));
}

TEST(CellRule, APictureThatMovesEverywhereStaysWhole) {
    Stream s;
    s.add(kAll, 70);
    EXPECT_EQ(s.text(), run('k', 'W', 60) + run('k', 'W', 10));
}

// What opens the cells' sessions ahead of the choice: the first picture that moves in a few rows, and no pan.
TEST(CellRule, ItLeansToCellsAsSoonAsAPictureSpeaksForThem) {
    Stream few, pan;
    few.add(kRows), pan.add(kAll);
    EXPECT_EQ(few.rule.leans(), 0u) << "a key frame alone says nothing";
    few.add(kNothing);
    EXPECT_EQ(few.rule.leans(), 0u) << "nor does an equal picture";
    few.add(kRows);
    EXPECT_GE(few.rule.leans(), 2u);
    for (int k = 0; k < 130; ++k) {
        pan.add(kAll);
        ASSERT_EQ(pan.rule.leans(), 0u) << k;
    }
    few.rule.limit(0);
    EXPECT_EQ(few.rule.leans(), 0u);
}

// Rows from 480 of 1,080 down: with the fixed share, 60% of a whole picture's cost.
TEST(CellRule, TheLimitIsTheCallers) {
    for (const uint32_t under : {5u, 7u}) {
        CellRule<uint32_t> rule(1920, 1080, 12, 8, under);
        std::vector<CellRule<uint32_t>::Planned> out;
        for (uint64_t n = 0; n < 10; ++n) {
            auto rows = std::make_shared<RowHashes>(15 * 68);
            std::fill(rows->begin() + 30 * 15, rows->end(), n);
            rule.add(uint32_t(n), rows, !n, false, out);
        }
        ASSERT_EQ(out.size(), 10u);
        for (const auto& p : out) EXPECT_EQ(bool(p.cells), under == 7) << under;
    }
}

TEST(CellRule, WithoutHashesNothingIsHeldBack) {
    Stream s;
    s.add({{0, 1}}, 70, false, false);
    EXPECT_EQ(s.most, 0u);
    EXPECT_EQ(s.text(), run('k', 'W', 60) + run('k', 'W', 10));
}

TEST(CellRule, APictureOfUnknownPlacesInAPartOfCellsIsCodedWhole) {
    Stream s;
    s.add(kRows, 20);
    s.add(kRows, 1, false, false);
    s.add(kRows, 3);
    EXPECT_EQ(s.text(), run('c', 'C', 20) + "kWWW");
}

TEST(CellRule, TheChoiceIsMadeAnewAtEveryKeyFrameAndLooksAhead) {
    Stream s;
    s.add(kRows, 60);
    s.add(kAll, 60);
    s.add({{100, 110}}, 60);
    EXPECT_EQ(s.text(), run('c', 'C', 60) + run('k', 'W', 60) + run('c', 'C', 60));
    EXPECT_NE(*s.out[0].cells, *s.out[120].cells);
    // Equal pictures say nothing: three that move decide behind five that do not.
    Stream still;
    still.add(kNothing, 6);
    still.add(kRows, 3);
    still.add(kAll, 1);
    EXPECT_EQ(still.text(), run('c', 'C', 9) + "k");
}

TEST(CellRule, ACameraMoveInAPartOfCellsEndsIt) {
    Stream s;
    s.add(kRows, 20);
    s.add(kAll, 100);
    EXPECT_EQ(s.text(), run('c', 'C', 20) + run('k', 'W', 60) + run('k', 'W', 40));
    // Even if the change is brief, don't let short parts pile up.
    Stream shorter;
    shorter.add(kRows, 12);
    shorter.add(kAll, 1);
    shorter.add(kRows, 69);
    EXPECT_EQ(shorter.text(), run('c', 'C', 12) + run('k', 'W', 60) + run('c', 'C', 10));
}

// The sessions are asked for when the first cells are due, and a short part's are due as the next part's key frame comes.
TEST(CellRule, RefusedCellsLoseNoPictureThatIsHeld) {
    Stream s;
    for (uint32_t n = 0; n < 4; ++n) s.add(kRows, 1, false, true, 4);
    EXPECT_EQ(s.out.size(), 0u);
    s.add(kRows, 1, false, true, 4);
    ASSERT_EQ(s.out.size(), 4u);
    EXPECT_TRUE(s.out[0].cells);
    ASSERT_EQ(s.rule.held(), 1u);
    s.rule.limit(0);
    s.add(kRows, 10, false, true, 4);
    EXPECT_EQ(s.text().substr(4), "kWWWkWWWkWW");
}

// An opening thread can run ahead of the final choice. Its first refusal isn't a refusal of the sessions it opened.
TEST(CellRule, ARefusedLayoutDoesNotDisableSmallerLayouts) {
    Stream s;
    s.add({{0, 1, 0, 2}}, 10);
    ASSERT_TRUE(s.out[0].cells);
    const size_t capacity = s.out[0].cells->size() - 1;
    s.rule.limit(capacity);
    s.add({{0, 1, 0, 2}}, 50);
    s.add({{30, 96}}, 20);
    EXPECT_FALSE(s.out[10].cells);
    ASSERT_TRUE(s.out[60].cells);
    EXPECT_LE(s.out[60].cells->size(), capacity);
}

TEST(CellRule, APartsEndClosesTheChoice) {
    Stream s;
    s.add(kRows, 4, true);
    EXPECT_EQ(s.rule.held(), 0u);
    EXPECT_EQ(s.text(), run('c', 'C', 4));
    Stream one;
    one.add(kNothing, 1, true);
    EXPECT_EQ(one.text(), "k") << "nothing speaks for cells";
}

TEST(CellRule, TheFirstChangeAtAnEdgeIsAlreadyANewKeyFrame) {
    Stream s;
    s.add(kRows, 20);
    ASSERT_TRUE(s.out.front().cells);
    const auto& cells = *s.out.front().cells;
    ASSERT_GT(cells.size(), 1u);
    const auto band = cells[1].top / 16;
    s.add({{band, band + 1}}, 1, true);
    ASSERT_EQ(s.out.size(), 21u);
    EXPECT_TRUE(s.out.back().key);
}

TEST(CellRule, NoEdgeBordersAMovingPlaceEvenInTheLookahead) {
    Stream s;
    s.add({{40, 50, 20, 25}}, 20);
    ASSERT_TRUE(s.out.front().cells);
    for (const auto& c : *s.out.front().cells) {
        if (c.left) EXPECT_TRUE(c.left < 20 * 128 || c.left > 25 * 128);
        if (c.top && c.left < 25 * 128 && c.left + c.width > 20 * 128)
            EXPECT_TRUE(c.top < 40 * 16 || c.top > 50 * 16);
    }
}

TEST(CellRule, ABoxCanMoveAWholeBlockWithoutForcingAnotherKeyFrame) {
    Stream s;
    s.add(kRows, 10);
    s.add({{42, 52}}, 10);
    EXPECT_EQ(s.text(), run('c', 'C', 20));
}
