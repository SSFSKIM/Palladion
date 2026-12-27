// The queue's memory (gpu.h, "The queue's memory") on the trace device: which slots are placed there and where, the
// dependency a recording begins with, what its frames are charged as they come and go, how a larger chunk takes a
// smaller one's place under frames that hold it, and what each refusal says. The order of what runs is
// symcheck_test.cpp's to judge; that the bytes are right, the battery's.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "builder.h"

#include <gtest/gtest.h>

#include <atomic>
#include <array>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

constexpr uint64_t MiB = 1024 * 1024;
constexpr size_t kBytes = 0, kTex = 1;  // of Frame::queued

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    explicit Fixture(uint64_t limit = 64 * MiB, DeviceClass c = DeviceClass::VulkanCore, DeviceOptions o = {}) {
        if (!o.queueMemory) o.queueMemory = true;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = limit;
        o.reclaimKeptMs = 600'000, o.reclaimThread = false;
        t = TraceDevice::create(c, o);
    }
    ~Fixture() {
        t->completeAll();
        EXPECT_EQ(t->badFrees(), 0u);
        EXPECT_EQ(t->lifetimeViolations(), 0u) << t->lastLifetimeViolation();
        EXPECT_EQ(detail::budgetUnderruns(t->device()), 0u) << "a budget was credited past what it had charged";
        EXPECT_EQ(root().used(), 0u) << "a charge is left with no frame";
    }
    Device& d() { return t->device(); }
    Budget& root() { return d().frameBudget(); }
    Admission ask(const Reservation& r, Budget* b = nullptr) { return d().admit(b ? *b : root(), r); }
    std::shared_ptr<Frame> admit(const Reservation& r, Budget* b = nullptr) {
        Admission a = ask(r, b);
        EXPECT_TRUE(a.frame) << a.what;
        return a.frame;
    }
    // Every pass of `g` recorded on `f`.
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const PassGraph& g) {
        auto r = d().record(f, g);
        for (uint32_t l = 0; l < g.lists.size() && r->state() == RecordingState::Recording; ++l) {
            List* list = r->list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p)
                if (PassEncoder* e = list->compute(p)) e->end();
            list->end();
        }
        return r;
    }
    Serial submit(const std::shared_ptr<Recording>& r) {
        std::vector<SegmentRef> refs;
        for (uint32_t s = 0; s < r->segments(); ++s) refs.push_back({r, s});
        return d().submit(refs);
    }
    // Where each slot of the recording submission `s` carries is.
    std::vector<Location> places(Serial s, size_t segment = 0) { return t->submission(s)->segments[segment].slotPlace; }
    uint64_t held() { return t->framePool().bytes; }
};

// A share of `bytes` and of `textures` of the queue's memory, beside `own` bytes of scratch.
Reservation share(uint64_t bytes, uint64_t textures = 0, uint64_t own = 0) {
    Reservation r;
    r.queueScratch = bytes, r.queueTextures = textures, r.scratch = own;
    return r;
}
// A graph that writes `bytes` of scratch and then reads it, and a texture when `side`.
PassGraph blur(uint64_t bytes, uint32_t side = 0) {
    Builder b;
    const uint32_t s = b.scratch(bytes);
    if (!side) {
        b.compute({{s, W, kStageCompute}});
        b.compute({{s, R, kStageCompute}});
        return b.build();
    }
    const uint32_t x = b.texture(kTexStorage | kTexSampled, Format::RGBA8Unorm, side, side);
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {x, W, kStageCompute}});
    b.compute({{x, R, kStageCompute}});
    return b.build();
}

// ---- What is placed there ------------------------------------------------------------------------------------------

TEST(QueueMemory, NeedSharesWhatLivesInsideOneGraphAndReservesTheRest) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch(1000), kept = b.scratch(2000), st = b.stream(256), x = b.texture(), rb = b.readback(512);
    b.slot(kept).kept = true;
    b.compute({{s, W, kStageCompute}, {kept, W, kStageCompute}, {st, R, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {x, W, kStageCompute}, {rb, W, kStageCompute}});
    const Reservation r = f.d().need(b.build());
    EXPECT_EQ(r.queueScratch, 1024u);
    EXPECT_EQ(r.scratch, 2048u);
    EXPECT_EQ(r.queueTextures, 16u * 16 * 4);
    EXPECT_EQ(r.textures, 0u);
    EXPECT_EQ(r.stream, 256u);
    EXPECT_EQ(r.total(), 2048u + 256 + 512) << "a share is counted beside the reservation, not in it";
}

TEST(QueueMemory, IsOffWhereEachSlotHasItsOwnMemoryAndWhereADependencyIsDropped) {
    const PassGraph g = blur(1 * MiB);
    const auto shares = [&](DeviceOptions o) {
        setenv("PALLADION_GPU_MUTATIONS", "1", 1);
        Fixture f(64 * MiB, DeviceClass::VulkanCore, o);
        unsetenv("PALLADION_GPU_MUTATIONS");
        return f.d().need(g).queueScratch != 0;
    };
    DeviceOptions o;
    EXPECT_TRUE(shares(o));
    o.poison = true;
    EXPECT_FALSE(shares(o));
    o = {}, o.mutation = Mutation::InList;
    EXPECT_FALSE(shares(o));
    o = {}, o.mutation = Mutation::QueueMemory;  // (no trace device opens with the guard: Device.OneThatCannotGuard...)
    EXPECT_TRUE(shares(o)) << "the mutation of its own dependency has nothing to drop";
    o = {}, o.queueMemory = false;
    EXPECT_FALSE(shares(o));
    // A share asked for where the device has none is the frame's own memory.
    Fixture f(64 * MiB, DeviceClass::VulkanCore, o);
    auto frame = f.admit(share(1 * MiB, 2 * MiB));
    EXPECT_EQ(frame->reserved(), 3 * MiB);
    EXPECT_EQ(frame->queued()[kBytes].chunk, 0u);
    frame->release();
}

TEST(QueueMemory, IsOffUnlessAskedFor) {
    const auto shares = [](std::optional<bool> asked, const char* env) {
        DeviceOptions o;
        o.queueMemory = asked;
        const char* was = std::getenv("PALLADION_GPU_QUEUE_MEMORY");
        const std::string before = was ? was : "";
        env ? setenv("PALLADION_GPU_QUEUE_MEMORY", env, 1) : unsetenv("PALLADION_GPU_QUEUE_MEMORY");
        auto t = TraceDevice::create(DeviceClass::VulkanCore, o);
        was ? setenv("PALLADION_GPU_QUEUE_MEMORY", before.c_str(), 1) : unsetenv("PALLADION_GPU_QUEUE_MEMORY");
        return t->device().need(blur(1 * MiB)).queueScratch != 0;
    };
    EXPECT_FALSE(shares({}, nullptr));
    EXPECT_FALSE(shares({}, "0"));
    EXPECT_TRUE(shares({}, "1"));
    EXPECT_TRUE(shares(true, nullptr));
    EXPECT_FALSE(shares(false, "1"));
}

