// Reading a clip's frames (C7 D10): files made with the pinned ffmpeg, each frame known by what is in it.
#include "palladion/media/clip.h"

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

#include <stdlib.h>

using namespace palladion::media;
namespace fs = std::filesystem;

namespace {

struct Clip : ::testing::Test {
    fs::path dir;
    void SetUp() override {
        std::string name = ::testing::TempDir() + "pld_clip_XXXXXX";
        ASSERT_NE(::mkdtemp(name.data()), nullptr);
        dir = name;
    }
    void TearDown() override {
        if (!HasFailure()) fs::remove_all(dir);
    }
    // Frame n has luma 16 + n in its left half and 200 in its right, Cb 90 and Cr 160.
    std::string make(const std::string& name, int frames, std::vector<std::string> codec, const std::string& rate = "30",
                     const std::string& size = "34x18", const std::string& format = "yuv420p") {
        const std::string file = (dir / name).string(), scale = format.ends_with("10le") ? "4*" : format.ends_with("12le") ? "16*" : "";
        std::vector<std::string> args = {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                         "color=s=" + size + ":r=" + rate + ",format=" + format + ",geq=lum='" + scale +
                                             "(if(lt(X,W/2),16+N,200))':cb='" + scale + "90':cr='" + scale + "160'",
                                         "-frames:v", std::to_string(frames)};
        args.insert(args.end(), codec.begin(), codec.end());
        args.push_back(file);
        const RunResult r = run(pinnedTool("ffmpeg"), args);
        EXPECT_EQ(r.status, 0) << r.err;
        return file;
    }
};

int at(const ClipPlane& plane, int bits, uint32_t x, uint32_t y) {
    const uint8_t* p = plane.at + y * plane.pitch;
    return bits > 8 ? p[2 * x] | p[2 * x + 1] << 8 : p[x];
}
int luma(const ClipFrame& f, uint32_t x, uint32_t y) {
    return at(f.planes.luma, f.planes.bits, x, y);
}

// make()'s 150 frames as H.264 in MP4, which the pinned ffmpeg reads and does not write, by another one: -c:v libx264 -qp 2
// -g 20 -bf 3 -b_strategy 0 -sc_threshold 0. B-frames, and a key frame every 20.
const std::string kH264 = PLD_MEDIA_TEST_DATA "/clip.mp4";
const std::vector<std::string> kFfv1 = {"-c:v", "ffv1"};

}  // namespace

TEST_F(Clip, ADevicesDecoderReadsLargePicturesWhoseCodecSaysEverySample) {
    ClipFile c;
    c.width = 3840, c.height = 2160, c.codec = "hevc";
    const auto of = [](ClipFile f) { return ClipCursor::decoderOf(f) == ClipCursor::Decoder::Device; };
    EXPECT_TRUE(of(c));
    ClipFile hd = c, prores = c, wide = c;
    hd.width = 1920, hd.height = 1080, prores.codec = "prores", wide.halfDown = false;
    EXPECT_FALSE(of(hd)); EXPECT_FALSE(of(prores)); EXPECT_FALSE(of(wide));
}

