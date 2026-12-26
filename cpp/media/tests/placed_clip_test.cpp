// A package's generated clips, placed (C7 D10): the frames they show, the identity of each picture, the file held to the
// package's word, and the match at the ends.
#include "palladion/media/placed_clip.h"

#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <memory>

#include <stdlib.h>

#include "palladion/ir/schema.h"

using namespace palladion::media;
namespace S = palladion::schema;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kNone = 0xFFFFFFFFu;

std::unique_ptr<S::ClipFileT> file(uint32_t blob, int64_t frames, int64_t rate) {
    auto f = std::make_unique<S::ClipFileT>();
    f->blob = blob, f->frames = frames, f->rate = std::make_unique<S::Rational>(rate, 1);
    f->width = 34, f->height = 18, f->primaries = 1, f->transfer = 13, f->matrix = 6;
    return f;
}

// Blobs 0, 1, 2 are named by 32 bytes of 10, 11, 12; the video is at 60 fps.
struct Package {
    S::ScenePackageT p;
    flatbuffers::FlatBufferBuilder b;
    Package() {
        p.frame_rate = std::make_unique<S::Rational>(60, 1);
        p.composition = std::make_unique<S::CompositionT>();
        p.baked = std::make_unique<S::BakedT>();
        for (uint8_t i = 0; i < 3; ++i) {
            std::array<uint8_t, 32> bytes;
            bytes.fill(uint8_t(0x10 + i));
            auto blob = std::make_unique<S::BlobT>();
            blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const uint8_t, 32>(bytes));
            p.blobs.push_back(std::move(blob));
        }
    }
    S::GeneratedClipT& clip(int64_t start, int64_t end) {
        auto c = std::make_unique<S::GeneratedClipT>();
        c->key = "gen/clip";
        c->interval = uint32_t(p.baked->solved.size());
        p.baked->solved.emplace_back(start, end);
        p.composition->generated.push_back(std::move(c));
        return *p.composition->generated.back();
    }
    std::vector<PlacedClip> placed() {
        b.Clear();
        b.Finish(S::ScenePackage::Pack(b, &p));
        return placedClips(*flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer()));
    }
};

}  // namespace

TEST(PlacedClip, AClipShowsItsFramesInItsSlot) {
    Package p;
    p.clip(40, 340).file = file(0, 150, 30);
    p.clip(0, 60);  // unbound
    std::vector<PlacedClip> c = p.placed();
    ASSERT_EQ(c.size(), 1u);
    EXPECT_EQ(c[0].key, "gen/clip");
    EXPECT_EQ(c[0].sourceAt(39), std::nullopt);
    EXPECT_EQ(c[0].sourceAt(40), 0);
    EXPECT_EQ(c[0].sourceAt(41), 0);
    EXPECT_EQ(c[0].sourceAt(339), 149);
    EXPECT_EQ(c[0].sourceAt(340), std::nullopt);
    EXPECT_EQ(c[0].blob.substr(0, 4), "1010");
    // At twice the rate each output frame has its own.
    p.p.composition->generated[0]->interpolated = file(1, 300, 60);
    c = p.placed();
    EXPECT_EQ(c[0].blob.substr(0, 4), "1111");
    EXPECT_EQ(c[0].sourceAt(41), 1);
    EXPECT_EQ(c[0].sourceAt(339), 299);
}

TEST(PlacedClip, AClipPinnedAtBothEndsEndsOnItsLastFrame) {
    Package p;
    S::GeneratedClipT& c = p.clip(0, 290);
    c.file = file(0, 150, 30);
    EXPECT_EQ(p.placed()[0].sourceAt(289), 144);
    c.first = 1;
    EXPECT_EQ(p.placed()[0].sourceAt(289), 144);
    c.last = 2;
    EXPECT_EQ(p.placed()[0].sourceAt(289), 149);
}

