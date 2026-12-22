// The caption rules (C7): every word once and in order, breaks where the speech breaks, times that hold on the timeline.
#include "palladion/media/captions.h"

#include <gtest/gtest.h>

using namespace palladion::media;

namespace {

constexpr int64_t kS = kFlicksPerSecond;

// Words from the text's whitespace, each `per` long with a tenth of a second between; '|' in the text is a pause of
// one second and is taken out.
Utterance speak(const std::string& marked, int64_t start = 0, int64_t per = kS / 4) {
    Utterance u;
    u.start = start;
    int64_t t = 0;
    uint32_t c = 0, word = 0;
    bool in = false;
    const auto close = [&] {
        if (in) u.words.push_back({word, c, t, t + per}), t += per + kS / 10;
        in = false;
    };
    for (unsigned char ch : marked) {
        if (ch == '|') {
            close();
            t += kS;
            continue;
        }
        u.text += char(ch);
        if ((ch & 0xC0) == 0x80) continue;  // inside a code point
        if (ch == ' ') close();
        else if (!in) word = c, in = true;
        ++c;
    }
    close();
    return u;
}

std::string joined(const std::vector<Caption>& cs) {
    std::string o;
    for (const Caption& c : cs)
        for (const std::string& l : c.lines) o += (o.empty() ? "" : " ") + l;
    return o;
}

void holds(const std::vector<Caption>& cs, int64_t videoEnd, int columns = 42) {
    for (size_t i = 0; i < cs.size(); ++i) {
        EXPECT_GE(cs[i].lines.size(), 1u);
        EXPECT_LE(cs[i].lines.size(), 2u);
        for (const std::string& l : cs[i].lines) EXPECT_LE(columnsOf(l), columns) << l;
        EXPECT_LT(cs[i].start, cs[i].end);
        EXPECT_LE(cs[i].end, i + 1 < cs.size() ? cs[i + 1].start : videoEnd);
    }
}

}  // namespace

TEST(Captions, ALongNarrationKeepsEveryWordInOrder) {
    const Utterance u = speak(
        "Take a circle of radius r. Unroll its thin rings into a triangle, whose base is the circumference and whose "
        "height is the radius. Its area is pi r squared.");
    const std::vector<Caption> cs = captionsOf({&u, 1}, 60 * kS);
    holds(cs, 60 * kS);
    EXPECT_EQ(joined(cs), u.text);
    EXPECT_EQ(cs.front().start, 0);
    // The middle sentence is too wide for one caption and breaks at its comma.
    ASSERT_EQ(cs.size(), 4u);
    EXPECT_EQ(cs[0].lines, std::vector<std::string>{"Take a circle of radius r."});
    EXPECT_EQ(cs[1].lines, std::vector<std::string>{"Unroll its thin rings into a triangle,"});
    EXPECT_EQ(cs[3].lines, std::vector<std::string>{"Its area is pi r squared."});
}

TEST(Captions, StartAndEndFollowTheWordsOnTheTimeline) {
    const std::vector<Utterance> us = {speak("Second one here.", 20 * kS), speak("First.", 3 * kS)};
    const std::vector<Caption> cs = captionsOf(us, 21 * kS);
    ASSERT_EQ(cs.size(), 2u);
    EXPECT_EQ(cs[0].start, 3 * kS);
    EXPECT_EQ(cs[0].end, 4 * kS) << "a short one stays a second";
    EXPECT_EQ(cs[1].start, 20 * kS);
    EXPECT_EQ(cs[1].end, 21 * kS) << "none outlasts the video";
}

TEST(Captions, ALongPauseSeparates) {
    const Utterance u = speak("we wait||for it");
    const std::vector<Caption> cs = captionsOf({&u, 1}, 60 * kS);
    ASSERT_EQ(cs.size(), 2u);
    EXPECT_EQ(cs[0].lines, std::vector<std::string>{"we wait"});
    EXPECT_LT(cs[0].end, cs[1].start) << "it does not stay up through the silence";
}

TEST(Captions, WideTextWithoutSpacesIsCutByWidth) {
    // One token of 60 wide characters, a clause mark after the tenth.
    std::string text;
    for (int i = 0; i < 60; ++i) text += i == 10 ? "、" : "円";
    Utterance u{text, {{0, 60, 0, 12 * kS}}, 0};
    const std::vector<Caption> cs = captionsOf({&u, 1}, 20 * kS);
    holds(cs, 20 * kS);
    std::string all;
    for (const Caption& c : cs)
        for (const std::string& l : c.lines) all += l;
    EXPECT_EQ(all, text) << "nothing lost and no space added";
    ASSERT_GE(cs.size(), 2u);
    EXPECT_GT(cs[1].start, 0);
    EXPECT_LT(cs[1].start, 12 * kS);
}

TEST(Captions, SentencesOfAnUnspacedParagraphAreSeen) {
    // Ten characters and a full stop, seven and a comma, ten: one word to the aligner.
    const std::string ten = "円円円円円円円円円円", seven = "円円円円円円円";
    Utterance u{ten + "。" + seven + "、" + ten + " 3.14", {{0, 29, 0, 9 * kS}, {30, 34, 9 * kS, 10 * kS}}, 0};
    const std::vector<Caption> cs = captionsOf({&u, 1}, 20 * kS);
    holds(cs, 20 * kS);
    ASSERT_EQ(cs.size(), 2u);
    EXPECT_EQ(cs[0].lines, std::vector<std::string>{ten + "。"});
    EXPECT_EQ(cs[1].lines, std::vector<std::string>{seven + "、" + ten + " 3.14"}) << "a number is not a sentence's end";
}

TEST(Captions, WordsWithNoTimeOfTheirOwnStillGetTheirCaptions) {
    // Six words of 40 columns at one instant, then one at the very end.
    Utterance u;
    for (uint32_t i = 0; i < 6; ++i) {
        u.text += (i ? " " : "") + std::string(40, 'x');
        u.words.push_back({i * 41, i * 41 + 40, kS, kS});
    }
    u.text += " end";
    u.words.push_back({246, 249, 2 * kS, 2 * kS});
    const std::vector<Caption> cs = captionsOf({&u, 1}, 2 * kS);
    EXPECT_GE(cs.size(), 4u);
    holds(cs, 2 * kS);
    EXPECT_EQ(joined(cs), u.text);
}

TEST(Captions, HangulCountsTwoColumns) {
    EXPECT_EQ(columnsOf("원의 넓이"), 9);
    EXPECT_EQ(columnsOf("r²"), 2);
    const Utterance u = speak("반지름이 r인 원을 생각해 봅시다. 얇은 고리를 펼치면 밑변이 원의 둘레이고 높이가 반지름인 삼각형이 됩니다.");
    const std::vector<Caption> cs = captionsOf({&u, 1}, 60 * kS);
    holds(cs, 60 * kS);
    EXPECT_EQ(joined(cs), u.text);
}

TEST(Captions, WebVttEscapesAndStampsToTheMillisecond) {
    const std::vector<Caption> cs = {{3'661 * kS + kS / 2, 3'662 * kS, {"a < b & c", "x --> y"}}};
    EXPECT_EQ(webVtt(cs), "WEBVTT\n\n01:01:01.500 --> 01:01:02.000\na &lt; b &amp; c\nx --&gt; y\n");
    EXPECT_EQ(webVtt({}), "WEBVTT\n");
}