// What the device cannot get through, the processor reads on from there. (A frame that the processor's decoder leaves out, too, moves
// those after it up by one, until one is asked for by itself.)
TEST_F(Clip, ADamagedFileIsReadAlikeByTheDevicesDecoder) {
    const std::string file = (dir / "large.mp4").string();
#if defined(__APPLE__)
    const std::string encoder = "h264_videotoolbox";
#else
    const std::string encoder = "h264_nvenc";
#endif
    const RunResult made = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                      "color=s=320x180:r=30,format=yuv420p,geq=lum='16+4*N+mod(X*Y,3)':cb=128:cr=128", "-frames:v", "50",
                                                      "-c:v", encoder, "-b:v", "8M", "-g", "10", "-bf", "0", file});
    if (made.status != 0) GTEST_SKIP() << "no encoder of the device's here: " << made.err;
    const RunResult packets = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_entries", "packet=pos,size", "-of", "csv=p=0", file});
    std::istringstream lines(packets.out);
    std::vector<std::pair<long, long>> all;
    for (std::string line; std::getline(lines, line);) {
        long size = 0, at = 0;
        if (std::sscanf(line.c_str(), "%ld,%ld", &size, &at) == 2) all.push_back({at, size});
    }
    ASSERT_EQ(all.size(), 50u);
    for (const size_t n : {23, 24}) {  // the inside of two frames between key frames
        std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(all[n].first + 4);
        f << std::string(size_t(all[n].second) - 4, '\xff');
    }
    std::string error;
    const auto c = openClip(file, &error);
    ASSERT_TRUE(c) << error;
    ClipCursor device(*c, pinnedTool("ffmpeg"), ClipCursor::Decoder::Device);
    ClipFrame f;
    for (int64_t n = 0; n < 50; ++n) {
        if (!device.read(n, &f, &error)) break;  // the processor's own way with a damaged file, which may end short
        if (n < 23) ASSERT_NEAR(luma(f, 0, 0), 16 + 4 * n, 3) << n;
    }
    // Asked for by itself, one after the damage is itself again.
    ASSERT_TRUE(device.read(35, &f, &error)) << error;
    EXPECT_NEAR(luma(f, 0, 0), 16 + 4 * 35, 3);
}

TEST_F(Clip, EveryFrameIsItselfInAnyOrder) {
    std::string error;
    const std::optional<ClipFile> c = openClip(kH264, &error);
    ASSERT_TRUE(c) << error;
    EXPECT_EQ(c->width, 34u); EXPECT_EQ(c->height, 18u); EXPECT_EQ(c->bits, 8); EXPECT_EQ(c->frames, 150);
    EXPECT_EQ(c->rate.str(), "30/1");
    EXPECT_EQ(c->frameBytes(), 34u * 18 + 34 * 9);
    ClipCursor cursor(*c);
    ClipFrame f;
    for (int64_t n = 0; n < 150; ++n) {
        ASSERT_TRUE(cursor.read(n, &f, &error)) << error;
        ASSERT_EQ(luma(f, 0, 0), 16 + n);
    }
    EXPECT_EQ(luma(f, 33, 17), 200);
    EXPECT_EQ(at(f.planes.cb, 8, 0, 0), 90); EXPECT_EQ(at(f.planes.cr, 8, 16, 8), 160);
    EXPECT_FALSE(f.planes.alpha.at);
    EXPECT_EQ(f.size, c->frameBytes());
    // The same by the machine's own decoder, which this one may not have, or not for so small a picture.
    ClipCursor device(*c, pinnedTool("ffmpeg"), ClipCursor::Decoder::Device);
    ClipFrame g;
    for (const int64_t n : {0, 1, 2, 90, 30, 149}) {
        ASSERT_TRUE(device.read(n, &g, &error)) << error;
        ASSERT_TRUE(cursor.read(n, &f, &error)) << error;
        ASSERT_EQ(std::memcmp(f.bytes.get(), g.bytes.get(), f.size), 0) << n;
    }
    EXPECT_FALSE(device.read(150, &g, &error));
    const ClipFrame held = f;
    for (const int64_t n : {0, 149, 1, 20, 19, 21, 60, 61, 107, 40, 40, 148, 149}) {
        ASSERT_TRUE(cursor.read(n, &f, &error)) << error;
        ASSERT_EQ(luma(f, 0, 0), 16 + n);
    }
    EXPECT_EQ(luma(held, 0, 0), 165);
    EXPECT_FALSE(cursor.read(150, &f, &error));
    EXPECT_NE(error.find("no frame 150"), std::string::npos) << error;
    ASSERT_TRUE(cursor.read(149, &f, &error)) << error << " (a refusal leaves the cursor usable)";
}