// Two frames in flight, each with its own recording: the same bytes, the same images, one charge.
TEST(QueueMemory, FramesInFlightUseTheSameBytesInTurn) {
    Fixture f;
    const PassGraph g = blur(1 * MiB, 256);
    const Reservation need = f.d().need(g);
    auto a = f.admit(need), b = f.admit(need);
    EXPECT_EQ(f.d().queueCharge(need)[kBytes], 1 * MiB);
    EXPECT_EQ(f.d().queueCharge(need)[kTex], 256 * 1024u);
    EXPECT_EQ(f.root().used(), 1 * MiB + 256 * 1024);
    EXPECT_EQ(f.held(), 1 * MiB + 256 * 1024);
    for (size_t i : {kBytes, kTex}) {
        EXPECT_NE(a->queued()[i].chunk, 0u);
        EXPECT_EQ(a->queued()[i].chunk, b->queued()[i].chunk);
        EXPECT_EQ(b->queued()[i].bytes, f.d().queueCharge(need)[i]);
    }
    EXPECT_NE(a->queued()[kBytes].chunk, a->queued()[kTex].chunk);
    EXPECT_EQ(a->reserved(), 0u);
    auto ra = f.record(a, g), rb = f.record(b, g);
    ASSERT_EQ(rb->state(), RecordingState::Recording) << rb->refusal();
    const auto pa = f.places(f.submit(ra)), pb = f.places(f.submit(rb));
    for (size_t s = 0; s < pa.size(); ++s) EXPECT_TRUE(pa[s].buffer == pb[s].buffer && pa[s].offset == pb[s].offset) << s;
    EXPECT_EQ(f.t->textures().made, 1u) << "a frame made the image that another has at the same place";
    a->release(), b->release(), ra.reset(), rb.reset();
    f.t->complete();
    EXPECT_EQ(f.root().used(), 1 * MiB + 256 * 1024) << "the charge went with the first of two frames";
    f.t->complete();
    EXPECT_EQ(f.root().used(), 0u);
    EXPECT_EQ(f.t->framePool().idleChunks, 2u);
    // A later frame takes the same chunks and image again.
    auto c = f.admit(need);
    auto rc = f.record(c, g);
    const auto pc = f.places(f.submit(rc));
    EXPECT_EQ(pc[0].buffer, pa[0].buffer);
    EXPECT_EQ(f.t->framePool().made, 2u);
    EXPECT_EQ(f.t->textures().made, 1u);
    c->release();
}

// Two graphs of one frame each begin at the start of the chunk; the slots of one graph never share a byte.
TEST(QueueMemory, EveryGraphBeginsAtItsStartAndNoTwoSlotsOfOneMeet) {
    Fixture f;
    Builder b;
    const uint32_t s0 = b.scratch(1000), s1 = b.scratch(3000), s2 = b.scratch(256);
    b.compute({{s0, W, kStageCompute}, {s1, W, kStageCompute}, {s2, W, kStageCompute}});
    const PassGraph g = b.build(), h = blur(4096);
    auto a = f.admit(share(5 * 1024));
    const auto pg = f.places(f.submit(f.record(a, g))), ph = f.places(f.submit(f.record(a, h)));
    EXPECT_EQ(pg[s0].offset, 0u);
    EXPECT_EQ(pg[s1].offset, 1024u);
    EXPECT_EQ(pg[s2].offset, 4096u);
    EXPECT_EQ(ph[0].offset, 0u);
    EXPECT_EQ(ph[0].buffer, pg[0].buffer);
    a->release();
}

// A graph too large for its frame's share is placed in the frame's own memory, whole, and counted there.
TEST(QueueMemory, AGraphItsShareDoesNotHoldTakesTheFramesOwnMemory) {
    Fixture f;
    auto a = f.admit(share(1 * MiB));
    EXPECT_EQ(a->shortfall(blur(1 * MiB)), 0u);
    EXPECT_EQ(a->shortfall(blur(2 * MiB)), 2 * MiB);
    auto r = f.d().record(a, blur(2 * MiB));
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_EQ(r->refusalShortfall(), 2 * MiB) << r->refusal();
    ASSERT_EQ(a->grow(blur(2 * MiB), nullptr), Grow::Granted);
    auto own = f.record(a, blur(2 * MiB));
    ASSERT_EQ(own->state(), RecordingState::Recording) << own->refusal();
    EXPECT_NE(f.places(f.submit(own))[0].buffer, a->queued()[kBytes].chunk);
    EXPECT_EQ(f.t->queueHeads().size(), 0u) << "a recording that uses none of the queue's memory waits for all before it";
    a->release();
}

// ---- What orders it ------------------------------------------------------------------------------------------------

// The recording begins with the full dependency, before its first pass, and there its textures' contents are dead; the
// passes after it wait for what they did before.
TEST(QueueMemory, ARecordingBeginsBehindEverythingBeforeItAndItsTexturesDieThere) {
    Fixture f;
    const PassGraph g = blur(1 * MiB, 64);
    auto a = f.admit(f.d().need(g));
    auto r = f.record(a, g);
    const auto rec = f.t->submission(f.submit(r));
    const std::vector<detail::Command>& c = rec->segments[0].lists[0];
    ASSERT_FALSE(c.empty());
    ASSERT_EQ(c[0].kind, detail::Command::Barrier) << "the first pass runs before the dependency";
    EXPECT_TRUE(c[0].barrier.queue);
    EXPECT_EQ(c[0].barrier.dep, detail::kFullDep);
    EXPECT_FALSE(c[0].barrier.full) << "counted as the oracle's";
    size_t heads = 0;
    for (const detail::Command& x : c) heads += x.kind == detail::Command::Barrier && x.barrier.queue;
    EXPECT_EQ(heads, 1u);
    const auto h = f.t->queueHeads();
    ASSERT_EQ(h.size(), 1u);
    EXPECT_EQ(h[0].pass, 0u);
    EXPECT_EQ(h[0].dead.size(), 1u) << "the texture leaves UNDEFINED somewhere else than in the dependency";
    EXPECT_EQ(f.t->textures().reused, 0u) << "its image was made ready at the submission's head, outside that dependency";
    a->release();
}

