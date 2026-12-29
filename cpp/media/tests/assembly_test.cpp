// Whole files (C7): chunks made with the pinned ffmpeg, joined with a mix, and read back.
#include "../src/aac.h"
#include "../src/hevc_syntax.h"
#include "../src/loudness.h"
#include "palladion/media/assembly.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>

#include <stdlib.h>
#include <unistd.h>

using namespace palladion::media;
namespace ir = palladion::ir;
namespace fs = std::filesystem;

namespace {

constexpr int64_t kS = kFlicksPerSecond;

Stem stem(std::string file, int64_t start) {
    Stem s;
    s.file = std::move(file);
    s.start = start;
    return s;
}

struct Assembly : ::testing::Test {
    fs::path dir;
    void SetUp() override {
        std::string name = ::testing::TempDir() + "pld_assembly_XXXXXX";  // this run's own
        ASSERT_NE(::mkdtemp(name.data()), nullptr);
        dir = name;
    }
    void TearDown() override {
        if (!HasFailure()) fs::remove_all(dir);
    }
    std::string at(const std::string& name) const { return (dir / name).string(); }

    // A video of an encoder's, which a chunk is: its pictures, and how many times over make `frames` at least.
    static std::string hevc(const char* name) { return std::string(PLD_HEVC_REPEATS_DATA) + "/" + name; }
    static std::vector<std::string> hevc(const char* name, size_t count) { return std::vector<std::string>(count, hevc(name)); }
    // `frames` of a moving pattern from `first` on.
    std::string chunk(const std::string& name, int first, int frames, const std::string& rate,
                      std::vector<std::string> codec, const std::string& size = "64x48") {
        std::vector<std::string> args = {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                         "testsrc2=s=" + size + ":r=" + rate, "-vf",
                                         "trim=start_frame=" + std::to_string(first) + ",setpts=N/(FRAME_RATE*TB)",
                                         "-frames:v", std::to_string(frames)};
        args.insert(args.end(), codec.begin(), codec.end());
        args.push_back(at(name));
        const RunResult r = run(pinnedTool("ffmpeg"), args);
        EXPECT_EQ(r.status, 0) << r.err;
        return at(name);
    }
    // A mono 16-bit WAV of `seconds` that is one click, at sample `where`.
    std::string click(const std::string& name, uint32_t rate, double seconds, size_t where = 0) {
        std::vector<int16_t> s(size_t(rate * seconds));
        s[where] = 16000;
        std::ofstream f(at(name), std::ios::binary);
        const auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        const auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
        const uint32_t bytes = uint32_t(s.size() * 2);
        f << "RIFF", u32(36 + bytes), f << "WAVEfmt ", u32(16), u16(1), u16(1), u32(rate), u32(rate * 2), u16(2), u16(16);
        f << "data", u32(bytes), f.write(reinterpret_cast<const char*>(s.data()), bytes);
        return at(name);
    }
    std::vector<std::string> frameHashes(const std::string& file) {
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-i", file, "-map", "0:v:0",
                                                       "-f", "framemd5", "-"});
        EXPECT_EQ(r.status, 0) << r.err;
        std::vector<std::string> out;
        std::istringstream in(r.out);
        for (std::string line; std::getline(in, line);)
            if (!line.empty() && line[0] != '#') out.push_back(line.substr(line.rfind(',') + 1));
        return out;
    }
    std::vector<float> sound(const std::string& file) {
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-i", file, "-map", "0:a:0",
                                                       "-af", "pan=mono|c0=c0", "-ar", "48000", "-f", "f32le", "-"});
        EXPECT_EQ(r.status, 0) << r.err;
        std::vector<float> s(r.out.size() / 4);
        std::memcpy(s.data(), r.out.data(), s.size() * 4);
        return s;
    }
    // encodeSound's own file, whose first packet is before the track.
    std::vector<float> track(const std::string& file) {
        std::vector<float> s = sound(file);
        s.erase(s.begin(), s.begin() + std::min<long>(1024, long(s.size())));
        return s;
    }
    // ffprobe's `entries` of one stream, a line each.
    std::string probe(const std::string& file, const char* stream, const char* entries) {
        const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-select_streams", stream, "-show_data_hash", "sha256", "-show_entries", entries, "-of", "csv=p=0", file});
        EXPECT_EQ(r.status, 0) << r.err;
        EXPECT_EQ(r.err, "");
        return r.out;
    }
    size_t filesLeft() const {
        size_t n = 0;
        for (const auto& e : fs::directory_iterator(dir)) n += e.path().filename().string()[0] == '.';
        return n;
    }
};

size_t loudest(std::span<const float> s, size_t from, size_t to) {
    size_t best = from;
    for (size_t i = from; i < std::min(to, s.size()); ++i)
        if (std::fabs(s[i]) > std::fabs(s[best])) best = i;
    return best;
}

const std::vector<std::string> kFfv1 = {"-c:v", "ffv1", "-pix_fmt", "bgra"};

}  // namespace

TEST_F(Assembly, LosslessChunksJoinToTheirOwnFramesAt29_97) {
    AssemblyRequest q;
    q.chunks = {chunk("a.mkv", 0, 7, "30000/1001", kFfv1), chunk("it's b.mkv", 7, 40, "30000/1001", kFfv1),
                chunk("c.mkv", 47, 1, "30000/1001", kFfv1)};
    q.frames = 48;
    q.rate = {30000, 1001};
    q.output = at("out.mkv");
    std::string error;
    ASSERT_TRUE(assemble(q, &error)) << error;  // which reads the timestamps back
    std::vector<std::string> want;
    for (const std::string& c : q.chunks)
        for (const std::string& h : frameHashes(c)) want.push_back(h);
    EXPECT_EQ(frameHashes(q.output), want);
    EXPECT_EQ(want.size(), 48u);
    EXPECT_EQ(filesLeft(), 0u);
}

