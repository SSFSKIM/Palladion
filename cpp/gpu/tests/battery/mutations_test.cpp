// The negative controls (the plan's M2): a device made with one part of the derivation removed (gpu.h, Mutation;
// only under PALLADION_GPU_MUTATIONS=1, which only run_battery.sh sets) changes a result where the hole can show on
// this GPU, each against an unmutated baseline. Each of the in-list and earlier-list arms is carried by the device
// where it detects the arm, else by the checker's witness, and says which in a fixed line (the plan's L40S row); the
// upload dependency is run and its result recorded; the product, carried-slot, transfer-wait and
// completion-as-visibility holes have no GPU case in M2 (one queue, no graph across graphs on a GPU) and stand on the
// checker's witnesses (tests/symcheck_test.cpp).
//
// The hang rule: every kernel run here carries the mutation-safe mark, and on no executor is an indirect argument the
// GPU wrote used (an Apple device refuses one; HangRule.*): with an edge into that memory dropped, a dispatch sizes
// itself by stale words and runs until the watchdog ends it, which no count of differing captures can show.
#include "differential.h"
#include "verdicts.h"

#include "../symcheck_witness.h"

#include <gtest/gtest-spi.h>

#include <algorithm>
#include <cstdlib>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

// PALLADION_MUTATION_VALIDATION=1: beside InListAndEarlierListShow's runs, which stay unvalidated and alone decide
// its counts, a diagnostic reruns the pair and each generator seed on validated Derived devices (mutated, and the
// generator's unmutated too) and prints what validation rejected and counted, so whether synchronisation validation
// flags a dropped dependency is recorded. Never required.
bool mutationValidation() {
    const char* v = std::getenv("PALLADION_MUTATION_VALIDATION");
    return v && std::string(v) == "1";
}

// A long or validated run (PALLADION_MUTATION_VALIDATION=1, or more seeds than the default 16) names every device of
// the case before it opens, and every pack of the validated diagnostic before its first submission, each line flushed,
// so a run the watchdog ends says where it was; at the defaults the log is as it was. (The generator's unvalidated
// devices and packs are named always: generatorShows, PackOptions::log.)
bool namedRun(uint32_t seeds) { return mutationValidation() || seeds > 16; }
void named(bool on, const std::string& what) {
    if (!on) return;
    std::printf("[gpu-battery] %s, %s: opens\n", testkit::executor().c_str(), what.c_str());
    std::fflush(stdout);
}

bool mutationsAllowed() {
    const char* v = std::getenv("PALLADION_GPU_MUTATIONS");
    return v && std::string(v) == "1";
}

#define PLD_GPU_MUTATED(dev, m)                                                                       \
    if (!mutationsAllowed()) GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)"; \
    DeviceOptions dev##Opts_ = testkit::options();                                                      \
    dev##Opts_.mutation = (m);                                                                          \
    PLD_GPU_OPEN(dev, dev##Opts_)

// A writer with work enough to still be running when an unordered reader starts, then the reader, then a copy out:
// in one list, or with the reader in a second list of the same segment.
Captures writerThenReader(Device& d, bool twoLists, uint32_t n, uint32_t iters) {
    Kernels k(d);
    auto write = k.compute(shaders::basics(), "csWrite"), scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    Builder b;
    const uint32_t A = b.scratch(n * 4), B = b.scratch(n * 4), RB = b.readback(n * 4);
    b.compute({{A, W, kStageCompute}});
    b.compute({{A, R, kStageCompute}, {B, W, kStageCompute}});
    b.copy(B, RB);
    if (twoLists) b.lists({1});
    const PassGraph g = b.build();
    return runGraph(
        d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == 2) return l.copy(p, 0, 0, n * 4);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.n = n;
            if (p == 0) {
                w.dst = e->address(0), w.salt = 9, w.iters = iters;
                e->dispatch(write.get(), &w, sizeof w, n / 64);
            } else {
                w.src = e->address(0), w.dst = e->address(1), w.scale = 5, w.salt = 1;
                e->dispatch(scaleAdd.get(), &w, sizeof w, n / 64);
            }
            e->end();
            return true;
        },
        {RB});
}