// On Metal a consumer barrier orders its own encoder alone, so every encoder from the first use on has one.
TEST(QueueMemory, OnMetalEveryEncoderFromTheFirstUseOnOrdersItself) {
    Fixture f(64 * MiB, DeviceClass::AppleTile);
    Builder b;
    const uint32_t s = b.scratch(1 * MiB), rb = b.readback(256);
    b.compute({{rb, W, kStageCompute}});
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}});
    b.lists({1, 2});  // a list begins an encoder
    const PassGraph g = b.build();
    auto a = f.admit(f.d().need(g));
    auto r = f.record(a, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    f.submit(r);
    const auto h = f.t->queueHeads();
    ASSERT_GE(h.size(), 2u);
    for (size_t i = 1; i < h.size(); ++i) EXPECT_GT(h[i].pass, h[i - 1].pass);
    EXPECT_EQ(h.back().pass, 2u);
    a->release();
}

// What a segment leaves for the next in the queue's memory, another recording may write over between two submissions.
TEST(QueueMemory, ARecordingThatUsesItGoesToTheQueueInOneSubmission) {
    Fixture f;
    Builder b;
    const uint32_t s = b.scratch(1 * MiB), t = b.scratch(64 * 1024), u = b.scratch(64 * 1024);
    b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    b.compute({{t, R, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {u, W, kStageCompute}});
    b.compute({{u, R, kStageCompute}});
    PassGraph g = b.lists({2}).segments({1}).build();
    g.pieces = false;
    auto a = f.admit(f.d().need(g));
    auto r = f.record(a, g), other = f.record(a, blur(4096));
    const SegmentRef first{r, 0}, between{other, 0};
    EXPECT_EQ(f.d().submit({&first, 1}), 0u);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("PassGraph::pieces"), std::string::npos) << r->refusal();
    r = f.record(a, g);
    const SegmentRef parted[3] = {{r, 0}, between, {r, 1}};
    EXPECT_EQ(f.d().submit(parted), 0u) << "another recording's work went between its segments";
    r = f.record(a, g), other = f.record(a, blur(4096));
    const SegmentRef whole[3] = {{r, 0}, {r, 1}, {other, 0}};
    EXPECT_NE(f.d().submit(whole), 0u) << r->refusal();
    a->release();

    // Said to go apart, only what one segment uses is there, and each segment that does begins with the dependency.
    g.pieces = true;
    EXPECT_EQ(f.d().need(g).queueScratch, 2u * 64 * 1024);
    EXPECT_EQ(f.d().need(g).scratch, 1 * MiB);
    auto p = f.admit(f.d().need(g));
    const size_t before = f.t->queueHeads().size();
    r = f.record(p, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    for (uint32_t seg : {0u, 1u}) {
        const SegmentRef ref{r, seg};
        EXPECT_NE(f.d().submit({&ref, 1}), 0u) << r->refusal();
    }
    const auto h = f.t->queueHeads();
    ASSERT_EQ(h.size(), before + 2);
    EXPECT_EQ(h[before].pass, 0u);
    EXPECT_EQ(h[before + 1].pass, 2u);
    p->release();
}

// ---- What it is charged ---------------------------------------------------------------------------------------------

// A share larger than the chunk that stands takes one of its own beside it. Later shares join the larger; the smaller
// goes idle with its last holder. Each budget is charged the largest share of each chunk under it.
TEST(QueueMemory, ALargerShareTakesAChunkOfItsOwnUnderFramesThatHoldTheOther) {
    Fixture f;
    auto a = f.admit(share(1 * MiB)), a2 = f.admit(share(1 * MiB));
    auto b = f.admit(share(4 * MiB));
    EXPECT_NE(a->queued()[kBytes].chunk, b->queued()[kBytes].chunk);
    EXPECT_EQ(f.root().used(), 5 * MiB);
    EXPECT_EQ(f.held(), 5 * MiB);
    auto c = f.admit(share(2 * MiB));
    EXPECT_EQ(c->queued()[kBytes].chunk, b->queued()[kBytes].chunk);
    EXPECT_EQ(c->queued()[kBytes].bytes, 2 * MiB) << "a frame is charged for more than it asked";
    EXPECT_EQ(f.root().used(), 5 * MiB) << "a chunk's bytes were charged twice";
    a->release();
    EXPECT_EQ(f.root().used(), 5 * MiB);
    a2->release();
    EXPECT_EQ(f.root().used(), 4 * MiB) << "the replaced chunk's charge did not go with its last holder";
    b->release();
    EXPECT_EQ(f.root().used(), 2 * MiB) << "the frame left alone is charged for its own share";
    EXPECT_EQ(f.t->framePool().idleBytes, 1 * MiB);
    c->release();
    EXPECT_EQ(f.root().used(), 0u);
    EXPECT_EQ(f.t->framePool().idleBytes, 5 * MiB);
    // The chunk that stood last serves a share of at least half its size; a smaller one takes one of its own size.
    auto d = f.admit(share(2 * MiB));
    EXPECT_EQ(f.t->framePool().idleBytes, 1 * MiB);
    d->release();
    auto e = f.admit(share(1 * MiB));
    EXPECT_EQ(f.t->framePool().idleBytes, 4 * MiB);
    e->release();
    EXPECT_EQ(f.t->framePool().made, 2u);
}

// Under children of one root: each is charged what its own frames share, the root the largest once.
TEST(QueueMemory, EachBudgetIsChargedTheLargestShareUnderIt) {
    Fixture f;
    Budget* one = f.root().child("one", 8 * MiB);
    Budget* two = f.root().child("two", 8 * MiB);
    auto a = f.admit(share(4 * MiB), one), b = f.admit(share(1 * MiB), two), c = f.admit(share(2 * MiB), two);
    EXPECT_EQ(one->used(), 4 * MiB);
    EXPECT_EQ(two->used(), 2 * MiB);
    EXPECT_EQ(f.root().used(), 4 * MiB);
    a->release();
    EXPECT_EQ(one->used(), 0u);
    EXPECT_EQ(two->used(), 2 * MiB);
    EXPECT_EQ(f.root().used(), 2 * MiB);
    c->release();
    EXPECT_EQ(two->used(), 1 * MiB);
    EXPECT_EQ(f.root().used(), 1 * MiB);
    b->release();
}

// The charge falls as the largest holder ends, and a request that fits in the difference is called then, though the
// chunk still has a holder.
TEST(QueueMemory, TheLargestHoldersEndGivesTheDifferenceBackAndCallsWhoWaitsForIt) {
    Fixture f;
    Budget* job = f.root().child("job", 8 * MiB);
    auto large = f.admit(share(4 * MiB), job), small = f.admit(share(1 * MiB), job);
    Reservation rest;
    rest.scratch = 4 * MiB;
    auto own = f.admit(rest, job);
    ASSERT_EQ(job->used(), 8 * MiB);
    rest.scratch = 3 * MiB;
    Admission w = f.ask(rest, job);
    ASSERT_TRUE(w.refused.waits());
    EXPECT_EQ(w.refused.bytes(), 3 * MiB);
    int calls = 0;
    ASSERT_TRUE(job->whenRoom(w.refused.ticket(), [&] { ++calls; }));
    EXPECT_EQ(calls, 0);
    large->release();
    EXPECT_EQ(calls, 1) << "the credit that came back with a holder left called nobody";
    EXPECT_EQ(job->used(), 5 * MiB);
    auto got = f.admit(rest, job);
    EXPECT_EQ(job->used(), 8 * MiB);
    small->release(), own->release();
    if (got) got->release();
}

// A refused share says what it would add: nothing where a frame there is charged as much, the difference where less.
TEST(QueueMemory, ARefusalNamesWhatTheAdmissionWouldAdd) {
    Fixture f;
    Budget* one = f.root().child("one", 8 * MiB);
    Budget* two = f.root().child("two", 8 * MiB);
    auto a = f.admit(share(4 * MiB), one), b = f.admit(share(1 * MiB), one);
    Reservation fill;
    fill.scratch = 4 * MiB;
    auto own = f.admit(fill, one);
    const auto bytes = [&](const Reservation& r, Budget* under) {
        Admission w = f.ask(r, under);
        EXPECT_TRUE(w.refused.waits()) << w.what;
        return w.refused.bytes();
    };
    EXPECT_EQ(bytes(share(4 * MiB, 0, 1 * MiB), one), 1 * MiB) << "a chunk its own budget is charged for already was counted";
    fill.scratch = 5 * MiB;
    auto other = f.admit(fill, two);
    EXPECT_EQ(bytes(share(4 * MiB), two), 4 * MiB) << "a budget that is charged nothing for the chunk";
    auto third = f.admit(share(2 * MiB), two);
    EXPECT_EQ(bytes(share(4 * MiB), two), 2 * MiB) << "what the share is charged above the largest there";
    EXPECT_EQ(bytes(share(8 * MiB), one), 8 * MiB) << "a chunk still to be made";
    a->release(), b->release(), own->release(), other->release(), third->release();
}

// With two chunks the frames take them in turn, and each is charged and let go as the one is.
TEST(QueueMemory, FramesTakeSeveralChunksInTurn) {
    DeviceOptions o;
    o.queueChunks = 2;
    Fixture f(64 * MiB, DeviceClass::VulkanCore, o);
    std::vector<std::shared_ptr<Frame>> a;
    for (int i = 0; i < 4; ++i) a.push_back(f.admit(share(2 * MiB)));
    const auto of = [&](size_t i) { return a[i]->queued()[kBytes].chunk; };
    EXPECT_NE(of(0), of(1));
    EXPECT_EQ(of(0), of(2));
    EXPECT_EQ(of(1), of(3));
    EXPECT_EQ(f.root().used(), 4 * MiB);
    a[0]->release(), a[2]->release();
    EXPECT_EQ(f.root().used(), 2 * MiB);
    const uint64_t first = of(1);
    a.push_back(f.admit(share(2 * MiB)));  // the first turn's chunk, idle meanwhile
    a.push_back(f.admit(share(2 * MiB)));
    EXPECT_NE(of(4), first);
    EXPECT_EQ(of(5), first);
    EXPECT_EQ(f.t->framePool().made, 2u);
    for (const auto& x : a) x->release();
    EXPECT_EQ(f.t->framePool().idleChunks, 2u);
}

// ---- A share that grows under frames in flight ----------------------------------------------------------------------

// At the bound, the frame whose share grew waits for the frames that hold the smaller chunk, which its refusal names; as
// the last of them ends, that chunk goes to its free for it, and it is served.
TEST(QueueMemory, AShareThatGrowsAtTheBoundWaitsForTheHoldersOfTheSmallerChunk) {
    Fixture f(8 * MiB);
    const PassGraph small = blur(3 * MiB), large = blur(6 * MiB);
    auto a = f.admit(f.d().need(small)), b = f.admit(f.d().need(small));
    auto ra = f.record(a, small), rb = f.record(b, small);
    f.submit(ra), f.submit(rb);
    a->release(), b->release();
    Admission w = f.ask(f.d().need(large));
    ASSERT_FALSE(w.frame);
    ASSERT_TRUE(w.refused.waits()) << "refused for good for memory that frames in flight will give back: " << w.what;
    EXPECT_EQ(w.refused.bytes(), 6 * MiB);
    EXPECT_NE(w.what.find("2 frame(s) hold the one of " + std::to_string(3 * MiB)), std::string::npos) << w.what;
    int calls = 0, rounds = 0;
    const auto wait = [&] { ASSERT_TRUE(f.root().whenRoom(w.refused.ticket(), [&] { ++calls; })); };
    wait();
    f.t->complete();
    w = f.ask(f.d().need(large));
    ASSERT_FALSE(w.frame) << "served beside a chunk that a frame still holds, past the bound";
    EXPECT_NE(w.what.find("1 frame(s)"), std::string::npos) << w.what;
    calls = 0;
    wait();
    EXPECT_EQ(calls, 0);
    f.t->complete();
    EXPECT_EQ(calls, 1) << "the last holder's end called nobody";
    EXPECT_EQ(f.root().used(), 0u) << "the smaller chunk's charge stayed behind";
    for (w = f.ask(f.d().need(large)); !w.frame && w.refused.waits() && rounds < 4; ++rounds) f.d().reclaim(), w = f.ask(f.d().need(large));
    ASSERT_TRUE(w.frame) << w.what;
    EXPECT_LE(rounds, 1);
    EXPECT_EQ(f.root().used(), 6 * MiB);
    EXPECT_EQ(f.held(), 6 * MiB) << "the smaller chunk was not freed for it";
    auto r = f.record(w.frame, large);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    f.submit(r);
    w.frame->release();
}

// With room for both, a share grows while frames in flight hold the smaller chunk: nobody waits, both are charged while
// both are held, and later frames of either size join the larger one.
TEST(QueueMemory, AShareGrowsInTheMiddleOfAFilmWithNoWait) {
    Fixture f(32 * MiB);
    const PassGraph small = blur(3 * MiB, 128), large = blur(6 * MiB, 512);
    std::vector<std::shared_ptr<Frame>> frames;
    const auto frame = [&](const PassGraph& g) {
        frames.push_back(f.admit(f.d().need(g)));
        auto r = f.record(frames.back(), g);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        f.submit(r);
        frames.back()->release();
    };
    for (int i = 0; i < 3; ++i) frame(small);
    for (int i = 0; i < 3; ++i) frame(large);
    const uint64_t sizeS = 3 * MiB + 64 * 1024, sizeL = 7 * MiB;  // 6 MiB of bytes and 1 of texture
    EXPECT_EQ(f.root().used(), sizeS + sizeL);
    for (int i = 0; i < 3; ++i) f.t->complete();
    EXPECT_EQ(f.root().used(), sizeL);
    frame(small);
    EXPECT_EQ(f.root().used(), sizeL);
    EXPECT_EQ(frames.back()->queued()[kBytes].chunk, frames[4]->queued()[kBytes].chunk);
    f.t->completeAll();
    EXPECT_EQ(f.root().used(), 0u);
    EXPECT_EQ(f.t->framePool().made, 4u);
}

// ---- One made at a time, and what a refusal of the device undoes ----------------------------------------------------

TEST(QueueMemory, OneIsMadeAtATimeAndWhoNeedsItIsCalledAsTheMakeEnds) {
    Fixture f;
    auto& core = detail::coreOf(f.d());
    core.armPark(detail::Core::ParkPoint::Growth);
    Admission a;
    std::thread t([&] { a = f.ask(share(2 * MiB)); });
    const bool parked = core.waitParked(detail::Core::ParkPoint::Growth, 5000);
    Admission b;
    int calls = 0;
    if (parked) {
        b = f.ask(share(2 * MiB));
        if (b.refused.waits()) f.root().whenRoom(b.refused.ticket(), [&] { ++calls; });
    }
    const int before = calls;
    core.releasePark(detail::Core::ParkPoint::Growth);
    t.join();
    ASSERT_TRUE(parked);
    ASSERT_TRUE(a.frame) << a.what;
    EXPECT_FALSE(b.frame) << "two frames' shares were made at once";
    EXPECT_EQ(b.refused.obstacle(), RoomObstacle::Bound) << b.what;
    EXPECT_EQ(before, 0);
    EXPECT_EQ(calls, 1);
    b = f.ask(share(2 * MiB));
    ASSERT_TRUE(b.frame) << b.what;
    EXPECT_EQ(b.frame->queued()[kBytes].chunk, a.frame->queued()[kBytes].chunk);
    EXPECT_EQ(f.t->framePool().made, 1u);
    a.frame->release(), b.frame->release();
}

TEST(QueueMemory, ARefusedMakeLeavesNothingChargedAndNoChunkStanding) {
    Fixture f;
    auto old = f.admit(share(1 * MiB));
    f.t->refuseAllocationsAfter(1);  // its own chunk is made, the queue's refused
    Admission a = f.ask(share(4 * MiB, 0, 2 * MiB));
    ASSERT_FALSE(a.frame);
    EXPECT_EQ(f.root().used(), 1 * MiB);
    f.t->refuseAllocationsAfter(~uint64_t(0));
    f.d().reclaim();
    EXPECT_EQ(f.held(), 1 * MiB) << "what a refused admission made is still the pool's";
    auto joins = f.admit(share(1 * MiB));
    EXPECT_EQ(joins->queued()[kBytes].chunk, old->queued()[kBytes].chunk) << "the chunk that was never made stands";
    auto b = f.admit(share(4 * MiB));
    EXPECT_EQ(f.root().used(), 5 * MiB);
    old->release(), joins->release(), b->release();
}

TEST(QueueMemory, AnImageTheDeviceRefusesIsARecordingsRefusalAndLeavesNone) {
    Fixture f;
    const PassGraph g = blur(1 * MiB, 64);
    auto a = f.admit(f.d().need(g));
    f.t->refuseTexturePlacementsAfter(0);
    auto r = f.d().record(a, g);
    ASSERT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("in the queue's memory"), std::string::npos) << r->refusal();
    f.t->refuseTexturePlacementsAfter(~uint64_t(0));
    r = f.record(a, g);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    a->release();
}