TEST_F(Assembly, AStemPlaysFromInsideItsFile) {
    // A click at 0.3 s of a take whose first quarter of a second is passed over; and then all of it.
    Stem s = stem(click("one.wav", 48000, 0.4, 14400), kS);
    s.from = kS / 4;
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({s}, 3 * kS, {}, &m, &error)) << error;
    EXPECT_EQ(loudest(m.samples, 0, 144000), 48000u + 14400 - 12000);
    EXPECT_NEAR(m.played.at(0), 0.15, 1e-4) << "what the file had left";
    s.from = 100 * kS;
    ASSERT_TRUE(mix({s}, 3 * kS, {}, &m, &error)) << error;
    EXPECT_EQ(m.loudness, -1e9) << "nothing is left to play";
    EXPECT_EQ(m.played.at(0), 0);
}

TEST_F(Assembly, SoundSitsOnItsSampleInBothContainers) {
    // Clicks at 0.5 s and at 2.75 s, from takes at two rates; the picture lasts 3 s.
    const std::vector<Stem> stems = {stem(click("one.wav", 24000, 0.4), kS / 2),
                                     stem(click("two.wav", 48000, 0.4), 11 * kS / 4)};
    Mix m;
    std::string error;
    ASSERT_TRUE(mix(stems, 3 * kS, {}, &m, &error)) << error;
    EXPECT_EQ(m.frames(), 144000u) << "the second take is cut at the end";
    EXPECT_EQ(m.channels, 1u);
    EXPECT_EQ(loudest(m.samples, 0, 72000), 24000u);
    EXPECT_EQ(loudest(m.samples, 72000, 144000), 132000u);
    for (const char* ext : {".mp4", ".mkv"}) {
        const bool mkv = std::string(ext) == ".mkv";
        AssemblyRequest q;
        q.chunks = mkv ? std::vector{chunk("a.mkv", 0, 100, "60", kFfv1), chunk("b.mkv", 100, 80, "60", kFfv1)} : hevc("nvenc-360p.hevc", 8);
        q.frames = mkv ? 180 : 192;
        q.sound = at(mkv ? "s.mka" : "s.aac");
        q.soundSamples = m.frames();
        ASSERT_TRUE(encodeSound(m, q.sound, &error)) << error;
        q.output = at(std::string("out") + ext);
        ASSERT_TRUE(assemble(q, &error)) << error;
        const std::vector<float> s = sound(q.output);
        ASSERT_GE(s.size(), 144000u);
        EXPECT_NEAR(double(loudest(s, 0, 72000)), 24000, 1) << ext;
        EXPECT_NEAR(double(loudest(s, 72000, 144000)), 132000, 1) << ext;
        if (mkv) EXPECT_NEAR(s[24000], m.samples[24000], 1e-4) << "as loud as the mix";
    }
}

// The .mp4 is written here (mp4.h): a reader finds in it what ffmpeg's own join of the same chunks holds.
TEST_F(Assembly, AnMp4IsWhatFfmpegsWouldBe) {
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({stem(click("one.wav", 48000, 2.1), kS / 7)}, 3 * kS, {}, &m, &error)) << error;
    ASSERT_TRUE(encodeSound(m, at("s.aac"), &error)) << error;
    ASSERT_EQ(run(pinnedTool("ffmpeg"), {"-v", "error", "-y", "-i", at("s.aac"), "-c", "copy", at("s.mp4")}).status, 0);
    const std::string packets = probe(at("s.mp4"), "a:0", "packet=data_hash");  // without their ADTS headers
    struct Case {
        const char* file;
        int frames;
        Rate rate;
    };
    for (const Case& c : {Case{"nvenc-360p.hevc", 24, {60, 1}}, Case{"vt-360p.hevc", 12, {30000, 1001}}, Case{"nvenc-2160p.hevc", 8, {24, 1}}}) {
        SCOPED_TRACE(c.file);
        AssemblyRequest q;
        q.chunks = hevc(c.file, 3);
        q.frames = uint64_t(c.frames) * 3;
        q.rate = c.rate;
        q.output = at("out.mp4");
        std::ofstream list(at("list"));
        for (const std::string& f : q.chunks) list << "file 'file:" << f << "'\n";
        list.close();
        const std::string n = "round(N*" + std::to_string(c.rate.den) + "/" + std::to_string(c.rate.num) + "/TB)",
                          next = "round((N+1)*" + std::to_string(c.rate.den) + "/" + std::to_string(c.rate.num) + "/TB)";
        std::vector<std::string> args = {"-v", "error", "-y", "-f", "concat", "-safe", "0", "-i", at("list"), "-map", "0:v:0", "-c:v", "copy", "-bsf:v",
                                         "setts=pts='" + n + "':dts='" + n + "':duration='" + next + "-" + n + "'," + hevcMetadataFilter(videoTags(ir::OutputTransform::Srgb))};
        for (const std::string& a : ffmpegTagArgs(videoTags(ir::OutputTransform::Srgb))) args.push_back(a);
        for (const std::string& a : {std::string("-tag:v:0"), std::string("hvc1"), std::string("-video_track_timescale"), std::to_string(c.rate.num), at("theirs.mp4")}) args.push_back(a);
        const RunResult r = run(pinnedTool("ffmpeg"), args);
        ASSERT_EQ(r.status, 0) << r.err;
        for (const bool heard : {false, true}) {
            q.sound = heard ? at("s.aac") : "";
            q.soundSamples = heard ? m.frames() : 0;
            ASSERT_TRUE(assemble(q, &error)) << error;
            for (const char* e : {"packet=pts,dts,duration,size,flags,data_hash",
                                  "stream=codec_name,profile,codec_tag_string,width,height,pix_fmt,level,color_range,color_space,color_transfer,color_primaries,"
                                  "chroma_location,r_frame_rate,avg_frame_rate,time_base,start_pts,duration_ts,nb_frames,extradata_hash"})
                EXPECT_EQ(probe(q.output, "v:0", e), probe(at("theirs.mp4"), "v:0", e));
            EXPECT_EQ(frameHashes(q.output), frameHashes(at("theirs.mp4")));
        }
        EXPECT_EQ(probe(q.output, "a:0", "stream=codec_name,profile,sample_rate,channels,start_time,duration_ts,nb_frames"),
                  "aac,LC,48000,2,0.000000," + std::to_string(m.frames()) + ",142\n");
        EXPECT_EQ(probe(q.output, "a:0", "packet=data_hash"), packets);
        // The index is in front, and nothing is behind what it speaks of.
        std::ifstream f(q.output, std::ios::binary);
        std::string b(64, '\0');
        f.read(b.data(), 64);
        EXPECT_EQ(b.substr(4, 4) + b.substr(32, 4), "ftypmoov");
        EXPECT_EQ(filesLeft(), 0u);
    }
}

