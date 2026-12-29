// How a clip meets its slot (C7 D10): which frame is shown when, and what its planes mean.
#include "../src/conform_lanes.h"
#include "palladion/media/conform.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <random>

using namespace palladion::media;

namespace {

std::vector<int64_t> shown(ClipTiming c) {
    std::vector<int64_t> out;
    for (int64_t k = 0; k < c.slot; ++k) out.push_back(sourceFrame(c, k));
    return out;
}

// One colour everywhere, 4:2:0.
std::vector<float> flat(int y, int cb, int cr, const ClipColour& c, int bits = 8) {
    std::vector<uint8_t> luma, blue, red;
    const auto put = [&](std::vector<uint8_t>& v, int s) {
        v.push_back(uint8_t(s));
        if (bits == 10) v.push_back(uint8_t(s >> 8));
    };
    for (int i = 0; i < 4; ++i) put(luma, y);
    put(blue, cb), put(red, cr);
    const size_t each = bits == 10 ? 2 : 1;
    return toRgb({2, 2, bits, {luma.data(), 2 * each}, {blue.data(), each}, {red.data(), each}}, c);
}

}  // namespace

TEST(Conform, ThirtyIntoSixtyShowsEachTwice) {
    for (const bool pinned : {false, true}) {
        const std::vector<int64_t> s = shown({150, {30, 1}, 300, {60, 1}, pinned});
        for (int64_t k = 0; k < 300; ++k) ASSERT_EQ(s[size_t(k)], k / 2);
    }
}

TEST(Conform, OtherRatesShowTheNearestInTime) {
    EXPECT_EQ(shown({4, {24, 1}, 10, {60, 1}, false}), (std::vector<int64_t>{0, 0, 1, 1, 2, 2, 2, 3, 3, 3}));
    EXPECT_EQ(shown({6, {60, 1}, 3, {30, 1}, false}), (std::vector<int64_t>{0, 2, 4}));
    EXPECT_EQ(shown({8, {30, 1}, 6, {24, 1}, false}), (std::vector<int64_t>{0, 1, 2, 4, 5, 6}));
    EXPECT_EQ(shown({2, {30, 1}, 6, {60, 1}, false}), (std::vector<int64_t>{0, 0, 1, 1, 1, 1})) << "the last is held";
    // 29.97 out of 30: one frame in a thousand is passed over.
    const std::vector<int64_t> s = shown({900, {30, 1}, 900, {30000, 1001}, false});
    int passed = 0;
    for (size_t k = 1; k < s.size(); ++k) {
        ASSERT_TRUE(s[k] - s[k - 1] == 1 || s[k] - s[k - 1] == 2 || s[k] == 899) << k;
        passed += s[k] - s[k - 1] == 2;
    }
    EXPECT_EQ(passed, 1);
    // Hours in, still exact.
    EXPECT_EQ(sourceFrame({int64_t(1) << 40, {30000, 1001}, int64_t(1) << 40, {60000, 1001}, false}, (int64_t(1) << 40) - 1),
              (int64_t(1) << 39) - 1);
}

TEST(Conform, APinnedClipIsSpreadWhole) {
    for (const int64_t slot : {2, 7, 299, 301, 450, 77}) {
        const std::vector<int64_t> s = shown({150, {30, 1}, slot, {60, 1}, true});
        EXPECT_EQ(s.front(), 0) << slot;
        EXPECT_EQ(s.back(), 149) << slot;
        for (size_t k = 1; k < s.size(); ++k) ASSERT_GE(s[k], s[k - 1]);
    }
    EXPECT_EQ(shown({150, {30, 1}, 1, {60, 1}, true}), std::vector<int64_t>{0});
    EXPECT_EQ(shown({6, {60, 1}, 3, {30, 1}, true}), (std::vector<int64_t>{0, 3, 5}));
}

