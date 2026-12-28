// A package's videos as pictures (C7 D20): each by its name, whatever order and however many threads ask.
#include "palladion/media/footage.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <functional>
#include <set>
#include <thread>

#include <stdlib.h>

#include "palladion/ir/footage.h"
#include "palladion/ir/schema.h"
#include "palladion/media/clip.h"
#include "palladion/media/conform.h"

using namespace palladion;
using namespace palladion::media;
namespace S = palladion::schema;
namespace fs = std::filesystem;

namespace {

// A package that shows clip.mp4 (150 frames of 34x18 at 30/1) as a file of the author's, and its store.
struct Shown {
    fs::path blobs;
    flatbuffers::FlatBufferBuilder b;
    const S::ScenePackage* package = nullptr;
    ir::FootageClip clip;
    explicit Shown(int64_t frames = 150, const fs::path& file = PLD_MEDIA_TEST_DATA "/clip.mp4", uint8_t turned = 0, bool uneven = false, const std::function<void(S::ClipFileT&)>& also = {}, const fs::path& matte = {}) {
        std::string name = ::testing::TempDir() + "pld_footage_XXXXXX";
        EXPECT_NE(::mkdtemp(name.data()), nullptr);
        blobs = name;
        S::ScenePackageT p;
        p.frame_rate = std::make_unique<S::Rational>(60, 1);
        std::array<uint8_t, 32> bytes;
        for (const uint8_t each : {0xaa, 0xbb}) {
            bytes.fill(each);
            auto blob = std::make_unique<S::BlobT>();
            blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const uint8_t, 32>(bytes));
            blob->role = "footage";
            p.blobs.push_back(std::move(blob));
        }
        p.composition = std::make_unique<S::CompositionT>();
        S::FootageT f;
        f.file = std::make_unique<S::ClipFileT>();
        f.file->frames = frames, f.file->rate = std::make_unique<S::Rational>(30, 1);
        f.file->width = 34, f.file->height = 18, f.file->primaries = 1, f.file->transfer = 13, f.file->matrix = 6;
        f.file->turned = turned, f.file->uneven = uneven;
        if (also) also(*f.file);
        auto n = std::make_unique<S::NodeT>();
        n->kind.Set(std::move(f));
        p.composition->nodes.push_back(std::move(n));
        b.Finish(S::ScenePackage::Pack(b, &p));
        package = flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer());
        clip = *ir::footage_of(*package, *package->composition()->nodes()->Get(0)->kind_as_Footage());
        fs::create_directories(blobs / "sha256/aa");
        fs::copy_file(file, blobs / "sha256/aa" / std::string(64, 'a'));
        fs::create_directories(blobs / "sha256/bb");
        if (!matte.empty()) fs::copy_file(matte, blobs / "sha256/bb" / std::string(64, 'b'));
    }
    ~Shown() { fs::remove_all(blobs); }
};

TEST(Footage, ANameSaysItsFrame) {
    Shown s;
    for (const int64_t n : {0, 1, 7, 149}) EXPECT_EQ(s.clip.frame_of(s.clip.picture(n)), n);
    EXPECT_FALSE(s.clip.frame_of(s.clip.picture(150)));
    EXPECT_FALSE(s.clip.frame_of(s.clip.name));
    ir::Hash other = s.clip.picture(3);
    other.bytes[20] ^= 1;
    EXPECT_FALSE(s.clip.frame_of(other));
}

TEST(Footage, ASecondIsItsNearestFrame) {
    Shown s;
    const std::vector<std::pair<double, int64_t>> all = {{-3, 0}, {0, 0}, {1 / 60.0, 0}, {1.001 / 60, 1}, {2 / 60.0, 1}, {5 / 60.0, 2}, {4.99, 149}, {5, 149}, {900, 149}, {NAN, 0}};
    for (const auto& [t, n] : all) EXPECT_EQ(s.clip.frame_at(t), n) << t;
    // At 60 a second each is shown twice, however the time was summed.
    for (int64_t k = 0; k < 300; ++k) EXPECT_EQ(s.clip.frame_at(double(k) / 60), k / 2) << k;
}