// With a border no texture may lie across (DeviceLimits::textureBorder), none in the queue's memory does; the share counts
// what the border leaves free, so a frame admitted for a graph records it there, and a smaller graph beside it too.
TEST(QueueMemory, NoTextureLiesAcrossABorder) {
    std::mt19937 rng(20251227);
    uint64_t moved = 0;
    for (int round = 0; round < 200; ++round) {
        const uint64_t border = uint64_t(64 * 1024) << (rng() % 5);
        DeviceOptions o;
        o.textureBorder = border;
        Fixture f(256 * MiB, DeviceClass::VulkanCore, o);
        const auto draw = [&](size_t most) {
            Builder b;
            for (size_t n = 1 + rng() % most; n--;)
                b.compute({{b.texture(kTexStorage, Format::R8Unorm, 1024, 1 + uint32_t(rng() % (border / 1024))), W, kStageCompute}});
            return b.build();
        };
        const PassGraph g = draw(12), few = draw(2);
        Reservation need = f.d().need(g);
        moved += need.queueTextures > needOf(g, f.d().deviceClass()).textures;
        EXPECT_EQ(need.textures, 0u);
        need.also(f.d().need(few));
        auto a = f.admit(need);
        ASSERT_TRUE(a);
        const uint64_t held = f.held();
        for (const PassGraph* x : {&g, &few}) {
            EXPECT_EQ(a->shortfall(*x), 0u);
            auto r = f.record(a, *x);
            ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
            f.submit(r);
        }
        EXPECT_EQ(f.held(), held) << "a texture went to other memory than the share";
        for (const TraceDevice::TexturePlace& p : f.t->texturePlaces())
            EXPECT_EQ(p.offset / border, (p.offset + p.bytes - 1) / border)
                << p.bytes << " bytes at " << p.offset << " lie across a multiple of " << border;
        EXPECT_GE(f.t->texturePlaces().size(), g.slots.size());
        a->release();
        if (HasFailure()) FAIL() << "round " << round << ", border " << border;
    }
    EXPECT_GT(moved, 50u);
}

