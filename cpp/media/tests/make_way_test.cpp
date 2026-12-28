// One group of sounds makes way for another (C7): when, by how much, and when not. The levels are stated, a tenth of a second each.
#include "../src/loudness.h"
#include "../src/make_way.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace palladion::media;

namespace {

using Row = std::vector<double>;
double energy(double lufs) { return double(kMixRate) / 10 * std::pow(10, (lufs + 0.691) / 10); }
Row row(size_t tenths, double lufs) { return Row(tenths, energy(lufs)); }
void put(Row& r, size_t first, size_t end, double lufs) { std::fill(r.begin() + long(first), r.begin() + long(end), energy(lufs)); }
// As loud over [first, end) as the way leaves it.
double left(const Row& behind, const MakingWay& way, size_t first, size_t end) {
    Row r(behind.begin() + long(first), behind.begin() + long(end));
    for (size_t h = 0; h < r.size() && !way.decibels.empty(); ++h) r[h] *= std::pow(10, (way.decibels[first + h] + way.decibels[first + h + 1]) / 20);
    return integrated(r);
}

TEST(MakeWay, WhatIsMissingAndNoMore) {
    Row speech = row(300, -80);
    put(speech, 100, 150, -20);
    const Row loud = row(300, -14), low = row(300, -33);
    const MakingWay way = makeWay(speech, loud, 12);
    ASSERT_EQ(way.passages.size(), 1u);
    EXPECT_NEAR(way.passages[0].lowered, 18, 1e-6);
    EXPECT_NEAR(way.passages[0].front, -20, 1e-6);
    EXPECT_NEAR(way.passages[0].behind, -14, 1e-6);
    ASSERT_EQ(way.decibels.size(), 301u);
    for (size_t h = 0; h <= 300; ++h) {
        if (h <= 94 || h >= 168) EXPECT_EQ(way.decibels[h], 0) << h;
        if (h >= 99 && h <= 153) EXPECT_NEAR(way.decibels[h], -18, 1e-4) << h;  // down a tenth before the first word
        if (h > 94 && h <= 99) EXPECT_LT(way.decibels[h], way.decibels[h - 1]) << h;
        if (h > 153 && h <= 168) EXPECT_GT(way.decibels[h], way.decibels[h - 1]) << h;
    }
    EXPECT_TRUE(makeWay(speech, low, 12).decibels.empty()) << "13 under already";
    EXPECT_TRUE(makeWay(speech, row(300, -31.6), 12).decibels.empty()) << "nobody hears 0.4 dB";
    EXPECT_TRUE(makeWay(row(300, -90), loud, 12).decibels.empty()) << "nobody speaks";
    EXPECT_TRUE(makeWay(speech, row(300, -200), 12).decibels.empty()) << "nothing is there to lower";
}

TEST(MakeWay, ShortPausesAreBridgedAndLongOnesAreNot) {
    Row speech = row(400, -60);  // a room
    put(speech, 50, 80, -20), put(speech, 130, 140, -20), put(speech, 191, 240, -20);  // five seconds, and a tenth more
    speech[300] = energy(-15);  // a click
    const MakingWay way = makeWay(speech, row(400, -14), 12);
    ASSERT_EQ(way.passages.size(), 2u);
    EXPECT_EQ(way.passages[0].first, 50u);
    EXPECT_EQ(way.passages[0].end, 140u);
    for (size_t h = 49; h <= 143; ++h) EXPECT_NEAR(way.decibels[h], way.decibels[60], 1e-6) << h;
    for (size_t h = 158; h <= 185; ++h) EXPECT_EQ(way.decibels[h], 0) << h;
    for (size_t h = 260; h <= 400; ++h) EXPECT_EQ(way.decibels[h], 0) << h;
}

TEST(MakeWay, ALoudPassageGoesFurtherDownThanAQuietOne) {
    Row speech = row(600, -80), music = row(600, -14);
    put(speech, 100, 150, -20), put(speech, 400, 450, -20);
    put(music, 300, 600, -26);
    const MakingWay way = makeWay(speech, music, 12);
    ASSERT_EQ(way.passages.size(), 2u);
    EXPECT_NEAR(way.passages[0].lowered, 18, 1e-6);
    EXPECT_NEAR(way.passages[1].lowered, 6, 1e-6);
}

// A long passage over music that swells and has a beat: no three seconds of it stand out, and it moves too slowly to be heard moving.
TEST(MakeWay, ItKeepsItsShapeAndDoesNotPump) {
    Row speech = row(800, -80), music(800);
    put(speech, 100, 700, -20);
    for (size_t h = 0; h < 800; ++h) music[h] = energy(-26 + 14 * std::sin(double(h) / 800 * 3.14159) + (h % 5 == 0 ? 6 : -3));
    const MakingWay way = makeWay(speech, music, 12);
    ASSERT_EQ(way.passages.size(), 1u);
    EXPECT_LE(left(music, way, 100, 700), -32 + 1e-6);
    for (size_t h = 100; h + 30 <= 700; ++h) EXPECT_LE(left(music, way, h, h + 30), -32 + 3 + 0.2) << h;
    for (size_t h = 101; h <= 700; ++h) EXPECT_LT(std::fabs(way.decibels[h] - way.decibels[h - 1]), 0.3) << h;
}

// Two who speak in turn, the second softly: the music is under the second too.
TEST(MakeWay, ASoftVoiceIsHeardBesideALoudOne) {
    Row speech = row(400, -80);
    put(speech, 100, 200, -14), put(speech, 210, 300, -23);
    const MakingWay way = makeWay(speech, row(400, -14), 12);
    ASSERT_EQ(way.passages.size(), 1u);
    for (size_t h = 230; h <= 300; ++h) EXPECT_LE(way.decibels[h], -(12 + 9 - 3) + 1e-4) << h;
    EXPECT_GT(way.decibels[120], -15) << "and not as far under the first";
}

// Three seconds are three seconds: as long a soft voice between two loud ones is held apart over all of it.
TEST(MakeWay, ThreeSecondsOfASoftVoiceAreEnough) {
    Row speech = row(400, -80), music = row(400, -20);
    put(speech, 100, 160, -14), put(speech, 160, 190, -32), put(speech, 190, 250, -14);
    const MakingWay way = makeWay(speech, music, 12);
    for (size_t h = 160; h <= 190; ++h) EXPECT_LE(way.decibels[h], -21 + 1e-4) << h;
    EXPECT_LE(left(music, way, 160, 190), -32 - 9 + 1e-3);
}

// The last tenth of a word, or a breath, beside a long pause is no soft voice.
TEST(MakeWay, TheEndOfAWordIsNoSoftVoice) {
    Row speech = row(400, -80);
    put(speech, 100, 150, -20), put(speech, 150, 152, -36), put(speech, 180, 230, -20);
    const MakingWay way = makeWay(speech, row(400, -14), 12);
    ASSERT_EQ(way.passages.size(), 1u);
    EXPECT_NEAR(way.passages[0].lowered, 18, 0.3);
}

// What ends as a short answer begins is not under it: only what plays while it is heard is measured.
TEST(MakeWay, WhatIsOverBeforeAWordIsNotUnderIt) {
    for (const size_t tenths : {2u, 3u, 4u}) {
        Row speech = row(200, -80), cue = row(200, -200);
        put(speech, 100, 100 + tenths, -20), put(cue, 50, 100, -8);
        put(speech, 20, 40, -20);
        EXPECT_TRUE(makeWay(speech, cue, 12).decibels.empty()) << tenths;
        put(cue, 100, 200, -14);
        const MakingWay way = makeWay(speech, cue, 12);
        ASSERT_EQ(way.passages.size(), 1u) << tenths;
        EXPECT_NEAR(way.passages[0].front, -20, 1e-6) << tenths;
        EXPECT_NEAR(way.passages[0].lowered, 18, 1e-6) << tenths;
    }
}

// An edit that moves what is said moves the way with it, and changes nothing else of it.
TEST(MakeWay, ItGoesAlong) {
    const auto at = [](size_t first) {
        Row speech = row(500, -80), music(500);
        put(speech, first, first + 80, -20);
        for (size_t h = 0; h < 500; ++h) music[h] = energy(-14 - double((h + 1000 - first) % 7));
        return makeWay(speech, music, 12);
    };
    const MakingWay a = at(100), b = at(230);
    for (size_t h = 0; h < 300; ++h) EXPECT_NEAR(a.decibels[h], b.decibels[h + 130], 1e-6) << h;
}

// At the ends of the track, and in one with hardly anything in it.
TEST(MakeWay, AtTheEnds) {
    for (const size_t n : {size_t(0), size_t(1), size_t(4), size_t(7)}) {
        const MakingWay way = makeWay(row(n, -20), row(n, -14), 12);
        if (n < 4) EXPECT_TRUE(way.decibels.empty());
        else for (const float db : way.decibels) EXPECT_NEAR(db, -18, 1e-4);
    }
    Row speech = row(40, -80);
    put(speech, 38, 40, -20);
    EXPECT_EQ(makeWay(speech, row(40, -14), 12).passages.size(), 1u);
}

}  // namespace