TEST(Conform, CodeValuesAreWhatTheTagsSay) {
    ClipColour c;  // BT.601, limited
    for (float v : flat(235, 128, 128, c)) EXPECT_NEAR(v, 1, 1e-6);
    for (float v : flat(16, 128, 128, c)) EXPECT_NEAR(v, 0, 1e-6);
    // 75% red in BT.601: 65, 100, 212 (BT.801).
    std::vector<float> red = flat(65, 100, 212, c);
    EXPECT_NEAR(red[0], 0.75, 0.005); EXPECT_NEAR(red[1], 0, 0.005); EXPECT_NEAR(red[2], 0, 0.005);
    c.matrix = 1;  // and in BT.709: 51, 109, 212
    red = flat(51, 109, 212, c);
    EXPECT_NEAR(red[0], 0.75, 0.005); EXPECT_NEAR(red[1], 0, 0.005); EXPECT_NEAR(red[2], 0, 0.005);
    red = flat(51 * 4, 109 * 4, 212 * 4, c, 10);
    EXPECT_NEAR(red[0], 0.75, 0.005); EXPECT_NEAR(red[1], 0, 0.005); EXPECT_NEAR(red[2], 0, 0.005);
    c.fullRange = true;
    EXPECT_NEAR(flat(51, 128, 128, c)[0], 0.2, 1e-6);
    // White stays white and grey grey in other primaries; a P3 red is out of BT.709's and is clamped there.
    c.primaries = 12;
    for (float v : flat(255, 128, 128, c)) EXPECT_NEAR(v, 1, 1e-4);
    for (float v : flat(51, 128, 128, c)) EXPECT_NEAR(v, 0.2, 1e-4);
    c.primaries = 1, c.transfer = 17;
    EXPECT_NE(validate(c).find("transfer characteristics 17"), std::string::npos);
    c.transfer = 1;
    EXPECT_EQ(validate(c), "");
}

// A ramp in chroma: what a sample's place is decides the value beside it.
TEST(Conform, ChromaIsReadWhereItSits) {
    const std::vector<uint8_t> luma(8 * 2, 128), cb = {88, 108, 128, 148}, cr(4, 128);
    ClipColour c;
    c.fullRange = true, c.matrix = 1;
    const auto blue = [&](uint8_t location) {
        c.chromaLocation = location;
        const std::vector<float> rgb = toRgb({8, 2, 8, {luma.data(), 8}, {cb.data(), 4}, {cr.data(), 4}}, c);
        std::vector<double> out;
        for (size_t x = 0; x < 8; ++x) out.push_back((rgb[x * 3 + 2] - 128 / 255.0) / (2 * (1 - 0.0722)) * 255);
        return out;
    };
    const std::vector<double> left = {-40, -30, -20, -10, 0, 10, 20, 20}, centre = {-40, -35, -25, -15, -5, 5, 15, 20};
    for (size_t x = 0; x < 8; ++x) {
        EXPECT_NEAR(blue(0)[x], left[x], 1e-3) << x;
        EXPECT_NEAR(blue(1)[x], centre[x], 1e-3) << x;
    }
}