// One larger than the border as the device places it has no share, and its recording is refused by name.
TEST(QueueMemory, ATextureLargerThanTheBorderIsRefusedByName) {
    DeviceOptions o;
    o.textureBorder = 64 * 1024;
    Fixture f(64 * MiB, DeviceClass::VulkanCore, o);
    f.t->scriptFootprint(65 * 1024);
    Builder b;
    b.compute({{b.texture(kTexStorage, Format::R8Unorm, 1024, 4), W, kStageCompute}});
    const PassGraph g = b.build();
    EXPECT_EQ(f.d().need(g).queueTextures, 0u);
    auto a = f.admit(share(0, 1 * MiB));
    auto r = f.d().record(a, g);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("a border no texture may lie across"), std::string::npos) << r->refusal();
    f.t->scriptFootprint(0);
    a->release();
}

// ---- Without loans, and a share as a loan ---------------------------------------------------------------------------

// A frame admitted without loans shares a chunk of its own size class alone. Where a larger one stands it has one of its own
// size, which no other frame joins and which changes nothing for them.
TEST(QueueMemory, AFrameWithoutLoansJoinsNoLargerChunk) {
    Fixture f;
    Reservation r = share(1 * MiB);
    r.noLoan = true;
    const auto chunk = [](const std::shared_ptr<Frame>& x) { return x->queued()[kBytes].chunk; };
    auto a = f.admit(share(4 * MiB)), b = f.admit(r);
    EXPECT_EQ(b->reserved(), 0u);
    EXPECT_EQ(b->queued()[kBytes].bytes, 1 * MiB);
    EXPECT_NE(chunk(b), 0u);
    EXPECT_NE(chunk(b), chunk(a));
    EXPECT_EQ(f.root().used(), 5 * MiB);
    auto rec = f.record(b, blur(1 * MiB));
    EXPECT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    rec->drop();
    auto other = f.admit(share(1 * MiB)), again = f.admit(r);
    EXPECT_EQ(chunk(other), chunk(a)) << "the chunk of a frame without loans took the larger one's place";
    EXPECT_NE(chunk(again), chunk(a));
    EXPECT_NE(chunk(again), chunk(b)) << "two frames share a chunk that is one's own";
    EXPECT_EQ(f.root().used(), 6 * MiB);
    b->release(), again->release(), other->release(), a->release();
    // With no larger chunk standing its chunk is as any other's.
    auto c = f.admit(r), d = f.admit(r), e = f.admit(share(1 * MiB));
    EXPECT_EQ(c->queued()[kBytes].bytes, 1 * MiB);
    EXPECT_EQ(chunk(d), chunk(c));
    EXPECT_EQ(chunk(e), chunk(c));
    EXPECT_EQ(f.root().used(), 1 * MiB);
    EXPECT_EQ(f.held(), 6 * MiB) << "a chunk was made where idle ones of its size were";
    c->release(), d->release(), e->release();
}