// What the file says of its samples follows from the video's output, and a PQ one names the display it was made for.
TEST_F(Assembly, AnMp4SaysWhatItsOutputIs) {
    constexpr const char* kDisplay =
        "Mastering display metadata|red_x=34000/50000|red_y=16000/50000|green_x=13250/50000|green_y=34500/50000|"
        "blue_x=7500/50000|blue_y=3000/50000|white_point_x=15635/50000|white_point_y=16450/50000|"
        "min_luminance=1/10000|max_luminance=10000000/10000|Content light level metadata|max_content=0|max_average=0|";
    struct Case {
        ir::OutputTransform output;
        const char* tags;
        uint32_t bits = 10;
    };
    for (const Case& c : {Case{ir::OutputTransform::Srgb, "tv,bt709,iec61966-2-1,bt709,center", 8}, Case{ir::OutputTransform::Srgb, "tv,bt709,iec61966-2-1,bt709,left"},
                          Case{ir::OutputTransform::Rec709, "tv,bt709,bt709,bt709,left"},
                          Case{ir::OutputTransform::DisplayP3, "tv,bt709,iec61966-2-1,smpte432,left"}, Case{ir::OutputTransform::Pq, "tv,bt2020nc,smpte2084,bt2020,topleft"}}) {
        SCOPED_TRACE(std::string(ir::name(c.output)));
        AssemblyRequest q;
        q.chunks = hevc("nvenc-360p.hevc", 2);
        q.frames = 48;
        q.output_transform = c.output, q.bits = c.bits;
        q.output = at("out.mp4");
        std::string error;
        ASSERT_TRUE(assemble(q, &error)) << error;
        EXPECT_EQ(probe(q.output, "v:0", "stream=color_range,color_space,color_transfer,color_primaries,chroma_location"), std::string(c.tags) + "\n");
        const RunResult r = run(pinnedTool("ffprobe"), {"-v", "error", "-show_entries", "stream_side_data", "-of", "default=nw=1", q.output});
        std::string display;
        for (char ch : r.out) display += ch == '\n' ? '|' : ch;
        for (size_t p; (p = display.find("side_data_type=")) != std::string::npos;) display.erase(p, 15);
        EXPECT_EQ(display, c.output == ir::OutputTransform::Pq ? kDisplay : "");
    }
    AssemblyRequest q;
    q.chunks = {chunk("a.mkv", 0, 4, "60", kFfv1)};
    q.frames = 4;
    q.output_transform = ir::OutputTransform::Pq;
    q.output = at("out.mkv");
    std::string error;
    EXPECT_FALSE(assemble(q, &error));
    EXPECT_NE(error.find("PQ"), std::string::npos) << error;
}

TEST_F(Assembly, AnMp4IsOfHevcStreamsOfOneKind) {
    std::ofstream(at("out.mp4")) << "the old video";
    AssemblyRequest q;
    q.output = at("out.mp4");
    const auto refused = [&](std::vector<std::string> chunks, uint64_t frames, const std::string& why) {
        q.chunks = std::move(chunks), q.frames = frames;
        std::string error;
        EXPECT_FALSE(assemble(q, &error));
        EXPECT_NE(error.find(why), std::string::npos) << error;
        std::ifstream f(at("out.mp4"));
        std::string s;
        std::getline(f, s);
        EXPECT_EQ(s, "the old video");
        EXPECT_EQ(filesLeft(), 0u);
    };
    const std::string a = hevc("nvenc-360p.hevc");
    refused({a, hevc("vt-360p.hevc")}, 36, "vt-360p.hevc was encoded with other parameters");
    refused({a, at("gone.hevc")}, 48, "gone.hevc cannot be read");
    refused({chunk("a.mkv", 0, 10, "30", kFfv1)}, 10, "a.mkv cannot be read");
    refused({a, a}, 47, "has 48 frames, not 47");
    // A stream cut off inside a picture is a whole one to this reader: a chunk is checked by its digest before.
    std::ifstream in(a, std::ios::binary);
    const std::string all(std::istreambuf_iterator<char>(in), {});
    std::ofstream(at("tail.hevc"), std::ios::binary) << all.substr(all.find(std::string("\0\0\1", 3), 3000));
    refused({a, at("tail.hevc")}, 47, "tail.hevc cannot be read: it does not open with");
    std::string error;
    std::ofstream(at("ended.hevc"), std::ios::binary) << all << std::string("\0\0\1\x48\1", 5);  // says that the sequence ends
    q.chunks = {at("ended.hevc"), a}, q.frames = 48, q.output = at("ended.mp4");
    EXPECT_TRUE(assemble(q, &error)) << error;
    EXPECT_EQ(frameHashes(q.output).size(), 48u);
    q.output = at("out.mp4");
    std::ofstream(at("s.aac")) << "not a sound";
    q.sound = at("s.aac"), q.soundSamples = 38400;
    refused({a}, 24, "is not AAC in ADTS");
}

