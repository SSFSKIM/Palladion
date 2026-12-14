// The backends' free lists (src/pools.h): a second give is a named fatal, and a give's work stays flat however much
// the list holds, allocating nothing once warmed. These do not reproduce the Metal defect the fatal was added for (a
// staged copy's command buffer given back by both the completion and the copy): that was the backend's bookkeeping of
// who owns a buffer, which has no CPU counterpart; the fatal turns any such defect into a named stop.
#include "../src/pools.h"
#include "palladion/gpu/gpu.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

namespace palladion::gpu::detail {
namespace {

struct Handle {
    uint64_t v = 0;
};
struct HandleKey {
    uint64_t operator()(const Handle& h) const { return h.v; }
};
using Pool = HandlePool<Handle, HandleKey>;

// Handles shaped like heap pointers: 64-byte aligned, so their low bits carry nothing.
Handle handle(uint64_t i) { return {0x100000000ull + 64 * (i + 1)}; }

TEST(PoolsDeathTest, AHandleGivenBackTwiceIsANamedFatal) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            Pool p("test command buffers");
            p.give(handle(0));
            p.give(handle(1));
            p.give(handle(0));
        },
        "palladion gpu: test command buffers: 0x100000040 given back while already in the pool");
}

TEST(PoolsDeathTest, AnIndexFreedTwiceOrNeverHandedOutIsANamedFatal) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH(
        {
            IndexPool p("test slots");
            p.limit(1, 8);
            const uint32_t a = p.take(0);
            p.take(0);
            p.give(a);
            p.give(a);
        },
        "palladion gpu: test slots: 0x1 freed while already free");
    EXPECT_DEATH(
        {
            IndexPool p("test slots");
            p.limit(1, 8);
            p.take(0);
            p.give(2);
        },
        "palladion gpu: test slots: 0x2 freed but never handed out");
}

// Metal's command buffers (device_mtl.mm): under any validation the device states, the pool keeps nothing, so every
// take finds it empty and a fresh buffer is made, and each given back is let go (give answers false); otherwise a buffer
// given back is the next one taken.
TEST(Pools, APoolThatKeepsNothingUnderValidationHandsOutNothingItWasGiven) {
    for (const bool api : {false, true})
        for (const bool shader : {false, true}) {
            ValidationState v;
            v.api = api, v.shader = shader;
            Pool p("command buffers");
            if (v.on()) p.keepNothing();
            const bool kept = p.give(handle(1));
            EXPECT_EQ(kept, !v.on()) << "api " << api << ", shader " << shader;
            EXPECT_EQ(p.take().v, v.on() ? 0u : handle(1).v) << "api " << api << ", shader " << shader;
            EXPECT_EQ(p.keys().size(), 0u);
            if (v.on()) EXPECT_TRUE(p.empty());
        }
}

TEST(Pools, AHandleTakenAndGivenAgainIsAccepted) {
    Pool p("test");
    for (uint64_t i = 0; i < 100; ++i) p.give(handle(i));
    for (int round = 0; round < 3; ++round) {
        std::vector<Handle> out;
        while (!p.empty()) out.push_back(p.take());
        EXPECT_EQ(out.size(), 100u);
        EXPECT_EQ(p.take().v, 0u) << "an empty pool hands out the empty handle";
        for (const Handle& h : out) p.give(h);
    }
    EXPECT_EQ(p.keys().size(), 100u);
}

TEST(Pools, AnIndexPoolHandsOutFreedIndicesThenNewOnesThenNone) {
    IndexPool p("test");
    p.limit(1, 4);
    EXPECT_EQ(p.take(0), 1u);
    EXPECT_EQ(p.take(0), 2u);
    p.give(1);
    EXPECT_EQ(p.take(0), 1u);
    EXPECT_EQ(p.take(0), 3u);
    EXPECT_EQ(p.take(0), 0u) << "past the cap";
    p.give(3), p.give(1), p.give(2);
    EXPECT_EQ(p.size(), 3u);
}

// The work of a give, as the slots its membership check looks at, at 10 handles held and at 2,000: flat (a walk of
// the list would grow 200-fold). The bursts take and give back half the pool in a scrambled order, as a loop's lists
// end out of order; once warmed, neither the list nor the set is resized.
TEST(Pools, AGivesWorkStaysFlatFrom10To2000HandlesHeldAndAllocatesNothingOnceWarmed) {
    std::vector<double> perGive;
    for (const uint64_t held : {10ull, 100ull, 1000ull, 2000ull}) {
        Pool p("test");
        for (uint64_t i = 0; i < held; ++i) p.give(handle(i));
        const size_t listCap = p.capacity(), setCap = p.keys().capacity();
        uint64_t gives = 0, probes = 0;
        std::vector<Handle> out;
        out.reserve(held);
        std::mt19937_64 rng(held);
        for (int burst = 0; burst < 200; ++burst) {
            out.clear();
            for (uint64_t i = 0; i < held / 2; ++i) out.push_back(p.take());
            std::shuffle(out.begin(), out.end(), rng);
            const uint64_t before = p.keys().probes;
            for (const Handle& h : out) p.give(h);
            probes += p.keys().probes - before, gives += out.size();
        }
        EXPECT_EQ(p.size(), held);
        EXPECT_EQ(p.capacity(), listCap) << "the list was resized after warming";
        EXPECT_EQ(p.keys().capacity(), setCap) << "the set was resized after warming";
        perGive.push_back(double(probes) / double(gives));
        std::printf("[pools] %llu held: %.2f slots looked at per give\n", (unsigned long long)held, perGive.back());
    }
    for (double w : perGive) EXPECT_LE(w, 4.0) << "a give's membership check is not O(1)";
    EXPECT_LE(perGive.back(), 2.0 * perGive.front() + 1.0) << "a give's work grows with the pool";
}

}  // namespace
}  // namespace palladion::gpu::detail
