// The negative controls (the plan's M2): a device made with one part of the derivation removed (gpu.h, Mutation;
// only under PALLADION_GPU_MUTATIONS=1, which only run_battery.sh sets) changes a result where the hole can show on
// this GPU, each against an unmutated baseline. One of the in-list and earlier-list dependencies must change a
// fixed-seed graph of the generator (KosmicKrisp: recorded only); the upload dependency is run and its result recorded; the product, carried-slot, transfer-wait and completion-as-visibility holes have no GPU case in
// M2 (one queue, no graph across graphs on a GPU) and stand on the checker's witnesses (tests/symcheck_test.cpp).
//
// The hang rule: every kernel run here carries the mutation-safe mark, and on no executor is an indirect argument the
// GPU wrote used (an Apple device refuses one; HangRule.*): with an edge into that memory dropped, a dispatch sizes
// itself by stale words and runs until the watchdog ends it, which no count of differing captures can show.
#include "differential.h"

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

// Each mutation: the writer-reader pair, against its unmutated baseline (every run right and full-size first), then
// the generator's fixed seeds against Oracle, the seeds that differ named. The plan: each mutation that can show on a
// GPU changes at least one fixed-seed graph on the mini's Metal and on the L4; so each of InList and EarlierList that
// runs there must change one, arm by arm (C12's writer, 2026-12-12: a sum let one arm's power fall to zero unseen). On an
// executor that is not hardware (a CPU driver, or a translated one such as KosmicKrisp: the plan's residue 17) the
// counts are recorded and not required. A mutation that changes nothing on an executor is reported
// here, and the checker's witness (tests/symcheck_test.cpp) stands for it.
TEST(Mutations, InListAndEarlierListShow) {
    if (!mutationsAllowed()) GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    constexpr uint32_t n = 1u << 16, iters = 4000, runs = 8;
    const uint32_t seeds = envOr("PALLADION_MUTATION_SEEDS", 16);
    std::vector<std::pair<Mutation, uint32_t>> armDiffer;  // per arm run: seeds that differ
    Executor kind = Executor::Hardware;
    std::string oneList;  // the manifest's leadingBarrier: the earlier-list form skipped, the generator one list a graph
    {
        PLD_GPU_OPEN(d, testkit::options());
        oneList = testkit::exclusion(*d, "leadingBarrier");
    }
    for (const auto& [m, twoLists] : {std::pair{Mutation::InList, false}, std::pair{Mutation::EarlierList, true}}) {
        if (twoLists && !oneList.empty()) {
            std::printf("[gpu-battery] %s, mutation %s: skipped (the manifest's exclusion leadingBarrier: %s)\n",
                        testkit::executor().c_str(), mutationName(m), oneList.c_str());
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
            kind = d->facts().executor;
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
        armDiffer.push_back({m, differ});
        std::string named;
        for (uint32_t s : which) named += " " + std::to_string(s);
        std::printf("[gpu-battery] %s, mutation %s: the writer-reader pair differs from its baseline in %u of %u runs; "
                    "%u of %u generator seeds differ from Oracle%s%s\n",
                    testkit::executor().c_str(), mutationName(m), pair, runs, differ, seeds,
                    named.empty() ? "" : ": seeds", named.c_str());
        RecordProperty(std::string(mutationName(m)) + "_pair_differs", int(pair));
        RecordProperty(std::string(mutationName(m)) + "_seeds_differ", int(differ));
    }
    if (kind != Executor::Hardware) return;  // recorded, not required (residue 17)
    // Each arm that ran on its own: a mutation that changes no fixed-seed graph here has no negative control here.
    for (const auto& [m, differ] : armDiffer)
        EXPECT_GT(differ, 0u) << mutationName(m) << " changed no fixed-seed graph of the generator on "
                              << testkit::executor();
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