// The renderer's bytes against the definition, on noise: every tag that takes the short way, odd sizes, both depths, colour as fine as the
// picture across, down, or not, RGB, and an alpha: the file's own or a matte's, its colours multiplied by it or not.
TEST(Conform, ThePicturesBytesAreTheDefinitions) {
    std::mt19937 r(5);
    constexpr uint32_t kW = 37, kH = 21;
    const ColourMatch match = {0.95f, 0.02f, 0, 0.01f, 0.01f, 1.03f, -0.02f, 0, 0, 0, 0.9f, 0.05f};
    for (const int bits : {8, 10})
        for (const uint8_t matrix : {0, 1, 6, 9})
            for (const uint8_t location : {0, 1, 2})
                for (const auto& [primaries, transfer] : {std::pair<uint8_t, uint8_t>(1, 13), {12, 13}, {9, 18}, {9, 16}})
                    for (const auto& [full, across, down] : {std::array{false, true, true}, {true, true, true}, {false, true, false}, {true, false, false}}) {
                        if (matrix == 0 && (across || location)) continue;
                        const int cut = int(r() % 5);  // 0: opaque; else its alpha's
                        const uint32_t kCw = across ? 19 : kW, kCh = down ? 11 : kH;
                        const size_t each = bits == 10 ? 2 : 1;
                        std::vector<uint8_t> luma(kW * kH * each), cb(kCw * kCh * each), cr(kCw * kCh * each), alpha(kW * kH * each);
                        for (auto* plane : {&luma, &cb, &cr, &alpha})
                            for (size_t i = 0; i < plane->size(); ++i) (*plane)[i] = uint8_t(bits == 10 && i % 2 ? r() & 3 : r());
                        ClipPlanes p{kW, kH, bits, {luma.data(), kW * each}, {cb.data(), kCw * each}, {cr.data(), kCw * each}, across, down};
                        if (cut) p.alpha = {alpha.data(), kW * each}, p.alphaBits = bits, p.alphaFull = cut & 1, p.premultiplied = cut > 2;
                        const ClipColour c{primaries, transfer, matrix, full, location};
                        const std::vector<float> want = toRgb(p, c, match);
                        std::vector<uint8_t> got(kW * kH * 4), wide(got.size());
                        toRgba(p, c, match, got.data(), *lanes::kernelsNamed("base"));
                        for (const char* name : {"avx2", "avx512"})  // the same bytes on every processor
                            if (const lanes::Kernels* k = lanes::kernelsNamed(name)) {
                                toRgba(p, c, match, wide.data(), *k);
                                ASSERT_EQ(wide, got) << name;
                            }
                        for (size_t i = 0; i < kW * kH; ++i) {
                            // A byte is the nearest, or of a deeper file one of the two around it; the curves cost a little, and PQ's where
                            // two strong channels take away nearly all of a third.
                            const double off = (bits == 10 ? 1 : 0.5) + (primaries == 1 && transfer == 13 ? 0.002 : transfer == 16 ? 2 : 0.1);
                            const double there = alphaAt(p, uint32_t(i % kW), uint32_t(i / kW));
                            for (size_t k = 0; k < 3; ++k) ASSERT_NEAR(got[4 * i + k], want[3 * i + k] * 255, off) << int(transfer) << " " << i << " " << bits << " " << int(matrix) << " " << int(location);
                            ASSERT_NEAR(got[4 * i + 3], there * 255, 0.502);
                            if (!cut) ASSERT_EQ(got[4 * i + 3], 255);
                        }
                    }
}

// Grey of a 10-bit file, over the 8 by 8 pixels of the pattern.
std::vector<uint8_t> grey(uint32_t code, const ClipColour& c) {
    std::vector<uint8_t> luma(128), chroma(32), out(256);
    for (size_t i = 0; i < 64; ++i) luma[2 * i] = uint8_t(code), luma[2 * i + 1] = uint8_t(code >> 8);
    for (size_t i = 0; i < 16; ++i) chroma[2 * i] = 0, chroma[2 * i + 1] = 2;
    toRgba({8, 8, 10, {luma.data(), 16}, {chroma.data(), 8}, {chroma.data(), 8}}, c, kNoMatch, out.data());
    return out;
}

// Half of a colour over black is that colour at half, and nothing where it isn't.
TEST(Conform, PremultipliedColoursAreDividedByTheirAlpha) {
    const std::vector<uint8_t> green = {45, 45, 0, 90}, blue = {15, 15, 0, 30}, red = {100, 100, 0, 200}, alpha = {128, 128, 0, 255};
    ClipPlanes p{2, 2, 8, {green.data(), 2}, {blue.data(), 2}, {red.data(), 2}, false, false, {alpha.data(), 2}, 8, true, true};
    const ClipColour rgb{1, 13, 0, true, 0};
    std::vector<uint8_t> out(16);
    toRgba(p, rgb, kNoMatch, out.data());
    EXPECT_NEAR(out[0], 199, 1);
    EXPECT_NEAR(out[1], 90, 1);
    EXPECT_NEAR(out[2], 30, 1);
    EXPECT_EQ(out[3], 128);
    EXPECT_EQ((std::vector<uint8_t>(out.begin() + 8, out.end())), (std::vector<uint8_t>{0, 0, 0, 0, 200, 90, 30, 255}));
    p.premultiplied = false;
    toRgba(p, rgb, kNoMatch, out.data());
    EXPECT_EQ(out[0], 100);
}

