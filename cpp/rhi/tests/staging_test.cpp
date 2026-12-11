// The upload staging pool's policy (C1 K2.h, src/staging.h), without a GPU: frame sequences replayed through the pool
// as both backends drive it, with the renderer's frame slots (1 to 3 in flight) and a GPU that completes 0 to 3
// submissions behind, counting the chunks allocated and freed and the bytes held. The battery shows the same on the
// devices' counters.
#include "../src/staging.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace palladion::rhi::detail {
namespace {

using staging::chunkSize;
using staging::kFloorChunks;
using staging::kIdleSubmissions;
using staging::kMinChunk;
constexpr uint64_t MiB = 1ull << 20;

struct Sim {
    StagingPool<int> pool;
    uint64_t allocated = 0, freed = 0, held = 0, heldPeak = 0;
    uint32_t failNext = 0;  // allocations that fail
    int nextId = 0;
    SubmitSerial last = 0, done = 0;
    std::function<bool(StagingPool<int>::Chunk&, uint64_t, bool)> alloc = [this](StagingPool<int>::Chunk& c, uint64_t,
                                                                                bool) {
        if (failNext) return --failNext, false;
        c.native = ++nextId;
        c.bytes = c.size;
        ++allocated;
        held += c.bytes;
        heldPeak = std::max(heldPeak, held);
        return true;
    };
    std::function<void(StagingPool<int>::Chunk&)> release = [this](StagingPool<int>::Chunk& c) {
        EXPECT_LE(c.serial, done) << "chunk " << c.native << " released while submission " << c.serial
                                  << " may still read it";
        ++freed;
        held -= c.bytes;
    };
    // As the backends' stage: collect only when the open chunk lacks room.
    StagingPool<int>::Slice upload(uint64_t size) {
        size = (size + 15) & ~uint64_t(15);
        if (!pool.fits(size)) pool.collect(done, last, release);
        return pool.take(size, alloc, release);
    }
    void beginCommands() { pool.collect(done, last, release); }
    void submit() { pool.submitted(++last); }
    void completeThrough(SubmitSerial s) { done = std::max(done, std::min(s, last)); }
};

// A renderer with `slots` frames in flight (it waits for frame f - slots before recording frame f) on a GPU that is
// `lag` submissions behind the last one submitted when the next frame begins; each frame stages `sizes(f)`.
using Sizes = std::function<std::vector<uint64_t>(uint32_t)>;
struct Seq {
    uint32_t slots = 3, lag = 3;
    Sizes sizes;
    std::vector<uint64_t> allocatedAfter, freedAfter, heldAfter, chunksAfter;  // per frame
};
Seq seq(uint32_t slots, uint32_t lag, Sizes sizes) {
    Seq r;
    r.slots = slots;
    r.lag = lag;
    r.sizes = std::move(sizes);
    return r;
}
void play(Sim& s, Seq& r, uint32_t frames) {
    for (uint32_t f = 0; f < frames; ++f) {
        const SubmitSerial serial = s.last + 1;
        if (serial > r.slots) s.completeThrough(serial - r.slots);
        if (s.last > r.lag) s.completeThrough(s.last - r.lag);
        for (uint64_t b : r.sizes(f)) ASSERT_TRUE(s.upload(b).chunk);
        s.beginCommands();
        s.submit();
        r.allocatedAfter.push_back(s.allocated);
        r.freedAfter.push_back(s.freed);
        r.heldAfter.push_back(s.held);
        r.chunksAfter.push_back(s.pool.chunks());
    }
}

std::string what(const Seq& r) { return std::to_string(r.slots) + " in flight, lag " + std::to_string(r.lag); }

TEST(StagingChunkSize, EightSizesPerDoublingAtMostAnEighthOver) {
    EXPECT_EQ(chunkSize(1), kMinChunk);
    EXPECT_EQ(chunkSize(kMinChunk), kMinChunk);
    EXPECT_EQ(chunkSize(kMinChunk + 1), kMinChunk + kMinChunk / 8);
    EXPECT_EQ(chunkSize(32 * MiB), 32 * MiB);
    EXPECT_EQ(chunkSize(32 * MiB + 1), 36 * MiB);
    uint64_t previous = 0;
    for (uint64_t r = kMinChunk; r < (1ull << 34); r = r + r / 97 + 4093) {
        const uint64_t c = chunkSize(r);
        ASSERT_GE(c, r);
        ASSERT_LE(double(c), double(r) * 1.125) << r;
        ASSERT_GE(c, previous) << r;
        previous = c;
    }
}

// Point 2 of K2.h: equal frames allocate nothing and free nothing once warm, whatever the depth and the lag; the pool
// holds at most a chunk per frame in flight plus the one being filled.
TEST(StagingPool, EqualFramesAllocateAndFreeNothingOnceWarm) {
    for (uint64_t bytes : {uint64_t(256), 5 * MiB, uint64_t(33'800'000)})
        for (uint32_t slots = 1; slots <= 3; ++slots)
            for (uint32_t lag = 0; lag <= 3; ++lag) {
                Sim s;
                Seq r = seq(slots, lag, [&](uint32_t) { return std::vector<uint64_t>{bytes, 483'000}; });
                play(s, r, 600);
                const std::string w = what(r) + ", " + std::to_string(bytes) + " bytes";
                const uint32_t warm = slots + 2;
                EXPECT_EQ(r.allocatedAfter.back(), r.allocatedAfter[warm]) << w;
                EXPECT_EQ(r.freedAfter.back(), r.freedAfter[warm]) << w;
                EXPECT_EQ(s.freed, 0u) << w;
                // The paints share the frame's chunk when its rounding leaves room for them, else take a 4 MiB one.
                const uint64_t a = (bytes + 15) & ~uint64_t(15), paints = (483'000 + 15) & ~uint64_t(15);
                const uint64_t perFrame = chunkSize(a) >= a + paints ? 1 : 2;
                EXPECT_LE(s.allocated, (slots + 1) * perFrame) << w;
            }
}

// Point 2: two sizes in turn, both of which fit chunks of the other (5 and 8 MiB) or not (5 and 12 MiB, past the fit
// limit), allocate nothing and free nothing once both have been seen and the window has passed the warm-up.
TEST(StagingPool, AlternatingSizesSettle) {
    for (uint64_t big : {8 * MiB, 12 * MiB, uint64_t(33'800'000)})
        for (uint32_t slots = 1; slots <= 3; ++slots)
            for (uint32_t lag = 0; lag <= 3; ++lag) {
                Sim s;
                Seq r = seq(slots, lag, [&](uint32_t f) { return std::vector<uint64_t>{f % 2 ? big : 5 * MiB}; });
                play(s, r, 600);
                const std::string w = what(r) + ", 5 MiB and " + std::to_string(big) + " bytes";
                const uint32_t settled = 2 * (slots + 2);
                EXPECT_EQ(r.allocatedAfter.back(), r.allocatedAfter[settled]) << w;
                EXPECT_EQ(r.freedAfter.back(), r.freedAfter[settled]) << w;
                EXPECT_LE(s.pool.chunks(), 2u * (slots + 1)) << w;
            }
}

// Point 3: a frame that grows by a little each frame (4.1 to 16.4 MiB over 1,000 frames, 0.14% a frame) adds chunks in
// the log of the ratio, not one per new maximum; the chunks of sizes it has outgrown are given back.
TEST(StagingPool, ASlowRampAddsChunksInTheLogOfItsRatio) {
    for (uint32_t slots = 1; slots <= 3; ++slots)
        for (uint32_t lag = 0; lag <= 3; ++lag) {
            Sim s;
            constexpr uint32_t kFrames = 1000;
            constexpr double kFrom = 4.1 * MiB, kRatio = 4.0;
            Seq r = seq(slots, lag, [&](uint32_t f) {
                return std::vector<uint64_t>{uint64_t(kFrom * std::pow(kRatio, double(f) / (kFrames - 1)))};
            });
            play(s, r, kFrames);
            const uint64_t sizesCrossed = uint64_t(std::ceil(staging::kSizesPerDoubling * std::log2(kRatio))) + 1;
            EXPECT_LE(s.allocated, (slots + 1) * sizesCrossed) << what(r);
            EXPECT_LE(s.pool.chunks(), 2 * (slots + 1u) + kFloorChunks) << what(r);
            // What the last kIdleSubmissions submissions read: the frames' chunks of the last two sizes (the window
            // spans a ratio of 4^(64/1000), under one size step of 2^(1/8)).
            EXPECT_LE(s.held, 2 * (slots + 1) * chunkSize(uint64_t(kFrom * kRatio)) + kFloorChunks * kMinChunk)
                << what(r);
        }
}

// Point 1: after a heavy stretch (a burst of 20 submissions in flight, then 1080p-sized frames), the pool returns to
// what the last kIdleSubmissions submissions read once uploads shrink, and to the floor once they stop.
TEST(StagingPool, MemoryReturnsAfterUploadsShrinkAndStop) {
    for (uint32_t slots = 1; slots <= 3; ++slots) {
        Sim s;
        // The burst: 20 submissions back to back, nothing completing, as #277's sustained loop.
        for (int i = 0; i < 20; ++i) {
            ASSERT_TRUE(s.upload(33'800'000).chunk);
            s.beginCommands();
            s.submit();
        }
        EXPECT_EQ(s.pool.chunks(), 20u);
        s.completeThrough(s.last);
        Seq heavy = seq(slots, 1, [](uint32_t) { return std::vector<uint64_t>{33'800'000}; });
        play(s, heavy, kIdleSubmissions + 1);
        EXPECT_LE(s.pool.chunks(), slots + 1u) << what(heavy) << ": the burst's surplus is given back";
        Seq light = seq(slots, 1, [](uint32_t) { return std::vector<uint64_t>{4096}; });
        play(s, light, kIdleSubmissions + 1);
        EXPECT_LE(s.held, (slots + 1) * kMinChunk) << what(light) << ": shrunk to the small uploads' chunks";
        Seq none = seq(slots, 1, [](uint32_t) { return std::vector<uint64_t>{}; });
        play(s, none, kIdleSubmissions + 1);
        EXPECT_LE(s.held, kFloorChunks * kMinChunk) << what(none) << ": the floor";
        EXPECT_EQ(s.allocated - s.freed, s.pool.chunks());
    }
}

// A chunk is never released while a submission that read it may be in flight (Sim::release checks it), however long
// it waits.
TEST(StagingPool, ABusyChunkIsNeverReleased) {
    Sim s;
    for (int i = 0; i < 300; ++i) {
        ASSERT_TRUE(s.upload(i < 10 ? 20 * MiB : 1024).chunk);
        s.beginCommands();
        s.submit();
    }
    EXPECT_EQ(s.freed, 0u) << "nothing has completed";
    s.completeThrough(s.last);
    s.beginCommands();
    EXPECT_GT(s.freed, 0u);
}

// Point 3: a small upload takes the smallest free chunk that fits, not the first; and not one past the fit limit.
TEST(StagingPool, BestFitWithinTheFitLimit) {
    Sim s;
    ASSERT_TRUE(s.upload(30 * MiB).chunk);  // fills a 30 MiB chunk
    ASSERT_TRUE(s.upload(1024).chunk);      // a 4 MiB chunk
    s.submit();
    s.completeThrough(s.last);
    EXPECT_EQ(s.allocated, 2u);
    const StagingPool<int>::Slice small = s.upload(1024);  // free: 30 MiB first, then 4 MiB
    ASSERT_TRUE(small.chunk);
    EXPECT_EQ(small.chunk->size, kMinChunk) << "the smallest free chunk that fits";
    ASSERT_TRUE(s.upload(30 * MiB).chunk);
    EXPECT_EQ(s.allocated, 2u) << "the large upload found its chunk free";
    s.submit();
    s.completeThrough(s.last);
    s.beginCommands();
    ASSERT_TRUE(s.upload(1024).chunk);  // takes the 4 MiB chunk: only the 30 MiB one is left free
    const StagingPool<int>::Slice next = s.upload(kMinChunk);  // does not fit its remainder; 30 MiB is past 2 x 4 MiB
    ASSERT_TRUE(next.chunk);
    EXPECT_EQ(next.chunk->size, kMinChunk) << "a chunk past the fit limit is not taken";
    EXPECT_EQ(s.allocated, 3u);
}

// Point 4's policy half: a failed allocation releases the idle free chunks and tries once more; failing again it is
// refused (null), and the pool stays usable.
TEST(StagingPool, AFailedAllocationIsRetriedOnceThenRefused) {
    Sim s;
    ASSERT_TRUE(s.upload(1024).chunk);
    s.submit();
    s.completeThrough(s.last);
    s.beginCommands();  // one free 4 MiB chunk
    s.failNext = 1;
    ASSERT_TRUE(s.upload(9 * MiB).chunk) << "retried after releasing the free chunk";
    EXPECT_EQ(s.freed, 1u);
    s.failNext = 2;
    EXPECT_FALSE(s.upload(9 * MiB).chunk) << "a second chunk that cannot be allocated: refused";
    s.failNext = 1;
    EXPECT_FALSE(s.upload(20 * MiB).chunk) << "no free chunk to release: refused at once";
    EXPECT_TRUE(s.upload(1024).chunk) << "an upload that fits the open chunk";
    EXPECT_TRUE(s.upload(20 * MiB).chunk) << "a later allocation that succeeds";
    s.submit();
    s.completeThrough(s.last);
    s.pool.releaseAll(s.release);
    EXPECT_EQ(s.held, 0u);
}

}  // namespace
}  // namespace palladion::rhi::detail
