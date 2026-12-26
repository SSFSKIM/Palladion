// Budget, admission, growth and the frame pool on a GPU (the plan's M3, "Budget"; gpu.h, "Budget, admission and growth"
// and "Release"): the frame budget filled by 4K-sized frames in flight, every admitted frame completing and none failing
// at submission, at the default budget; a frame beyond it waiting and admitted when memory returns; a steady loop making
// and freeing no memory after its warm-up; the pool's held memory falling to its bound after the loop; two frames that
// fill a budget and both ask to grow; the layer's figures of what it charges (Device::frameCharge, growCharge,
// stagingCharge) equal what admission, growth and staging charge; a growth for a graph exact in its placement.
#include "flow.h"

#include "../../src/core.h"  // detail::backendOf: the speculative-release cases free memory of their own on the backend

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

// A 4K-sized frame: an RGBA8 3840x2160 target's bytes of scratch, written whole, and its first 4 KiB copied out.
constexpr uint64_t k4KWords = 3840ull * 2160ull;
constexpr uint32_t kOutWords = 1024;

struct Frame4K {
    PassGraph g;
    uint32_t S = 0, RB = 0;
    Frame4K() {
        Builder b;
        S = b.scratch(k4KWords * 4);
        RB = b.readback(kOutWords * 4);
        b.compute({{S, W, kStageCompute}});
        b.copy(S, RB);
        g = b.build();
    }
};

// Records and submits one 4K frame on an admitted frame, its output copied in its hook; its serial.
struct Submitted {
    std::shared_ptr<Recording> rec;
    std::shared_ptr<Captured> cap;
    Serial serial = 0;
};
Submitted submit4K(Device& d, Pipeline& write, const Frame4K& F, const std::shared_ptr<Frame>& f, uint32_t salt) {
    Submitted out;
    out.rec = d.record(f, F.g);
    if (out.rec->state() != RecordingState::Recording) {
        ADD_FAILURE() << out.rec->refusal();
        return out;
    }
    out.cap = Captured::on(out.rec, {F.RB});
    out.serial = recordAndSubmit(d, out.rec, F.g, 0, *f, [&](List& l, uint32_t p, Frame&) {
        if (p == 1) return l.copy(p, 0, 0, kOutWords * 4);
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        // Written whole, in dispatches of at most 2^15 groups (Vulkan's floor for maxComputeWorkGroupCount is 65535):
        // the readback copies the first part's words.
        constexpr uint64_t kPart = uint64_t(1) << 21;  // words a dispatch writes: 2^15 groups of 64
        for (uint64_t at = 0; at < k4KWords; at += kPart) {
            WritePush w;
            w.dst = e->address(0) + at * 4, w.n = uint32_t(std::min(kPart, k4KWords - at)), w.salt = salt;
            e->dispatch(&write, &w, sizeof w, (w.n + 63) / 64);
        }
        e->end();
        return true;
    });
    EXPECT_NE(out.serial, 0u) << out.rec->refusal();
    f->release();
    return out;
}

// The default budget on a GPU; on a trace device (the CPU's run of this case's flow) a small one, since its memory is
// the host's.
DeviceOptions budgetOptions() {
    DeviceOptions o = testkit::options();
    const std::string e = testkit::executor();
    if (e.rfind("trace-", 0) == 0) o.budgets.frame = 256ull << 20;
    return o;
}

// A CPU executor's device memory is the host's: half of it (the default frame budget) held some 30,000 of these frames
// on lavapipe, each written whole on the CPU. There the case fills a child of the frame budget of this size, which
// still holds many frames in flight; a GPU executor fills the device's default budget, unchanged.
constexpr uint64_t kCpuFrameBudget = 512ull << 20;