// The picture starts after the sound does: a seek is by the picture's clock.
TEST_F(Clip, ALateStartMovesNoFrame) {
    const std::string late = (dir / "late.mp4").string();
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", "sine=d=4",
                                                   "-itsoffset", "0.25", "-i", kH264, "-map", "0:a",
                                                   "-map", "1:v", "-c:v", "copy", "-c:a", "aac", late});
    ASSERT_EQ(r.status, 0) << r.err;
    std::string error;
    const std::optional<ClipFile> c = openClip(late, &error);
    ASSERT_TRUE(c) << error;
    EXPECT_NEAR(c->times[0], 0.25, 0.03);
    ClipCursor cursor(*c);
    ClipFrame f;
    for (const int64_t n : {99, 0, 60, 1, 77}) {
        ASSERT_TRUE(cursor.read(n, &f, &error)) << error;
        EXPECT_EQ(luma(f, 0, 0), 16 + n);
    }
}

// A clock that ticks once a frame.
TEST_F(Clip, ACoarseClockMovesNoFrame) {
    const std::string coarse = (dir / "coarse.mp4").string();
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-i", kH264, "-c", "copy",
                                                   "-video_track_timescale", "30", coarse});
    ASSERT_EQ(r.status, 0) << r.err;
    std::string error;
    const std::optional<ClipFile> c = openClip(coarse, &error);
    ASSERT_TRUE(c) << error;
    ClipFrame f;
    for (const int64_t n : {1, 2, 3, 19, 20, 21, 74, 149}) {
        ASSERT_TRUE(ClipCursor(*c).read(n, &f, &error)) << error;
        EXPECT_EQ(luma(f, 0, 0), 16 + n);
    }
}

TEST_F(Clip, ReadersDoNotShareAPlace) {
    std::string error;
    const std::optional<ClipFile> c = openClip(kH264, &error);
    ASSERT_TRUE(c) << error;
    std::vector<std::thread> threads;
    std::vector<int> wrong(4);
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&, t] {
            ClipCursor cursor(*c);
            ClipFrame f;
            for (int64_t n = 25 * t; n < 150; ++n)
                if (!cursor.read(n, &f, nullptr) || luma(f, 0, 0) != 16 + n) ++wrong[size_t(t)];
        });
    for (std::thread& t : threads) t.join();
    EXPECT_EQ(wrong, std::vector<int>(4));
}

// Its rate is as the file has it; its planes lie one after another.
TEST_F(Clip, ARateOfTwoTerms) {
    std::string error;
    const std::optional<ClipFile> c = openClip(make("a.mkv", 5, kFfv1, "30000/1001"), &error);
    ASSERT_TRUE(c) << error;
    EXPECT_EQ(c->rate.str(), "30000/1001");
}