TEST(Conform, ADeeperFilesStepsAreKeptInTheMean) {
    const ClipColour c{1, 1, 1, true, 0};
    for (const uint32_t code : {100u, 101u, 102u, 103u, 104u, 1023u, 0u}) {
        const std::vector<uint8_t> got = grey(code, c);
        double mean = 0;
        for (size_t i = 0; i < 64; ++i) mean += got[4 * i] / 64.0;
        EXPECT_NEAR(mean, code * 255 / 1023.0, 1 / 100.0) << code;
    }
}

TEST(Conform, HdrIsShownAsAnSdrScreenCan) {
    // Paper is at three quarters of HLG's signal and at 0.58 of PQ's (BT.2408, 203 cd/m2), and comes to 0.79 of the screen's light;
    // what is far under it stays as it is, and the brightest a phone writes is white.
    const auto light = [](uint32_t code, uint8_t transfer) {
        double sum = 0;
        for (size_t i = 0; const uint8_t v : grey(code, {9, transfer, 9, true, 0})) sum += i++ % 4 == 0 ? v / 64.0 / 255 : 0;
        return sum <= 0.04045 ? sum / 12.92 : std::pow((sum + 0.055) / 1.055, 2.4);
    };
    EXPECT_NEAR(light(767, 18), 0.79, 0.01);
    EXPECT_NEAR(light(594, 16), 0.79, 0.01);
    EXPECT_NEAR(light(1023, 18), 1, 1e-3);
    EXPECT_NEAR(light(1023, 16), 1, 1e-3);  // 10,000 cd/m2
    EXPECT_NEAR(light(512, 18), std::pow(1 / 12.0, 1.2) * 1000 / 203, 3e-3);  // HLG's middle, 50 cd/m2
    EXPECT_NEAR(light(450, 16), 50 / 203.0, 3e-3);
    double before = 0;
    for (uint32_t code = 0; code < 1024; code += 31) {
        EXPECT_GE(light(code, 18), before) << code;
        before = light(code, 18);
    }
}

TEST(Conform, TheMatchUndoesADrift) {
    std::mt19937 r(3);
    std::uniform_real_distribution<float> u(0.1f, 0.9f), noise(-0.01f, 0.01f);
    std::vector<float> wanted(3 * 4000), got(wanted.size());
    for (size_t i = 0; i < wanted.size(); ++i) wanted[i] = u(r);
    for (size_t p = 0; p < wanted.size(); p += 3)
        for (size_t c = 0; c < 3; ++c)
            got[p + c] = 0.94f * wanted[p + c] + 0.02f * wanted[p + (c + 1) % 3] - 0.01f + noise(r);
    const ColourMatch m = fitColourMatch(got, wanted);
    double before = 0, after = 0;
    for (size_t p = 0; p < got.size(); p += 3)
        for (size_t c = 0; c < 3; ++c) {
            const float* k = m.data() + 4 * c;
            before += std::pow(got[p + c] - wanted[p + c], 2);
            after += std::pow(k[0] * got[p] + k[1] * got[p + 1] + k[2] * got[p + 2] + k[3] - wanted[p + c], 2);
        }
    EXPECT_LT(after, before / 15);
    // One grey says nothing of other colours: they keep their hue, and nearly their place.
    const std::vector<float> grey(300, 0.5f), darker(300, 0.48f);
    const ColourMatch g = fitColourMatch(darker, grey);
    for (size_t c = 0; c < 3; ++c) {
        const float* k = g.data() + 4 * c;
        EXPECT_NEAR(k[0] * 0.48f + k[1] * 0.48f + k[2] * 0.48f + k[3], 0.5, 1e-3);
        EXPECT_NEAR(k[c] + k[3], 1.02, 0.02);
    }
    EXPECT_EQ(fitColourMatch(grey, grey), kNoMatch);
    EXPECT_EQ(fitColourMatch({}, {}), kNoMatch);
}
