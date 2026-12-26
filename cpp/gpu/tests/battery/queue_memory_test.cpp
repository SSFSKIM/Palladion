// Frames in flight in the same bytes, on a GPU (gpu.h, "The queue's memory"): a film whose share grows in its middle
// gives the bytes it gives with each frame's memory its own, and a device that drops the dependency each recording
// begins with is recorded beside the symbolic checker's witness, which carries it. The differential's units use the same
// memory in graphs of every shape (differential.h); here are the frame loop's.
#include "flow.h"

#include "../symcheck_witness.h"

#include <deque>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

// One frame: `iters` rounds of work into scratch, scratch into more scratch, and that read back. Every frame's words are
// its own (the salt), so a frame that met another's work in its memory reads wrong.
struct FilmFrame {
    uint32_t n = 0, salt = 0;
};
constexpr uint32_t kIters = 400;

// The frames of a film, `window` in flight, as a loop makes them: each is admitted for its need, recorded, submitted, and
// its frame let go. Each one's readback; `chunks`: how many chunks of the queue's memory they had.
std::vector<Captures> film(Device& d, const std::vector<FilmFrame>& frames, size_t window, std::vector<uint64_t>* chunks = nullptr) {
    Kernels k(d);
    auto write = k.compute(shaders::basics(), "csWrite"), scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    std::vector<Captures> out;
    std::vector<std::shared_ptr<Captured>> caps;
    std::deque<Serial> inFlight;
    if (!write || !scaleAdd) return out;
    for (const FilmFrame& x : frames) {
        Builder b;
        const uint64_t bytes = uint64_t(x.n) * 4;
        const uint32_t A = b.scratch(bytes), B = b.scratch(bytes), RB = b.readback(bytes);
        b.compute({{A, W, kStageCompute}});
        b.compute({{A, R, kStageCompute}, {B, W, kStageCompute}});
        b.copy(B, RB);
        const PassGraph g = b.build();
        Admission a = d.admit(d.frameBudget(), d.need(g));
        while (!a.frame && a.refused.waits() && !inFlight.empty()) {  // a growth at the bound: until the holders have ended
            d.wait(inFlight.front()), inFlight.pop_front(), d.reclaim();
            a = d.admit(d.frameBudget(), d.need(g));
        }
        if (!a.frame) {
            ADD_FAILURE() << "a frame of " << x.n << " words was not admitted: " << a.what;
            return out;
        }
        if (chunks)
            if (const uint64_t c = a.frame->queued()[0].chunk; c && (chunks->empty() || chunks->back() != c)) chunks->push_back(c);
        auto r = d.record(a.frame, g);
        caps.push_back(Captured::on(r, {RB}));
        const Serial s = recordAndSubmit(d, r, g, 0, *a.frame, [&](List& l, uint32_t p, Frame&) {
            if (p == 2) return l.copy(p, 0, 0, bytes);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.n = x.n;
            if (p == 0) {
                w.dst = e->address(0), w.salt = x.salt, w.iters = kIters;
                e->dispatch(write.get(), &w, sizeof w, (x.n + 63) / 64);
            } else {
                w.src = e->address(0), w.dst = e->address(1), w.scale = 5, w.salt = 1;
                e->dispatch(scaleAdd.get(), &w, sizeof w, (x.n + 63) / 64);
            }
            e->end();
            return true;
        });
        a.frame->release();
        if (!s) {
            ADD_FAILURE() << "a frame was refused: " << r->refusal();
            return out;
        }
        inFlight.push_back(s);
        if (inFlight.size() >= window) d.wait(inFlight.front()), inFlight.pop_front();
    }
    d.wait(d.mark());
    for (const auto& c : caps) out.push_back(c->get());
    return out;
}
// Of the frames, those whose bytes are not what the CPU knows they are.
uint32_t wrong(const std::vector<FilmFrame>& frames, const std::vector<Captures>& got) {
    uint32_t bad = 0;
    for (size_t f = 0; f < frames.size(); ++f) {
        if (f >= got.size() || got[f].size() != 1 || got[f][0].size() != size_t(frames[f].n) * 4) {
            ++bad;
            continue;
        }
        const auto v = words(got[f][0]);
        for (uint32_t i = 0; i < frames[f].n; ++i)
            if (v[i] != busy(mix(i, 0, frames[f].salt, i), kIters) * 5 + 1) {
                ++bad;
                break;
            }
    }
    return bad;
}
// A film whose frames need `small` words, from its middle on `large`, and at its end some of either: what frames in flight
// hold while a share grows, and joins of both sizes after.
std::vector<FilmFrame> growing(uint32_t small, uint32_t large, uint32_t count) {
    std::vector<FilmFrame> f;
    for (uint32_t i = 0; i < count; ++i) f.push_back({i < count / 3 || (i > 2 * count / 3 && i % 3) ? small : large, i + 1});
    return f;
}