bool writerThenReaderRight(const Captures& c, uint32_t n, uint32_t iters) {
    if (c.size() != 1) return false;
    const auto v = words(c[0]);
    for (uint32_t i = 0; i < n; ++i)
        if (v[i] != busy(mix(i, 0, 9, i), iters) * 5 + 1) return false;
    return true;
}

// PALLADION_MUTATION_VALIDATION's diagnostic for the generator: each seed alone on a validated Derived device of its
// own, mutated by `mm` (a reported hazard fails its submission and invalidates the recording's later segments): how
// many seeds validation rejected or counted an error against, and the errors, printed. Its captures are not compared:
// the counts the case requires come from the unvalidated run alone.
void validatedSeeds(const std::vector<GenGraph>& graphs, PackOptions po, Mutation arm, Mutation mm) {
    DeviceOptions o = testkit::options();
    o.sync = SyncMode::Derived, o.mutation = mm;
    const bool name = namedRun(uint32_t(graphs.size()));
    const std::string device = std::string("mutation ") + mutationName(arm) +
                               "'s generator, a validated Derived device" +
                               (mm == Mutation::None ? "" : std::string(" mutated ") + mutationName(mm));
    const uint32_t base = po.firstSeed;
    uint32_t rejected = 0, flagged = 0;
    uint64_t errors = 0;
    std::string first;
    for (size_t i = 0; i < graphs.size(); ++i) {
        const GenGraph& g = graphs[i];
        const uint32_t seed = base + uint32_t(i);
        named(name, device + ", seed " + std::to_string(seed));
        po.log = name ? testkit::executor() + ", " + device : std::string();
        po.firstSeed = seed;  // its one graph is this seed's
        auto d = testkit::open(o);
        testkit::Drained drained(d);  // at the end of the seed, after its counts: a rejection leaves work in flight
        if (!d) {
            ADD_FAILURE() << "no device";
            return;
        }
        ::testing::TestPartResultArray caught;
        std::string why;
        {
            ::testing::ScopedFakeTestPartResultReporter intercept(
                ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &caught);
            try {
                (void)runPacks(*d, {g}, po);
            } catch (const std::exception& e) {
                why = e.what();
            }
        }
        if (why.empty() && caught.size()) why = caught.GetTestPartResult(0).message();
        errors += d->errorCount();
        rejected += !why.empty();
        if (!why.empty() || d->errorCount())
            if (!flagged++) first = why;
    }
    std::printf("[gpu-battery] %s, mutation %s, generator under validation: %u of %zu seeds rejected, %u flagged; %llu "
                "error(s) counted%s%.300s\n",
                testkit::executor().c_str(), mutationName(mm), rejected, graphs.size(), flagged,
                (unsigned long long)errors, first.empty() ? "" : "; the first: ", first.c_str());
}

