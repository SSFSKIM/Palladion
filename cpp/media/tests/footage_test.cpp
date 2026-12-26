// A package's videos as pictures (C7 D20): each by its name, whatever order and however many threads ask.
#include "palladion/media/footage.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <filesystem>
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
    explicit Shown(int64_t frames = 150) {
        std::string name = ::testing::TempDir() + "pld_footage_XXXXXX";
        EXPECT_NE(::mkdtemp(name.data()), nullptr);
        blobs = name;
        S::ScenePackageT p;
        p.frame_rate = std::make_unique<S::Rational>(60, 1);
        std::array<uint8_t, 32> bytes;
        bytes.fill(0xaa);
        auto blob = std::make_unique<S::BlobT>();
        blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const uint8_t, 32>(bytes));
        blob->role = "footage";
        p.blobs.push_back(std::move(blob));
        p.composition = std::make_unique<S::CompositionT>();
        S::FootageT f;
        f.file = std::make_unique<S::ClipFileT>();
        f.file->frames = frames, f.file->rate = std::make_unique<S::Rational>(30, 1);
        f.file->width = 34, f.file->height = 18, f.file->primaries = 1, f.file->transfer = 13, f.file->matrix = 6;
        auto n = std::make_unique<S::NodeT>();
        n->kind.Set(std::move(f));
        p.composition->nodes.push_back(std::move(n));
        b.Finish(S::ScenePackage::Pack(b, &p));
        package = flatbuffers::GetRoot<S::ScenePackage>(b.GetBufferPointer());
        clip = *ir::footage_of(*package, *package->composition()->nodes()->Get(0)->kind_as_Footage());
        fs::create_directories(blobs / "sha256/aa");
        fs::copy_file(PLD_MEDIA_TEST_DATA "/clip.mp4", blobs / "sha256/aa" / std::string(64, 'a'));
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
    const auto source = openFootage(*s.package, s.blobs);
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

TEST(Footage, WhatCannotBeReadIsSaidWhenItIsAskedFor) {
    Shown s(151);
    const auto source = openFootage(*s.package, s.blobs);
    ASSERT_TRUE(source);
    for (int i = 0; i < 2; ++i) try {
            source->pixels(s.clip.picture(2));
            ADD_FAILURE();
        } catch (const std::runtime_error& e) {
            EXPECT_NE(std::string(e.what()).find("holds 150 frames"), std::string::npos) << e.what();
        }
}

}  // namespace