// Files that have an alpha, and files of red, green and blue: a colour of three values and an alpha that grows by the frame.
TEST_F(Clip, AnAlphaAndRgbAreReadAsTheyAre) {
    const auto made = [&](const std::string& name, const std::string& format, std::vector<std::string> codec) {
        const std::string file = (dir / name).string();
        std::vector<std::string> args = {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                         "color=s=34x18:r=30,format=gbrap,geq=r='200':g='90':b='30':a='40+20*N',format=" + format, "-frames:v", "4"};
        args.insert(args.end(), codec.begin(), codec.end());
        args.push_back(file);
        const RunResult r = run(pinnedTool("ffmpeg"), args);
        EXPECT_EQ(r.status, 0) << r.err;
        return file;
    };
    struct Row {
        const char *name, *format;
        std::vector<std::string> codec;
        bool rgb, alpha;
        int bits;
    };
    for (const Row& row : {Row{"a.mkv", "bgra", {"-c:v", "ffv1"}, true, true, 8}, {"p.mov", "rgba", {"-c:v", "png"}, true, true, 8}, {"q.mov", "argb", {"-c:v", "qtrle"}, true, true, 8},
                           {"r.mov", "rgb24", {"-c:v", "png"}, true, false, 8}, {"d.mkv", "gbrap10le", {"-c:v", "ffv1"}, true, true, 10}, {"y.mkv", "yuva420p", {"-c:v", "ffv1"}, false, true, 8},
                           {"z.mov", "yuva444p10le", {"-c:v", "prores_ks", "-profile:v", "4444", "-q:v", "1"}, false, true, 10}}) {
        std::string error;
        std::optional<ClipFile> c = openClip(made(row.name, row.format, row.codec), &error);
        ASSERT_TRUE(c) << error;
        EXPECT_EQ(c->rgb, row.rgb) << row.name;
        EXPECT_EQ(c->alpha, row.alpha) << row.name;
        EXPECT_EQ(c->bits, row.bits) << row.name;
        ClipFrame f;
        ClipCursor cursor(*c);
        const int k = row.bits == 10 ? 4 : 1;
        for (const int64_t n : {0, 3, 1}) {
            ASSERT_TRUE(cursor.read(n, &f, &error)) << error;
            EXPECT_EQ(f.planes.alpha.at != nullptr, row.alpha);
            if (row.alpha) EXPECT_NEAR(alphaAt(f.planes, 20, 9) * 255, 40 + 20 * int(n), .5) << row.name;
            if (row.rgb) {
                EXPECT_NEAR(at(f.planes.luma, row.bits, 5, 5), 90 * k, k) << row.name;
                EXPECT_NEAR(at(f.planes.cb, row.bits, 5, 5), 30 * k, k) << row.name;
                EXPECT_NEAR(at(f.planes.cr, row.bits, 5, 5), 200 * k, k) << row.name;
            }
        }
        const std::vector<float> rgb = toRgb(f.planes, {1, 13, uint8_t(row.rgb ? 0 : 6), row.rgb, 0});
        EXPECT_NEAR(rgb[0] * 255, 200, 2) << row.name;
        EXPECT_NEAR(rgb[1] * 255, 90, 2) << row.name;
        EXPECT_NEAR(rgb[2] * 255, 30, 2) << row.name;
        // Without its alpha, who doesn't want it.
        c->alpha = false;
        ASSERT_TRUE(ClipCursor(*c).read(2, &f, &error)) << error;
        EXPECT_FALSE(f.planes.alpha.at);
        EXPECT_NEAR(toRgb(f.planes, {1, 13, uint8_t(row.rgb ? 0 : 6), row.rgb, 0})[0] * 255, 200, 2) << row.name;
    }
}

TEST_F(Clip, OddSizesTenBitsAndFullRange) {
    std::string error;
    ClipFrame f;
    std::optional<ClipFile> c = openClip(make("odd.mkv", 3, kFfv1, "25", "33x17"), &error);
    ASSERT_TRUE(c) << error;
    EXPECT_EQ(c->frameBytes(), 33u * 17 + 34 * 9);
    ASSERT_TRUE(ClipCursor(*c).read(2, &f, &error)) << error;
    EXPECT_EQ(luma(f, 0, 16), 18); EXPECT_EQ(luma(f, 32, 16), 200); EXPECT_EQ(at(f.planes.cr, 8, 16, 8), 160);
    c = openClip(make("ten.mkv", 3, kFfv1, "25", "34x18", "yuv420p10le"), &error);
    ASSERT_TRUE(c) << error;
    EXPECT_EQ(c->bits, 10);
    ASSERT_TRUE(ClipCursor(*c).read(1, &f, &error)) << error;
    EXPECT_EQ(luma(f, 0, 0), 68); EXPECT_EQ(luma(f, 33, 0), 800);
    // Colour that is finer than a quarter of the picture is read as fine as it is.
    for (const auto& [format, bytes] : {std::pair("yuv422p", 33u * 17 + 34 * 17), {"yuv444p", 33u * 17 * 3}, {"yuv422p10le", 2 * (33u * 17 + 34 * 17)}, {"yuv444p12le", 2 * 33u * 17 * 3}}) {
        c = openClip(make(std::string(format) + ".mkv", 3, kFfv1, "25", "33x17", format), &error);
        ASSERT_TRUE(c) << error;
        EXPECT_EQ(c->frameBytes(), bytes) << format;
        ASSERT_TRUE(ClipCursor(*c).read(2, &f, &error)) << error;
        const uint32_t last = c->halfAcross ? 16 : 32;
        EXPECT_EQ(at(f.planes.cb, c->bits, last, 16), c->bits > 8 ? 360 : 90) << format;
        EXPECT_EQ(at(f.planes.cr, c->bits, last, 16), c->bits > 8 ? 640 : 160) << format;
        EXPECT_EQ(luma(f, 32, 16), c->bits > 8 ? 800 : 200) << format;
    }
    // Made for this encoder, 17, 200 and 90 become 1, 214 and 85 of the full range; reading the file does not turn them back.
    c = openClip(make("full.mkv", 3, {"-c:v", "mjpeg", "-q:v", "1"}, "25", "34x18", "yuvj420p"), &error);
    ASSERT_TRUE(c) << error;
    ASSERT_TRUE(ClipCursor(*c).read(1, &f, &error)) << error;
    EXPECT_NEAR(luma(f, 0, 0), 1, 1);
    EXPECT_NEAR(luma(f, 33, 0), 214, 1);
    EXPECT_NEAR(at(f.planes.cb, 8, 0, 0), 85, 1);
}

