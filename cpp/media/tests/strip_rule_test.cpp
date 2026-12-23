// When a stream is encoded in strips: the rule over pictures given as their rows' hashes.
#include "../src/strip_rule.h"

#include <gtest/gtest.h>

#include <string>

using namespace palladion::media;
using palladion::render::loop::RowHashes;

namespace {

const std::vector<uint32_t> kCut = {288, 288, 288, 288, 256, 256, 256, 240};
constexpr uint32_t kBands = 135, kAll = 255;

// A stream at 4K whose pictures are told by the bands of rows that differ from the picture before. Its plan as text: a
// letter for each picture, W or S, and k or s beside it where it is a key frame.
struct Stream {
    StripRule<uint32_t> rule{3840, 2160, kCut, 8, 7};
    std::vector<StripRule<uint32_t>::Planned> out;
    std::vector<uint64_t> bands = std::vector<uint64_t>(kBands);
    uint32_t at = 0, key = 0;
    size_t most = 0;

    void add(uint32_t from, uint32_t to, uint32_t times = 1, bool ends = false, bool known = true, uint32_t interval = 60) {
        for (; times; --times, ++at) {
            for (uint32_t b = from; b < to; ++b) ++bands[b];
            auto rows = std::make_shared<RowHashes>();
            for (uint64_t b : bands) rows->push_back(b);
            const bool isKey = !at || at - key >= interval || rule.restarts();
            if (isKey) key = at;
            rule.add(at, known ? rows : nullptr, isKey, ends && times == 1, out);
            most = std::max(most, rule.held());
        }
    }
    std::string text() {
        rule.decide(out);
        std::string s;
        for (size_t i = 0; i < out.size(); ++i) {
            EXPECT_EQ(out[i].picture, i) << "out of order";
            s += out[i].strips ? out[i].key ? 's' : 'S' : out[i].key ? 'k' : 'W';
        }
        return s;
    }
};
std::string run(char key, char rest, size_t n) { return key + std::string(n - 1, rest); }

}  // namespace

TEST(StripRule, AFewRowsThatMoveAreStripsFromTheFirstKeyFrame) {
    Stream s;
    s.add(40, 50, 130);
    EXPECT_EQ(s.text(), run('s', 'S', 60) + run('s', 'S', 60) + run('s', 'S', 10));
    EXPECT_EQ(s.out[0].changed, kAll);
    // Rows 640 to 799 lie in the third strip alone: 576 to 863.
    EXPECT_EQ(s.out[1].changed, 4u);
    EXPECT_EQ(s.out[60].changed, kAll);
    EXPECT_EQ(s.most, 8u);
}

TEST(StripRule, APictureThatMovesEverywhereStaysWhole) {
    Stream s;
    s.add(0, kBands, 70);
    EXPECT_EQ(s.text(), run('k', 'W', 60) + run('k', 'W', 10));
}

// What opens the strips' sessions ahead of the choice: the first picture that moves in a few rows, and no pan.
TEST(StripRule, ItLeansToStripsAsSoonAsAPictureSpeaksForThem) {
    Stream few, pan;
    few.add(40, 50), pan.add(0, kBands);
    EXPECT_FALSE(few.rule.leans()) << "a key frame alone says nothing";
    few.add(0, 0);
    EXPECT_FALSE(few.rule.leans()) << "nor does an equal picture";
    few.add(40, 50);
    EXPECT_TRUE(few.rule.leans());
    for (int k = 0; k < 130; ++k) {
        pan.add(0, kBands);
        ASSERT_FALSE(pan.rule.leans()) << k;
    }
    few.rule.refuse();
    EXPECT_FALSE(few.rule.leans());
}

// Four of six strips at 1080p cost 81 to 91% of a whole picture.
TEST(StripRule, TheLimitIsTheCallers) {
    for (const uint32_t under : {7u, 9u}) {
        StripRule<uint32_t> rule(1920, 1080, {192, 192, 192, 192, 160, 152}, 8, under);
        std::vector<StripRule<uint32_t>::Planned> out;
        for (uint64_t n = 0; n < 10; ++n) {
            auto rows = std::make_shared<RowHashes>(68);
            for (size_t b = 24; b < 68; ++b) (*rows)[b] = n;  // from row 384 on
            rule.add(uint32_t(n), rows, !n, false, out);
        }
        ASSERT_EQ(out.size(), 10u);
        EXPECT_EQ(out[1].changed, 0b111100u);
        for (const auto& p : out) EXPECT_EQ(p.strips, under == 9) << under;
    }
}

