// The upload staging pool's policy (C1 K2.h, src/staging.h), without a GPU: frame sequences replayed through the pool
// as both backends drive it, with the renderer's frame slots (1 to 3 in flight) and a GPU that completes 0 to 3
// submissions behind, counting the chunks allocated and freed and the bytes held. With a fixed lag the exact claims
// hold (nothing allocated or freed once warm); with a lag that varies from frame to frame, the bounds the battery
// asserts on the devices hold (battery/staging_test.cpp), whatever the GPU's pace does.
#include "../src/staging.h"
#include "staging_bound.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace palladion::rhi::detail {
namespace {

using staging::chunkSize;
using staging::kFitLimit;
using staging::kFloorChunks;
using staging::kIdleSubmissions;
using staging::kMinChunk;
constexpr uint64_t MiB = 1ull << 20;

struct Sim {
    StagingPool<int> pool;
    uint64_t allocated = 0, freed = 0, held = 0, heldPeak = 0;
    std::map<uint64_t, int64_t> liveBySize;  // chunks held, by chunk size
    uint32_t failNext = 0;  // allocations that fail
    int nextId = 0;
    SubmitSerial last = 0, done = 0;
    std::function<bool(StagingPool<int>::Chunk&, uint64_t, bool)> alloc = [this](StagingPool<int>::Chunk& c, uint64_t,
                                                                                bool) {
        if (failNext) return --failNext, false;
        c.native = ++nextId;
        c.bytes = c.size;
        ++allocated;
        ++liveBySize[c.size];
        held += c.bytes;
        heldPeak = std::max(heldPeak, held);
        return true;
    };
    std::function<void(StagingPool<int>::Chunk&)> release = [this](StagingPool<int>::Chunk& c) {
        EXPECT_LE(c.serial, done) << "chunk " << c.native << " released while submission " << c.serial
                                  << " may still read it";
        ++freed;
        --liveBySize[c.size];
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

// The bound the battery asserts on the devices (its derivation is in staging_bound.h).
using staging_bound::Bound;
using staging_bound::liveBound;

// Lags that change from frame to frame, deterministic: the adverse patterns (a stretch long enough for the surplus to
// idle out at lag 0, then the largest lag, and back; the shortest such cycle, for the most churn), and seeded random
// sequences, per frame and in runs. A lag of n - 1 or more is the slots' own limit.
std::vector<std::pair<std::string, std::vector<uint32_t>>> lagPatterns(uint32_t n, uint32_t frames) {
    std::vector<std::pair<std::string, std::vector<uint32_t>>> out;
    auto cycle = [&](const char* name, uint32_t first, uint32_t firstLag, uint32_t second, uint32_t secondLag) {
        std::vector<uint32_t> l;
        while (l.size() < frames) {
            for (uint32_t i = 0; i < first && l.size() < frames; ++i) l.push_back(firstLag);
            for (uint32_t i = 0; i < second && l.size() < frames; ++i) l.push_back(secondLag);
        }
        out.emplace_back(name, std::move(l));
    };
    cycle("0 for 100, then the largest for 100", 100, 0, 100, n);
    cycle("the largest for 100, then 0 for 100", 100, n, 100, 0);
    cycle("0 for 66, then the largest for n", uint32_t(kIdleSubmissions) + 2, 0, n, n);
    cycle("alternating 0 and the largest", 1, 0, 1, n);
    for (uint32_t seed = 1; seed <= 4; ++seed) {
        std::mt19937 g(seed);
        std::vector<uint32_t> l;
        while (l.size() < frames) l.push_back(uint32_t(g() % (n + 1)));
        out.emplace_back("random per frame, seed " + std::to_string(seed), std::move(l));
        std::vector<uint32_t> runs;
        while (runs.size() < frames) {
            const uint32_t lag = uint32_t(g() % (n + 1)), len = 1 + uint32_t(g() % 90);
            for (uint32_t i = 0; i < len && runs.size() < frames; ++i) runs.push_back(lag);
        }
        out.emplace_back("random runs, seed " + std::to_string(seed), std::move(runs));
    }
    return out;
}

// The battery's frames (one upload a frame: equal 5 MiB frames; 5 MiB and 8 MiB in turn, nested by the fit limit;
// 5 MiB and 12 MiB in turn, past it) on a GPU whose lag changes from frame to frame: at every frame the chunks held, per
// size and in all, stay within liveBound, the bytes held within its chunks' sizes, and the chunks freed within what the
// 64-submission window allows over the frames so far (each chunk freed was held for more than 64 frames). Allocated is
// held plus freed, so that bounds the churn too.
TEST(StagingPool, ABoundHoldsWhateverTheGpusPace) {
    constexpr uint32_t kFrames = 600;
    for (const auto& [small, big] : std::vector<std::pair<uint64_t, uint64_t>>{{5 * MiB, 5 * MiB}, {5 * MiB, 8 * MiB},
                                                                                {5 * MiB, 12 * MiB}})
        for (uint32_t n = 1; n <= 3; ++n) {
            const Bound b = liveBound(n, small, big);
            uint64_t maxHeld = 0, maxFreed = 0;
            for (const auto& [name, lags] : lagPatterns(n, kFrames)) {
                Sim s;
                const std::string what = std::to_string(n) + " in flight, " + std::to_string(small / MiB) + " and " +
                                         std::to_string(big / MiB) + " MiB, lag " + name;
                for (uint32_t f = 0; f < kFrames; ++f) {
                    const SubmitSerial serial = s.last + 1;
                    if (serial > n) s.completeThrough(serial - n);
                    if (s.last > lags[f]) s.completeThrough(s.last - lags[f]);
                    ASSERT_TRUE(s.upload(f % 2 ? big : small).chunk) << what;
                    s.beginCommands();
                    s.submit();
                    const uint64_t live = s.allocated - s.freed;
                    ASSERT_LE(live, b.total()) << what << ", frame " << f;
                    ASSERT_LE(s.liveBySize[chunkSize(small)], int64_t(small == big ? b.total() : b.small))
                        << what << ", frame " << f;
                    if (small != big) ASSERT_LE(s.liveBySize[chunkSize(big)], int64_t(b.big)) << what << ", frame " << f;
                    ASSERT_LE(s.held, b.small * chunkSize(small) + b.big * chunkSize(big)) << what << ", frame " << f;
                    ASSERT_LE(s.freed, b.total() * (f + 1) / kIdleSubmissions) << what << ", frame " << f;
                    maxHeld = std::max(maxHeld, live);
                }
                maxFreed = std::max(maxFreed, s.freed);
            }
            // How close the patterns come to the bound (for the record; the bound is what is proved).
            std::printf("[staging] %u in flight, %llu and %llu MiB: at most %llu chunks held (bound %llu), %llu freed "
                        "over %u frames (bound %llu)\n",
                        n, (unsigned long long)(small / MiB), (unsigned long long)(big / MiB),
                        (unsigned long long)maxHeld, (unsigned long long)b.total(), (unsigned long long)maxFreed,
                        kFrames, (unsigned long long)(b.total() * kFrames / kIdleSubmissions));
        }
}

}  // namespace
}  // namespace palladion::rhi::detail