TEST(Footage, EveryPictureIsItsFramesInAnyOrderOnManyThreads) {
    Shown s;
    const auto source = openFootage({&s.package, 1}, s.blobs);
    ASSERT_TRUE(source);
    const auto e = source->extent(s.clip.picture(5));
    ASSERT_TRUE(e);
    EXPECT_EQ(e->width, 34u);
    EXPECT_EQ(e->height, 18u);
    EXPECT_TRUE(e->opaque);
    EXPECT_FALSE(source->extent(s.clip.name));

    std::string error;
    const auto file = openClip(PLD_MEDIA_TEST_DATA "/clip.mp4", &error);
    ASSERT_TRUE(file) << error;
    std::vector<std::vector<uint8_t>> want(150, std::vector<uint8_t>(34 * 18 * 4));
    ClipCursor cursor(*file);
    ClipColour colour;
    for (int64_t n = 0; n < 150; ++n) {
        ClipFrame f;
        ASSERT_TRUE(cursor.read(n, &f, &error)) << error;
        toRgba(f.planes, colour, kNoMatch, want[size_t(n)].data());
    }
    // Eight threads that draw one film's neighbours, and two that look elsewhere.
    std::atomic<int64_t> next{0};
    std::atomic<int> wrong{0};
    const auto check = [&](int64_t n) { wrong += *source->pixels(s.clip.picture(n)) != want[size_t(n)]; };
    std::vector<std::thread> all;
    for (int t = 0; t < 8; ++t)
        all.emplace_back([&] {
            for (int64_t n; (n = next++) < 150;) check(n);
        });
    all.emplace_back([&] { for (int64_t n = 149; n >= 0; n -= 29) check(n); });
    all.emplace_back([&] { for (const int64_t n : {60, 3, 140, 61, 4}) check(n); });
    for (std::thread& t : all) t.join();
    EXPECT_EQ(wrong, 0);
}

TEST(Footage, APhonesFileIsUprightAndShowsTheFrameNearestInTime) {
    // The clip without every seventh frame, each of the others at its own time, to be shown turned.
    const fs::path dir = [] {
        std::string name = ::testing::TempDir() + "pld_phone_XXXXXX";
        EXPECT_NE(::mkdtemp(name.data()), nullptr);
        return fs::path(name);
    }();
    const auto ffmpeg = [](std::vector<std::string> args) {
        args.insert(args.begin(), {"-hide_banner", "-loglevel", "error", "-y"});
        const RunResult r = run(pinnedTool("ffmpeg"), args);
        ASSERT_EQ(r.status, 0) << r.err;
    };
    ffmpeg({"-i", PLD_MEDIA_TEST_DATA "/clip.mp4", "-vf", "select=not(eq(mod(n\\,7)\\,3))", "-fps_mode", "passthrough", "-c:v", "prores", (dir / "a.mov").string()});
    for (const auto& [degrees, turned] : {std::pair("-90", 1), {"180", 2}, {"90", 3}}) {
        ffmpeg({"-display_rotation", degrees, "-i", (dir / "a.mov").string(), "-c", "copy", (dir / "b.mov").string()});
        std::string error;
        const auto file = openClip((dir / "b.mov").string(), &error);
        ASSERT_TRUE(file) << error;
        ASSERT_FALSE(file->even);
        ASSERT_EQ(file->turned, turned);
        Shown s(150, dir / "b.mov", uint8_t(turned), true);
        const auto source = openFootage({&s.package, 1}, s.blobs);
        const auto e = source->extent(s.clip.picture(0));
        EXPECT_EQ(e->width, turned == 2 ? 34u : 18u);
        EXPECT_EQ(e->height, turned == 2 ? 18u : 34u);
        ClipCursor cursor(*file);
        for (const int64_t n : {0, 2, 3, 4, 10, 100, 149}) {
            // Frame 3 is gone: the one before is as near as the one after, and the earlier is shown.
            const int64_t shown = n % 7 == 3 ? n - 1 : n, k = shown - (shown + 4) / 7;
            ClipFrame f;
            ASSERT_TRUE(cursor.read(k, &f, &error)) << error;
            std::vector<uint8_t> lying(34 * 18 * 4);
            toRgba(f.planes, {}, kNoMatch, lying.data());
            const auto got = source->pixels(s.clip.picture(n));
            const size_t w = e->width;
            size_t wrong = 0;
            for (size_t y = 0; y < 18; ++y)
                for (size_t x = 0; x < 34; ++x) {
                    const size_t tx = turned == 1 ? 17 - y : turned == 2 ? 33 - x : y, ty = turned == 1 ? x : turned == 2 ? 17 - y : 33 - x;
                    wrong += std::memcmp(&(*got)[4 * (ty * w + tx)], &lying[4 * (y * 34 + x)], 4) != 0;
                }
            EXPECT_EQ(wrong, 0u) << "frame " << n << " turned " << turned;
        }
        EXPECT_NE(ir::footage_of(*s.package, *s.package->composition()->nodes()->Get(0)->kind_as_Footage())->name, Shown().clip.name);
    }
    fs::remove_all(dir);
}

