// x264's stream with its repeats (x264_stream.h), without a GPU: decoded by the pinned ffmpeg, whose decoder is its own.
#include "../src/x264_stream.h"
#include "palladion/media/assembly.h"
#include "palladion/media/process.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <random>
#include <sstream>

#include <stdlib.h>

using namespace palladion::media;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<uint8_t>;
constexpr uint32_t kW = 320, kH = 180;  // not whole macroblocks high, so the picture is cropped
const VideoFormat kFormat{.width = kW, .height = kH, .rate = {30000, 1001}, .codec = Codec::H264};

// A smooth ground with a bright bar and a coloured one that move: NV12.
Bytes frame(int n) {
    Bytes b(size_t(kW) * kH * 3 / 2);
    for (uint32_t y = 0; y < kH; ++y)
        for (uint32_t x = 0; x < kW; ++x)
            b[y * kW + x] = (x + 7 * uint32_t(n)) % kW / 16 == 3 ? 220 : uint8_t(40 + (x + y) / 4);
    for (uint32_t y = 0; y < kH / 2; ++y)
        for (uint32_t x = 0; x < kW / 2; ++x) {
            const bool bar = (y + 3 * uint32_t(n)) % (kH / 2) / 8 == 2;
            b[size_t(kW) * kH + y * kW + 2 * x] = bar ? 90 : 128, b[size_t(kW) * kH + y * kW + 2 * x + 1] = bar ? 200 : 128;
        }
    return b;
}
X264Stream::Picture picture(const Bytes& b) { return {b.data(), kW, b.data() + size_t(kW) * kH, kW}; }

double psnr(const uint8_t* a, const uint8_t* b, size_t n) {
    double sum = 0;
    for (size_t i = 0; i < n; ++i) sum += (double(a[i]) - b[i]) * (double(a[i]) - b[i]);
    return sum ? 10 * std::log10(255.0 * 255 * double(n) / sum) : 99;
}

struct Stream : ::testing::Test {
    fs::path dir;
    void SetUp() override {
        std::string name = ::testing::TempDir() + "pld_x264_XXXXXX";
        ASSERT_NE(::mkdtemp(name.data()), nullptr);
        dir = name;
    }
    void TearDown() override {
        if (!HasFailure()) fs::remove_all(dir);
    }
    std::string file(const std::string& name, const Bytes& b) const {
        std::ofstream(dir / name, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), long(b.size()));
        return (dir / name).string();
    }
    // Every frame, and nothing said against the stream: ffmpeg says a gap in the numbers.
    std::vector<Bytes> decode(const std::string& name) const {
        const std::string raw = (dir / "raw").string();
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "warning", "-y", "-i", name, "-map", "0:v:0", "-fps_mode",
                                                       "passthrough", "-pix_fmt", "nv12", "-f", "rawvideo", raw});
        EXPECT_EQ(r.status, 0);
        EXPECT_EQ(r.err, "");
        std::ifstream f(raw, std::ios::binary);
        const Bytes all{std::istreambuf_iterator<char>(f), {}};
        const size_t size = size_t(kW) * kH * 3 / 2;
        std::vector<Bytes> out;
        for (size_t at = 0; at + size <= all.size(); at += size) out.emplace_back(all.begin() + long(at), all.begin() + long(at + size));
        return out;
    }
};

struct Commit {
    uint32_t count = 1;
    bool key = false, ends = false;
    uint32_t more = 0;  // frames like it that come by themselves
};
struct Made {
    std::vector<Bytes> parts{1};
    uint32_t frames = 0, coded = 0, ended = 0;
    std::string why;
};
Made made(const std::vector<Commit>& commits, uint32_t qp = 20) {
    Made m;
    X264Stream s(kFormat, qp, {[&](std::span<const uint8_t> b, bool coded) {
                                   m.parts.back().insert(m.parts.back().end(), b.begin(), b.end());
                                   ++m.frames, m.coded += coded;
                                   return true;
                               },
                               [&] { ++m.ended, m.parts.emplace_back(); }});
    m.why = s.open();
    for (size_t i = 0; i < commits.size() && m.why.empty(); ++i) {
        const Bytes b = frame(int(i));
        m.why = s.encode(picture(b), !i || commits[i].key, commits[i].count);
        if (m.why.empty() && commits[i].more) m.why = s.more(commits[i].more);
        if (m.why.empty() && commits[i].ends) m.why = s.endPart();
    }
    if (m.why.empty()) m.why = s.finish();
    return m;
}

}  // namespace

// Repeats are the picture before them to the bit, whatever number they and the pictures behind them have: more of them than
// the numbers go round, over a key frame, first and last.
TEST_F(Stream, ARepeatIsThePictureBeforeIt) {
    const std::vector<Commit> commits{{40}, {1}, {2}, {1}, {1, false, false, 3}, {300}, {1}, {17, true}, {1}, {15}, {1}, {16}, {1}, {1}, {9}};
    const Made m = made(commits);
    ASSERT_EQ(m.why, "");
    EXPECT_EQ(m.coded, commits.size()) << "a repeat was encoded";
    const auto frames = decode(file("stream.h264", m.parts[0]));
    ASSERT_EQ(frames.size(), m.frames);
    size_t at = 0;
    for (size_t i = 0; i < commits.size(); ++i) {
        const uint32_t n = commits[i].count + commits[i].more;
        const Bytes wanted = frame(int(i));
        EXPECT_GT(psnr(wanted.data(), frames[at].data(), size_t(kW) * kH), 36) << "picture " << i;
        EXPECT_GT(psnr(wanted.data() + size_t(kW) * kH, frames[at].data() + size_t(kW) * kH, size_t(kW) * kH / 2), 34) << "its colours, " << i;
        for (uint32_t k = 1; k < n; ++k) ASSERT_TRUE(frames[at + k] == frames[at]) << "frame " << at + k << " is not picture " << i;
        at += n;
    }
    EXPECT_EQ(at, frames.size());
}