// As an M1 Max's chunks and an M4's do: the same stream, but for how many pictures it has a decoder keep.
TEST_F(Assembly, ChunksThatDifferInTheDecodersBufferAloneAreJoined) {
    const std::string few = hevc("vt-360p.hevc");
    std::ifstream in(few, std::ios::binary);
    const std::vector<uint8_t> all(std::istreambuf_iterator<char>(in), {});
    std::vector<uint8_t> more;
    uint32_t stated = 0;
    for (size_t at = hevc::nextUnit(all, 0); at < all.size();) {
        const size_t next = hevc::nextUnit(all, at);
        size_t end = next < all.size() ? next - 3 : all.size();
        while (end > at && all[end - 1] == 0) --end;
        const std::span<const uint8_t> unit(all.data() + at, end - at);
        more.insert(more.end(), {0, 0, 0, 1});
        const uint32_t had = hevc::withPictureBuffer(unit, 11, more);
        if (!had) more.insert(more.end(), unit.begin(), unit.end());
        stated = std::max(stated, had);
        at = next;
    }
    ASSERT_GT(stated, 0u);
    ASSERT_LT(stated, 11u);
    // Cut short anywhere, a set is refused or read to its end.
    for (size_t at = hevc::nextUnit(all, 0), n = 0; n < 2; ++n, at = hevc::nextUnit(all, at))
        for (size_t length = 0; length < 40; ++length) {
            std::vector<uint8_t> out;
            const uint32_t had = hevc::withPictureBuffer(std::span(all).subspan(at, length), 11, out);
            EXPECT_EQ(had == 0, out.empty());
            EXPECT_LE(out.size(), length + 3);
        }
    std::ofstream(at("more.hevc"), std::ios::binary).write(reinterpret_cast<const char*>(more.data()), std::streamsize(more.size()));
    AssemblyRequest q;
    q.rate = {30, 1};
    q.chunks = {few, at("more.hevc"), few};
    q.frames = 36;
    std::vector<std::string> want = frameHashes(few);
    ASSERT_EQ(want.size(), 12u);
    ASSERT_EQ(frameHashes(at("more.hevc")), want);
    std::string error;
    q.output = at("both.mp4");
    ASSERT_TRUE(assemble(q, &error)) << error;
    const std::vector<std::string> got = frameHashes(q.output);
    ASSERT_EQ(got.size(), 36u);
    for (size_t i = 0; i < 36; ++i) EXPECT_EQ(got[i], want[i % 12]) << i;
    // The file states the most, whichever chunk is first.
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-i", q.output, "-map", "0:v:0", "-c",
                                                   "copy", "-frames:v", "1", "-f", "hevc", "-"});
    ASSERT_EQ(r.status, 0) << r.err;
    const std::span<const uint8_t> out(reinterpret_cast<const uint8_t*>(r.out.data()), r.out.size());
    std::vector<uint8_t> ignored;
    uint32_t most = 0;
    for (size_t at = hevc::nextUnit(out, 0); at < out.size(); at = hevc::nextUnit(out, at))
        most = std::max(most, hevc::withPictureBuffer(out.subspan(at), 1, ignored));
    EXPECT_EQ(most, 11u);
}

// A decoded sound is the same one to the mix.
TEST_F(Assembly, ADecodedSoundIsReadInPlace) {
    const std::string take = click("one.wav", 24000, 0.4, 5000);
    std::string error;
    ASSERT_TRUE(decodeSound(take, at("decoded.wav"), &error)) << error;
    Mix a, b;
    ASSERT_TRUE(mix({stem(take, kS / 3)}, kS, {}, &a, &error)) << error;
    ASSERT_TRUE(mix({stem(at("decoded.wav"), kS / 3)}, kS, {}, &b, &error, at("no ffmpeg"))) << error;
    EXPECT_EQ(a.samples, b.samples);
    EXPECT_FALSE(decodeSound(at("gone.wav"), at("x.wav"), &error));
}

// A stem that is there twice reads its file once, and its loudness goes straight from one level to the next.
TEST_F(Assembly, AStemFollowsItsLevels) {
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                   "aevalsrc=0.5:s=48000:d=2", "-c:a", "pcm_f32le", at("dc.wav")});
    ASSERT_EQ(r.status, 0) << r.err;
    Stem s = stem(at("dc.wav"), 0), again = stem(at("dc.wav"), 2 * kS);
    s.levels = {{kS / 2, 1}, {kS, 0.25}, {3 * kS / 2, 0.25}};
    s.effect = again.effect = true;  // at the gain they have
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({s, again}, 4 * kS, {}, &m, &error)) << error;
    const auto near = [&](double seconds, double want) { EXPECT_NEAR(m.samples[size_t(seconds * 48000)], 0.5 * want, 2e-3) << seconds; };
    again.passage = {{0, 0}, {kS, 1}}, again.levels = {{0, 0.5}};
    Mix rising;
    ASSERT_TRUE(mix({again}, 4 * kS, {}, &rising, &error)) << error;
    EXPECT_NEAR(rising.samples[size_t(2.5 * 48000)], 0.5 * 0.25, 2e-3);
    EXPECT_NEAR(rising.samples[size_t(3.5 * 48000)], 0.5 * 0.5, 2e-3);
    near(0.2, 1), near(0.5, 1), near(0.75, 0.625), near(1, 0.25), near(1.25, 0.25), near(1.9, 0.25), near(2.5, 1);

    // In decibels it goes straight in them, however short the way: out of silence in the time of a frame.
    Stem steep = stem(at("dc.wav"), 0);
    steep.effect = true, steep.decibels = {{kS / 2, -100}, {kS / 2 + kS / 60, -6}, {kS, -6}, {3 * kS / 2, -26}};
    ASSERT_TRUE(mix({steep}, 2 * kS, {}, &m, &error)) << error;
    for (size_t k = 0; k <= 24000; ++k) ASSERT_EQ(m.samples[k], 0) << k;
    for (size_t k = 24001; k < 96000; ++k) {
        const double db = k < 24800 ? -100 + 94 * double(k - 24000) / 800 : k < 48000 ? -6 : std::max(-26., -6 - 20 * double(k - 48000) / 24000);
        ASSERT_NEAR(m.samples[k] / (0.5 * std::pow(10, db / 20)), 1, 1e-4) << k;
    }
}