// The chunk that stands is no obstacle to a frame without loans: a budget that can hold what it asks for serves it at once.
TEST(QueueMemory, AFrameWithoutLoansIsServedBesideALargerChunkInTheRoomItAsksFor) {
    Fixture f;
    constexpr uint64_t kUnit = 128 * 1024;
    Budget* job = f.root().child("job", 34 * kUnit);  // 17 units take a chunk of 18, beside one of 16
    auto a = f.admit(share(8 * MiB));
    Reservation r = share(16 * kUnit + 1, 0, 16 * kUnit);
    r.noLoan = true;
    Admission w = f.ask(r, job);
    ASSERT_TRUE(w.frame) << w.what;
    EXPECT_EQ(job->used(), 34 * kUnit);
    EXPECT_EQ(w.frame->reserved(), 16 * kUnit);
    Admission second = f.ask(r, job);
    EXPECT_TRUE(second.refused.waits());
    w.frame->release();
    second = f.ask(r, job);
    EXPECT_TRUE(second.frame) << second.what;
    second.frame->release(), a->release();
}

// A picture made of two frames is charged for one chunk whatever other frames bring: another's larger chunk has taken the
// place of the first's, or was there before it, and the second joins the first's all the same. That holds without loans
// too, where the chunk is of the share's size; and no other frame joins it.
TEST(QueueMemory, FramesOfOnePictureShareAChunkThatDoesNotStand) {
    for (const bool noLoan : {false, true}) {
        SCOPED_TRACE(noLoan);
        Fixture f;
        Reservation r = share(1 * MiB, 0, 1 * MiB);
        r.noLoan = noLoan;
        std::shared_ptr<Frame> larger;
        if (noLoan) larger = f.admit(share(4 * MiB));
        auto a = f.admit(r);
        if (!noLoan) larger = f.admit(share(4 * MiB));
        EXPECT_FALSE(a->queued()[kBytes].stands);
        EXPECT_TRUE(larger->queued()[kBytes].stands);
        r.beside = {nullptr, a};
        auto b = f.admit(r);
        EXPECT_EQ(b->queued()[kBytes].chunk, a->queued()[kBytes].chunk);
        EXPECT_EQ(b->queued()[kBytes].size, 1 * MiB);
        EXPECT_EQ(f.root().used(), 7 * MiB);
        auto other = f.admit(share(1 * MiB));
        EXPECT_EQ(other->queued()[kBytes].chunk, larger->queued()[kBytes].chunk);
        EXPECT_EQ(other->queued()[kBytes].size, 4 * MiB);
        larger->release(), other->release();
        EXPECT_EQ(f.root().used(), 3 * MiB);
        auto rec = f.record(b, blur(1 * MiB));
        EXPECT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
        rec->drop();
        a->release();
        r.beside = {b, b};
        auto c = f.admit(r);
        EXPECT_EQ(c->queued()[kBytes].chunk, b->queued()[kBytes].chunk);
        b->release(), c->release();
    }
}

// With two turns: a picture's second frame that joins the first's old chunk takes no turn, so the next frame of another picture
// finds the chunk that stands in it.
TEST(QueueMemory, JoiningAnOldChunkTakesNoTurn) {
    Fixture f(64 * MiB, DeviceClass::VulkanCore, [] { DeviceOptions o; o.queueChunks = 2; return o; }());
    auto a = f.admit(share(1 * MiB)), b = f.admit(share(1 * MiB)), larger = f.admit(share(4 * MiB)), again = f.admit(share(1 * MiB));
    ASSERT_NE(larger->queued()[kBytes].chunk, a->queued()[kBytes].chunk);
    ASSERT_EQ(again->queued()[kBytes].chunk, b->queued()[kBytes].chunk);
    Reservation r = share(1 * MiB);
    r.beside = {a};
    auto second = f.admit(r), next = f.admit(share(1 * MiB));
    EXPECT_EQ(second->queued()[kBytes].chunk, a->queued()[kBytes].chunk);
    EXPECT_EQ(next->queued()[kBytes].chunk, larger->queued()[kBytes].chunk);
    for (const auto& x : {a, b, larger, again, second, next}) x->release();
}

