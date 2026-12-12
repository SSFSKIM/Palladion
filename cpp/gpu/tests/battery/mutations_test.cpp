// The negative controls (the plan's M2): a device made with one part of the derivation removed (gpu.h, Mutation;
// only under PALLADION_GPU_MUTATIONS=1, which only run_battery.sh sets) changes a result where the hole can show on
// this GPU. In-list and earlier-list dependencies are expected to show on every GPU; the upload dependency is run and
// its result recorded; the product, carried-slot, transfer-wait and completion-as-visibility holes have no GPU case in
// M2 (one queue, no graph across graphs on a GPU) and stand on the checker's witnesses (tests/symcheck_test.cpp).
//
// The hang rule: every kernel run here carries the mutation-safe mark, and on an Apple GPU no indirect argument the GPU
// wrote is used (the device refuses one; HangRule.*).
#include "differential.h"

#include <cstdlib>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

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

// Fixed seeds of the generator, heavier than the differential's own, on the mutated device against Oracle's results.
// The number of seeds whose captures differ.
uint32_t generatorShows(Mutation m, uint32_t seeds) {
    GenOptions go;
    go.width = 64, go.maxIters = 64, go.gpuArgs = !testkit::appleGpu();
    std::vector<GenGraph> graphs;
    for (uint32_t s = 0; s < seeds; ++s) graphs.push_back(generate(1000 + s, go));
    PackOptions po;
    DeviceOptions oo = testkit::options();
    oo.sync = SyncMode::Oracle;
    auto oracle = testkit::open(oo);
    if (!oracle) return 0;
    const auto want = runPacks(*oracle, graphs, po);
    EXPECT_TRUE(testkit::noErrors(*oracle));
    oracle.reset();
    DeviceOptions mo = testkit::options();
    mo.mutation = m;
    mo.validation = false;  // a mutated device's hazards are what it is for; the zero-error rule is the others'
    auto mutated = testkit::open(mo);
    if (!mutated) return 0;
    const auto got = runPacks(*mutated, graphs, po);
    uint32_t differ = 0;
    for (size_t i = 0; i < graphs.size() && i < got.size() && i < want.size(); ++i)
        differ += !testkit::difference(want[i], got[i]).empty();
    return differ;
}

void expectShows(Mutation m, bool twoLists) {
    if (!mutationsAllowed()) GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    constexpr uint32_t n = 1u << 16, iters = 4000;
    DeviceOptions o = testkit::options();
    o.mutation = m;
    o.validation = false;
    PLD_GPU_OPEN(d, o);
    uint32_t wrong = 0, runs = 8;
    for (uint32_t i = 0; i < runs; ++i) wrong += !writerThenReaderRight(writerThenReader(*d, twoLists, n, iters), n, iters);
    d.reset();
    const uint32_t seeds = wrong ? 0 : envOr("PALLADION_MUTATION_SEEDS", 16);
    const uint32_t differ = seeds ? generatorShows(m, seeds) : 0;
    std::printf("[gpu-battery] %s, mutation %s: the writer-reader pair wrong in %u of %u runs; %u of %u generator seeds "
                "differ from Oracle\n",
                testkit::executor().c_str(), mutationName(m), wrong, runs, differ, seeds);
    EXPECT_GT(wrong + differ, 0u) << "the mutation '" << mutationName(m) << "' changed no result on " << testkit::executor();
}

TEST(Mutations, InListShows) { expectShows(Mutation::InList, false); }
TEST(Mutations, EarlierListShows) { expectShows(Mutation::EarlierList, true); }

// The upload dependency dropped: a kernel reads a range whose staged copy is at the head of the same submission.
// Recorded, not required: whether it can show depends on the copy and the kernel overlapping on this GPU.
TEST(Mutations, UploadIsRecorded) {
    PLD_GPU_MUTATED(d, Mutation::Upload);
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    ASSERT_TRUE(scaleAdd);
    constexpr uint32_t n = 1u << 22;  // 16 MiB: a copy long enough to be running when the kernel starts
    uint32_t wrong = 0, runs = 4;
    for (uint32_t run = 0; run < runs; ++run) {
        auto range = d->allocate(d->residentBudget(), n * 4, "upload control");
        ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
        {
            auto st = d->stage(range);
            ASSERT_EQ(st->bytes().size(), n * 4u);
            auto* w = reinterpret_cast<uint32_t*>(st->bytes().data());
            for (uint32_t i = 0; i < n; ++i) w[i] = i ^ (run << 24);
            ASSERT_TRUE(st->commit());
        }
        Builder b;
        const uint32_t out = b.readback(n * 4);
        b.compute({{out, W, kStageCompute}});
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        auto captured = Captured::on(r, {out});  // readable in the hook, not once the recording is done
        const Pin pin = r->pin(range);
        ASSERT_TRUE(pin.ok());
        List* l = r->list(0);
        PassEncoder* e = l->compute(0);
        ASSERT_TRUE(e);
        WritePush w;
        w.src = pin.address, w.dst = e->address(0), w.n = n, w.scale = 1, w.salt = 0;
        e->dispatch(scaleAdd.get(), &w, sizeof w, n / 64);
        e->end();
        ASSERT_TRUE(l->end());
        const SegmentRef ref{r, 0};
        d->wait(d->submit({&ref, 1}));
        const auto got = captured->get()[0];
        ASSERT_EQ(got.size(), n * 4u);
        const auto* v = reinterpret_cast<const uint32_t*>(got.data());
        for (uint32_t i = 0; i < n; ++i)
            if (v[i] != (i ^ (run << 24))) {
                ++wrong;
                break;
            }
        f->release();
        range->retire();
    }
    std::printf("[gpu-battery] %s, mutation upload: a kernel read the range wrong in %u of %u runs\n",
                testkit::executor().c_str(), wrong, runs);
    RecordProperty("upload_wrong_runs", int(wrong));
}

}  // namespace
}  // namespace palladion::gpu::battery
