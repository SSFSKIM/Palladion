// cpp/media without a GPU: the colour tags in their one place, HEVC framing, the child process.
#include "../src/mux.h"
#include "palladion/media/process.h"
#include "palladion/media/video.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <iterator>

#include <fcntl.h>
#include <unistd.h>

using namespace palladion::media;
namespace ir = palladion::ir;

TEST(Video, FormatsAreValidated) {
    EXPECT_EQ(validate({1920, 1080, {60, 1}}), "");
    EXPECT_EQ(validate({3840, 2160, {30000, 1001}}), "");
    EXPECT_NE(validate({1918, 1080, {60, 1}}), "") << "width not a multiple of 4";
    EXPECT_NE(validate({1920, 1081, {60, 1}}), "") << "odd height";
    EXPECT_NE(validate({1920, 1080, {0, 1}}), "") << "zero rate";
    EXPECT_EQ((Rate{30000, 1001}).str(), "30000/1001");
}

TEST(Video, OutputsBesideSrgbHaveTenBitsAndTheirOwnStreams) {
    for (const auto t : {ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq}) {
        VideoFormat f{1920, 1080, {60, 1}, 8, t};
        EXPECT_NE(validate(f).find(ir::name(t)), std::string::npos) << validate(f);
        f.bits = 10;
        EXPECT_EQ(validate(f), "");
        EXPECT_EQ(outputSettings(f), " " + std::string(ir::name(t)));
    }
    EXPECT_EQ(outputSettings({1920, 1080, {60, 1}, 10}), "") << "sRGB's chunks keep their keys";
}

// The convention, stated once: whoever changes it changes this test with it.
TEST(Video, TagsAreBt709LimitedWithTheSrgbTransfer) {
    EXPECT_EQ(videoTags(ir::OutputTransform::Srgb).primaries, 1);
    EXPECT_EQ(videoTags(ir::OutputTransform::Srgb).matrix, 1);
    EXPECT_EQ(videoTags(ir::OutputTransform::Srgb).transfer, 13);
    EXPECT_FALSE(videoTags(ir::OutputTransform::Srgb).fullRange);
    EXPECT_EQ(videoTags(ir::OutputTransform::Srgb).chromaLocation, 1) << "the conversion's 2x2 box sites chroma at the centre";
    const std::vector<std::string> want = {"-color_primaries", "bt709",  "-color_trc",   "iec61966-2-1",
                                           "-colorspace",      "bt709",  "-color_range", "tv",
                                           "-chroma_sample_location", "center"};
    EXPECT_EQ(ffmpegTagArgs(videoTags(ir::OutputTransform::Srgb)), want);
    EXPECT_EQ(hevcMetadataFilter(videoTags(ir::OutputTransform::Srgb)),
              "hevc_metadata=colour_primaries=1:transfer_characteristics=13:matrix_coefficients=1:video_full_range_flag=0"
              ":chroma_sample_loc_type=1");
    // Of 10 bits every output but PQ has chroma where a player looks for it that reads no tag.
    for (const auto t : {ir::OutputTransform::Srgb, ir::OutputTransform::Rec709, ir::OutputTransform::DisplayP3, ir::OutputTransform::Pq}) {
        ColourTags want10 = videoTags(t);
        if (t != ir::OutputTransform::Pq) want10.chromaLocation = 0, want10.chromaLocationName = "left";
        EXPECT_EQ(ffmpegTagArgs(videoTags(t, 10)), ffmpegTagArgs(want10));
        EXPECT_EQ(hevcMetadataFilter(videoTags(t, 10)), hevcMetadataFilter(want10));
        EXPECT_EQ(videoTags(t, 8).chromaLocation, videoTags(t).chromaLocation);
    }
}

