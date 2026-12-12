// The differential generator (the plan's M2 and M3; differential.h): Derived equals Oracle bit for bit on every captured
// slot, on one thread and on many, in packs of one to four graphs a submission with up to three in flight, and a
// Derived device records no full dependency; graphs cut into successive graphs give the bytes of the whole ones; a
// product's readers give the same bytes in each of its three states; the poison mode's two patterns give one result.
#include "differential.h"

namespace palladion::gpu::battery {

namespace {

// Seeds: PALLADION_DIFFERENTIAL_FIRST_SEED and PALLADION_DIFFERENTIAL_SEEDS (gpu-fuzz), else the fixed 24.
std::vector<uint32_t> seeds() {
    const uint32_t first = envOr("PALLADION_DIFFERENTIAL_FIRST_SEED", 1), count = envOr("PALLADION_DIFFERENTIAL_SEEDS", 24);
    std::vector<uint32_t> s;
    for (uint32_t i = 0; i < count; ++i) s.push_back(first + i);
    return s;
}

void differential(bool threads) {
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    if (!probe) {
        if (testkit::required()) FAIL() << "no device: " << why;
        GTEST_SKIP() << "no device: " << why;
    }
    GenOptions go;
    go.vertexWrites = vertexStores(*probe);
    probe.reset();
    for (uint32_t seed : seeds()) {
        std::vector<GenGraph> graphs;
        for (uint32_t k = 0; k < 6; ++k) graphs.push_back(generate(seed * 8 + k, go));
        PackOptions po;
        po.threads = threads, po.packSeed = seed;
        const testkit::Case c = [&](Device& d) {
            const auto all = runPacks(d, graphs, po);
            Captures flat;
            for (const auto& g : all) flat.insert(flat.end(), g.begin(), g.end());
            return flat;
        };
        ASSERT_TRUE(testkit::derivedEqualsOracle(c)) << "seed " << seed << (threads ? ", many threads" : ", one thread");
    }
}

TEST(Differential, DerivedEqualsOracleOnOneThread) { differential(false); }
TEST(Differential, DerivedEqualsOracleOnManyThreads) { differential(true); }

// The generator's options on this executor (vertex stores where the device has them).
GenOptions optionsHere() {
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    GenOptions go;
    if (probe) go.vertexWrites = vertexStores(*probe);
    return go;
}

Captures flatten(const std::vector<Captures>& all) {
    Captures flat;
    for (const auto& g : all) flat.insert(flat.end(), g.begin(), g.end());
    return flat;
}

// The plan's M3, "A frame over many submissions (B12)": the generator's graphs, each cut at random into two to four
// successive graphs on one frame (what a later graph needs was kept and is carried), packed with other frames' segments
// between a frame's graphs, give the bytes the whole graphs give; and Derived equals Oracle on the cut ones, on one
// thread and on many.
TEST(Differential, SuccessiveGraphsGiveTheBytesOfOneGraph) {
    PLD_GPU_OPEN(probe, testkit::options());
    const bool values = testkit::runsKernels(*probe);
    probe.reset();
    const GenOptions go = optionsHere();
    uint32_t cut = 0, total = 0;
    for (uint32_t seed : seeds()) {
        std::vector<GenGraph> whole, parts;
        for (uint32_t k = 0; k < 6; ++k) {
            whole.push_back(generate(seed * 8 + k, go));
            parts.push_back(whole.back());
            cutIntoGraphs(parts.back(), seed * 8 + k);
            cut += !parts.back().parts.empty(), ++total;
        }
        for (bool threads : {false, true}) {
            PackOptions po;
            po.threads = threads, po.packSeed = seed;
            const testkit::Case run = [&](Device& d) {
                const Captures a = flatten(runPacks(d, whole, po)), b = flatten(runPacks(d, parts, po));
                if (values) {
                    const std::string diff = testkit::difference(a, b);
                    EXPECT_EQ(diff, "") << "seed " << seed << ": the successive graphs' bytes differ from the whole's ("
                                        << (d.options().sync == SyncMode::Oracle ? "Oracle" : "Derived") << ")";
                }
                return b;
            };
            ASSERT_TRUE(testkit::derivedEqualsOracle(run)) << "seed " << seed;
        }
    }
    std::printf("[gpu-battery] %s: %u of %u graphs cut into successive graphs\n", testkit::executor().c_str(), cut, total);
    EXPECT_GT(cut, total / 3);
}

// The plan's M3, "Products": the generator's products in each of three states (produced in the reader's own graph;
// produced in a submission still in flight, or earlier in the same one; complete), read by graphs run alone and packed
// several to a submission: a reader's bytes are the same in each, and Derived equals Oracle in each.
TEST(Differential, AProductsReadersGiveTheSameBytesInEachState) {
    PLD_GPU_OPEN(probe, testkit::options());
    const bool values = testkit::runsKernels(*probe);
    probe.reset();
    const GenOptions go = optionsHere();
    for (uint32_t seed : seeds()) {
        const ProductScenario sc = productScenario(seed, go);
        for (uint32_t maxPack : {1u, 4u}) {
            PackOptions po;
            po.packSeed = seed, po.maxPack = maxPack;
            Captures first;
            for (Produced when : {Produced::Here, Produced::InFlight, Produced::Complete}) {
                const testkit::Case run = [&](Device& d) { return flatten(runProductScenario(d, sc, when, po)); };
                ASSERT_TRUE(testkit::derivedEqualsOracle(run)) << "seed " << seed << ", " << producedName(when);
                if (!values) continue;
                auto d = testkit::open();
                ASSERT_TRUE(d);
                const Captures c = run(*d);
                ASSERT_TRUE(testkit::noErrors(*d));
                if (when == Produced::Here) first = c;
                else ASSERT_EQ(testkit::difference(first, c), "") << "seed " << seed << ", pack of " << maxPack << ": "
                                                                   << producedName(when) << " against produced here";
            }
        }
    }
}

// The plan's M3: the poison mode runs the generator's fixed seeds twice with two patterns and gets the same bytes
// (nothing read what it did not write; no pass leaned on a discarded target), with products and successive graphs.
TEST(Poison, TheGeneratorsFixedSeedsGiveTheSameBytesUnderTwoPatterns) {
    PLD_GPU_OPEN(probe, testkit::options());
    const bool values = testkit::runsKernels(*probe);
    probe.reset();
    const GenOptions go = optionsHere();
    for (uint32_t seed : seeds()) {
        std::vector<GenGraph> graphs;
        for (uint32_t k = 0; k < 6; ++k) {
            graphs.push_back(generate(seed * 8 + k, go));
            if (k % 2) cutIntoGraphs(graphs.back(), seed * 8 + k);
        }
        const ProductScenario sc = productScenario(seed, go, 2);
        PackOptions po;
        po.packSeed = seed;
        bool equal = false;
        const testkit::Case run = [&](Device& d) {
            Captures c = flatten(runPacks(d, graphs, po));
            const Captures p = flatten(runProductScenario(d, sc, Produced::InFlight, po));
            c.insert(c.end(), p.begin(), p.end());
            return c;
        };
        ASSERT_TRUE(testkit::poisonRuns(run, equal)) << "seed " << seed;
        if (values) EXPECT_TRUE(equal) << "seed " << seed << ": the bytes depend on the poison pattern";
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