// Every moment of a stem goes to its own nearest sample: what ends where another begins leaves no gap and no overlap, between
// samples too. One that begins further up its rise is the end of the whole one.
TEST_F(Assembly, AStemsMomentsAreItsOwn) {
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                   "aevalsrc=0.5:s=48000:d=2", "-c:a", "pcm_f32le", at("dc.wav")});
    ASSERT_EQ(r.status, 0) << r.err;
    constexpr int64_t kSample = kS / 48000;
    Stem one = stem(at("dc.wav"), kSample * 2 / 5), two = stem(at("dc.wav"), 1000 * kSample + kSample * 4 / 5);
    one.effect = two.effect = true, one.duration = two.start - one.start;
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({one, two}, kS, {}, &m, &error)) << error;
    for (size_t k = 0; k < 48000; ++k) ASSERT_EQ(m.samples[k], 0.5f) << k;

    Stem whole = stem(at("dc.wav"), 0);
    whole.effect = true, whole.fadeIn = kS, whole.decibels = {{kS / 4, 0}, {kS / 2, -20}};
    ASSERT_TRUE(mix({whole}, 2 * kS, {}, &m, &error)) << error;
    Stem rest = whole;
    rest.start = rest.from = rest.risen = 3 * kS / 8, rest.decibels = {{-kS / 8, 0}, {kS / 8, -20}};
    Mix late;
    ASSERT_TRUE(mix({rest}, 2 * kS, {}, &late, &error)) << error;
    for (size_t k = 18000; k < 96000; ++k) ASSERT_EQ(m.samples[k], late.samples[k]) << k;
}

// A file that goes round: its last sample is followed by its first, or each round crosses the one before at equal power.
TEST_F(Assembly, AStemGoesRound) {
    constexpr int64_t kHeld = 4800;  // a tenth of a second
    const auto made = [&](const char* name, const std::string& form) {
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                       "aevalsrc=" + form + ":s=48000:d=0.1", "-c:a", "pcm_f32le", at(name)});
        EXPECT_EQ(r.status, 0) << r.err;
        return at(name);
    };
    Stem ramp = stem(made("ramp.wav", "n/9600"), kS);
    ramp.loops = ramp.effect = true, ramp.duration = kS / 4, ramp.from = 7 * kS / 100;
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({ramp}, 2 * kS, {}, &m, &error)) << error;
    EXPECT_EQ(m.played[0], 0.25);
    for (const int64_t k : {0, 1, 1439, 1440, 6239, 6240, 11999}) EXPECT_NEAR(m.samples[size_t(48000 + k)], double((3360 + k) % kHeld) / 9600, 1e-5) << k;
    EXPECT_EQ(m.samples[47999], 0);
    EXPECT_EQ(m.samples[60000], 0) << "it is over where it is said to be";
    // Begun later in its file by a whole number of rounds it is the same: an effect whose start lies before the film.
    Mix later;
    ramp.from += 3 * kS / 10;
    ASSERT_TRUE(mix({ramp}, 2 * kS, {}, &later, &error)) << error;
    EXPECT_EQ(m.samples, later.samples);

    // Crossing by a fifth: no step, and of two that have nothing in common the power stays.
    Stem noise = stem(made("noise.wav", "0.5*(random(0)-0.5)"), 0);
    noise.loops = noise.effect = true, noise.duration = 2 * kS, noise.overlap = kS / 50;
    ASSERT_TRUE(mix({noise}, 2 * kS, {}, &m, &error)) << error;
    double inside = 0, across = 0;
    int64_t n = 0, x = 0;
    for (int64_t k = 3840; k < 96000; ++k) {
        const double p = double(m.samples[size_t(k)]) * m.samples[size_t(k)];
        if (k % 3840 < 960) across += p, ++x;
        else inside += p, ++n;
    }
    EXPECT_NEAR(across / double(x), inside / double(n), 0.15 * inside / double(n));
    Stem flat = stem(made("flat.wav", "0.25"), 0);
    flat.loops = flat.effect = true, flat.duration = kS, flat.overlap = kS / 50;
    ASSERT_TRUE(mix({flat}, kS, {}, &m, &error)) << error;
    EXPECT_NEAR(m.samples[100], 0.25, 1e-6) << "the first round has none before it";
    EXPECT_NEAR(m.samples[3840 + 480], 0.25 * std::sqrt(2), 1e-3) << "alike, the two add up in the middle of a crossing";
    for (size_t k = 1; k < 48000; ++k) ASSERT_LT(std::fabs(m.samples[k] - m.samples[k - 1]), 1e-3) << k;

    flat.overlap = kS / 10;
    EXPECT_FALSE(mix({flat}, kS, {}, &m, &error));
    EXPECT_NE(error.find("more than half"), std::string::npos) << error;
}