TEST(PlacedClip, APictureIsNamedByWhatItDependsOn) {
    Package p;
    S::GeneratedClipT& c = p.clip(0, 300);
    c.file = file(0, 150, 30);
    const PlacedClip base = p.placed()[0];
    EXPECT_EQ(base.picture(3), p.placed()[0].picture(3));
    std::vector<palladion::ir::Hash> all = {base.picture(3), base.picture(4)};
    c.file->matrix = 1, all.push_back(p.placed()[0].picture(3)), c.file->matrix = 6;
    c.file->full_range = true, all.push_back(p.placed()[0].picture(3)), c.file->full_range = false;
    c.file->blob = 1, all.push_back(p.placed()[0].picture(3)), c.file->blob = 0;
    c.first = 2, all.push_back(p.placed()[0].picture(3)), c.first = kNone;
    c.last = 2, all.push_back(p.placed()[0].picture(3)), c.last = kNone;
    for (size_t i = 0; i < all.size(); ++i)
        for (size_t j = 0; j < i; ++j) EXPECT_NE(all[i], all[j]) << i << " " << j;
    // Where it stands is no part of what it shows.
    p.p.baked->solved[0] = {70, 370};
    EXPECT_EQ(p.placed()[0].picture(3), base.picture(3));
}

TEST(PlacedClip, TheFileIsThePackagesAndItsEndsMeetTheirPictures) {
    std::string name = ::testing::TempDir() + "pld_placed_XXXXXX", error;
    ASSERT_NE(::mkdtemp(name.data()), nullptr);
    const fs::path blobs = name;
    PlacedClip c;
    c.key = "gen/clip", c.blob = std::string(64, 'a'), c.opening = std::string(64, 'b');
    c.timing = {150, {30, 1}, 300, {60, 1}, false};
    c.width = 34, c.height = 18;
    fs::create_directories(blobs / "sha256/aa"), fs::create_directories(blobs / "sha256/bb");
    fs::copy_file(PLD_MEDIA_TEST_DATA "/clip.mp4", blobs / "sha256/aa" / c.blob);
    std::optional<ClipFile> f = openClip(c, blobs, &error);
    ASSERT_TRUE(f) << error;

    // The picture the first frame was made from: a little lighter than the clip came back, and twice its size.
    ClipFrame frame;
    ASSERT_TRUE(ClipCursor(*f).read(0, &frame, &error)) << error;
    const std::vector<float> have = toRgb(frame.planes, c.colour);
    const RunResult r = run(pinnedTool("ffmpeg"),
                            {"-hide_banner", "-loglevel", "error", "-i", PLD_MEDIA_TEST_DATA "/clip.mp4", "-vf",
                             "scale=68:36:flags=neighbor:in_color_matrix=bt601,format=gbrp,lutrgb=r=val+8:g=val+8:b=val+8,format=rgb24",
                             "-frames:v", "1", "-f", "image2", "-c:v", "png", (blobs / "sha256/bb" / c.opening).string()});
    ASSERT_EQ(r.status, 0) << r.err;
    const std::optional<ColourMatch> m = colourMatch(c, *f, blobs, &error);
    ASSERT_TRUE(m) << error;
    const std::vector<float> met = toRgb(frame.planes, c.colour, *m);
    const size_t inside = (9 * 34 + 25) * 3;  // well within the right half
    for (size_t i = inside; i < inside + 3; ++i) EXPECT_NEAR(met[i], std::min(1.0f, have[i] + 8 / 255.0f), 2 / 255.0f);

    c.opening.clear();
    EXPECT_EQ(colourMatch(c, *f, blobs, &error), kNoMatch);
    c.timing.frames = 151;
    EXPECT_FALSE(openClip(c, blobs, &error));
    EXPECT_NE(error.find("holds 150 frames of 34x18 at 30/1, and the package says 151"), std::string::npos) << error;
    c.colour.transfer = 17;
    EXPECT_FALSE(openClip(c, blobs, &error));
    EXPECT_NE(error.find("transfer characteristics 17"), std::string::npos) << error;
    c.colour.transfer = 13, c.blob = std::string(64, 'c');
    EXPECT_FALSE(openClip(c, blobs, &error));
    if (!HasFailure()) fs::remove_all(blobs);
}
