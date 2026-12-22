// The differential generator (the plan's M2 and M3; differential.h): Derived equals Oracle bit for bit on every captured
// slot, on one thread and on many, in packs of one to four graphs a submission with up to three in flight, and a
// Derived device records no full dependency; graphs cut into successive graphs give the bytes of the whole ones; a
// product's readers give the same bytes in each of its three states; the poison mode's two patterns give one result.
#include "differential.h"

#include "../../src/derive.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>

namespace palladion::gpu::battery {

namespace {

// Seeds: PALLADION_DIFFERENTIAL_FIRST_SEED and PALLADION_DIFFERENTIAL_SEEDS (gpu-fuzz), else the fixed seeds.
std::vector<uint32_t> seeds() {
    const char* f = std::getenv("PALLADION_DIFFERENTIAL_FIRST_SEED");
    const char* n = std::getenv("PALLADION_DIFFERENTIAL_SEEDS");
    if ((!f || !*f) && (!n || !*n)) return fixedSeeds();
    const uint32_t first = envOr("PALLADION_DIFFERENTIAL_FIRST_SEED", 1), count = envOr("PALLADION_DIFFERENTIAL_SEEDS", 24);
    std::vector<uint32_t> s;
    for (uint32_t i = 0; i < count; ++i) s.push_back(first + i);
    return s;
}

// The generator's options on this device, as the battery runs it: vertex stores where the device has them, one list a
// graph under the manifest's exclusion leadingBarrier, and the share of direct draws made natively indexed from
// PALLADION_DIFFERENTIAL_INDEXED (percent; unset or 0: none, every graph as before; gpu-fuzz's indexed arm sets it).
GenOptions batteryOptions(Device& d) {
    GenOptions go;
    go.vertexWrites = vertexStores(d);
    go.indexedPercent = std::min(100u, envOr("PALLADION_DIFFERENTIAL_INDEXED", 0));
    if (go.indexedPercent)
        std::printf("[gpu-battery] %s: %u%% of direct draws natively indexed\n", testkit::executor().c_str(),
                    go.indexedPercent);
    if (const std::string excluded = testkit::exclusion(d, "leadingBarrier"); !excluded.empty()) {
        go.oneList = true;
        std::printf("[gpu-battery] %s: each graph runs as one list (the manifest's exclusion leadingBarrier: %s)\n",
                    testkit::executor().c_str(), excluded.c_str());
    }
    return go;
}

// The graphs a case dropped over its window (seedGraphs): one line, and the case fails when more than one was dropped and
// more than 1 in 100, so that a change of the generator cannot empty a window while the job stays green, and a single
// dropped graph never fails a short window.
struct Dropped {
    uint32_t graphs = 0, dropped = 0;
    std::string seeds;
    std::vector<GenGraph> of(uint32_t seed, const GenOptions& go) {
        const uint32_t before = dropped;
        auto g = seedGraphs(seed, go, dropped);
        graphs += 6;
        if (dropped != before) seeds += " " + std::to_string(seed);
        return g;
    }
    void report(const char* what) const {
        std::printf("[gpu-battery] %s, %s: %u of %u generated graphs dropped (no pass)%s%s\n", testkit::executor().c_str(),
                    what, dropped, graphs, seeds.empty() ? "" : ", seeds", seeds.c_str());
        EXPECT_FALSE(dropped > 1 && uint64_t(dropped) * 100 > graphs) << "more than 1 graph in 100 of the window has no pass";
    }
};

void differential(bool threads) {
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    testkit::Drained drained(probe);
    if (!probe) {
        if (testkit::required()) FAIL() << "no device: " << why;
        GTEST_SKIP() << "no device: " << why;
    }
    const GenOptions go = batteryOptions(*probe);
    // As the device read it, as the battery's other cases print it (#343: the L4's failing run showed no such line).
    std::printf("[gpu-battery] %s, %s: %s\n", testkit::executor().c_str(), threads ? "many threads" : "one thread",
                testkit::validationTag(*probe).c_str());
    probe.reset();
    {
        const std::vector<uint32_t> w = seeds();
        if (!w.empty())
            std::printf("[gpu-battery] %s: seeds %u..%u, mode warmed (a seed's graphs in packs on one device per seed, "
                        "memory recycled between them), %s\n",
                        testkit::executor().c_str(), w.front(), w.back(), threads ? "many threads" : "one thread");
    }
    Dropped dropped;
    // PALLADION_DIFFERENTIAL_SEED_LINES=1: a flushed line for each seed and each of its two devices before it runs, so a
    // process that dies with no text (a trap; PALLADION_GPU_TRAP_REPORT) names the seed it died in.
    const bool seedLines = std::getenv("PALLADION_DIFFERENTIAL_SEED_LINES") &&
                           std::string(std::getenv("PALLADION_DIFFERENTIAL_SEED_LINES")) == "1";
    for (uint32_t seed : seeds()) {
        const std::vector<GenGraph> graphs = dropped.of(seed, go);
        PackOptions po;
        po.threads = threads, po.packSeed = seed;
        uint32_t indexedDraws = 0;
        for (const GenGraph& G : graphs)
            indexedDraws += uint32_t(std::count_if(G.ops.begin(), G.ops.end(), [](const Op& op) { return op.indexed; }));
        const testkit::Case c = [&](Device& d) {
            if (seedLines) {
                std::printf("[seed] %s seed %u, %s device, %zu graphs, %u indexed draws\n", testkit::executor().c_str(),
                            seed, d.options().sync == SyncMode::Oracle ? "Oracle" : "Derived", graphs.size(),
                            indexedDraws);
                std::fflush(stdout);
            }
            const auto all = runPacks(d, graphs, po);
            Captures flat;
            for (const auto& g : all) flat.insert(flat.end(), g.begin(), g.end());
            return flat;
        };
        ASSERT_TRUE(testkit::derivedEqualsOracle(c)) << "seed " << seed << (threads ? ", many threads" : ", one thread");
    }
    dropped.report(threads ? "many threads" : "one thread");
}

// Triage of a seed that fails (PALLADION_DIFFERENTIAL_TRIAGE=1, with the seed variables above), in the battery's
// configuration (batteryOptions; one thread): each graph's ops with the slot every capture copies, then Derived and
// Oracle each run `PALLADION_DIFFERENTIAL_RUNS` times (default 4), and every run compared with the first of its mode
// and with the other mode's first. A capture that differs between runs of one mode is evidence of nondeterminism, in
// the graph, the executor or the synchronisation; it does not rule out a dependency the derivation left out, which can
// make Derived alternate while Oracle stays stable. Overrides: PALLADION_DIFFERENTIAL_ORIGINAL_CUTS=1 (the generator's
// own list cuts even under leadingBarrier), PALLADION_DIFFERENTIAL_THREADS=1 (each list on a thread of its own),
// PALLADION_DIFFERENTIAL_PACK, _IN_FLIGHT, _GRAPH and _SHOW (below). A count that is not a number, or is 0, is refused.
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
    // A count from the environment, at least 1: refused by name otherwise (a pack of 0 would divide by it).
    auto count = [](const char* name, uint32_t fallback, uint32_t& out) -> std::string {
        out = fallback;
        const char* v = std::getenv(name);
        if (!v || !*v) return {};
        char* end = nullptr;
        const unsigned long n = std::strtoul(v, &end, 10);
        if (*end || n == 0 || n > 0xFFFFFFFFul) return std::string(name) + "='" + v + "' is not a count of at least 1";
        out = uint32_t(n);
        return {};
    };
    PackOptions base;
    uint32_t runs = 0, maxPack = 0, inFlight = 0;
    for (const std::string& bad : {count("PALLADION_DIFFERENTIAL_RUNS", 4, runs),
                                   count("PALLADION_DIFFERENTIAL_PACK", base.maxPack, maxPack),
                                   count("PALLADION_DIFFERENTIAL_IN_FLIGHT", base.inFlight, inFlight)})
        ASSERT_EQ(bad, "");
    const char* cuts = std::getenv("PALLADION_DIFFERENTIAL_ORIGINAL_CUTS");
    const char* threads = std::getenv("PALLADION_DIFFERENTIAL_THREADS");
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    testkit::Drained drained(probe);
    ASSERT_TRUE(probe) << why;
    GenOptions go = batteryOptions(*probe);
    std::printf("[triage] %s: %s\n", testkit::executor().c_str(), testkit::validationTag(*probe).c_str());
    if (cuts && std::string(cuts) == "1") go.oneList = false, std::printf("[triage] the generator's own list cuts\n");
    probe.reset();
    Dropped dropped;
    for (uint32_t seed : seeds()) {
        std::vector<GenGraph> graphs = dropped.of(seed, go);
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
        po.maxPack = maxPack, po.inFlight = inFlight;
        po.threads = threads && std::string(threads) == "1";
        if (const uint32_t only = envOr("PALLADION_DIFFERENTIAL_GRAPH", ~0u); only < graphs.size()) {
            GenGraph keep = std::move(graphs[only]);
            graphs.clear();
            graphs.push_back(std::move(keep));
            std::printf("[triage] seed %u: graph %u alone (its captures from 0)\n", seed, only);
        }
        std::printf("[triage] seed %u: packs of at most %u graphs, %u submissions in flight, %s\n", seed, po.maxPack,
                    po.inFlight, po.threads ? "a thread a list" : "one thread");
        Captures first[2];
        for (int mode = 0; mode < 2; ++mode) {
            for (uint32_t r = 0; r < runs; ++r) {
                DeviceOptions o = testkit::options();
                o.sync = mode == 0 ? SyncMode::Derived : SyncMode::Oracle;
                auto d = testkit::open(o, &why);
                testkit::Drained drained(d);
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
    dropped.report("triage");
}

// The fresh-memory mode (PALLADION_DIFFERENTIAL_FRESH=1; the job gpu-fuzz-fresh): every graph of the window runs alone
// as the first graph of a Derived device opened for it, so that every buffer it uses is new. Issue #343 showed a fault
// only on the first use of the buffers, and the warmed run (above: a seed's graphs packed on one device per seed, so all
// but the first graph get memory the backend recycled) would hide it. The Oracle runs on one device per chunk: it orders
// everything, and recycled memory is dead at a graph's start (no graph reads what it did not write), so its bytes do not
// depend on the memory's history. The run does not stop at a failing graph: each prints one line at once ("FAIL seed S
// graph K"), and the case fails at the end with the list, so that a window's count of failing graphs is its result.
// Chunks of PALLADION_DIFFERENTIAL_CHUNK seeds (default 64) each print their graphs, failures and seconds per graph, and
// the projected time of the window, as they end.
TEST(Differential, FreshMemory) {
    const char* v = std::getenv("PALLADION_DIFFERENTIAL_FRESH");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "the fresh-memory mode: PALLADION_DIFFERENTIAL_FRESH=1";
    std::string why;
    auto probe = testkit::open(testkit::options(), &why);
    testkit::Drained drained(probe);
    if (!probe) {
        if (testkit::required()) FAIL() << "no device: " << why;
        GTEST_SKIP() << "no device: " << why;
    }
    const GenOptions go = batteryOptions(*probe);
    const std::string tag = testkit::validationTag(*probe);
    probe.reset();
    const std::vector<uint32_t> window = seeds();
    const uint32_t chunk = std::max(1u, envOr("PALLADION_DIFFERENTIAL_CHUNK", 64));
    if (window.empty()) FAIL() << "an empty window";
    std::printf("[gpu-fuzz] %s: seeds %u..%u, mode fresh-memory (each graph alone, the first on a Derived device of its "
                "own; Oracle on a device per chunk), chunks of %u seeds, %s\n",
                testkit::executor().c_str(), window.front(), window.back(), chunk, tag.c_str());
    std::fflush(stdout);
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    Dropped dropped;
    std::vector<std::string> failing;
    uint32_t graphsRun = 0, nonzero = 0;
    for (size_t c0 = 0; c0 < window.size(); c0 += chunk) {
        const auto chunkStart = Clock::now();
        const size_t c1 = std::min(window.size(), c0 + chunk);
        uint32_t chunkGraphs = 0, chunkFailing = 0;
        DeviceOptions oo = testkit::options();
        oo.sync = SyncMode::Oracle;
        auto oracle = testkit::open(oo, &why);
        testkit::Drained oracleDrained(oracle);
        ASSERT_TRUE(oracle) << why;
        for (size_t i = c0; i < c1; ++i) {
            const uint32_t seed = window[i];
            std::vector<GenGraph> graphs = dropped.of(seed, go);
            // The graph's index among the seed's graphs (as the triage's PALLADION_DIFFERENTIAL_GRAPH names it), and its
            // generator index.
            std::vector<uint32_t> genIndex;
            for (uint32_t k = 0; k < 6; ++k)
                if (!generate(seed * 8 + k, go).g.passes.empty()) genIndex.push_back(seed * 8 + k);
            for (uint32_t gi = 0; gi < graphs.size(); ++gi) {
                std::vector<GenGraph> alone;
                alone.push_back(std::move(graphs[gi]));
                PackOptions po;
                po.packSeed = seed;
                std::string bad;
                Captures got[2];
                {
                    DeviceOptions od = testkit::options();
                    od.sync = SyncMode::Derived;
                    auto d = testkit::open(od, &why);
                    testkit::Drained dd(d);
                    if (!d) {
                        bad = "no device: " + why;
                    } else {
                        for (const auto& gc : runPacks(*d, alone, po)) got[0].insert(got[0].end(), gc.begin(), gc.end());
                        if (auto r = testkit::noErrors(*d); !r) bad = std::string("Derived: ") + r.message();
                        else if (testkit::fullBarriers(*d) != 0) bad = "the Derived device recorded a full dependency";
                    }
                }
                const uint64_t errorsBefore = oracle->errorCount();
                for (const auto& gc : runPacks(*oracle, alone, po)) got[1].insert(got[1].end(), gc.begin(), gc.end());
                if (bad.empty() && oracle->errorCount() != errorsBefore) bad = "Oracle: an error counted";
                if (bad.empty() && (got[0].size() != alone[0].captures.size() || got[1].size() != got[0].size()))
                    bad = "a capture missing";
                if (bad.empty()) bad = testkit::difference(got[0], got[1]);
                nonzero += std::any_of(got[1].begin(), got[1].end(), [](const std::vector<uint8_t>& cap) {
                    return std::any_of(cap.begin(), cap.end(), [](uint8_t b) { return b != 0; });
                });
                ++graphsRun, ++chunkGraphs;
                if (!bad.empty()) {
                    ++chunkFailing;
                    const std::string id = std::to_string(seed) + "/" + std::to_string(gi);
                    failing.push_back(id);
                    std::printf("[gpu-fuzz] %s: FAIL seed %u graph %u (generate(%u)): %s\n", testkit::executor().c_str(),
                                seed, gi, genIndex.size() > gi ? genIndex[gi] : 0u, bad.c_str());
                    std::fflush(stdout);
                }
            }
        }
        ASSERT_TRUE(testkit::fullBarriers(*oracle) != 0) << "the Oracle device recorded no full dependency";
        const double chunkS = std::chrono::duration<double>(Clock::now() - chunkStart).count();
        const double allS = std::chrono::duration<double>(Clock::now() - start).count();
        const double perGraph = chunkGraphs ? chunkS / chunkGraphs : 0.0;
        std::printf("[gpu-fuzz] %s: chunk seeds %u..%u: %u graphs, %u failing (%zu so far), %.1f s, %.3f s a graph; "
                    "%.0f s so far, about %.0f s for the window\n",
                    testkit::executor().c_str(), window[c0], window[c1 - 1], chunkGraphs, chunkFailing, failing.size(),
                    chunkS, perGraph, allS, allS / double(c1) * double(window.size()));
        std::fflush(stdout);
    }
    std::string list;
    for (const std::string& f : failing) list += " " + f;
    std::printf("[gpu-fuzz] %s: fresh-memory, seeds %u..%u: %u graphs, %zu failing%s%s\n", testkit::executor().c_str(),
                window.front(), window.back(), graphsRun, failing.size(), failing.empty() ? "" : ":", list.c_str());
    dropped.report("fresh-memory");
    EXPECT_GT(nonzero, 0u) << "no graph captured a nonzero byte: the comparison is vacuous";
    EXPECT_TRUE(failing.empty()) << failing.size() << " graphs differ between Derived and Oracle (seed/graph):" << list;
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

// The same seeds with a third of the direct draws natively indexed (PALLADION_DIFFERENTIAL_INDEXED moves the share),
// each pack's index range uploaded at the head of its first submission: Derived equals Oracle, and an indexed draw
// draws what its plain twin draws (the same seed's graphs without the flag), so a fetch the upload did not precede shows.
TEST(Differential, IndexedDerivedEqualsOracleAndItsPlainTwin) {
    PLD_GPU_OPEN(probe, testkit::options());
    GenOptions go = batteryOptions(*probe);
    const bool values = testkit::runsKernels(*probe);
    probe.reset();
    GenOptions plain = go;
    plain.indexedPercent = 0;
    if (!go.indexedPercent) go.indexedPercent = 33;
    Dropped dropped;
    uint32_t indexed = 0, twinDiffers = 0;
    std::string twinSeeds;
    for (uint32_t seed : seeds()) {
        const std::vector<GenGraph> graphs = dropped.of(seed, go);
        uint32_t droppedPlain = 0;
        const std::vector<GenGraph> twins = seedGraphs(seed, plain, droppedPlain);
        for (const GenGraph& G : graphs)
            indexed += uint32_t(std::count_if(G.ops.begin(), G.ops.end(), [](const Op& op) { return op.indexed; }));
        PackOptions po;
        po.packSeed = seed;
        const testkit::Case c = [&](Device& d) { return flatten(runPacks(d, graphs, po)); };
        ASSERT_TRUE(testkit::derivedEqualsOracle(c)) << "seed " << seed << ", indexed";
        if (!values) continue;
        PLD_GPU_OPEN(d, testkit::options());
        const Captures a = flatten(runPacks(*d, graphs, po)), b = flatten(runPacks(*d, twins, po));
        if (!testkit::difference(a, b).empty()) ++twinDiffers, twinSeeds += " " + std::to_string(seed);
    }
    dropped.report("indexed");
    std::printf("[gpu-battery] %s, indexed: %u indexed draws over the window\n", testkit::executor().c_str(), indexed);
    EXPECT_GT(indexed, 0u) << "no draw of the window was indexed";
    EXPECT_EQ(twinDiffers, 0u) << "seeds whose indexed graphs differ from their plain twins:" << twinSeeds;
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
                testkit::Drained drained(d);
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