TEST(QueueMemory, AFilmWhoseShareGrowsInItsMiddleGivesTheBytesOfFramesWithTheirOwnMemory) {
    const std::vector<FilmFrame> frames = growing(1u << 14, 1u << 16, 48);
    DeviceOptions shared = testkit::options(), own = shared;
    shared.queueMemory = true, own.queueMemory = false;
    // With room for all, and at a bound that holds the larger chunk and little beside it, where the growing frame waits for
    // the holders of the smaller one.
    for (const uint64_t limit : {uint64_t(0), uint64_t(1408) * 1024}) {
        SCOPED_TRACE("frame budget " + std::to_string(limit));
        shared.budgets.frame = limit;
        std::vector<uint64_t> chunks;
        std::vector<Captures> got[2];
        {
            PLD_GPU_OPEN(d, shared);
            got[0] = film(*d, frames, limit ? 2 : 4, &chunks);
            EXPECT_TRUE(testkit::noErrors(*d));
            if (testkit::runsKernels(*d)) EXPECT_EQ(wrong(frames, got[0]), 0u);
            EXPECT_EQ(d->frameBudget().used(), 0u);
        }
        EXPECT_GE(chunks.size(), 2u) << "the share never grew to a chunk of its own";
        PLD_GPU_OPEN(d, own);
        got[1] = film(*d, frames, 4);
        if (!testkit::runsKernels(*d)) continue;
        ASSERT_EQ(got[0].size(), got[1].size());
        for (size_t f = 0; f < frames.size(); ++f) EXPECT_EQ(testkit::difference(got[0][f], got[1][f]), "") << "frame " << f;
    }
}

// The dependency each recording begins with, dropped. Whether two submissions overlap is the GPU's to choose, so the
// device's count is recorded; the witness carries the mutation, run here as the other arms' are (mutations_test.cpp).
TEST(QueueMemory, FramesWithoutTheirFirstDependencyAreRecordedAndTheWitnessCarriesThem) {
    const char* v = std::getenv("PALLADION_GPU_MUTATIONS");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    std::vector<FilmFrame> frames;
    for (uint32_t i = 0; i < 48; ++i) frames.push_back({1u << 18, i + 1});
    DeviceOptions o = testkit::options();
    o.queueMemory = true, o.validation = false;
    uint32_t mutated = 0;
    bool runs = false;
    {
        PLD_GPU_OPEN(d, o);
        runs = testkit::runsKernels(*d);
        const auto got = film(*d, frames, 4);
        if (runs) ASSERT_EQ(wrong(frames, got), 0u) << "the unmutated device's frames are wrong";
    }
    {
        o.mutation = Mutation::QueueMemory;
        PLD_GPU_OPEN(d, o);
        const auto got = film(*d, frames, 4);
        if (runs) mutated = wrong(frames, got);
    }
    std::printf("[gpu-battery] %s, mutation %s: %u of %zu frames are wrong with the dependency dropped (recorded)\n",
                testkit::executor().c_str(), mutationName(Mutation::QueueMemory), mutated, frames.size());
    RecordProperty("queue_memory_wrong_frames", int(mutated));
    EXPECT_EQ(symwitness::run(Mutation::QueueMemory), "") << "the symbolic checker's witness did not stand";
}

}  // namespace
}  // namespace palladion::gpu::battery