// Admitted without loans beside the holder of a larger chunk, a frame has none of it: it is never told that its loans end,
// which it was admitted to be spared.
TEST(QueueMemory, AFrameWithoutLoansIsNeverToldThatItsLoansEnd) {
    Fixture f(11 * MiB);
    auto a = f.admit(share(4 * MiB));
    Reservation r = share(1 * MiB, 0, 4 * MiB);
    r.noLoan = true, r.beside = {nullptr, a};
    auto b = f.admit(r);
    EXPECT_NE(b->queued()[kBytes].chunk, a->queued()[kBytes].chunk);
    a->release();
    Frame::StreamAnswer s = b->stream(1, 4 * MiB);
    for (int i = 0; i < 3 && s.bytes.empty(); ++i) {
        ASSERT_TRUE(s.refused.waits()) << "action " << int(s.refused.action());
        f.d().reclaim(), s = b->stream(1, 4 * MiB);
    }
    EXPECT_FALSE(s.bytes.empty()) << "the larger chunk is idle, and its room was not given";
    b->release();
}

// The last chunk that stood is taken again, larger than the share, only where the whole request fits beside it. Nothing else
// is in flight here, so a request that waited for it would wait for good.
TEST(QueueMemory, AnIdleLargerChunkNeverKeepsARequestThatFitsWithoutIt) {
    struct Asked {
        Reservation before, then;
        const char* what;
    };
    Reservation three = share(5 * MiB, 4 * MiB);
    three.textures = 3 * MiB;
    const Asked cases[] = {{share(8 * MiB, 4 * MiB), share(5 * MiB, 6 * MiB), "the other kind's share is a chunk to be made"},
                           {share(8 * MiB, 4 * MiB), three, "the other kind's share is idle, and it has memory of its own"},
                           {share(4 * MiB, 8 * MiB), share(6 * MiB, 5 * MiB), "the textures' is the larger one"}};
    for (const Asked& c : cases) {
        SCOPED_TRACE(c.what);
        Fixture f(12 * MiB);
        f.admit(c.before)->release();
        ASSERT_EQ(f.held(), 12 * MiB);
        Admission a = f.ask(c.then);
        for (int i = 0; i < 4 && !a.frame; ++i) {
            ASSERT_TRUE(a.refused.waits()) << a.what;
            f.d().reclaim(), a = f.ask(c.then);
        }
        ASSERT_TRUE(a.frame) << a.what;
        EXPECT_LE(f.held(), 12 * MiB);
        a.frame->release();
    }
}

// The next share takes the chunk that stood last, whichever went idle last: one that a larger had replaced before is not it.
TEST(QueueMemory, AReplacedChunkThatOutlivesItsSuccessorIsNotTheLastThatStood) {
    Fixture f;
    auto a = f.admit(share(1 * MiB)), b = f.admit(share(4 * MiB));
    const uint64_t larger = b->queued()[kBytes].chunk;
    ASSERT_NE(larger, a->queued()[kBytes].chunk);
    b->release(), a->release();
    auto c = f.admit(share(3 * MiB));
    EXPECT_EQ(c->queued()[kBytes].chunk, larger);
    EXPECT_EQ(f.held(), 5 * MiB) << "a chunk was made where the last that stood would have served";
    c->release();
}

// The system leaves less than one frame needs, and a picture is made of two that share. The chunk that the first holds is no
// other picture's memory, whether the second joins it or needs a larger one; the frames of another picture wait.
TEST(QueueMemory, FramesOfOnePictureShareAChunkPastTheLoweredBound) {
    for (const uint64_t second : {4 * MiB, 6 * MiB}) {
        SCOPED_TRACE(second);
        Fixture f;
        auto a = f.admit(share(4 * MiB, 0, 2 * MiB));
        f.t->memoryBudget(1 * MiB);
        EXPECT_TRUE(f.d().reclaim());
        ASSERT_LT(f.t->framePool().bound, 2 * MiB);
        Reservation r = share(second, 0, 2 * MiB);
        EXPECT_TRUE(f.ask(r).refused.waits()) << "another picture's frame did not wait";
        r.beside = {a, a};
        Admission b = f.ask(r);
        ASSERT_TRUE(b.frame) << b.what;
        EXPECT_EQ(b.frame->queued()[kBytes].chunk == a->queued()[kBytes].chunk, second == 4 * MiB);
        // A third of the picture finds both chunks its own; one that names only the first waits for the second's.
        r.beside = {a};
        EXPECT_TRUE(f.ask(r).refused.waits());
        r.beside = {a, b.frame};
        Admission c = f.ask(r);
        ASSERT_TRUE(c.frame) << c.what;
        a->release(), b.frame->release(), c.frame->release();
    }
}

// Another picture's frame holds the chunk too, and nothing else: it goes with its last holder, so waiting for that frame
// would bring nothing back.
TEST(QueueMemory, AChunkThatAFrameBesideHoldsIsNotWaitedForWhoeverElseHoldsIt) {
    Fixture f;
    auto mine = f.admit(share(4 * MiB)), other = f.admit(share(4 * MiB));
    f.t->memoryBudget(1 * MiB);
    EXPECT_TRUE(f.d().reclaim());
    Reservation r = share(4 * MiB, 0, 2 * MiB);
    EXPECT_TRUE(f.ask(r).refused.waits());
    r.beside = {mine};
    Admission b = f.ask(r);
    ASSERT_TRUE(b.frame) << b.what;
    mine->release(), other->release(), b.frame->release();
}

// The frame that alone holds a chunk larger than its share keeps the pool from serving its own next request: it is told to
// end, and admitted again without loans it is served.
TEST(QueueMemory, ALoneHolderOfALargerChunkMeetsLoansEnd) {
    Fixture f(8 * MiB);
    auto large = f.admit(share(4 * MiB));
    Reservation r = share(1 * MiB, 0, 4 * MiB);
    auto a = f.admit(r);
    large->release();
    ASSERT_EQ(f.root().used(), 5 * MiB);
    ASSERT_EQ(f.held(), 8 * MiB);
    Frame::StreamAnswer s = a->stream(1, 1 * MiB);
    ASSERT_TRUE(s.bytes.empty());
    EXPECT_EQ(s.refused.action(), Refusal::Action::LoansEnd) << "the pool is full of what the frame's own chunk is beyond its share";
    a->release();
    r.noLoan = true;
    Admission w = f.ask(r);
    for (int i = 0; i < 3 && !w.frame && w.refused.waits(); ++i) f.d().reclaim(), w = f.ask(r);
    ASSERT_TRUE(w.frame) << w.what;
    EXPECT_EQ(w.frame->queued()[kBytes].bytes, 1 * MiB);
    EXPECT_FALSE(w.frame->stream(1, 1 * MiB).bytes.empty());
    w.frame->release();
}
// While another frame holds it too, that frame's end can be what gives the room: a wait.
TEST(QueueMemory, ABesideHolderOfALargerChunkWaits) {
    Fixture f(8 * MiB);
    auto large = f.admit(share(4 * MiB));
    auto a = f.admit(share(1 * MiB, 0, 4 * MiB));
    Budget& b = f.root();
    ASSERT_EQ(b.used(), 8 * MiB);
    const Frame::StreamAnswer s = a->stream(1, 1 * MiB);
    ASSERT_TRUE(s.bytes.empty());
    EXPECT_TRUE(s.refused.waits());
    large->release(), a->release();
}

