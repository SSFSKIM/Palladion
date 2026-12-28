// Pictures that a package holds as files: read once, whoever asks, and named where they can't be.
#include "palladion/media/pictures.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

#include "palladion/ir/picture_file.h"
#include "palladion/ir/schema.h"

using namespace palladion;
namespace S = palladion::schema;

namespace {

// 3 by 2 pixels, straight alpha, as the png crate and others write them: stored, no filter.
std::vector<uint8_t> png(const std::array<uint8_t, 24>& pixels) {
    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const auto word = [](std::vector<uint8_t>& to, uint32_t v) { for (int k = 24; k >= 0; k -= 8) to.push_back(uint8_t(v >> k)); };
    const auto chunk = [&](std::string_view kind, const std::vector<uint8_t>& data) {
        word(out, uint32_t(data.size()));
        std::vector<uint8_t> body(kind.begin(), kind.end());
        body.insert(body.end(), data.begin(), data.end());
        uint32_t c = ~0u;
        for (const uint8_t b : body) {
            c ^= b;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        }
        out.insert(out.end(), body.begin(), body.end());
        word(out, ~c);
    };
    chunk("IHDR", {0, 0, 0, 3, 0, 0, 0, 2, 8, 6, 0, 0, 0});
    std::vector<uint8_t> rows;
    for (size_t y = 0; y < 2; ++y) rows.push_back(0), rows.insert(rows.end(), pixels.begin() + 12 * y, pixels.begin() + 12 * (y + 1));
    std::vector<uint8_t> packed{0x78, 0x01, 1, uint8_t(rows.size()), 0, uint8_t(~rows.size()), 0xFF};
    packed.insert(packed.end(), rows.begin(), rows.end());
    uint32_t a = 1, b = 0;
    for (const uint8_t v : rows) a = (a + v) % 65521, b = (b + a) % 65521;
    word(packed, b << 16 | a);
    chunk("IDAT", packed);
    chunk("IEND", {});
    return out;
}
std::vector<uint8_t> resource(uint32_t width, uint32_t height, const std::vector<uint8_t>* pixels, const ir::Hash* file, bool opaque = false, uint32_t left = 0, uint32_t top = 0) {
    flatbuffers::FlatBufferBuilder b;
    std::optional<S::BlobDigest> digest;
    if (file) digest.emplace(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const uint8_t, 32>(file->bytes));
    b.Finish(S::CreateImageDataDirect(b, width, height, pixels, nullptr, 0, nullptr, digest ? &*digest : nullptr, opaque, left, top));
    return {b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize()};
}
ir::Hash name(uint8_t k) {
    ir::Hash h{};
    h.bytes[0] = k;
    return h;
}

ir::Hash file(uint8_t k) { return ir::picture_file_name(name(k)); }

struct Others final : ir::PictureSource {
    std::optional<Extent> extent(const ir::Hash& h) const override { return h == name(9) ? std::optional(Extent{1, 1, true}) : std::nullopt; }
    std::shared_ptr<const std::vector<uint8_t>> pixels(const ir::Hash&) const override { return std::make_shared<const std::vector<uint8_t>>(4, uint8_t(7)); }
};

struct Store final : ir::Blobs {
    std::map<ir::Hash, std::vector<uint8_t>> files;
    mutable std::atomic<int> read = 0;
    Held open(const ir::Hash& h, bool whole) const override {
        const auto it = files.find(h);
        if (it == files.end()) throw std::runtime_error("LOCK_BLOB_MISSING: blob sha256:" + h.hex() + " is not in the store");
        read += whole;
        return {it->second, nullptr};
    }
};

// A package with an ImagePaint for each of `resources`, which are named by their places, at line 10 and on of scene.py; its blobs
// are called file 1 and so on, by their first byte.
struct Shows {
    std::vector<std::vector<uint8_t>> resources;
    std::vector<uint8_t> ir;
    ir::Container container;
    Shows(std::vector<std::vector<uint8_t>> given, const std::vector<ir::Hash>& blobs) : resources(std::move(given)) {
        S::ScenePackageT p;
        p.composition = std::make_unique<S::CompositionT>();
        for (const ir::Hash& h : blobs) {
            p.blobs.push_back(std::make_unique<S::BlobT>());
            p.blobs.back()->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const uint8_t, 32>(h.bytes));
            p.blobs.back()->name = "file " + std::to_string(h.bytes[0]);
        }
        for (uint32_t i = 0; i < resources.size(); ++i) {
            auto n = std::make_unique<S::NodeT>();
            S::ImagePaintT paint;
            paint.data = std::make_unique<S::ResourceRef>(i);
            n->kind.Set(std::move(paint));
            n->provenance = std::make_unique<S::ProvenanceT>();
            n->provenance->file = "scene.py", n->provenance->line = 10 + i;
            p.composition->nodes.push_back(std::move(n));
            container.resources.push_back({.hash = name(uint8_t(i + 1)), .size = resources[i].size(), .apart = resources[i].data()});
        }
        flatbuffers::FlatBufferBuilder b;
        b.Finish(S::ScenePackage::Pack(b, &p));
        ir.assign(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
        container.ir = ir;
    }
};
std::shared_ptr<const ir::PictureSource> open(std::vector<const ir::Container*> packages, std::shared_ptr<const ir::Blobs> blobs, std::shared_ptr<const ir::PictureSource> others = nullptr) {
    return media::openPictures(packages, std::move(blobs), std::move(others));
}
std::string refused(const std::function<void()>& call) {
    try {
        call();
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

TEST(PictureFiles, AreReadAsTheyWereWrittenAndOnce) {
    std::array<uint8_t, 24> pixels;
    for (size_t k = 0; k < 24; ++k) pixels[k] = uint8_t(11 * k + 3);
    const std::vector<uint8_t> raw(pixels.begin(), pixels.end());
    const auto store = std::make_shared<Store>();
    const ir::Hash whole = name(1), half = name(2), sheet = name(3), missing = name(4);
    store->files[whole] = store->files[sheet] = store->files[half] = png(pixels);
    store->files[half].resize(50);
    const Shows shows({resource(3, 2, nullptr, &whole), resource(3, 2, &raw, nullptr), resource(3, 2, nullptr, &half), resource(1, 1, nullptr, &sheet, true, 1, 1),
                       resource(1, 2, nullptr, &sheet, false, 2, 0), resource(3, 2, nullptr, &whole)},
                      {whole, half, sheet});
    const auto pictures = open({&shows.container}, store, std::make_shared<Others>());
    EXPECT_EQ(store->read, 0);

    const auto extent = pictures->extent(file(1));
    ASSERT_TRUE(extent);
    EXPECT_EQ(extent->width, 3u);
    EXPECT_EQ(extent->height, 2u);
    EXPECT_FALSE(extent->opaque);
    EXPECT_TRUE(pictures->extent(file(4))->opaque);
    EXPECT_FALSE(pictures->extent(file(2)));  // its pixels are there
    EXPECT_FALSE(pictures->extent(name(1))) << "which is its resource";
    EXPECT_FALSE(pictures->extent(file(8)));
    EXPECT_EQ(pictures->extent(name(9))->width, 1u);
    EXPECT_EQ(pictures->pixels(name(9))->front(), 7);

    std::vector<std::shared_ptr<const std::vector<uint8_t>>> got(8);
    std::vector<std::jthread> threads;
    for (auto& g : got) threads.emplace_back([&] { g = pictures->pixels(file(1)); });
    threads.clear();
    EXPECT_EQ(*got[0], raw);
    for (const auto& g : got) EXPECT_EQ(g, got[0]);
    EXPECT_EQ(store->read, 1) << "one reading for all";
    EXPECT_EQ(*pictures->pixels(file(4)), std::vector<uint8_t>(raw.begin() + 16, raw.begin() + 20));
    auto right = std::vector<uint8_t>(raw.begin() + 8, raw.begin() + 12);
    right.insert(right.end(), raw.begin() + 20, raw.end());
    EXPECT_EQ(*pictures->pixels(file(5)), right);
    EXPECT_EQ(store->read, 2) << "one for the parts of a sheet";
    for (int again = 0; again < 2; ++again) {
        const std::string said = refused([&] { pictures->pixels(file(3)); });
        EXPECT_NE(said.find("the picture \"file 2\" (scene.py:12): it is no picture that has 3 x 2 pixels"), std::string::npos) << said;
    }

    // Of two packages, the second a view's: a file that both name is one.
    const Shows other({resource(1, 1, nullptr, &whole), resource(3, 2, nullptr, &whole, false, 0, 0)}, {whole});
    Shows outer({resource(3, 2, nullptr, &whole)}, {whole});
    outer.container.resources[0].hash = name(7);
    const auto both = open({&outer.container, &other.container}, store);
    EXPECT_EQ(both->pixels(file(7)), both->pixels(file(2)));
    EXPECT_EQ(*both->pixels(file(1)), std::vector<uint8_t>(raw.begin(), raw.begin() + 4));
    EXPECT_EQ(store->read, 4);

    // What isn't there is said before anything is read.
    const Shows lacks({resource(3, 2, nullptr, &whole), resource(3, 2, nullptr, &missing)}, {whole, missing});
    EXPECT_EQ(refused([&] { open({&lacks.container}, store); }),
              "LOCK_BLOB_MISSING: the picture \"file 4\" (scene.py:11): blob sha256:" + missing.hex() + " is not in the store");
    EXPECT_NE(refused([&] { open({&shows.container}, nullptr); }).find("\"file 1\" (scene.py:10): it is a file, and no blob store"), std::string::npos);
    const Shows none({resource(3, 2, &raw, nullptr)}, {});
    EXPECT_EQ(open({&none.container}, nullptr), nullptr);
}

TEST(PictureFiles, TheNextOnesAreReadAheadWhereOneComesAfterAnother) {
    const auto store = std::make_shared<Store>();
    std::vector<std::vector<uint8_t>> resources;
    std::vector<ir::Hash> blobs;
    std::array<uint8_t, 24> pixels{};
    for (uint8_t k = 1; k <= 8; ++k) {
        blobs.push_back(name(k));
        pixels[0] = k;
        store->files[name(k)] = png(pixels);
        resources.push_back(resource(3, 2, nullptr, &blobs.back()));
    }
    const Shows shows(resources, blobs);
    const auto after = [&](int many) {
        for (int k = 0; k < 2000 && store->read < many; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return int(store->read);
    };
    const auto pictures = open({&shows.container}, store);
    pictures->pixels(file(3));
    EXPECT_EQ(after(1), 1) << "one alone, as in a still";
    pictures->pixels(file(4));
    const int all = 2 + std::clamp(int(std::thread::hardware_concurrency()) / 2, 1, 4);
    EXPECT_EQ(after(all), all) << "and the next ones, of four that are left";
    for (uint8_t k = 5; k <= 8; ++k) EXPECT_EQ(pictures->pixels(file(k))->front(), k);
    EXPECT_EQ(after(6), 6);
}

// What an animation's drawings are made into is kept by whoever draws them: when it comes round, one that has to be read again
// brings no others with it, until two in a row had to.
TEST(PictureFiles, WhatWasReadOnceIsReadAheadAgainOnlyWhereTwoInARowHadToBe) {
    const auto store = std::make_shared<Store>();
    std::vector<std::vector<uint8_t>> resources;
    std::vector<ir::Hash> blobs;
    std::array<uint8_t, 24> pixels{};
    for (uint8_t k = 1; k <= 8; ++k) {
        blobs.push_back(name(k));
        pixels[0] = k;
        store->files[name(k)] = png(pixels);
        resources.push_back(resource(3, 2, nullptr, &blobs.back()));
    }
    const Shows shows(resources, blobs);
    const auto pictures = media::openPictures(std::array{&std::as_const(shows.container)}, store, nullptr, 3 * pixels.size());  // of which one is read ahead at a time
    const auto after = [&](int many) {
        for (int k = 0; k < 2000 && store->read < many; ++k) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        return int(store->read);
    };
    for (uint8_t k = 1; k <= 8; ++k) EXPECT_EQ(pictures->pixels(file(k))->front(), k);
    EXPECT_EQ(after(8), 8);
    pictures->pixels(file(2)), pictures->pixels(file(5));
    EXPECT_EQ(after(10), 10);
    pictures->pixels(file(6));
    EXPECT_EQ(after(12), 12);
}

}  // namespace