// Music stays under speech by what is asked, measured on what comes out; and what is under it already is the same to the sample.
TEST_F(Assembly, MusicMakesWayForSpeech) {
    const auto noise = [&](const char* name, const char* seed, const char* loud, const char* seconds) {
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                       std::string("anoisesrc=c=pink:r=48000:seed=") + seed + ":a=" + loud + ":d=" + seconds,
                                                       "-c:a", "pcm_f32le", at(name)});
        EXPECT_EQ(r.status, 0) << r.err;
        return at(name);
    };
    Stem voice = stem(noise("voice.wav", "1", "0.2", "3"), 3 * kS), music = stem(noise("music.wav", "2", "0.3", "10"), 0);
    voice.leads = true, music.under = 12;
    const MixOptions quiet{.loudness = -40};  // the limiter has nothing to do
    Mix with, voiceAlone, before;
    std::string error;
    const auto alone = [&](const Mix& m) {  // the music as it comes out, at the level it went in with
        std::vector<float> s(m.samples.size());
        for (size_t k = 0; k < s.size(); ++k)
            s[k] = float(m.samples[k] / std::pow(10, m.gainDb / 20) - voiceAlone.samples[k] / std::pow(10, voiceAlone.gainDb / 20));
        return s;
    };
    const auto over = [&](std::span<const float> s, size_t first, size_t end) { return measure(s.subspan(first * 48000, (end - first) * 48000), 1).integrated; };
    ASSERT_TRUE(mix({voice}, 10 * kS, quiet, &voiceAlone, &error)) << error;
    ASSERT_TRUE(mix({voice, music}, 10 * kS, quiet, &with, &error)) << error;
    music.under = -1;
    ASSERT_TRUE(mix({voice, music}, 10 * kS, quiet, &before, &error)) << error;
    ASSERT_EQ(with.lowered.size(), 1u);
    const Mix::Lowered& l = with.lowered[0];
    EXPECT_EQ(l.stem, 1u);
    EXPECT_NEAR(l.from, 3, 1e-9);
    EXPECT_NEAR(l.to, 6, 0.11);
    EXPECT_NEAR(l.by, 12 - (l.front - l.behind), 0.6) << "noise has no loud moments";
    const std::vector<float> now = alone(with), was = alone(before);
    EXPECT_NEAR(over(was, 3, 6), l.behind, 0.1);
    EXPECT_NEAR(over(voiceAlone.samples, 3, 6) - voiceAlone.gainDb, l.front, 0.1);
    EXPECT_LE(over(now, 3, 6), l.front - 12 + 0.1);
    EXPECT_GE(over(now, 3, 6), l.front - 12 - 0.7);
    EXPECT_NEAR(over(now, 0, 2), over(was, 0, 2), 0.01);
    EXPECT_NEAR(over(now, 8, 10), over(was, 8, 10), 0.01);

    music.gainDb = l.front - l.behind - 13;
    Mix set, same;
    ASSERT_TRUE(mix({voice, music}, 10 * kS, quiet, &set, &error)) << error;
    music.under = 12;
    ASSERT_TRUE(mix({voice, music}, 10 * kS, quiet, &same, &error)) << error;
    EXPECT_TRUE(same.lowered.empty());
    EXPECT_EQ(set.samples, same.samples);

    // Two pieces at once are one group: together they are under it, and neither moves against the other.
    Stem other = stem(noise("other.wav", "3", "0.3", "10"), 0);
    other.under = 12, music.gainDb = 0;
    Mix both;
    ASSERT_TRUE(mix({voice, music, other}, 10 * kS, quiet, &both, &error)) << error;
    ASSERT_EQ(both.lowered.size(), 2u);
    EXPECT_EQ(both.lowered[0].by, both.lowered[1].by);
    EXPECT_NEAR(both.lowered[0].by, l.by + 3, 0.5);
}

// Of two pieces one after the other under one voice, each is told by how much it went down itself.
TEST_F(Assembly, EachPieceIsToldItsOwn) {
    const auto noise = [&](const char* name, const char* seed, const char* loud, const char* seconds) {
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                       std::string("anoisesrc=c=pink:r=48000:seed=") + seed + ":a=" + loud + ":d=" + seconds,
                                                       "-c:a", "pcm_f32le", at(name)});
        EXPECT_EQ(r.status, 0) << r.err;
        return at(name);
    };
    Stem voice = stem(noise("voice.wav", "1", "0.2", "16"), 3 * kS), one = stem(noise("one.wav", "2", "0.1", "13"), 0),
         two = stem(noise("two.wav", "3", "0.316", "3"), 16 * kS);
    voice.leads = true, one.under = two.under = 12;
    const MixOptions quiet{.loudness = -40};
    Mix m, alone;
    std::string error;
    ASSERT_TRUE(mix({voice}, 20 * kS, quiet, &alone, &error)) << error;
    ASSERT_TRUE(mix({voice, one, two}, 20 * kS, quiet, &m, &error)) << error;
    ASSERT_EQ(m.lowered.size(), 2u);
    EXPECT_GT(m.lowered[1].by, m.lowered[0].by + 1);
    const auto rawOf = [](const Mix& x, size_t k) { return double(x.samples[k]) / std::pow(10, x.gainDb / 20); };
    Mix before;
    one.under = two.under = -1;
    ASSERT_TRUE(mix({voice, one, two}, 20 * kS, quiet, &before, &error)) << error;
    for (const Mix::Lowered& l : m.lowered) {
        double most = 0;
        for (size_t k = size_t(l.from * 48000); k < size_t(l.to * 48000); ++k)
            if (const double was = rawOf(before, k) - rawOf(alone, k); std::fabs(was) > 0.02) most = std::max(most, -20 * std::log10((rawOf(m, k) - rawOf(alone, k)) / was));
        EXPECT_NEAR(l.by, most, 0.05) << l.stem;
    }
}

TEST_F(Assembly, TheMixIsTheSumAtOneGain) {
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                   "sine=f=440:r=48000:d=2", "-ac", "2", "-c:a", "pcm_f32le", at("t.wav")});
    ASSERT_EQ(r.status, 0) << r.err;
    Mix one, two, faded;
    std::string error;
    const Stem a = stem(at("t.wav"), 0);
    Stem b = stem(at("t.wav"), kS);
    b.duration = kS / 2;
    b.gainDb = -6;
    Stem c = b;
    c.fadeIn = c.fadeOut = kS / 10;
    ASSERT_TRUE(mix({a}, 3 * kS, {}, &one, &error)) << error;
    ASSERT_TRUE(mix({a, b}, 3 * kS, {}, &two, &error)) << error;
    EXPECT_EQ(two.channels, 2u);
    EXPECT_NEAR(one.loudness, -14, 0.1);
    EXPECT_NEAR(two.loudness, -14, 0.1);
    // Alone, the first take is the same samples but for the gain.
    const double ratio = std::pow(10, (two.gainDb - one.gainDb) / 20);
    for (size_t i : {1000u, 20001u, 95000u}) EXPECT_NEAR(two.samples[i], one.samples[i] * ratio, 1e-4) << i;
    EXPECT_EQ(two.samples[size_t(2.6 * 48000) * 2], 0) << "nothing after both end";
    ASSERT_TRUE(mix({c}, 3 * kS, {}, &faded, &error)) << error;
    double early = 0, middle = 0;
    for (size_t i = 0; i < 480; ++i) {
        early = std::max(early, double(std::fabs(faded.samples[(48000 + i) * 2])));
        middle = std::max(middle, double(std::fabs(faded.samples[(60000 + i) * 2])));
    }
    EXPECT_LT(early, middle * 0.12);
}