// ---- Stalls: a frame that holds nothing but a share ------------------------------------------------------------------

// Its end can give what another waits for: a wait. When it waits as well, both are told that a holder has to end.
TEST(QueueMemory, AFrameThatHoldsOnlyAShareHoldsMemoryInAStall) {
    Fixture f(8 * MiB);
    auto shares = f.admit(share(4 * MiB));
    Reservation r;
    r.scratch = 4 * MiB;
    auto own = f.admit(r);
    Frame::StreamAnswer a = own->stream(1, 1 * MiB);
    ASSERT_TRUE(a.refused.waits()) << "a frame that holds only a share, and works, was not counted as one whose end gives room";
    ASSERT_EQ(shares->grow(kWholeFrame, 1 * MiB, [](bool, const std::string&) {}), Grow::Waiting);
    a = own->stream(1, 1 * MiB);
    EXPECT_EQ(a.refused.action(), Refusal::Action::AHolderEnds) << "two holders wait for each other and none is told";
    shares->release();
    for (int i = 0; i < 3 && a.bytes.empty(); ++i) f.d().reclaim(), a = own->stream(1, 1 * MiB);
    EXPECT_FALSE(a.bytes.empty());
    own->release();
}

// ---- A run of frames over every form at once --------------------------------------------------------------------------

// Frames of random shares on two budgets, recorded, submitted, completed and ended in random order at a tight bound:
// the pool never passes its limit, a budget is charged exactly what its frames hold by their own figures, everyone is
// served in the end, and nothing is left.
TEST(QueueMemory, RandomFramesAreChargedWhatTheirSharesSay) {
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        SCOPED_TRACE("seed " + std::to_string(seed));
        std::mt19937 rng(seed);
        const auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
        Fixture f(12 * MiB);
        Budget* child[2] = {f.root().child("one", 10 * MiB), f.root().child("two", 12 * MiB)};
        struct Live {
            std::shared_ptr<Frame> frame;
            std::shared_ptr<Recording> rec;
            int budget;
        };
        std::vector<Live> live;
        std::vector<Serial> pending;
        uint32_t served = 0, waited = 0;
        const auto agree = [&] {
            uint64_t used[3] = {};
            for (int n = 0; n < 3; ++n) {
                std::map<uint64_t, uint64_t> most;
                for (const Live& l : live) {
                    if (n < 2 && l.budget != n) continue;
                    used[n] += l.frame->reserved();
                    for (const QueueShare& q : l.frame->queued())
                        if (q.chunk) most[q.chunk] = std::max(most[q.chunk], q.bytes);
                }
                for (const auto& [chunk, bytes] : most) used[n] += bytes;
            }
            EXPECT_EQ(child[0]->used(), used[0]);
            EXPECT_EQ(child[1]->used(), used[1]);
            EXPECT_EQ(f.root().used(), used[2]);
            EXPECT_LE(f.held(), 12 * MiB);
        };
        for (int step = 0; step < 120; ++step) {
            const uint32_t what = pick(10);
            if (what < 5) {
                const PassGraph g = blur((1 + pick(4)) * 512 * 1024, pick(3) ? 0 : 128u << pick(3));
                Reservation need = f.d().need(g);
                need.stream = pick(2) ? 64 * 1024 : 0, need.noLoan = pick(4) == 0;
                if (!live.empty() && pick(3) == 0) need.beside.push_back(live[pick(uint32_t(live.size()))].frame);
                const int b = int(pick(2));
                Admission a = f.ask(need, child[b]);
                if (!a.frame) {
                    EXPECT_TRUE(a.refused.waits()) << a.what;
                    ++waited, f.d().reclaim();
                    continue;
                }
                ++served;
                auto r = f.record(a.frame, g);
                EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
                if (pick(8)) f.submit(r);
                else r->drop();
                live.push_back({a.frame, r, b});
            } else if (what < 8) {
                f.t->complete();
            } else if (!live.empty()) {
                const size_t i = pick(uint32_t(live.size()));
                live[i].frame->release();
                live[i].rec.reset();
            }
            // A released frame whose work is done has finished: it says that it holds nothing.
            agree();
            if (::testing::Test::HasFailure()) return;
        }
        EXPECT_GT(served, 10u);
        for (Live& l : live) l.frame->release(), l.rec.reset();
        f.t->completeAll();
        agree();
    }
}

// The same from several threads, for the thread sanitizer: admissions that make, join and wait, at a tight bound.
TEST(QueueMemory, ThreadsShareAndGrowAtOnce) {
    Fixture f(16 * MiB);
    std::atomic<bool> stop{false};
    std::atomic<uint32_t> served{0};
    std::thread gpu([&] {
        while (!stop) f.t->complete(), f.d().reclaim(), std::this_thread::yield();
    });
    std::vector<std::thread> loops;
    for (uint32_t n = 0; n < 4; ++n)
        loops.emplace_back([&, n] {
            std::mt19937 rng(n + 1);
            for (int i = 0; i < 150; ++i) {
                const PassGraph g = blur((1 + rng() % 6) * 512 * 1024, rng() % 2 ? 128 : 0);
                Reservation need = f.d().need(g);
                need.noLoan = rng() % 5 == 0;
                Admission a = f.ask(need);
                while (!a.frame && a.refused.waits()) std::this_thread::yield(), a = f.ask(need);
                ASSERT_TRUE(a.frame) << a.what;
                auto r = f.record(a.frame, g);
                ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
                ASSERT_NE(f.submit(r), 0u) << r->refusal();
                a.frame->release();
                ++served;
            }
        });
    for (std::thread& t : loops) t.join();
    stop = true;
    gpu.join();
    f.t->completeAll();
    EXPECT_EQ(served.load(), 600u);
}

}  // namespace
}  // namespace palladion::gpu