// Parts decode alone and joined, also those of two streams, into a file whose frames, times and tags are as asked.
TEST_F(Stream, PartsStandAloneAndJoin) {
    const Made a = made({{3}, {1, false, true}, {60, true}, {1}, {1, false, true}, {1, true, true}, {2, true}, {5, false, true}});
    // Two streams of one frame each lie side by side: both key pictures have the first number of one (idr_pic_id), and it is by
    // the file's samples that a decoder tells them apart.
    const Made b = made({{1}, {8, false, true}}), one = made({{1, true, true}});
    ASSERT_EQ(a.why + b.why + one.why, "");
    EXPECT_EQ(a.ended, 4u);
    AssemblyRequest q;
    std::vector<Bytes> alone;
    for (const Made* m : {&a, &one, &one, &b})
        for (size_t i = 0; i + 1 < m->parts.size(); ++i) {
            q.chunks.push_back(file(std::to_string(q.chunks.size()) + ".h264", m->parts[i]));
            for (Bytes& f : decode(q.chunks.back())) alone.push_back(std::move(f));
        }
    q.frames = a.frames + 2 * one.frames + b.frames, q.rate = kFormat.rate, q.codec = Codec::H264, q.output = (dir / "joined.mp4").string();
    std::string why;
    ASSERT_TRUE(assemble(q, &why)) << why;
    const auto joined = decode(q.output);
    ASSERT_EQ(joined.size(), q.frames);
    EXPECT_TRUE(joined == alone);

    const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", "v:0", "-show_entries",
                                                    "stream=codec_name,codec_tag_string,width,height,pix_fmt,r_frame_rate,nb_frames,color_range,"
                                                    "color_space,color_transfer,color_primaries,chroma_location,has_b_frames",
                                                    "-of", "default=nw=1", q.output});
    std::map<std::string, std::string> says;
    std::istringstream lines(r.out);
    for (std::string line; std::getline(lines, line);) says[line.substr(0, line.find('='))] = line.substr(line.find('=') + 1);
    const std::map<std::string, std::string> wanted{
        {"codec_name", "h264"}, {"codec_tag_string", "avc1"}, {"width", "320"}, {"height", "180"}, {"pix_fmt", "yuv420p"},
        {"r_frame_rate", "30000/1001"}, {"nb_frames", std::to_string(q.frames)}, {"color_range", "tv"}, {"color_space", "bt709"},
        {"color_transfer", "iec61966-2-1"}, {"color_primaries", "bt709"}, {"chroma_location", "center"}, {"has_b_frames", "0"}};
    EXPECT_EQ(says, wanted) << r.err;

    q.codec = Codec::Hevc;
    EXPECT_FALSE(assemble(q, &why));
    EXPECT_NE(why.find("cannot be read"), std::string::npos) << why;
}

TEST_F(Stream, TheSameFramesGiveTheSameBytes) {
    const std::vector<Commit> commits{{4}, {1}, {1}, {1, true}, {1}, {30}, {1}};
    const Made a = made(commits), b = made(commits);
    ASSERT_EQ(a.why + b.why, "");
    EXPECT_TRUE(a.parts == b.parts);
}

TEST_F(Stream, WhatCannotBeCodedIsSaid) {
    VideoFormat f = kFormat;
    f.bits = 10;
    X264Stream s(f, 20, {});
    EXPECT_NE(s.open().find("8 bits"), std::string::npos);
}

// The number alone changes, wherever the payload has bytes that need an escape.
TEST(Numbered, NothingElseOfASliceChanges) {
    const auto escaped = [](const Bytes& raw) {
        Bytes out{0, 0, 1, 0x41};
        int zeros = 0;
        for (const uint8_t b : raw) {
            if (zeros >= 2 && b <= 3) out.push_back(3), zeros = 0;
            out.push_back(b), zeros = b ? 0 : zeros + 1;
        }
        return out;
    };
    std::mt19937 random(7);
    for (int round = 0; round < 4000; ++round) {
        // A slice's first macroblock (0, or 2040 as x264's second of four at 1080p), P, the first parameter set, the number.
        std::string bits = round % 2 ? "1" : "000000000011111111001";
        bits += "001101";
        const size_t at = bits.size();
        bits += "0000";
        Bytes raw;
        const size_t length = 6 + random() % 30;
        while (bits.size() < length * 8) bits += random() % 8 ? '0' : '1';
        bits.back() = '1';
        for (size_t i = 0; i + 8 <= bits.size(); i += 8) raw.push_back(uint8_t(std::stoi(bits.substr(i, 8), nullptr, 2)));
        const uint32_t number = random() % 16;
        Bytes wanted = raw, got;
        for (uint32_t i = 0; i < 4; ++i)
            if (number >> (3 - i) & 1) wanted[(at + i) / 8] |= uint8_t(0x80 >> (at + i) % 8);
        ASSERT_TRUE(appendNumbered(got, escaped(raw), number));
        ASSERT_TRUE(got == escaped(wanted)) << "round " << round;
    }
    Bytes out;
    EXPECT_FALSE(appendNumbered(out, Bytes{0, 0, 1, 0x41}, 1));
    EXPECT_FALSE(appendNumbered(out, Bytes{0, 0, 1, 0x41, 0, 0}, 1));
    EXPECT_FALSE(appendNumbered(out, Bytes{0x41, 0x9a, 0x02, 0x04}, 1));
}