// Whether the mix stays under its ceiling with them (a tick) or the limiter works (a crash).
TEST_F(Assembly, AnEffectLeavesTheRestAtItsLevel) {
    const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i",
                                                   "sine=f=440:r=48000:d=2", "-c:a", "pcm_f32le", at("t.wav")});
    ASSERT_EQ(r.status, 0) << r.err;
    const Stem voice = stem(at("t.wav"), 0);
    Mix alone;
    std::string error;
    ASSERT_TRUE(mix({voice}, 3 * kS, {}, &alone, &error)) << error;
    for (const double gain : {-20.0, 12.0}) {
        Stem hit = stem(click("one.wav", 48000, 0.4, 0), kS);
        hit.effect = true;
        hit.gainDb = gain;
        Mix both;
        ASSERT_TRUE(mix({voice, hit}, 3 * kS, {}, &both, &error)) << error;
        EXPECT_EQ(both.gainDb, alone.gainDb);
        EXPECT_EQ(both.loudnessIn, alone.loudnessIn);
        EXPECT_GT(both.samples[48000] - alone.samples[48000], 0.02);
        for (size_t i : {1000u, 20001u, 95000u}) EXPECT_EQ(both.samples[i], alone.samples[i]) << i;
        for (const float x : both.samples) ASSERT_LE(std::fabs(x), std::pow(10, -1 / 20.0) + 1e-3);
        EXPECT_EQ(both.limitedDb < -1, gain > 0);
        // Alone it is heard as its file is.
        ASSERT_TRUE(mix({hit}, 3 * kS, {}, &both, &error)) << error;
        EXPECT_EQ(both.gainDb, 0);
        if (gain < 0) EXPECT_NEAR(both.samples[48000], 16000 / 32768.0 / 10, 1e-6);
    }
}

TEST_F(Assembly, SilenceIsNotRaised) {
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({}, kS, {}, &m, &error)) << error;
    EXPECT_EQ(m.frames(), 48000u);
    EXPECT_EQ(m.gainDb, 0);
    EXPECT_EQ(m.samples, Samples(48000, 0.0f));
}

TEST_F(Assembly, AMixTooShortToMeasureIsStillHeldUnderTheCeiling) {
    Stem s = stem(click("one.wav", 48000, 0.3), kS / 10);
    s.gainDb = 20;
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({s}, 3 * kS / 10, {}, &m, &error)) << error;
    EXPECT_LT(m.loudness, -1e8);
    EXPECT_EQ(loudest(m.samples, 0, m.frames()), 4800u);
    EXPECT_NEAR(m.samples[4800], std::pow(10, -1 / 20.0), 0.01);
}

// A chunk whose own clock is another: the file's is the request's, its end included.
TEST_F(Assembly, TheRateIsTheRequestsWhateverTheChunksSay) {
    for (const char* ext : {".mp4", ".mkv"}) {
        AssemblyRequest q;
        const bool mkv = std::string(ext) == ".mkv";
        q.chunks = mkv ? std::vector{chunk("a.mkv", 0, 11, "30", kFfv1)} : hevc("vt-360p.hevc", 1);
        q.frames = mkv ? 11 : 12;
        q.rate = {60, 1};
        q.output = at(std::string("out") + ext);
        std::string error;
        EXPECT_TRUE(assemble(q, &error)) << error;
    }
}

TEST_F(Assembly, RefusalsNameTheirCauseAndLeaveTheOldFile) {
    std::ofstream(at("out.mkv")) << "the old video";
    AssemblyRequest q;
    q.rate = {30, 1};
    q.output = at("out.mkv");
    std::string error;
    const auto refused = [&](const std::string& why) {
        error.clear();
        EXPECT_FALSE(assemble(q, &error));
        EXPECT_NE(error.find(why), std::string::npos) << error;
        std::ifstream f(at("out.mkv"));
        std::string s;
        std::getline(f, s);
        EXPECT_EQ(s, "the old video");
        EXPECT_EQ(filesLeft(), 0u);
    };
    refused("no chunk");
    const std::string a = chunk("a.mkv", 0, 10, "30", kFfv1);
    q.chunks = {a, chunk("b.mkv", 10, 10, "30", kFfv1, "80x48")};
    q.frames = 20;
    refused("b.mkv was encoded with other parameters");
    q.chunks = {a, at("gone.mkv")};
    refused("gone.mkv cannot be read");
    q.chunks = {a, a};
    q.frames = 21;
    refused("has 20 frames, not 21");
    Mix m;
    EXPECT_FALSE(mix({{.file = at("gone.wav"), .name = "narration \"intro\""}}, kS, {}, &m, &error));
    EXPECT_NE(error.find("narration \"intro\""), std::string::npos) << error;
    EXPECT_FALSE(mix({stem(a, 0)}, kS, {}, &m, &error)) << "a file with no sound";
}

// Matroska rounds a packet's time and its length to a millisecond each, so the end of a sound may read a whole one off.
TEST_F(Assembly, ALosslessVideoOfAnyLengthHasItsSound) {
    const std::string take = click("take.wav", 48000, 8);
    for (const int frames : {30, 60, 90, 120, 150, 151, 157, 211, 240}) {
        Mix m;
        std::string error;
        ASSERT_TRUE(mix({stem(take, 0)}, frames * kS / 30, {}, &m, &error)) << error;
        AssemblyRequest q;
        q.chunks = {chunk("a.mkv", 0, frames, "30", kFfv1)};
        q.frames = uint64_t(frames);
        q.rate = {30, 1};
        q.sound = at("s.mka");
        q.soundSamples = m.frames();
        ASSERT_TRUE(encodeSound(m, q.sound, &error)) << error;
        q.output = at("out.mkv");
        EXPECT_TRUE(assemble(q, &error)) << frames << " frames: " << error;
    }
}