TEST(StripRule, WithoutHashesNothingIsHeldBack) {
    Stream s;
    s.add(0, 1, 70, false, false);
    EXPECT_EQ(s.most, 0u);
    EXPECT_EQ(s.text(), run('k', 'W', 60) + run('k', 'W', 10));
    // Hashes of another length say nothing either.
    std::vector<StripRule<uint32_t>::Planned> out;
    StripRule<uint32_t> rule(3840, 2160, kCut, 8, 7);
    rule.add(0, std::make_shared<RowHashes>(68), true, false, out);
    EXPECT_EQ(out.size(), 1u);
}

TEST(StripRule, APictureOfUnknownRowsInAPartOfStripsIsCodedWhole) {
    Stream s;
    s.add(40, 50, 20);
    s.add(40, 50, 1, false, false);
    s.add(40, 50, 3);
    EXPECT_EQ(s.text(), run('s', 'S', 24));
    EXPECT_EQ(s.out[20].changed, kAll);
    EXPECT_EQ(s.out[21].changed, kAll) << "compared with a picture nothing is known of";
    EXPECT_EQ(s.out[22].changed, 4u);
}

TEST(StripRule, TheChoiceIsMadeAnewAtEveryKeyFrameAndLooksAhead) {
    Stream s;
    s.add(40, 50, 60);
    s.add(0, kBands, 60);
    s.add(40, 50, 60);
    EXPECT_EQ(s.text(), run('s', 'S', 60) + run('k', 'W', 60) + run('s', 'S', 60));
    // Equal pictures say nothing: three that move decide behind five that do not.
    Stream still;
    still.add(0, 0, 6);
    still.add(40, 50, 3);
    still.add(0, kBands, 1);
    EXPECT_EQ(still.text(), run('s', 'S', 10));
}

TEST(StripRule, ACameraMoveInAPartOfStripsEndsIt) {
    Stream s;
    s.add(40, 50, 20);
    s.add(0, kBands, 100);
    EXPECT_EQ(s.text(), run('s', 'S', 28) + run('k', 'W', 60) + run('k', 'W', 32));
    // Seven are not enough, and a held picture between them does not count.
    Stream shorter;
    shorter.add(40, 50, 20);
    shorter.add(0, kBands, 7);
    shorter.add(40, 50, 1);
    shorter.add(0, kBands, 7);
    EXPECT_EQ(shorter.text(), run('s', 'S', 35));
    Stream held;
    held.add(40, 50, 20);
    held.add(0, kBands, 4);
    held.add(0, 0, 1);
    held.add(0, kBands, 5);
    EXPECT_EQ(held.text(), run('s', 'S', 29) + "k");
}

// The sessions are asked for when the first strips are due, and a short part's are due as the next part's key frame comes.
TEST(StripRule, RefusedStripsLoseNoPictureThatIsHeld) {
    Stream s;
    for (uint32_t n = 0; n < 4; ++n) s.add(40, 50, 1, false, true, 4);
    EXPECT_EQ(s.out.size(), 0u);
    s.add(40, 50, 1, false, true, 4);
    ASSERT_EQ(s.out.size(), 4u);
    EXPECT_TRUE(s.out[0].strips);
    ASSERT_EQ(s.rule.held(), 1u);
    s.rule.refuse();
    s.add(40, 50, 10, false, true, 4);
    EXPECT_EQ(s.text().substr(4), "kWWWkWWWkWW");
}

TEST(StripRule, APartsEndClosesTheChoice) {
    Stream s;
    s.add(40, 50, 4, true);
    EXPECT_EQ(s.rule.held(), 0u);
    EXPECT_EQ(s.text(), run('s', 'S', 4));
    Stream one;
    one.add(0, 0, 1, true);
    EXPECT_EQ(one.text(), "k") << "nothing speaks for strips";
}
