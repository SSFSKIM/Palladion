// The differential generator (the plan's M2; differential.h): Derived equals Oracle bit for bit on every captured
// slot, on one thread and on many, in packs of one to four graphs a submission with up to three in flight, and a
// Derived device records no full dependency.
#include "differential.h"

#include "../../src/derive.h"

#include <cstdio>
#include <cstdlib>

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
    if (const std::string excluded = testkit::exclusion(*probe, "leadingBarrier"); !excluded.empty()) {
        go.oneList = true;
        std::printf("[gpu-battery] %s: each graph runs as one list (the manifest's exclusion leadingBarrier: %s)\n",
                    testkit::executor().c_str(), excluded.c_str());
    }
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

// Triage of a seed that fails (PALLADION_DIFFERENTIAL_TRIAGE=1, with the seed variables above): each graph's ops with
// the slot every capture copies, then Derived and Oracle each run `PALLADION_DIFFERENTIAL_RUNS` times (default 4), on
// one thread, and every run compared with the first of its mode and with the other mode's first. A capture that
// differs between runs of one mode is nondeterminism in the graph or the executor, not a dependency the derivation
// left out; one that differs only between the modes is the derivation's.
std::string describe(const Op& op) {
    static const char* kinds[] = {"compute", "render", "copy", "fill", "args"};
    std::string s = std::string(kinds[op.kind]) + " pass " + std::to_string(op.pass);
    auto f = [&](const char* name, uint32_t v) {
        if (v != ~0u) s += std::string(" ") + name + "=" + std::to_string(v);
    };
    f("dst", op.dst), f("src0", op.src0), f("src1", op.src1), f("texIn", op.texIn), f("texOut", op.texOut);
    f("args", op.args), f("color", op.color), f("depth", op.depth);
    if (op.loadColor) s += " loadColor";
    if (op.loadDepth) s += " loadDepth";
    if (op.degenerate) s += " degenerate";
    if (op.noVertices) s += " noVertices";
    if (op.zero) s += " zero";
    if (op.vertexWrite) s += " vertexWrite";
    if (op.fragmentWrite) s += " fragmentWrite";
    if (op.capture) s += " capture";
    if (!op.capture) s += " salt=" + std::to_string(op.salt) + " iters=" + std::to_string(op.iters);
    return s;
}

TEST(Differential, Triage) {
    const char* v = std::getenv("PALLADION_DIFFERENTIAL_TRIAGE");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "triage of a failing seed: PALLADION_DIFFERENTIAL_TRIAGE=1";
    const uint32_t runs = envOr("PALLADION_DIFFERENTIAL_RUNS", 4);
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    ASSERT_TRUE(probe) << why;
    GenOptions go;
    go.vertexWrites = vertexStores(*probe);
    probe.reset();
    for (uint32_t seed : seeds()) {
        std::vector<GenGraph> graphs;
        for (uint32_t k = 0; k < 6; ++k) graphs.push_back(generate(seed * 8 + k, go));
        uint32_t capture = 0;
        for (uint32_t gi = 0; gi < graphs.size(); ++gi) {
            std::printf("[triage] seed %u graph %u: %zu passes, %zu lists, %zu segments\n", seed, gi,
                        graphs[gi].g.passes.size(), graphs[gi].g.lists.size(), graphs[gi].g.segments.size());
            const auto dv = detail::derive(graphs[gi].g, detail::Api::Vulkan);
            for (const Op& op : graphs[gi].ops) {
                std::printf("[triage]   %s", describe(op).c_str());
                if (op.capture) std::printf("  <- capture %u", capture++);
                if (op.pass < dv->passes.size()) {
                    const detail::Dep& dep = dv->passes[op.pass].dep[detail::kSameEncoder];
                    const detail::Dep& early = dv->passes[op.pass].dep[detail::kEarlierList];
                    std::printf("  [list %u; same-list dep %x/%x -> %x/%x; earlier-list dep %x/%x -> %x/%x]",
                                dv->listOfPass[op.pass], dep.srcStages, dep.srcAccess, dep.dstStages, dep.dstAccess,
                                early.srcStages, early.srcAccess, early.dstStages, early.dstAccess);
                }
                std::printf("\n");
            }
        }
        PackOptions po;
        po.packSeed = seed;
        po.maxPack = envOr("PALLADION_DIFFERENTIAL_PACK", po.maxPack);
        po.inFlight = envOr("PALLADION_DIFFERENTIAL_IN_FLIGHT", po.inFlight);
        if (const uint32_t only = envOr("PALLADION_DIFFERENTIAL_GRAPH", ~0u); only < graphs.size()) {
            GenGraph keep = std::move(graphs[only]);
            graphs.clear();
            graphs.push_back(std::move(keep));
            std::printf("[triage] seed %u: graph %u alone (its captures from 0)\n", seed, only);
        }
        std::printf("[triage] seed %u: packs of at most %u graphs, %u submissions in flight\n", seed, po.maxPack,
                    po.inFlight);
        Captures first[2];
        for (int mode = 0; mode < 2; ++mode) {
            for (uint32_t r = 0; r < runs; ++r) {
                DeviceOptions o = testkit::options();
                o.sync = mode == 0 ? SyncMode::Derived : SyncMode::Oracle;
                auto d = testkit::open(o, &why);
                ASSERT_TRUE(d) << why;
                Captures flat;
                for (const auto& g : runPacks(*d, graphs, po)) flat.insert(flat.end(), g.begin(), g.end());
                ASSERT_TRUE(testkit::noErrors(*d));
                const char* name = mode == 0 ? "Derived" : "Oracle";
                // PALLADION_DIFFERENTIAL_SHOW: a capture whose first words each run prints.
                if (const uint32_t show = envOr("PALLADION_DIFFERENTIAL_SHOW", ~0u); show < flat.size()) {
                    const auto w = words(flat[show]);
                    std::printf("[triage] seed %u: %s run %u, capture %u:", seed, name, r, show);
                    for (size_t i = 0; i < std::min<size_t>(w.size(), 8); ++i) std::printf(" %08x", w[i]);
                    std::printf("\n");
                }
                if (r == 0) {
                    first[mode] = flat;
                    if (mode == 1) {
                        const std::string diff = testkit::difference(first[0], first[1]);
                        std::printf("[triage] seed %u: Derived run 0 against Oracle run 0: %s\n", seed,
                                    diff.empty() ? "equal" : diff.c_str());
                    }
                } else {
                    const std::string diff = testkit::difference(first[mode], flat);
                    std::printf("[triage] seed %u: %s run %u against its run 0: %s\n", seed, name, r,
                                diff.empty() ? "equal" : diff.c_str());
                }
            }
        }
    }
}

TEST(Differential, DerivedEqualsOracleOnOneThread) { differential(false); }
TEST(Differential, DerivedEqualsOracleOnManyThreads) { differential(true); }

}  // namespace
}  // namespace palladion::gpu::battery