// Fixed seeds of the generator, heavier than the differential's own. The unmutated Derived device must equal Oracle on
// every seed (else a difference on the mutated one says nothing about the mutation); then the number of seeds whose
// captures on the mutated device differ from Oracle's, and which (`which`). Each device is named before it opens, and
// each pack before its first submission (PackOptions::log).
uint32_t generatorShows(Mutation m, uint32_t seeds, bool oneList, std::vector<uint32_t>& which) {
    GenOptions go;
    go.width = 64, go.maxIters = 64, go.gpuArgs = false, go.oneList = oneList;
    std::vector<GenGraph> graphs;
    for (uint32_t s = 0; s < seeds; ++s) graphs.push_back(generate(1000 + s, go));
    PackOptions po;
    po.firstSeed = 1000;
    // The unmutated Derived baseline runs under the mutated run's options (validation off: a mutated device's hazards
    // are what it is for), so the two differ only in the mutation; Oracle under the battery's own.
    auto run = [&](SyncMode sync, Mutation mm) -> std::vector<Captures> {
        DeviceOptions o = testkit::options();
        o.sync = sync, o.mutation = mm;
        if (sync == SyncMode::Derived) o.validation = false;
        po.log = testkit::executor() + ", mutation " + mutationName(m) + "'s generator, the " +
                 (sync == SyncMode::Oracle ? "Oracle" : "Derived") + " device" +
                 (mm == Mutation::None ? "" : std::string(" mutated ") + mutationName(mm));
        std::printf("[gpu-battery] %s: opens, seeds 1000 to %u\n", po.log.c_str(), 999 + seeds);
        std::fflush(stdout);
        auto d = testkit::open(o);
        testkit::Drained drained(d);
        if (!d) {
            ADD_FAILURE() << "no device";
            return {};
        }
        auto out = runPacks(*d, graphs, po);
        if (sync == SyncMode::Oracle) EXPECT_TRUE(testkit::noErrors(*d));
        return out;
    };
    const auto want = run(SyncMode::Oracle, Mutation::None);
    const auto derived = run(SyncMode::Derived, Mutation::None);
    if (want.size() != graphs.size() || derived.size() != graphs.size()) {
        ADD_FAILURE() << "the generator's seeds did not all run";
        return 0;
    }
    for (size_t i = 0; i < graphs.size(); ++i)
        if (const std::string diff = testkit::difference(want[i], derived[i]); !diff.empty()) {
            ADD_FAILURE() << "seed " << 1000 + i << ": unmutated Derived differs from Oracle: " << diff;
            return 0;
        }
    const auto got = run(SyncMode::Derived, m);
    uint32_t incomplete = 0;
    std::vector<uint32_t> at;
    const uint32_t differ = differingCaptures(want, got, incomplete, &at);
    for (uint32_t i : at) which.push_back(1000 + i);
    if (incomplete)
        std::printf("[gpu-battery] %s, mutation %s: %u of %zu seeds captured incompletely (not counted)\n",
                    testkit::executor().c_str(), mutationName(m), incomplete, graphs.size());
    po.log.clear();
    if (mutationValidation())
        for (Mutation mm : {Mutation::None, m}) validatedSeeds(graphs, po, m, mm);
    return differ;
}

// ---- The earlier-list arm's constructed pair (the plan's #343 item, ruling 5, its ruled form) -----------------------

// The named case's graph (copy_order_343_test.cpp's minimal graph): list 0 fills S0 and copies it to S1, list 1 copies
// S0 and S1 out. Under the earlier-list mutation list 1 loses its dependency on list 0's writes, its barrier and, with
// the fix, its head; the bare form on the L4 read wrong 4 of 4 without that barrier and right 8 of 8 with it first.
constexpr uint64_t kPairBytes = 256 * 4;
PassGraph namedCaseGraph(uint32_t& r2, uint32_t& r3) {
    Builder b;
    const uint32_t S0 = b.scratch(kPairBytes), S1 = b.scratch(kPairBytes);
    r2 = b.readback(kPairBytes), r3 = b.readback(kPairBytes);
    b.fill(S0), b.copy(S0, S1), b.copy(S0, r2), b.copy(S1, r3);
    return b.lists({2}).build();
}
// One execution of the named case's graph as the first graph of a device opened for it: whether both reads hold the
// run's word (false, with a failure added, when it could not run).
bool namedCaseRight(Mutation m, uint32_t run, bool& ran) {
    uint32_t r2 = 0, r3 = 0;
    const PassGraph g = namedCaseGraph(r2, r3);
    DeviceOptions o = testkit::options();
    o.mutation = m, o.validation = false;  // the pair differs only in the mutation, as the generator's arms do
    auto d = testkit::open(o);
    testkit::Drained drained(d);
    ran = false;
    if (!d) {
        ADD_FAILURE() << "no device for the constructed pair";
        return false;
    }
    const uint32_t word = 0x34300000u + 0x01010101u * (run + 1);
    const Captures out = runGraph(
        *d, g,
        [&g, word](List& l, uint32_t p, Frame&) {
            return g.passes[p].kind == PassKind::Fill ? l.fill(p, 0, kPairBytes, word) : l.copy(p, 0, 0, kPairBytes);
        },
        {r2, r3});
    if (out.size() != 2 || out[0].size() != kPairBytes || out[1].size() != kPairBytes) return false;
    ran = true;
    for (const auto& c : out)
        for (uint32_t w : words(c))
            if (w != word) return false;
    return true;
}
// The constructed pair `runs` times, control and mutant each on a device of its own: how many mutant runs read wrong.
// The control must read right every time.
uint32_t constructedPairShows(Mutation m, uint32_t runs) {
    uint32_t wrong = 0;
    for (uint32_t run = 0; run < runs; ++run) {
        bool ran = false;
        EXPECT_TRUE(namedCaseRight(Mutation::None, run, ran) && ran)
            << "the constructed pair's control (the named case, unmutated, on a new device) read wrong in run " << run;
        const bool right = namedCaseRight(m, run, ran);
        EXPECT_TRUE(ran) << "the constructed pair's mutant did not run whole in run " << run;
        wrong += ran && !right;
    }
    return wrong;
}