// No reclaim thread: once memory returns, the frames' chunks lie idle near the pool's bound, and an idle step could
// take them, still counted in the pool until freed, as the late frame asks: that first ask would meet the bound.
TEST(Budget, FramesOf4KFillTheBudgetEveryAdmittedFrameCompletesAndAWaitingOneIsAdmittedWhenMemoryReturns) {
    DeviceOptions o = budgetOptions();
    o.reclaimThread = false;
    o.queueMemory = false;  // frames that hold their targets themselves, which is what fills the budget
    // What the hold's hook and the frames' callbacks reach, declared before the device: a failed assertion returns with
    // callbacks still registered, and the device's drain guard (declared after) runs them before this goes.
    std::atomic<bool> filled{false}, holding{false}, room{false};
    std::vector<Outcome> outcomes;
    std::mutex m;
    PLD_GPU_OPEN(d, o);
    if (testkit::guards(*d)) 
        GTEST_SKIP() << "the guard mode holds what a frame places a second time, outside the budget: a full budget is "
                        "past the card";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Frame4K F;
    const Reservation need = d->need(F.g);
    Budget& budget = d->facts().executor == Executor::Cpu ? *d->frameBudget().child("cpu executor", kCpuFrameBudget)
                                                          : d->frameBudget();
    // Delivery is held while frames are admitted, so the budget fills on any GPU: a fast one completes each frame as
    // it is submitted, and a frame's memory returns when its recording is delivered (the L4 admitted 100,000 frames
    // with none waiting). A small submission ahead of every frame holds the delivering thread in its hook until the
    // budget says wait; delivery is in serial order, so every frame after it stays undelivered, its memory held.
    struct Let {  // a failed assertion below returns early: the hold goes then too, so the device can drain
        std::atomic<bool>& f;
        ~Let() { f = true; }
    } let{filled};
    {
        Builder h;
        h.fill(h.scratch(256));
        const PassGraph hg = h.build();
        Admission ha = d->admit(d->frameBudget(), d->need(hg));
        ASSERT_TRUE(ha.frame) << ha.what;
        auto hr = d->record(ha.frame, hg);
        hr->onSegment([&](SegmentEvent&) {
            holding = true;
            while (!filled.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        });
        ASSERT_NE(recordAndSubmit(*d, hr, hg, 0, *ha.frame, [](List& l, uint32_t p, Frame&) { return l.fill(p, 0, 256, 0); }),
                  0u);
        ha.frame->release();
    }
    while (!holding.load()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    // Admit and submit until the budget says wait; none is waited for meanwhile.
    std::vector<Submitted> inFlight;
    RoomTicket refusedAt;  // the refusal's ticket, for whenRoom
    for (uint32_t i = 0;; ++i) {
        Admission a = d->admit(budget, need);
        if (!a.frame) {
            ASSERT_FALSE(a.refused.never()) << a.what;
            // The budget, or the pool's bound on a card that others fill.
            ASSERT_NE(a.refused.obstacle(), RoomObstacle::Device) << "the device refused memory the budget had room for: " << a.what;
            refusedAt = a.refused.ticket();
            break;
        }
        if (i + 1 == 100000u) filled = true;  // never filled: the hold goes before the assertion below fails
        inFlight.push_back(submit4K(*d, *write, F, a.frame, i));
        ASSERT_NE(inFlight.back().serial, 0u);
        d->onComplete(inFlight.back().serial, [&](const Completion& c) {
            std::lock_guard<std::mutex> l(m);
            outcomes.push_back(c.outcome);
        });
        ASSERT_LT(i, 100000u);
    }
    const uint64_t admitted = inFlight.size();
    const uint64_t used = budget.used(), limit = budget.limit();
    filled = true;  // delivery goes on: the frames' memory returns
    // One more waits, and is admitted when memory returns.
    budget.whenRoom(refusedAt, [&] { room = true; });
    for (const Submitted& s : inFlight) d->wait(s.serial);  // throws on a frame that failed
    EXPECT_TRUE(room.load());
    Admission late = d->admit(budget, need);
    ASSERT_TRUE(late.frame) << late.what;
    const Submitted last = submit4K(*d, *write, F, late.frame, 999);
    EXPECT_EQ(outcomeOf(*d, last.serial), Outcome::Completed);
    {
        std::lock_guard<std::mutex> l(m);
        ASSERT_EQ(outcomes.size(), admitted);
        for (Outcome o : outcomes) EXPECT_EQ(o, Outcome::Completed) << "an admitted frame failed at submission";
    }
    if (testkit::runsKernels(*d))
        for (size_t i = 0; i < inFlight.size(); ++i)
            ASSERT_EQ(words(inFlight[i].cap->get()[0]), written(kOutWords, uint32_t(i))) << "frame " << i;
    const auto pool = testkit::framePool(*d);
    std::printf("[gpu-battery] %s: %llu frames of %.1f MB in flight filled %.2f of %.2f GB of the frame budget; the pool "
                "holds %.2f GB in %llu chunks\n",
                testkit::executor().c_str(), (unsigned long long)admitted, double(need.total()) / 1e6, double(used) / 1e9,
                double(limit) / 1e9, double(pool.bytes) / 1e9, (unsigned long long)pool.chunks);
    EXPECT_GE(admitted, 2u) << "the budget held fewer than two 4K frames";
    EXPECT_LE(pool.bytes, pool.limit);
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Budget, ASteadyLoopMakesNoMemoryAndThePoolFallsToItsBoundAtTheIdlePoint) {
    DeviceOptions o = budgetOptions();
    o.reclaimIdleMs = 300;
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Frame4K F;
    const Reservation need = d->need(F.g);
    // The loop's bound, declared: three frames in flight and a fourth admitted. Held at once before the loop, so the
    // pool holds that many frames' chunks whatever the device's speed (a fast GPU may never have more than three out
    // by any given frame), and the loop, which never exceeds it, makes none. A frame of no memory is held from before
    // the warm-up to the loop's end, so no idle point falls between them: a stall longer than reclaimIdleMs there would
    // let the idle step trim the warm chunks, and the loop would make them again or meet the pool's bound.
    constexpr uint32_t kDepth = 3;
    std::shared_ptr<Frame> open = holdOpen(*d);
    ASSERT_TRUE(open);
    {
        std::vector<std::shared_ptr<Frame>> held;
        for (uint32_t i = 0; i <= kDepth; ++i) {
            Admission a = d->admit(d->frameBudget(), need);
            ASSERT_TRUE(a.frame) << a.what;
            held.push_back(a.frame);
        }
        for (auto& f : held) f->release();
    }
    const testkit::FramePool warm = testkit::framePool(*d);
    std::deque<Serial> inFlight;
    for (uint32_t i = 0; i < 240; ++i) {
        Admission a = d->admit(d->frameBudget(), need);
        ASSERT_TRUE(a.frame) << a.what;
        inFlight.push_back(submit4K(*d, *write, F, a.frame, i).serial);
        while (inFlight.size() > kDepth) {
            d->wait(inFlight.front());
            inFlight.pop_front();
        }
        const auto p = testkit::framePool(*d);
        ASSERT_LE(p.bytes, p.limit) << "frame " << i;
    }
    while (!inFlight.empty()) {
        d->wait(inFlight.front());
        inFlight.pop_front();
    }
    const auto after = testkit::framePool(*d);
    EXPECT_EQ(after.made, warm.made) << "the steady loop made frame memory after its warm-up";
    EXPECT_EQ(after.freed, warm.freed) << "the steady loop freed frame memory after its warm-up";
    open->release();
    open.reset();
    // After the loop, the idle point: once no frame has been in flight for the device's reclaimIdleMs, the reclaim step
    // trims the pool to its floor (16 MiB of idle chunks); never by a count of submissions. A frame's chunks come back
    // when its recording is delivered, which may trail the waits above (the delivering thread runs its hooks first), so
    // the case waits for every chunk to be idle and the floor reached, not only for the idle bytes to be under it: lent
    // chunks are not idle, and a pool still lending all but one small chunk is already under the floor.
    const auto t0 = std::chrono::steady_clock::now(), until = t0 + std::chrono::seconds(10);
    const auto settled = [](const testkit::FramePool& p) { return p.bytes == p.idleBytes && p.idleBytes <= (16ull << 20); };
    while (!settled(testkit::framePool(*d)) && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const double settledMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    const auto end = testkit::framePool(*d);
    const testkit::Reclaim rc = testkit::reclaim(*d);
    std::printf("[gpu-battery] %s: the loop's pool held %.1f MB in %llu chunks (%.1f MB of them idle as its last wait "
                "returned; %llu made, %llu freed by the provision); after the idle point (%.0f ms later; reclaim steps %llu, "
                "idle frees %llu), %.1f MB in %llu chunks, %.1f MB idle\n",
                testkit::executor().c_str(), double(after.bytes) / 1e6, (unsigned long long)after.chunks,
                double(after.idleBytes) / 1e6, (unsigned long long)warm.made, (unsigned long long)warm.freed, settledMs,
                (unsigned long long)rc.runs, (unsigned long long)rc.idleFrees, double(end.bytes) / 1e6,
                (unsigned long long)end.chunks, double(end.idleBytes) / 1e6);
    EXPECT_LE(end.idleBytes, 16ull << 20) << "the floor";
    EXPECT_EQ(end.bytes, end.idleBytes) << "no frame is held";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Two frames fill a budget between them and both ask to grow: neither can release, so the younger's growth is refused
// by name; once its owner drops it, the elder's is granted, and the elder renders through the memory it grew into.
TEST(Budget, TwoFramesThatFillABudgetAndBothGrowTheYoungerIsRefusedAndTheElderGranted) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    ASSERT_TRUE(scaleAdd);
    constexpr uint64_t MiB = 1ull << 20;
    Budget* job = d->frameBudget().child("job", 64 * MiB);
    Reservation r;
    r.scratch = 30 * MiB;
    Admission older = d->admit(*job, r), younger = d->admit(*job, r);
    ASSERT_TRUE(older.frame && younger.frame) << older.what << younger.what;
    constexpr uint32_t kKey = 40, n = 2u << 20;  // a stream region of 8 MiB
    std::vector<std::string> events;
    std::mutex m;
    EXPECT_EQ(older.frame->grow(kKey, n * 4, [&](bool ok, const std::string& why) {
        std::lock_guard<std::mutex> l(m);
        events.push_back(ok ? "older granted" : "older refused: " + why);
    }), Grow::Waiting);
    EXPECT_EQ(younger.frame->grow(kKey, n * 4, [&](bool ok, const std::string& why) {
        std::lock_guard<std::mutex> l(m);
        events.push_back(ok ? "younger granted" : "younger refused: " + why);
    }), Grow::Waiting);
    {
        std::lock_guard<std::mutex> l(m);
        ASSERT_EQ(events.size(), 1u);
        EXPECT_EQ(events[0].rfind("younger refused: ", 0), 0u) << events[0];
        EXPECT_NE(events[0].find("waits to grow"), std::string::npos) << events[0];
    }
    younger.frame->release();
    younger.frame.reset();
    d->finished();  // a device call: deferred callbacks run
    {
        std::lock_guard<std::mutex> l(m);
        ASSERT_EQ(events.size(), 2u);
        EXPECT_EQ(events[1], "older granted");
    }
    // The elder uses what it grew into: its stream region of the key, read by a kernel.
    auto s = older.frame->stream(kKey, n * 4).bytes;
    ASSERT_EQ(s.size(), n * 4u);
    for (uint32_t i = 0; i < n; ++i) reinterpret_cast<uint32_t*>(s.data())[i] = i ^ 0x5555u;
    Builder b;
    const uint32_t ST = b.stream(n * 4, kKey), O = b.readback(4096);
    b.compute({{ST, R, kStageCompute}, {O, W, kStageCompute}});
    const PassGraph g = b.build();
    auto rec = d->record(older.frame, g);
    ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    auto cap = Captured::on(rec, {O});
    const Serial serial = recordAndSubmit(*d, rec, g, 0, *older.frame, [&](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        w.src = e->address(0), w.dst = e->address(1), w.n = 1024, w.scale = 5, w.salt = 1;
        e->dispatch(scaleAdd.get(), &w, sizeof w, 1024 / 64);
        e->end();
        return true;
    });
    EXPECT_EQ(outcomeOf(*d, serial), Outcome::Completed);
    if (testkit::runsKernels(*d))
        for (uint32_t i = 0; i < 1024; ++i) ASSERT_EQ(words(cap->get()[0])[i], (i ^ 0x5555u) * 5 + 1) << i;
    older.frame->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A product's bytes let go beside work in flight are kept for the next product, not freed: a lowered limit sends them to
// their free, which these cases are about.
void giveBackKept(Budget& b) {
    const uint64_t limit = b.limit();
    b.setLimit(1), b.setLimit(limit);
}

// Memory an owner drops is released by the reclaim step that frees it, not held for a submission that may never come
// (Metal: what leaves the residency set, item G). With nothing in flight, the step that commits the removal releases
// it; with a submission in flight, that submission's completion does. No later submission is made in either.
TEST(Budget, MemoryDroppedIsReleasedWithoutALaterSubmission) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the owner's reclaim decides when the step runs
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Busy warm = submitBusy(*d, *write, 1u << 12, 10);  // a serial on the queue before any removal
    ASSERT_NE(warm.serial, 0u);
    d->wait(warm.serial);
    const ComponentDesc bytes{SlotKind::Bytes, 4ull << 20, {}, "dropped"};
    auto p = d->product(d->derivedBudget(), {bytes}, "nothing in flight");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    p.reset();
    ASSERT_TRUE(d->reclaim());
    EXPECT_EQ(d->outstanding().spareRanges, 0u) << "kept: the case says nothing of its release";
    EXPECT_EQ(testkit::removalsHeld(*d), 0u) << "dropped with nothing in flight, and held after the reclaim step";
    auto again = d->product(d->derivedBudget(), {bytes}, "again");
    EXPECT_EQ(again->state(), ProductState::Empty) << again->refusal();
    again.reset();
    // A submission in flight as it is dropped: held until it completes, then released with no submission after.
    auto q = d->product(d->derivedBudget(), {bytes}, "in flight");
    ASSERT_EQ(q->state(), ProductState::Empty) << q->refusal();
    const Busy busy = submitBusy(*d, *write, 1u << 16, 2000);
    ASSERT_NE(busy.serial, 0u);
    q.reset();
    giveBackKept(d->derivedBudget());
    ASSERT_TRUE(d->reclaim());
    EXPECT_EQ(d->outstanding().spareRanges, 0u) << "kept: the case says nothing of its release";
    d->wait(busy.serial);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (testkit::removalsHeld(*d) && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    ASSERT_TRUE(d->reclaim());
    EXPECT_EQ(testkit::removalsHeld(*d), 0u) << "held after the submission in flight at its removal completed";
    std::printf("[gpu-battery] %s: memory dropped was released with no later submission\n", testkit::executor().c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Memory dropped while work is in flight is answered held through the core's protocol (BackendImpl::free's serial),
// not freed at once: the core counts it freed, and calls whoever waits for room, only once that work has ended and the
// memory is released (Metal: its residency removal is parked until then, item G). The order is fixed whatever the
// GPU's speed: a first submission's hook holds the delivering thread, so a second one stays unended to the backend
// while the product is dropped and the reclaim step runs.
TEST(Budget, MemoryDroppedUnderWorkInFlightIsHeldUntilItEndsThenAWaiterIsCalled) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the case's reclaim calls are the steps
    PLD_GPU_OPEN(d, o);
    if (d->facts().backend != Backend::Metal || !testkit::runsKernels(*d))
        GTEST_SKIP() << "Metal's residency removals (item G): the Metal backend only, not the trace device of its class";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    struct Hold {
        std::mutex m;
        std::condition_variable cv;
        bool in = false, let = false;
        void open() {
            std::lock_guard<std::mutex> l(m);
            let = true;
            cv.notify_all();
        }
    };
    auto hold = std::make_shared<Hold>();
    struct Let {  // a failed assertion returns early: the hold goes then too, so the device can drain
        std::shared_ptr<Hold> h;
        ~Let() { h->open(); }
    } let{hold};
    const ComponentDesc bytes{SlotKind::Bytes, 16ull << 20, {}, "dropped"};
    auto p = d->product(d->derivedBudget(), {bytes}, "under work in flight");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    const Busy first = submitBusy(*d, *write, 1u << 12, 10, [hold](SegmentEvent&) {
        std::unique_lock<std::mutex> l(hold->m);
        hold->in = true;
        hold->cv.notify_all();
        hold->cv.wait(l, [&] { return hold->let; });
    });
    ASSERT_NE(first.serial, 0u);
    {
        std::unique_lock<std::mutex> l(hold->m);
        ASSERT_TRUE(hold->cv.wait_for(l, std::chrono::seconds(10), [&] { return hold->in; })) << "the hook never ran";
    }
    const Busy second = submitBusy(*d, *write, 1u << 12, 10);  // unended to the backend while the first is held
    ASSERT_NE(second.serial, 0u);
    const uint64_t retired0 = testkit::reclaim(*d).retired;
    p.reset();
    giveBackKept(d->derivedBudget());
    ASSERT_TRUE(d->reclaim());
    EXPECT_GT(testkit::reclaim(*d).retired, retired0) << "dropped under work in flight, and counted freed at once";
    EXPECT_GT(testkit::removalsHeld(*d), 0u);
    std::atomic<bool> called{false};
    // A ticket on the resident root's marks (a wait needs a refusal: a range as large as its budget, refused beside one
    // that holds), which every release the device acknowledges calls; it waits on its own scope, whichever budget of
    // the device it is registered on.
    auto holder = d->allocate(d->residentBudget(), 256, "holder");
    ASSERT_NE(holder->state(), RangeState::Refused) << holder->refusal();
    const RoomTicket ticket =
        d->allocate(d->residentBudget(), d->residentBudget().limit(), "room ticket")->refused().ticket();
    ASSERT_TRUE(ticket);
    d->derivedBudget().whenRoom(ticket, [&called] { called = true; });
    EXPECT_FALSE(called.load()) << "a waiter was called while the memory was still held";
    hold->open();
    d->wait(second.serial);
    ASSERT_TRUE(d->reclaim());
    EXPECT_LE(testkit::reclaim(*d).retired, retired0) << "held after the work in flight at its drop ended";
    EXPECT_EQ(testkit::removalsHeld(*d), 0u);
    EXPECT_TRUE(called.load()) << "the waiter for the dropped bytes was not called once they were freed";
    std::printf("[gpu-battery] %s: memory dropped under work in flight was held until it ended, then a waiter was "
                "called\n", testkit::executor().c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A held texture's free is known by its allocation, not by the C++ wrapper its first free destroys (D7): a texture made
// after that free may get the same wrapper address, and its own free must remove it, not be taken for the first one's
// answer. Each round: texture A dropped under work in flight (held under the last submission), that submission ended
// on the backend (A's objects are released as its serial ends, and the backend keeps A's held record until A is
// asked again) but held in its segment hook, so the core has not delivered it and A is not yet due to be asked
// again. There texture B of another size is made and dropped (queued: a drop frees nothing on its thread), and the
// reclaim step asks B alone: B's free must release B in that step (its driver release counted). A backend that knew
// a held free by its wrapper's address would answer B as A there, done and nothing released, and release B only
// when A is asked again, after the count is read. Then the delivery ends, and A asked again leaves nothing held. Red
// only in a round where the allocator gives B A's old wrapper address, which reuse of a just-freed block of the
// same size makes likely within the rounds.
TEST(Budget, AHeldTexturesFreeIsNotTakenForALaterTextureMadeAtItsWrappersAddress) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the case's reclaim calls are the steps
    PLD_GPU_OPEN(d, o);
    if (d->facts().backend != Backend::Metal || !testkit::runsKernels(*d))
        GTEST_SKIP() << "Metal's residency removals (item G): the Metal backend only, not the trace device of its class";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    TextureDesc ta, tb;
    ta.format = tb.format = Format::RGBA8Unorm, ta.usage = tb.usage = kTexSampled;
    ta.width = ta.height = 64, tb.width = tb.height = 32;
    constexpr uint32_t kRounds = 24;
    for (uint32_t round = 0; round < kRounds; ++round) {
        auto a = d->allocateTexture(d->residentBudget(), ta, "A");
        ASSERT_EQ(a->state(), RangeState::Allocated) << a->refusal();
        Serial last = 0;
        {
            struct Hold {
                std::mutex m;
                std::condition_variable cv;
                bool in = false, let = false;
                void open() {
                    std::lock_guard<std::mutex> l(m);
                    let = true;
                    cv.notify_all();
                }
            };
            const auto holding = [](const std::shared_ptr<Hold>& h) {
                return [h](SegmentEvent&) {
                    std::unique_lock<std::mutex> l(h->m);
                    h->in = true;
                    h->cv.notify_all();
                    h->cv.wait(l, [&] { return h->let; });
                };
            };
            const auto entered = [](const std::shared_ptr<Hold>& h) {
                std::unique_lock<std::mutex> l(h->m);
                return h->cv.wait_for(l, std::chrono::seconds(10), [&] { return h->in; });
            };
            auto hold = std::make_shared<Hold>(), hold2 = std::make_shared<Hold>();
            struct Let {
                std::shared_ptr<Hold> h;
                ~Let() { h->open(); }
            } let{hold}, let2{hold2};
            const Busy first = submitBusy(*d, *write, 1u << 12, 10, holding(hold));
            ASSERT_NE(first.serial, 0u);
            ASSERT_TRUE(entered(hold));
            const Busy second = submitBusy(*d, *write, 1u << 12, 10, holding(hold2));
            ASSERT_NE(second.serial, 0u);
            last = second.serial;
            a.reset();
            ASSERT_TRUE(d->reclaim());
            ASSERT_GT(testkit::removalsHeld(*d), 0u) << "round " << round << ": A was not held";
            hold->open();
            // In the second submission's hook: the backend has ended it and released what was parked under it (A's
            // objects), and the core has not delivered it, so A is not asked again by the step below.
            ASSERT_TRUE(entered(hold2)) << "round " << round << ": the second submission's hook was not reached";
            ASSERT_EQ(testkit::removalsHeld(*d), 0u) << "round " << round << ": A's objects were not released at its end";
            testkit::resetDriverCounts();
            auto b = d->allocateTexture(d->residentBudget(), tb, "B");
            ASSERT_EQ(b->state(), RangeState::Allocated) << b->refusal();
            const auto releasedTextures = [] {
                const testkit::DriverCounts c = testkit::driverCounts();
                uint64_t n = 0;
                for (size_t r = 0; r < testkit::kRoles; ++r)
                    n += c.releasedOf[size_t(testkit::DriverClass::Texture)][r];
                return n;
            };
            b.reset();  // queued: a drop frees nothing on its thread
            EXPECT_EQ(releasedTextures(), 0u) << "round " << round << ": B's drop released on the dropping thread";
            ASSERT_TRUE(d->reclaim());  // B's first ask; A is not due
            EXPECT_EQ(releasedTextures(), 1u)
                << "round " << round << ": B's free was answered as A's, and B not released by its own step";
            hold2->open();
        }
        d->wait(last);
        ASSERT_TRUE(d->reclaim());  // A asked again
        EXPECT_EQ(testkit::removalsHeld(*d), 0u) << "round " << round;
        if (::testing::Test::HasFailure()) break;
    }
    std::printf("[gpu-battery] %s: %u rounds of a held texture's free beside a later texture's\n",
                testkit::executor().c_str(), kRounds);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- The layer's figures of what it charges (gpu.h, Device::frameCharge, growCharge, stagingCharge) ---------------

constexpr uint64_t kKiB = 1024, kMiB = kKiB * kKiB;

// The reservations whose figure the cases check, each admitted on a fresh child budget: the figure must be what the
// budget and the frame are charged, part by part across the frame pool's powers of two and its 12.5% steps.
std::vector<std::pair<std::string, Reservation>> chargeTable() {
    std::vector<std::pair<std::string, Reservation>> t;
    auto add = [&](std::string name, uint64_t scratch, uint64_t stream, uint64_t readback, uint64_t textures) {
        Reservation r;
        r.scratch = scratch, r.stream = stream, r.readback = readback, r.textures = textures;
        t.emplace_back(std::move(name), std::move(r));
    };
    add("no parts", 0, 0, 0, 0);
    add("one byte", 1, 0, 0, 0);
    add("powers of two at or under 1 MiB", 256, 1000, 64 * kKiB + 1, 1 * kMiB);
    add("1 MiB + 1", 1 * kMiB + 1, 0, 0, 0);
    add("each side of 1 MiB + 128 KiB", 1 * kMiB + 128 * kKiB, 1 * kMiB + 128 * kKiB + 1, 0, 0);
    add("each side of 2 MiB", 2 * kMiB - 1, 2 * kMiB, 2 * kMiB + 1, 0);
    add("each side of 3 MiB + 256 KiB", 0, 3 * kMiB + 256 * kKiB, 3 * kMiB + 256 * kKiB + 1, 3 * kMiB + 255 * kKiB);
    add("each side of 56 MiB", 56 * kMiB - 256, 56 * kMiB + 256, 0, 0);
    // A 4K frame's parts: an RGBA8 target's bytes of scratch, an RGBA16F target's of textures, a little stream and
    // readback.
    add("a 4K frame", 3840ull * 2160 * 4, 2 * kMiB + 3, 4 * kKiB, 3840ull * 2160 * 8);
    return t;
}

// A Metal device follows the system's memory level from its opening (gpu.h, "Release"); no other backend hears one.
TEST(Budget, AMetalDeviceHearsTheSystemsMemoryLevel) {
    PLD_GPU_OPEN(d, testkit::options());
    const auto heard = [&] { return detail::coreOf(*d).systemMemoryHeard(); };
    if (d->facts().backend != Backend::Metal || !testkit::runsKernels(*d)) {
        EXPECT_FALSE(heard());
        return;
    }
#if defined(__APPLE__)
    const auto system = [] {
        int level = 0;
        size_t size = sizeof level;
        EXPECT_EQ(sysctlbyname("kern.memorystatus_vm_pressure_level", &level, &size, nullptr, 0), 0);
        return level == 4   ? detail::SystemMemory::Critical
               : level == 2 ? detail::SystemMemory::Warning
                            : detail::SystemMemory::Normal;
    };
    // The system may change its level between the two reads: they agree within the time it takes to say so.
    bool agree = false;
    for (int i = 0; i < 500 && !agree; ++i) {
        agree = heard() == system();  // none heard is no level of the system's
        if (!agree) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(agree) << "the device's level is not the system's";
#endif
}

// A Vulkan device whose driver has VK_EXT_memory_budget reads the budget at a reclaim step, and memory it makes shows in
// what the process holds; no other backend says one. What a reading does to the pool is the trace device's to show
// (core_test.cpp, FramePool.ItsBound...), where the case says what the system gives.
TEST(Budget, AReclaimStepReadsWhatTheSystemLetsTheProcessHold) {
    PLD_GPU_OPEN(d, testkit::options());
    auto read = [&] {
        EXPECT_TRUE(d->reclaim());
        const auto s = detail::coreOf(*d).reclaimStats();
        return std::pair(s.systemBudget, s.systemUsed);
    };
    const auto [budget, used] = read();
    // The manifest's word for the extension is the driver's list, not what the backend made of it.
    const bool told = d->facts().backend == Backend::Vulkan && testkit::runsKernels(*d) &&
                      testkit::manifest(*d).find("\"VK_EXT_memory_budget\":true") != std::string::npos;
    if (!told) {
        EXPECT_EQ(budget + used, 0u);
        return;
    }
    ASSERT_GT(budget, 0u) << "the driver has the extension and the step read nothing";
    constexpr uint64_t kHeld = 64 * kMiB, kGrain = 4 * kMiB;  // a driver counts in its own blocks
    auto held = d->product(d->derivedBudget(), {{SlotKind::Bytes, kHeld, {}, "a"}}, "held");
    ASSERT_NE(held->state(), ProductState::Refused);
    const auto [later, more] = read();
    std::printf("[ budget   ] %s: %.1f of %.1f MiB held, then with 64 MiB made %.1f of %.1f MiB\n",
                d->facts().adapter.c_str(), double(used) / double(kMiB), double(budget) / double(kMiB),
                double(more) / double(kMiB), double(later) / double(kMiB));
    // What a warning is read from: how much the budget leaves, beside the default's sixteenth of the heap.
    const uint64_t heap = detail::coreOf(*d).reclaimStats().systemHeap;
    std::printf("[ budget   ] %.1f MiB left of a heap of %.1f MiB; under %.1f MiB is a warning\n",
                double(later - std::min(later, more)) / double(kMiB), double(heap) / double(kMiB),
                double(heap / 16) / double(kMiB));
    EXPECT_GE(heap, later) << "a budget larger than its heap";
    // The default limits are of the heap, not of what others left of it as the device opened.
    EXPECT_EQ(d->facts().limits.memoryBudget, heap);
    EXPECT_GT(later, 0u);
    // lavapipe reports the whole machine's memory in use, and memory no page of which is touched is not in use yet: an
    // allocation need not show there, and others' do.
    if (d->facts().executor == Executor::Cpu) std::printf("[ budget   ] a CPU driver: its use is the machine's, not compared\n");
    else EXPECT_GE(more + kGrain, used + kHeld) << "memory the device made is not in what the process holds";
    EXPECT_EQ(d->errorCount(), 0u);
}

// The reclaim step runs only where the case calls it: between cases, at an idle point. On the device's reclaim thread
// an idle step may run while an admission makes its chunks outside the lock, take those fresh chunks with the earlier
// cases' idle ones, and hold them counted in the pool until they are freed; a first ask may then meet the pool's bound
// and be told to wait, as the contract allows (gpu.h, "Release"), which is not what this case asks.
TEST(Budget, AnAdmissionChargesTheBudgetAndTheFrameExactlyItsFrameCharge) {
    DeviceOptions o = budgetOptions();
    o.reclaimThread = false;
    o.reclaimIdleMs = 0;  // each reclaim below trims
    PLD_GPU_OPEN(d, o);
    const auto table = chargeTable();
    for (const auto& [name, r] : table) {
        const uint64_t figure = d->frameCharge(r);
        EXPECT_GE(figure, r.total()) << name;
        // At a limit of exactly the figure it is admitted: the figure is all it takes.
        Budget& b = *d->frameBudget().child("charge: " + name, std::max<uint64_t>(figure, 1));
        const uint64_t before = b.used(), rootBefore = d->frameBudget().used();
        Admission a = d->admit(b, r);
        ASSERT_TRUE(a.frame) << name << ": " << a.what;
        EXPECT_EQ(a.frame->reserved(), figure) << name;
        EXPECT_EQ(b.used() - before, figure) << name;
        EXPECT_EQ(d->frameBudget().used() - rootBefore, figure) << name;
        a.frame->release();
        EXPECT_EQ(b.used(), before) << name << ": the charge came back whole at the frame's finish";
        if (figure > 0) {
            // A byte less, and it could never fit.
            Budget& tight = *d->frameBudget().child("charge less a byte: " + name, figure - 1);
            const Admission n = d->admit(tight, r);
            EXPECT_FALSE(n.frame) << name;
            EXPECT_TRUE(n.refused.never()) << name;
            EXPECT_EQ(tight.used(), 0u) << name;
        }
        ASSERT_TRUE(d->reclaim()) << name;  // the next case meets a pool trimmed to its floor
    }
    // Surfaces add nothing to the figure or to the frame budget's charge: they are charged when made.
    Reservation r;
    r.scratch = 1 * kMiB + 1, r.readback = 4 * kKiB;
    const uint64_t bare = d->frameCharge(r);
    r.surfaces = testkit::surfaces(*d, Format::RGBA8Unorm, 64, 64, 2);
    ASSERT_EQ(r.surfaces.size(), 2u);
    EXPECT_EQ(d->frameCharge(r), bare);
    Budget& b = *d->frameBudget().child("charge: with surfaces", bare);
    const uint64_t surfaceBefore = d->surfaceBudget().used();
    Admission a = d->admit(b, r);
    ASSERT_TRUE(a.frame) << a.what;
    EXPECT_EQ(a.frame->reserved(), bare);
    EXPECT_EQ(b.used(), bare);
    EXPECT_EQ(d->surfaceBudget().used(), surfaceBefore) << "admission charged the surfaces again";
    a.frame->release();
    std::printf("[gpu-battery] %s: %zu reservations charged their frameCharge, a byte less never fit\n",
                testkit::executor().c_str(), table.size() + 1);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The figure stands beside the refusal: a reservation whose rounding takes it past a budget it would fit unrounded is
// refused for good, its figure larger than the limit, and the budget is charged nothing.
TEST(Budget, ARefusedReservationStillHasItsFigureAndChargesNothing) {
    PLD_GPU_OPEN(d, budgetOptions());
    Reservation r;
    r.scratch = 1 * kMiB + 1;  // charged 1 MiB + 128 KiB
    const uint64_t figure = d->frameCharge(r);
    Budget& b = *d->frameBudget().child("charge: refused", 1 * kMiB + 64 * kKiB);
    ASSERT_LE(r.total(), 1 * kMiB + 64 * kKiB);
    EXPECT_GT(figure, 1 * kMiB + 64 * kKiB);
    const Admission a = d->admit(b, r);
    EXPECT_FALSE(a.frame);
    EXPECT_TRUE(a.refused.never()) << a.what;
    EXPECT_NE(a.what.find(std::to_string(figure)), std::string::npos) << "the refusal names another figure: " << a.what;
    EXPECT_EQ(b.used(), 0u);
    EXPECT_EQ(d->frameBudget().used(), 0u);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A granted growth charges its growCharge, and the new chunk the grown region then takes charges nothing more.
TEST(Budget, AGrantedGrowthChargesItsGrowChargeAndItsNewChunkNothingMore) {
    PLD_GPU_OPEN(d, budgetOptions());
    constexpr uint32_t kKey = 7;
    struct Case {
        uint64_t stream, region, grow;  // the reservation's stream part, the region first taken, the larger region
    };
    const Case cases[] = {
        {64 * kKiB, 64 * kKiB, 64 * kKiB + 1000},  // under 1 MiB
        {1 * kMiB, 1 * kMiB, 3 * kMiB + 1},        // past 1 MiB: its chunk's size class would be 3 MiB + 256 KiB
        {1 * kMiB + 1, 1 * kMiB + 1, 2 * kMiB + 77},  // in a frame whose chunk has rounding to spare
    };
    for (const Case& c : cases) {
        Reservation r;
        r.stream = c.stream;
        Budget& b = *d->frameBudget().child("growth", 64 * kMiB);
        Admission a = d->admit(b, r);
        ASSERT_TRUE(a.frame) << a.what;
        ASSERT_FALSE(a.frame->stream(kKey, c.region).bytes.empty());
        const uint64_t before = b.used(), reserved = a.frame->reserved();
        ASSERT_EQ(before, d->frameCharge(r));
        // The larger region does not fit what the frame holds: it grows by the region's bytes (the old region is let
        // go only once the new one is placed), then takes it, in a new chunk.
        EXPECT_TRUE(a.frame->stream(kKey, c.grow).bytes.empty()) << c.grow << ": the reservation held the larger region";
        ASSERT_EQ(a.frame->grow(kKey, c.grow, {}), Grow::Granted);
        EXPECT_EQ(b.used() - before, d->growCharge(c.grow)) << c.grow;
        EXPECT_EQ(a.frame->reserved() - reserved, d->growCharge(c.grow)) << c.grow;
        const testkit::FramePool pool0 = testkit::framePool(*d);
        ASSERT_FALSE(a.frame->stream(kKey, c.grow).bytes.empty()) << c.grow;
        const testkit::FramePool pool1 = testkit::framePool(*d);
        EXPECT_EQ(pool1.made + pool1.reused, pool0.made + pool0.reused + 1) << c.grow << ": no new chunk was taken";
        EXPECT_EQ(b.used() - before, d->growCharge(c.grow)) << c.grow << ": the new chunk charged more";
        EXPECT_EQ(a.frame->reserved() - reserved, d->growCharge(c.grow)) << c.grow;
        a.frame->release();
        EXPECT_EQ(b.used(), 0u);
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A graph recorded alone in a frame admitted for need() of it is charged exactly its frameCharge, and its share of the
// queue's memory what queueCharge says: every slot finds room in its kind's chunk. A region placed past its kind's part while the total still fits is charged its new chunk,
// with no grow (gpu.h, Device::frameCharge).
TEST(Budget, AGraphInAFrameAdmittedForItsNeedIsChargedItsFrameChargeAndARegionPastItsPartMore) {
    PLD_GPU_OPEN(d, budgetOptions());
    {
        Builder bl;
        const uint32_t S = bl.scratch(1 * kMiB + 1);
        const uint32_t T = bl.texture(kTexSampled | kTexStorage, Format::RGBA16Float, 512, 512);
        const uint32_t ST = bl.stream(64 * kKiB + 3);
        const uint32_t T2 = bl.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 300, 200);
        const uint32_t RB = bl.readback(4 * kKiB + 5);
        bl.compute({{S, Access::Write, kStageCompute}, {T, Access::Write, kStageCompute},
                    {T2, Access::Write, kStageCompute}, {ST, Access::Read, kStageCompute}});
        bl.copy(S, RB);
        const PassGraph g = bl.build();
        const Reservation r = d->need(g);
        const uint64_t own = d->frameCharge(r), figure = own + d->queueCharge(r)[0] + d->queueCharge(r)[1];
        Budget& b = *d->frameBudget().child("graph", figure);
        Admission a = d->admit(b, r);
        ASSERT_TRUE(a.frame) << a.what;
        auto rec = d->record(a.frame, g);
        ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
        EXPECT_EQ(a.frame->reserved(), own);
        EXPECT_EQ(b.used(), figure);
        rec->drop();
        rec.reset();
        a.frame->release();
        EXPECT_EQ(b.used(), 0u);
    }
    {
        Reservation r;
        r.scratch = 1 * kMiB, r.stream = 1 * kMiB;
        Budget& b = *d->frameBudget().child("past its part", 64 * kMiB);
        Admission a = d->admit(b, r);
        ASSERT_TRUE(a.frame) << a.what;
        const uint64_t figure = d->frameCharge(r);
        // The scratch chunk is idle; a stream region larger than the stream part fits the frame's total.
        ASSERT_FALSE(a.frame->stream(1, 1 * kMiB + 512 * kKiB).bytes.empty());
        EXPECT_GT(b.used(), figure) << "a region past its kind's part was placed in no new chunk";
        EXPECT_EQ(a.frame->reserved(), b.used());
        a.frame->release();
        EXPECT_EQ(b.used(), 0u);
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The resident budget is charged a staged copy's stagingCharge, below, at and above the staging pool's smallest size
// (64 KiB) and past 1 MiB; its staging memory's size class is no budget's.
TEST(Budget, AStagedCopyChargesTheResidentBudgetItsStagingCharge) {
    PLD_GPU_OPEN(d, budgetOptions());
    for (const uint64_t bytes : {uint64_t(1), uint64_t(1000), 64 * kKiB - 1, 64 * kKiB, 64 * kKiB + 1, 1 * kMiB,
                                 1 * kMiB + 1, 3 * kMiB + 7}) {
        auto range = d->allocate(d->residentBudget(), bytes, "charge");
        ASSERT_EQ(range->state(), RangeState::Allocated) << range->refusal();
        const uint64_t before = d->residentBudget().used();
        auto st = d->stage(range);
        ASSERT_FALSE(st->bytes().empty()) << bytes;
        EXPECT_EQ(d->residentBudget().used() - before, d->stagingCharge(bytes)) << bytes;
        st.reset();
        EXPECT_EQ(d->residentBudget().used(), before) << bytes;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- Growth for placement (gpu.h, Frame::shortfall and Frame::grow(graph)) ------------------------------------------

// The frame loop's case, at the device's own footprints and alignments: a frame whose scratch chunk has room, a graph
// that also needs a texture and a readback past 1 MiB (two kinds short at once), and a budget held full by another
// frame. By the byte total the scratch fits; by placement the frame is short two new chunks. Its growth for the graph
// waits, is granted at its shortfall as the other frame goes, and the graph then places with no record-time charge: the
// frame is charged its frameCharge plus its grant.
TEST(Budget, AGrowthForAGraphIsExactInPlacement) {
    PLD_GPU_OPEN(d, budgetOptions());
    Builder bl;
    const uint32_t S = bl.scratch(64 * kKiB);
    const uint32_t T = bl.texture(kTexSampled | kTexStorage, Format::RGBA16Float, 512, 300);
    const uint32_t RB = bl.readback(1 * kMiB + 5);
    bl.compute({{S, Access::Write, kStageCompute}, {T, Access::Write, kStageCompute}});
    bl.copy(S, RB);
    const PassGraph g = bl.build();
    Reservation r;
    r.scratch = 1 * kMiB;
    const uint64_t charge = d->frameCharge(r);
    // A frame to measure the shortfall on, alone on its budget; then the budget the case runs on, filled exactly.
    uint64_t sf = 0;
    {
        Budget& probe = *d->frameBudget().child("placement: probe", 64 * kMiB);
        Admission a = d->admit(probe, r);
        ASSERT_TRUE(a.frame) << a.what;
        sf = a.frame->shortfall(g);
        a.frame->release();
    }
    ASSERT_GT(sf, 0u) << "the texture and the readback need new chunks";
    Reservation fill;
    fill.scratch = sf;
    Budget& b = *d->frameBudget().child("placement", charge + d->frameCharge(fill));
    Admission a = d->admit(b, r);
    ASSERT_TRUE(a.frame) << a.what;
    Admission filler = d->admit(b, fill);
    ASSERT_TRUE(filler.frame) << filler.what;
    ASSERT_EQ(b.used(), b.limit());
    EXPECT_EQ(a.frame->shortfall(g), sf);
    int calls = 0;
    bool granted = false;
    EXPECT_EQ(a.frame->grow(g, [&](bool ok, const std::string&) { ++calls, granted = ok; }), Grow::Waiting);
    EXPECT_EQ(a.frame->reserved(), charge);
    filler.frame->release();
    filler.frame.reset();
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(granted);
    EXPECT_EQ(a.frame->reserved(), charge + sf);
    EXPECT_EQ(a.frame->shortfall(g), 0u);
    auto rec = d->record(a.frame, g);
    EXPECT_EQ(rec->refusalKind(), RefusalKind::None) << rec->refusal();
    ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
    EXPECT_EQ(a.frame->reserved(), charge + sf) << "a record-time charge after a grant";
    EXPECT_EQ(b.used(), charge + sf);
    rec->drop();
    rec.reset();
    a.frame->release();
    EXPECT_EQ(b.used(), 0u);
    std::printf("[gpu-battery] %s: a graph short %llu bytes in two kinds was granted them and placed with no more\n",
                testkit::executor().c_str(), static_cast<unsigned long long>(sf));
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- Speculative releases (Allocation::speculative) ----------------------------------------------------------------
// Memory a refused call made goes to its free marked speculative, and the backend carries the bit to the release, so
// the core can tell it from memory coming back. Nothing in the core sets the bit yet: these cases make memory of their
// own on the backend, mark it by hand and free it there, through each backend's late path (Metal: a removal parked in
// the residency set until the work in flight at its commit ends; Vulkan: an image a submission's head initialises,
// pinned until it ends). The core never counted that memory as made, so what it publishes of these releases only
// lowers its live figure on the case's own device.

// A submission whose hook holds the delivering thread, so that a submission after it stays unended to the backend.
struct HeldDelivery {
    struct Hold {
        std::mutex m;
        std::condition_variable cv;
        bool in = false, let = false;
        void open() {
            std::lock_guard<std::mutex> l(m);
            let = true;
            cv.notify_all();
        }
    };
    std::shared_ptr<Hold> hold = std::make_shared<Hold>();
    Busy first;
    ~HeldDelivery() { hold->open(); }  // a failed assertion returns early: the device can drain
    // True once the first submission's hook holds its thread.
    bool start(Device& d, Pipeline& write) {
        auto h = hold;
        first = submitBusy(d, write, 1u << 12, 10, [h](SegmentEvent&) {
            std::unique_lock<std::mutex> l(h->m);
            h->in = true;
            h->cv.notify_all();
            h->cv.wait(l, [&] { return h->let; });
        });
        if (!first.serial) return false;
        std::unique_lock<std::mutex> l(hold->m);
        return hold->cv.wait_for(l, std::chrono::seconds(10), [&] { return hold->in; });
    }
};
struct ReleaseCounts {
    uint64_t bytes = 0, speculative = 0;
};
ReleaseCounts releaseCounts(detail::BackendImpl& b) {
    ReleaseCounts c;
    c.speculative = b.releasedSpeculative.load(std::memory_order_acquire);  // first: speculative <= bytes as read
    c.bytes = b.released.load(std::memory_order_acquire);
    return c;
}

// A refused call's memory freed speculatively while work is in flight, its removal parked by the commit of its maker's
// retry (which makes memory again), and released only when that work ends: the release, late and on the delivering
// thread, still counts its bytes as speculative; asked again after it, the free releases nothing more. The retry's
// own memory, freed later and published, counts in `released` alone, on the thread whose reclaim releases it.
TEST(Budget, ASpeculativeRemovalReleasedAfterItsMakersRetryStillCountsAsSpeculative) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the case's calls are the only frees and reclaims
    PLD_GPU_OPEN(d, o);
    if (d->facts().backend != Backend::Metal || !testkit::runsKernels(*d))
        GTEST_SKIP() << "Metal's residency removals (item G): the Metal backend only, not the trace device of its class";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    testkit::Drained drained(d);  // after `write`: an early return opens the hold, drains, then drops the pipeline
    detail::BackendImpl& b = detail::backendOf(*d);
    HeldDelivery held;
    ASSERT_TRUE(held.start(*d, *write)) << "the hook never ran";
    const Busy second = submitBusy(*d, *write, 1u << 12, 10);  // unended to the backend while the first is held
    ASSERT_NE(second.serial, 0u);
    detail::Allocation made;
    ASSERT_TRUE(b.allocate(detail::MemKind::Scratch, 1ull << 20, made));
    made.speculative = true;  // its call was refused: undone, never published
    const ReleaseCounts c0 = releaseCounts(b);
    EXPECT_NE(b.free(made), 0u) << "freed under work in flight, and answered released";
    detail::Allocation retry;  // the retry makes memory again: its residency commit parks the removal
    ASSERT_TRUE(b.allocate(detail::MemKind::Scratch, 1ull << 20, retry));
    EXPECT_GT(testkit::removalsHeld(*d), 0u);
    const ReleaseCounts c1 = releaseCounts(b);
    EXPECT_EQ(c1.bytes, c0.bytes) << "released while the work in flight at its removal was still running";
    EXPECT_EQ(c1.speculative, c0.speculative);
    held.hold->open();
    d->wait(second.serial);
    const ReleaseCounts c2 = releaseCounts(b);
    EXPECT_EQ(c2.bytes - c0.bytes, made.bytes) << "not released once (exactly) the work in flight at its removal ended";
    EXPECT_EQ(c2.speculative - c0.speculative, made.bytes) << "its late release did not count as speculative";
    EXPECT_LE(c2.speculative, c2.bytes);
    EXPECT_EQ(b.free(made), 0u) << "asked again after its serial: answered held";
    const ReleaseCounts c3 = releaseCounts(b);
    EXPECT_EQ(c3.bytes, c2.bytes) << "asked again after its release, and counted again";
    EXPECT_EQ(c3.speculative, c2.speculative);
    // The retry's memory, published and freed at an idle point: parked under an ended serial, released by this
    // thread's reclaim, in `released` alone.
    (void)b.takeReleasedHere();
    EXPECT_EQ(b.free(retry), 0u) << "freed at an idle point, and answered held";
    b.reclaim();
    const detail::BackendImpl::Released here = b.takeReleasedHere();
    EXPECT_EQ(here.bytes, retry.bytes);
    EXPECT_EQ(here.speculative, 0u) << "a published allocation's release counted as speculative";
    const ReleaseCounts c4 = releaseCounts(b);
    EXPECT_EQ(c4.speculative, c3.speculative);
    EXPECT_EQ(testkit::removalsHeld(*d), 0u);
    std::printf("[gpu-battery] %s: a speculative removal released after its maker's retry counted %llu speculative "
                "bytes\n", testkit::executor().c_str(), static_cast<unsigned long long>(c2.speculative - c0.speculative));
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A speculative free and a published one removed under one commit, parked as one record under the serial in flight:
// at its release `released` gains both and `releasedSpeculative` the speculative one's bytes alone.
TEST(Budget, ASpeculativeAndAPublishedRemovalBatchedUnderOneSerialSplitTheirCounts) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;
    PLD_GPU_OPEN(d, o);
    if (d->facts().backend != Backend::Metal || !testkit::runsKernels(*d))
        GTEST_SKIP() << "Metal's residency removals (item G): the Metal backend only, not the trace device of its class";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    testkit::Drained drained(d);  // after `write`: an early return opens the hold, drains, then drops the pipeline
    detail::BackendImpl& b = detail::backendOf(*d);
    HeldDelivery held;
    ASSERT_TRUE(held.start(*d, *write)) << "the hook never ran";
    const Busy second = submitBusy(*d, *write, 1u << 12, 10);
    ASSERT_NE(second.serial, 0u);
    detail::Allocation spec, published;
    ASSERT_TRUE(b.allocate(detail::MemKind::Scratch, 1ull << 20, spec));
    ASSERT_TRUE(b.allocate(detail::MemKind::Scratch, 3ull << 20, published));
    spec.speculative = true;
    const ReleaseCounts c0 = releaseCounts(b);
    const uint64_t held0 = testkit::removalsHeld(*d);
    EXPECT_NE(b.free(spec), 0u);
    EXPECT_NE(b.free(published), 0u);
    b.reclaim();  // one commit: both removals parked as one record, under the serial in flight
    EXPECT_GT(testkit::removalsHeld(*d), held0);
    const ReleaseCounts c1 = releaseCounts(b);
    EXPECT_EQ(c1.bytes, c0.bytes) << "released while the work in flight at their removal was still running";
    EXPECT_EQ(c1.speculative, c0.speculative);
    held.hold->open();
    d->wait(second.serial);
    const ReleaseCounts c2 = releaseCounts(b);
    EXPECT_EQ(c2.bytes - c0.bytes, spec.bytes + published.bytes) << "not both released, once, when their serial ended";
    EXPECT_EQ(c2.speculative - c0.speculative, spec.bytes) << "the batch's speculative part, counted wrong";
    EXPECT_LE(c2.speculative, c2.bytes);
    EXPECT_EQ(b.free(spec), 0u);
    EXPECT_EQ(b.free(published), 0u);
    const ReleaseCounts c3 = releaseCounts(b);
    EXPECT_EQ(c3.bytes, c2.bytes) << "asked again after their release, and counted again";
    EXPECT_EQ(c3.speculative, c2.speculative);
    EXPECT_EQ(testkit::removalsHeld(*d), 0u);
    std::printf("[gpu-battery] %s: a batched removal released %llu bytes, %llu of them speculative\n",
                testkit::executor().c_str(), static_cast<unsigned long long>(c2.bytes - c0.bytes),
                static_cast<unsigned long long>(c2.speculative - c0.speculative));
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A texture never published (its call refused), freed speculatively while the head of a submission in flight still
// initialises it: the free answers that serial and releases nothing; asked again with the same allocation after the
// serial's delivery, it releases at once, the bit intact, in both counts and in this thread's record.
TEST(Budget, APinnedSpeculativeTextureReleasedAfterItsSerialCountsAsSpeculative) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;
    PLD_GPU_OPEN(d, o);
    if (d->facts().backend != Backend::Vulkan || !testkit::runsKernels(*d))
        GTEST_SKIP() << "Vulkan's pinned images: the Vulkan backend only, not the trace device of its class";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    testkit::Drained drained(d);  // after `write`: an early return opens the hold, drains, then drops the pipeline
    detail::BackendImpl& b = detail::backendOf(*d);
    HeldDelivery held;
    ASSERT_TRUE(held.start(*d, *write)) << "the hook never ran";
    TextureDesc td;
    td.format = Format::RGBA8Unorm, td.usage = kTexSampled, td.width = td.height = 64;
    detail::Allocation tex;
    ASSERT_TRUE(b.allocateTexture(detail::MemKind::Resident, td, tex));
    tex.speculative = true;
    const Busy second = submitBusy(*d, *write, 1u << 12, 10);  // its head initialises the texture; unended while held
    ASSERT_NE(second.serial, 0u);
    (void)b.takeReleasedHere();
    const ReleaseCounts c0 = releaseCounts(b);
    EXPECT_EQ(b.free(tex), second.serial) << "a texture the head in flight initialises was not answered pinned";
    const ReleaseCounts c1 = releaseCounts(b);
    EXPECT_EQ(c1.bytes, c0.bytes) << "a pinned free released";
    EXPECT_EQ(c1.speculative, c0.speculative);
    EXPECT_EQ(b.takeReleasedHere().bytes, 0u);
    held.hold->open();
    d->wait(second.serial);
    (void)b.takeReleasedHere();
    const ReleaseCounts c2 = releaseCounts(b);
    ASSERT_TRUE(tex.speculative);
    EXPECT_EQ(b.free(tex), 0u) << "asked again after its serial's delivery: still pinned";
    const ReleaseCounts c3 = releaseCounts(b);
    EXPECT_EQ(c3.bytes - c2.bytes, tex.bytes);
    EXPECT_EQ(c3.speculative - c2.speculative, tex.bytes) << "its release after delivery did not count as speculative";
    EXPECT_LE(c3.speculative, c3.bytes);
    const detail::BackendImpl::Released here = b.takeReleasedHere();
    EXPECT_EQ(here.bytes, tex.bytes);
    EXPECT_EQ(here.speculative, tex.bytes);
    std::printf("[gpu-battery] %s: a pinned speculative texture released after its serial counted %llu speculative "
                "bytes\n", testkit::executor().c_str(), static_cast<unsigned long long>(here.speculative));
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