TEST(Bitstream, LengthPrefixedUnitsBecomeAnnexB) {
    const uint8_t in[] = {0, 0, 0, 2, 0x40, 0x01, 0, 0, 0, 3, 0x26, 0x01, 0xAF};
    std::vector<uint8_t> out;
    ASSERT_TRUE(appendAnnexB(out, in, sizeof in, 4));
    const std::vector<uint8_t> want = {0, 0, 0, 1, 0x40, 0x01, 0, 0, 0, 1, 0x26, 0x01, 0xAF};
    EXPECT_EQ(out, want);
    out.clear();
    const uint8_t two[] = {0, 1, 0x42};
    ASSERT_TRUE(appendAnnexB(out, two, sizeof two, 2));
    EXPECT_EQ(out, (std::vector<uint8_t>{0, 0, 0, 1, 0x42}));
    const uint8_t cut[] = {0, 0, 0, 9, 1, 2};
    EXPECT_FALSE(appendAnnexB(out, cut, sizeof cut, 4)) << "a length past the end";
}

TEST(ChildProcess, BytesReachTheChildInOrder) {
    const std::string path = ::testing::TempDir() + "pld_media_child.bin";
    std::string error;
    auto c = ChildProcess::start("sh", {"-c", "cat > \"$0\"", path}, &error);
    ASSERT_TRUE(c) << error;
    std::vector<uint8_t> all;
    for (int i = 0; i < 64; ++i) {
        std::vector<uint8_t> chunk(100000, uint8_t(i));
        all.insert(all.end(), chunk.begin(), chunk.end());
        ASSERT_TRUE(c->write(std::move(chunk)));
    }
    EXPECT_TRUE(c->close()) << c->diagnostics();
    std::ifstream f(path, std::ios::binary);
    const std::vector<uint8_t> got((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    EXPECT_EQ(got, all);
    std::remove(path.c_str());
}

// A child that stops reading ends its stream, not this process (no SIGPIPE), and says why.
TEST(ChildProcess, AChildThatExitsEarlyIsReported) {
    std::string error;
    auto c = ChildProcess::start("sh", {"-c", "echo refused >&2; exit 3"}, &error);
    ASSERT_TRUE(c) << error;
    bool accepted = true;
    for (int i = 0; i < 200 && accepted; ++i) accepted = c->write(std::vector<uint8_t>(1 << 16, 7));
    EXPECT_FALSE(c->close());
    EXPECT_NE(c->diagnostics().find("exited with status 3"), std::string::npos) << c->diagnostics();
    EXPECT_NE(c->diagnostics().find("refused"), std::string::npos) << c->diagnostics();
}

TEST(ChildProcess, AMissingBinaryIsAnError) {
    std::string error;
    EXPECT_FALSE(ChildProcess::start("pld-no-such-binary", {}, &error));
    EXPECT_NE(error.find("pld-no-such-binary"), std::string::npos);
}

TEST(Run, CapturesOutputAndStatus) {
    const RunResult r = run("sh", {"-c", "printf out; printf err >&2; exit 4"});
    EXPECT_EQ(r.status, 4);
    EXPECT_EQ(r.out, "out");
    EXPECT_EQ(r.err, "err");
}

// With this process's standard streams closed, a new pipe takes their numbers; the child still gets the right ends,
// and no other descriptor of ours.
TEST(Run, WorksWithTheStandardStreamsClosed) {
    const char* script = "printf out; printf err >&2; ls /dev/fd | wc -l | tr -d ' ' >&2";
    const RunResult open = run("sh", {"-c", script});  // what the child sees with nothing to leak
    ASSERT_EQ(open.status, 0) << open.err;
    std::fflush(nullptr);
    int saved[3];
    for (int fd = 0; fd < 3; ++fd) saved[fd] = fcntl(fd, F_DUPFD_CLOEXEC, 10);
    for (int fd = 0; fd < 3; ++fd) close(fd);
    const RunResult r = run("sh", {"-c", script});
    for (int fd = 0; fd < 3; ++fd) {
        dup2(saved[fd], fd);
        close(saved[fd]);
    }
    EXPECT_EQ(r.status, 0) << r.err;
    EXPECT_EQ(r.out, "out");
    EXPECT_EQ(r.err, open.err) << "err, then how many descriptors the child holds: the same as with the streams open";
}