// The generator's seeds under mutation `m`, each graph alone as the first graph of a mutated device opened for it,
// against one Oracle device's captures: how many seeds differ. Measured, never required.
uint32_t generatorFreshShows(Mutation m, uint32_t seeds, bool oneList) {
    GenOptions go;
    go.width = 64, go.maxIters = 64, go.gpuArgs = false, go.oneList = oneList;
    std::vector<GenGraph> graphs;
    for (uint32_t s = 0; s < seeds; ++s) graphs.push_back(generate(1000 + s, go));
    PackOptions po;
    po.firstSeed = 1000;
    DeviceOptions oo = testkit::options();
    oo.sync = SyncMode::Oracle;
    std::vector<Captures> want;
    {
        auto oracle = testkit::open(oo);
        testkit::Drained drained(oracle);
        if (!oracle) return 0;
        want = runPacks(*oracle, graphs, po);
    }
    std::vector<Captures> got;
    for (size_t i = 0; i < graphs.size(); ++i) {
        DeviceOptions o = testkit::options();
        o.mutation = m, o.validation = false;
        auto d = testkit::open(o);
        testkit::Drained drained(d);
        std::vector<GenGraph> alone{graphs[i]};
        std::vector<Captures> one = d ? runPacks(*d, alone, po) : std::vector<Captures>{};
        got.push_back(one.empty() ? Captures{} : one[0]);
    }
    uint32_t incomplete = 0;
    return want.size() == got.size() ? differingCaptures(want, got, incomplete, nullptr) : 0;
}

// The writer-reader pair on `d`, `runs` times: how many captures differ from `baseline` (each must be full-size).
uint32_t pairDiffers(Device& d, bool twoLists, uint32_t n, uint32_t iters, uint32_t runs, const Captures& baseline) {
    uint32_t differ = 0;
    for (uint32_t i = 0; i < runs; ++i) {
        const Captures c = writerThenReader(d, twoLists, n, iters);
        if (c.size() != 1 || c[0].size() != n * 4u) {
            ADD_FAILURE() << "run " << i << ": no full capture";
            continue;
        }
        differ += !testkit::difference(baseline, c).empty();
    }
    return differ;
}

// The witness of `m`, run in this process (symcheck_witness.h, run: the body of the unit job's SymCheckWitness case
// the battery names): whether it ran and passed, any failure it reported counted against it and kept from this test's
// own result; `why`, what failed.
bool witnessStands(Mutation m, std::string& why) {
    ::testing::TestPartResultArray caught;
    {
        ::testing::ScopedFakeTestPartResultReporter intercept(
            ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &caught);
        try {
            why = symwitness::run(m);
        } catch (const std::exception& e) {
            why = std::string("threw: ") + e.what();
        }
    }
    for (int i = 0; i < caught.size(); ++i)
        if (caught.GetTestPartResult(i).failed()) why += std::string("\n") + caught.GetTestPartResult(i).message();
    return why.empty();
}

