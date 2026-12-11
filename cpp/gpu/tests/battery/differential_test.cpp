// The differential generator (the plan's M2; differential.h): Derived equals Oracle bit for bit on every captured
// slot, on one thread and on many, in packs of one to four graphs a submission with up to three in flight, and a
// Derived device records no full dependency.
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

}  // namespace
}  // namespace palladion::gpu::battery