// A cut-out: by the file's own alpha, or by the brightness of a second file, whose frames are taken by their time.
TEST(Footage, ACutOutHasItsAlpha) {
    const fs::path dir = [] {
        std::string name = ::testing::TempDir() + "pld_cutout_XXXXXX";
        EXPECT_NE(::mkdtemp(name.data()), nullptr);
        return fs::path(name);
    }();
    const auto made = [&](const std::string& name, const std::string& says, const std::string& format, int frames, int rate) {
        const RunResult r = run(pinnedTool("ffmpeg"), {"-hide_banner", "-loglevel", "error", "-y", "-f", "lavfi", "-i", "color=s=34x18:r=" + std::to_string(rate) + ",format=gbrap,geq=" + says + ",format=" + format,
                                                       "-frames:v", std::to_string(frames), "-c:v", "ffv1", (dir / name).string()});
        EXPECT_EQ(r.status, 0) << r.err;
        return dir / name;
    };
    const fs::path cut = made("cut.mkv", "r='200':g='90':b='30':a='40+N'", "bgra", 30, 30);
    const fs::path whole = made("whole.mkv", "r='200':g='90':b='30':a='255'", "gbrp", 30, 30), matte = made("matte.mkv", "r='100+N':g='100+N':b='100+N':a='255'", "gbrp", 15, 15);
    const auto rgb = [](S::ClipFileT& f) { f.matrix = 0, f.full_range = true; };
    const auto drawn = [&](const Shown& s, int64_t n) {
        const auto source = openFootage({&s.package, 1}, s.blobs);
        EXPECT_EQ(source->extent(s.clip.picture(n))->opaque, s.clip.file->alpha() == S::ClipAlpha::None);
        const auto p = source->pixels(s.clip.picture(n));
        return std::vector<int>(p->begin() + 400, p->begin() + 404);
    };
    const Shown own(30, cut, 0, false, [&](S::ClipFileT& f) { rgb(f), f.alpha = S::ClipAlpha::Straight; });
    EXPECT_EQ(drawn(own, 7), (std::vector<int>{200, 90, 30, 47}));
    EXPECT_EQ(drawn(Shown(30, cut, 0, false, rgb), 7), (std::vector<int>{200, 90, 30, 255})) << "whose alpha nobody asked for";
    const Shown over(30, cut, 0, false, [&](S::ClipFileT& f) { rgb(f), f.alpha = S::ClipAlpha::Premultiplied; });
    EXPECT_EQ(drawn(over, 29), (std::vector<int>{255, 255, 111, 69}));
    const auto with_matte = [&](S::ClipFileT& f) {
        rgb(f), f.alpha = S::ClipAlpha::Straight;
        f.matte = std::make_unique<S::ClipFileT>();
        f.matte->blob = 1, f.matte->frames = 15, f.matte->rate = std::make_unique<S::Rational>(15, 1), f.matte->width = 34, f.matte->height = 18, f.matte->primaries = 1, f.matte->transfer = 13;
        rgb(*f.matte);
    };
    const Shown second(30, whole, 0, false, with_matte, matte);
    // Two of the picture to one of the matte, and midway between two the earlier.
    for (const auto& [n, k] : {std::pair(0, 0), {1, 0}, {2, 1}, {3, 1}, {10, 5}, {28, 14}, {29, 14}}) EXPECT_EQ(drawn(second, n), (std::vector<int>{200, 90, 30, 100 + k})) << n;
    // A matte of one grey, and one in colour, whose brightness counts: BT.709's of red is .2126.
    const fs::path grey = made("grey.mkv", "r='100+N':g='100+N':b='100+N':a='255'", "gray16le", 15, 15), red = made("red.mkv", "r='255':g='0':b='0':a='255'", "gbrp10le", 15, 15);
    EXPECT_NEAR(drawn(Shown(30, whole, 0, false, with_matte, grey), 28)[3], 114, 1);
    EXPECT_NEAR(drawn(Shown(30, whole, 0, false, with_matte, red), 28)[3], 54, 1);
    std::set<ir::Hash> names;
    for (const Shown* s : {&own, &over, &second}) names.insert(s->clip.name);
    EXPECT_EQ(names.size(), 3u);
    const Shown none(30, whole, 0, false, [&](S::ClipFileT& f) { rgb(f), f.alpha = S::ClipAlpha::Straight; });
    try {
        openFootage({&none.package, 1}, none.blobs)->pixels(none.clip.picture(0));
        ADD_FAILURE();
    } catch (const std::runtime_error& e) {
        EXPECT_NE(std::string(e.what()).find("has no alpha, and the package says that it has"), std::string::npos) << e.what();
    }
    fs::remove_all(dir);
}

TEST(Footage, WhatCannotBeReadIsSaidWhenItIsAskedFor) {
    Shown s(151);
    const auto source = openFootage({&s.package, 1}, s.blobs);
    ASSERT_TRUE(source);
    for (int i = 0; i < 2; ++i) try {
            source->pixels(s.clip.picture(2));
            ADD_FAILURE();
        } catch (const std::runtime_error& e) {
            EXPECT_NE(std::string(e.what()).find("holds 150 frames"), std::string::npos) << e.what();
        }
}

}  // namespace