// Who carries the arm (verdicts.h, carrier), its fixed line and its properties: the device where it detected the arm;
// else the witness, run here first and passed; else nothing, and the case fails by name with no fixed line.
void carry(Mutation m, const ArmCounts& arm, const std::string& adapter, const std::string& driver) {
    std::string why;
    const bool device = deviceDetects(arm);
    const Carrier c = carrier(arm, !device && witnessStands(m, why));
    if (c == Carrier::None) {
        ADD_FAILURE() << "mutation " << mutationName(m) << " was detected on the device by no pair of its measure, "
                      << "and its witness " << armWitness(arm) << " did not pass when run here:\n" << why;
        ::testing::Test::RecordProperty(std::string(mutationName(m)) + "_carried_by", "none");
        return;
    }
    std::printf("%s\n", armLine(arm, c, testkit::executor(), adapter, driver).c_str());
    if (c == Carrier::Witness)
        std::printf("[gpu-battery] %s, mutation %s: not detected on the device by the arm's measure; the symbolic "
                    "checker's witness %s, run here, passed and carries it\n",
                    testkit::executor().c_str(), mutationName(m), armWitness(arm));
    std::fflush(stdout);
    ::testing::Test::RecordProperty(std::string(mutationName(m)) + "_carried_by",
                                    c == Carrier::Device ? "device" : "witness");
    if (c == Carrier::Witness)
        ::testing::Test::RecordProperty(std::string(mutationName(m)) + "_witness", armWitness(arm));
}