TEST_F(Clip, WhatCannotBeReadIsNamed) {
    std::string error;
    EXPECT_FALSE(openClip((dir / "none.mp4").string(), &error));
    EXPECT_NE(error.find("none.mp4: cannot be read"), std::string::npos) << error;
    const RunResult gap = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i",
                                                     "testsrc2=s=64x48:r=30,select='not(between(n,5,8))'", "-frames:v", "20",
                                                     "-fps_mode", "passthrough", (dir / "gap.mkv").string()});
    ASSERT_EQ(gap.status, 0) << gap.err;
    const auto uneven = openClip((dir / "gap.mkv").string(), &error);
    ASSERT_TRUE(uneven) << error;
    EXPECT_FALSE(uneven->even);
    EXPECT_NEAR(uneven->times[5] - uneven->times[4], 5 / 30.0, 2e-3);  // Matroska's clock is a thousandth's
    const auto made = [&](const std::string& name, std::vector<std::string> before, std::vector<std::string> after) {
        std::vector<std::string> args = {"-hide_banner", "-loglevel", "error"};
        args.insert(args.end(), before.begin(), before.end());
        args.insert(args.end(), {"-i", kH264});
        args.insert(args.end(), after.begin(), after.end());
        args.push_back((dir / name).string());
        const RunResult r = run(pinnedTool("ffmpeg"), args);
        EXPECT_EQ(r.status, 0) << r.err;
        return (dir / name).string();
    };
    EXPECT_FALSE(openClip(made("leaning.mp4", {"-display_rotation", "45"}, {"-c", "copy"}), &error));
    EXPECT_NE(error.find("whole quarters are read"), std::string::npos) << error;
    for (const auto& [degrees, quarters] : {std::pair("90", 3), {"-90", 1}, {"180", 2}, {"0", 0}}) {
        const auto turned = openClip(made("turned.mp4", {"-display_rotation", degrees}, {"-y", "-c", "copy"}), &error);
        ASSERT_TRUE(turned) << error;
        EXPECT_EQ(turned->turned, quarters) << degrees;
        EXPECT_TRUE(turned->even);
    }
    std::optional<ClipFile> c = openClip(make("short.mkv", 40, kFfv1), &error);
    ASSERT_TRUE(c) << error;
    c->frames = 60;
    c->times.resize(60, 2.0);
    ClipFrame f;
    EXPECT_FALSE(ClipCursor(*c).read(50, &f, &error));
    EXPECT_NE(error.find("frame 50 cannot be read"), std::string::npos) << error;
}