// 29.97 fps: a frame is 1601.6 samples, so neither a start nor the end falls on one.
TEST_F(Assembly, FramesThatAreNotWholeSamplesRoundOnceEach) {
    const int64_t frame = kS * 1001 / 30000;
    Mix m;
    std::string error;
    ASSERT_TRUE(mix({stem(click("one.wav", 48000, 0.2), 1003 * frame)}, 1024 * frame, {}, &m, &error)) << error;
    EXPECT_EQ(m.frames(), 1640038u);  // 1024 x 1601.6 = 1640038.4
    EXPECT_EQ(loudest(m.samples, 0, m.frames()), 1606405u);  // 1003 x 1601.6 = 1606404.8
    AssemblyRequest q;
    q.chunks = hevc("nvenc-360p.hevc", 43);
    q.frames = 43 * 24;  // eight past the sound's end
    q.rate = {30000, 1001};
    q.sound = at("s.aac");
    q.soundSamples = m.frames();
    ASSERT_TRUE(encodeSound(m, q.sound, &error)) << error;
    q.output = at("out.mp4");
    ASSERT_TRUE(assemble(q, &error)) << error;
    EXPECT_NEAR(double(loudest(sound(q.output), 0, m.frames())), 1606405, 1);
}

// A long track is encoded as pieces and joined (AAC): the joins are neither shifts nor places that sound worse.
TEST_F(Assembly, ALongSoundIsTheSameTrackThroughItsJoins) {
    const auto encode = [&](const Mix& m, const std::string& file) {
        std::string packets, error;
        size_t encodes = 0;
        EXPECT_TRUE(encodeAacTrack(m.samples, m.channels, &packets, &encodes, &error)) << error;
        std::ofstream(file, std::ios::binary) << packets;
        return encodes;
    };
    for (const uint32_t channels : {1u, 2u}) {
        SCOPED_TRACE(channels);
        Mix m;
        m.channels = channels;
        const size_t n = 65 * 48000 + 77;
        m.samples.resize(n * channels, 0.0f);
        uint32_t noise = 1;
        for (size_t i = 0; i < n; ++i) {
            // A chord with a tremolo and some hiss, never silent; a click every half second.
            const double t = double(i) / 48000, a = 0.04 * (1.2 + std::sin(2 * M_PI * 1.7 * t));
            noise = noise * 1664525 + 1013904223;
            const double hiss = (double(noise >> 16) / 32768 - 1) * 0.003, click = i % 24000 == 12000 ? 0.8 : 0;
            m.samples[i * channels] = float(a * std::sin(2 * M_PI * 220 * t) + a * std::sin(2 * M_PI * 1318.5 * t) + hiss + click);
            if (channels == 2) m.samples[i * 2 + 1] = float(a * std::sin(2 * M_PI * 330 * t) - hiss + click);
        }
        EXPECT_EQ(encode(m, at("s.aac")), 13u) << "pieces";
        const std::vector<float> s = track(at("s.aac"));
        ASSERT_GE(s.size(), n);
        // The error against the mix, a sixteenth of a second at a time: near a join (every 234 packets) as elsewhere.
        double join = 0, elsewhere = 0;
        for (size_t b = 0; b < n / 3000; ++b) {
            double e = 0;
            for (size_t i = b * 3000; i < (b + 1) * 3000; ++i) e += std::pow(double(s[i]) - m.samples[i * channels], 2);
            const double t = (double(b) + 0.5) / 16, off = std::fabs(t - 4.992 * std::round(t / 4.992));
            double& worst = off < 1 && t > 2.5 && t < 62.4 ? join : elsewhere;
            worst = std::max(worst, std::sqrt(e / 3000));
        }
        EXPECT_LT(elsewhere, 0.02);
        EXPECT_LT(join, 1.1 * elsewhere);
        for (size_t i = 12000; i < n; i += 24000) EXPECT_EQ(loudest(s, i - 200, i + 200), i);
    }
    // Silence between two lines, longer than what neighbours share: the cut that falls there is where the second begins.
    {
        Mix m;
        const size_t n = 20 * 48000, cut = 2 * 234 * 1024;
        m.samples.resize(n, 0.0f);
        for (size_t i = 0; i < n; ++i)
            if (i < cut - 90000 || i > cut + 90000) m.samples[i] = float(0.2 * std::sin(2 * M_PI * 330 * double(i) / 48000) * std::sin(double(i) / 3000));
        EXPECT_EQ(encode(m, at("lines.aac")), 4u) << "four pieces, all joined";
        const std::vector<float> s = track(at("lines.aac"));
        ASSERT_GE(s.size(), n);
        for (size_t b = 0; b < n / 3000; ++b) {
            double e = 0;
            for (size_t i = b * 3000; i < (b + 1) * 3000; ++i) e += std::pow(double(s[i]) - m.samples[i], 2);
            EXPECT_LT(std::sqrt(e / 3000), 0.01) << b;
        }
    }
    // Two neighbours that never choose the same windows are one piece: here since the encoder that heard the clicks on the
    // left keeps to short windows in the silence after them, and the one that begins there does not.
    {
        Mix m;
        m.channels = 2;
        const size_t n = 25 * 48000, cut = 2 * 234 * 1024;
        m.samples.resize(n * 2, 0.0f);
        for (size_t i = 0; i < n; ++i) {
            const bool click = i > cut - 48000 && i < cut + 48000 && i % 1100 < 4;
            m.samples[i * 2] = click ? 0.7f : 0;
            m.samples[i * 2 + 1] = float(0.2 * std::sin(2 * M_PI * 330 * double(i) / 48000));
        }
        EXPECT_GT(encode(m, at("one.aac")), 5u) << "five pieces, and two of them again as one";
        const std::vector<float> s = track(at("one.aac"));
        ASSERT_GE(s.size(), n);
        double e = 0;
        for (size_t i = cut - 48000; i < cut + 48000; ++i) e += std::pow(double(s[i]) - m.samples[i * 2], 2);
        EXPECT_LT(std::sqrt(e / 96000), 0.02);
    }
}