// Each mutation: the writer-reader pair, against its unmutated baseline (every run right and full-size first), then
// the generator's fixed seeds against Oracle, the seeds that differ named. The looser form, one rule on every device
// (the plan's L40S row, ruled 2026-12-15): each arm passes where the device detects it, by the arm's own measure
// (verdicts.h, deviceDetects), or where the symbolic checker's witness stands: the battery runs the exact witness case
// itself (witnessStands) and it passed, before it names it (verdicts.h, carrier). Per arm one fixed line,
// grepped by M7's closing, says which carried it with the device's counts (armLine), and the properties record it. On
// the L4 and the mini's Metal an arm carried by the witness, or a device count of zero, is a finding for the
// composite's writer read from that line, not a failure here. What fails here is a control (the unmutated pair wrong,
// unmutated Derived unequal to Oracle, the constructed pair's control wrong), or an arm carried by nothing: undetected,
// and its witness did not pass here.
TEST(Mutations, InListAndEarlierListShow) {
    if (!mutationsAllowed()) GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    constexpr uint32_t n = 1u << 16, iters = 4000, runs = 8;
    const uint32_t seeds = envOr("PALLADION_MUTATION_SEEDS", 16);
    constexpr uint32_t kConstructedRuns = 4;  // the bare case's count on the L4
    std::string oneList;  // the manifest's leadingBarrier: the earlier-list form skipped, the generator one list a graph
    std::string adapter, driver;
    {
        PLD_GPU_OPEN(d, testkit::options());
        oneList = testkit::exclusion(*d, "leadingBarrier");
        adapter = d->facts().adapter, driver = d->facts().driver;
    }
    for (const auto& [m, twoLists] : {std::pair{Mutation::InList, false}, std::pair{Mutation::EarlierList, true}}) {
        if (twoLists && !oneList.empty()) {
            // The device workload stays excluded; the arm goes through the checked witness alone, its counts "-".
            std::printf("[gpu-battery] %s, mutation %s: no device trials (the manifest's exclusion leadingBarrier: %s)\n",
                        testkit::executor().c_str(), mutationName(m), oneList.c_str());
            ArmCounts arm;
            arm.earlierList = true, arm.trials = false;
            carry(m, arm, adapter, driver);
            continue;
        }
        Captures baseline;
        const bool name = namedRun(seeds);
        {
            named(name, std::string("mutation ") + mutationName(m) + ", the pair's unmutated device");
            PLD_GPU_OPEN(d, testkit::options());
            uint32_t right = 0;
            for (uint32_t i = 0; i < runs; ++i) {
                const Captures c = writerThenReader(*d, twoLists, n, iters);
                if (c.size() == 1 && c[0].size() == n * 4u && writerThenReaderRight(c, n, iters)) right++, baseline = c;
            }
            ASSERT_EQ(right, runs) << "the unmutated pair (" << mutationName(m) << "'s form) was not right every run";
            EXPECT_TRUE(testkit::noErrors(*d));
        }
        uint32_t pair = 0;
        {
            DeviceOptions o = testkit::options();
            o.mutation = m;
            o.validation = false;
            named(name, std::string("mutation ") + mutationName(m) + ", the pair's mutated device");
            PLD_GPU_OPEN(d, o);
            pair = pairDiffers(*d, twoLists, n, iters, runs, baseline);
        }
        if (mutationValidation()) {  // the diagnostic beside it, on a validated mutated device; its result not counted
            DeviceOptions o = testkit::options();
            o.mutation = m;
            named(name, std::string("mutation ") + mutationName(m) + ", the pair's validated mutated device");
            auto v = testkit::open(o);
            testkit::Drained drained(v);
            ASSERT_TRUE(v);
            ::testing::TestPartResultArray caught;
            {
                ::testing::ScopedFakeTestPartResultReporter intercept(
                    ::testing::ScopedFakeTestPartResultReporter::INTERCEPT_ONLY_CURRENT_THREAD, &caught);
                try {
                    (void)pairDiffers(*v, twoLists, n, iters, runs, baseline);
                } catch (const std::exception&) {  // a rejected submission: its errors are counted below
                }
            }
            std::printf("[gpu-battery] %s, mutation %s, pair under validation: %llu error(s) counted in %u runs\n",
                        testkit::executor().c_str(), mutationName(m), (unsigned long long)v->errorCount(), runs);
        }
        std::vector<uint32_t> which;
        const uint32_t differ = generatorShows(m, seeds, !oneList.empty(), which);
        std::string named;
        for (uint32_t s : which) named += " " + std::to_string(s);
        std::printf("[gpu-battery] %s, mutation %s: the writer-reader pair differs from its baseline in %u of %u runs; "
                    "%u of %u generator seeds differ from Oracle%s%s\n",
                    testkit::executor().c_str(), mutationName(m), pair, runs, differ, seeds,
                    named.empty() ? "" : ": seeds", named.c_str());
        RecordProperty(std::string(mutationName(m)) + "_pair_differs", int(pair));
        RecordProperty(std::string(mutationName(m)) + "_seeds_differ", int(differ));
        ArmCounts arm;
        arm.earlierList = m == Mutation::EarlierList;
        arm.pair = pair, arm.runs = runs, arm.seeds = differ, arm.n = seeds;
        if (arm.earlierList) {
            // A constructed pair beside the seeded ones, each execution on a new device (the #343 item, ruling 5). The
            // seeded rate on new devices is measured beside, never detection.
            const uint32_t constructed = constructedPairShows(m, kConstructedRuns);
            const uint32_t fresh = generatorFreshShows(m, seeds, !oneList.empty());
            std::printf("[gpu-battery] %s, mutation %s: the constructed pair (the named case, list 1's dependency on "
                        "list 0's writes dropped; control and mutant each on a new device) reads wrong in %u of %u "
                        "runs, the control right in every run; %u of %u generator seeds differ from Oracle on new "
                        "devices (measured, not required)\n",
                        testkit::executor().c_str(), mutationName(m), constructed, kConstructedRuns, fresh, seeds);
            RecordProperty("EarlierList_constructed_wrong", int(constructed));
            RecordProperty("EarlierList_seeds_differ_fresh", int(fresh));
            arm.constructed = constructed, arm.k = kConstructedRuns, arm.fresh = fresh;
        }
        carry(m, arm, adapter, driver);
    }
}

// The upload dependency dropped: a kernel reads a range whose staged copy is at the head of the same submission. The
// same runs on an unmutated device first must all read the range right. The mutated runs are recorded and not
// required: whether the copy and the kernel overlap depends on the GPU (on Metal the head is an encoder of its own,
// and its producer barrier is what the mutation drops), so a mutated run that reads right says nothing either way;
// the checker's witness stands for the upload dependency.
// Runs on `d`: how many read the range wrong. Each capture must be full-size.
uint32_t uploadWrong(Device& d, uint32_t runs) {
    Kernels k(d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    if (!scaleAdd) return runs;
    constexpr uint32_t n = 1u << 22;  // 16 MiB: a copy long enough to be running when the kernel starts
    uint32_t wrong = 0;
    for (uint32_t run = 0; run < runs; ++run) {
        auto range = d.allocate(d.residentBudget(), n * 4, "upload control");
        EXPECT_EQ(range->state(), RangeState::Allocated) << range->refusal();
        if (range->state() != RangeState::Allocated) return runs;
        {
            auto st = d.stage(range);
            EXPECT_EQ(st->bytes().size(), n * 4u);
            if (st->bytes().size() != n * 4u) return runs;
            auto* w = reinterpret_cast<uint32_t*>(st->bytes().data());
            for (uint32_t i = 0; i < n; ++i) w[i] = i ^ (run << 24);
            if (!st->commit()) return runs;
        }
        Builder b;
        const uint32_t out = b.readback(n * 4);
        b.compute({{out, W, kStageCompute}});
        const PassGraph g = b.build();
        auto f = testkit::admit(d, g);
        if (!f) return runs;
        auto r = d.record(f, g);
        auto captured = Captured::on(r, {out});  // readable in the hook, not once the recording is done
        const Pin pin = r->pin(range);
        EXPECT_TRUE(pin.ok());
        List* l = r->list(0);
        PassEncoder* e = l->compute(0);
        if (!pin.ok() || !e) return runs;
        // Split by the device's groups per dispatch (lavapipe's is 65535, under the 65536 this needs whole): each
        // dispatch takes its own window of the range, the kernel's value being the source word's alone.
        const uint32_t step = std::min(n / 64, d.facts().limits.maxDispatch[0]) * 64;
        for (uint32_t at = 0; at < n; at += step) {
            WritePush w;
            w.src = pin.address + uint64_t(at) * 4, w.dst = e->address(0) + uint64_t(at) * 4;
            w.n = std::min(step, n - at), w.scale = 1, w.salt = 0;
            e->dispatch(scaleAdd.get(), &w, sizeof w, (w.n + 63) / 64);
        }
        e->end();
        EXPECT_TRUE(l->end());
        const SegmentRef ref{r, 0};
        d.wait(d.submit({&ref, 1}));
        const auto got = captured->get()[0];
        EXPECT_EQ(got.size(), n * 4u);
        if (got.size() != n * 4u) return runs;
        const auto* v = reinterpret_cast<const uint32_t*>(got.data());
        for (uint32_t i = 0; i < n; ++i)
            if (v[i] != (i ^ (run << 24))) {
                ++wrong;
                break;
            }
        f->release();
        range->retire();
    }
    return wrong;
}

TEST(Mutations, UploadIsRecorded) {
    if (!mutationsAllowed()) GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    constexpr uint32_t runs = 4;
    {
        PLD_GPU_OPEN(d, testkit::options());
        ASSERT_EQ(uploadWrong(*d, runs), 0u) << "the unmutated device read the uploaded range wrong";
        EXPECT_TRUE(testkit::noErrors(*d));
    }
    PLD_GPU_MUTATED(d, Mutation::Upload);
    const uint32_t wrong = uploadWrong(*d, runs);
    std::printf("[gpu-battery] %s, mutation upload: a kernel read the range wrong in %u of %u runs (recorded only)\n",
                testkit::executor().c_str(), wrong, runs);
    if (mutationValidation())  // this device validates as the run does
        std::printf("[gpu-battery] %s, mutation upload: %llu error(s) counted (validation %s)\n",
                    testkit::executor().c_str(), (unsigned long long)d->errorCount(),
                    d->validationState().api ? "on" : "off");
    RecordProperty("upload_wrong_runs", int(wrong));
}

}  // namespace
}  // namespace palladion::gpu::battery
