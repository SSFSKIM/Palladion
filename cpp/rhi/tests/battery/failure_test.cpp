// A submission that fails on the GPU is never taken for one that completed (C1 K2.g; rhi.h, Device::wait): every way
// to its results refuses, and only its own. The failure is injected (palladion/rhi/testing.h: on Metal through the
// commit-feedback path a real error takes), never provoked: a real GPU fault reaches every process on the machine.
#include "battery.h"
#ifdef __APPLE__
#include "gate.h"
#include "metal_hooks.h"
#endif
#include "palladion/rhi/frames.h"
#include "palladion/rhi/testing.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

namespace battery {
namespace {

namespace hook = palladion::rhi::testing;

constexpr uint64_t kBytes = 256;

class Failures : public ::testing::Test {
protected:
    NegativeDevice nd;
    Device* d = nullptr;
    Buffer* source = nullptr;
    std::vector<Buffer*> readbacks;

    void SetUp() override {
        if (!device()) GTEST_SKIP() << "no device here";
        ASSERT_TRUE(nd.create());
        d = nd.dev.get();
        source = d->createBuffer({kBytes * 4, kBufCopySrc | kBufCopyDst, "failure.source"});
        ASSERT_NE(source, nullptr);
        std::vector<uint8_t> init(kBytes * 4);
        for (size_t i = 0; i < init.size(); ++i) init[i] = uint8_t(i / kBytes + 1);  // block k holds k + 1
        d->writeBuffer(source, 0, init.data(), init.size());
    }
    void TearDown() override {
        if (!d) return;
        for (Buffer* b : readbacks) d->destroy(b);
        d->destroy(source);
    }
    Buffer* readback(const char* label) {
        readbacks.push_back(d->createBuffer({kBytes, kBufReadback | kBufCopyDst, label}));
        return readbacks.back();
    }
    // A submission that copies block `block` of the source (every byte block + 1) into `rb`.
    SubmitSerial copy(Buffer* rb, uint32_t block) {
        CommandEncoder* enc = d->beginCommands();
        enc->copyBufferToBuffer(source, block * kBytes, rb, 0, kBytes);
        return d->submit(enc);
    }
    bool holds(Buffer* rb, uint8_t value) {
        const auto* p = static_cast<const uint8_t*>(d->mapRead(rb));
        if (!p) return false;
        for (uint64_t i = 0; i < kBytes; ++i)
            if (p[i] != value) return false;
        return true;
    }
#ifdef __APPLE__
    // Metal: the feedback bound (10 s) shortened for a case that waits it out, for the watchdog and every reader alike,
    // through loseFeedbackFrom at the next serial (it lowers no outcome already in, once every earlier one is in: it
    // clears those that arrived out of order). A drain's wait for feedback becomes the same.
    void shortenFeedbackBound(std::chrono::milliseconds bound = std::chrono::milliseconds(2000)) {
        if (const SubmitSerial last = d->lastSubmitted()) d->wait(last);
        metal_hooks::loseFeedbackFrom(*d, d->lastSubmitted() + 1, bound);
    }
#endif
    size_t messagesNaming(const std::string& fragment) const {
        size_t n = 0;
        for (const std::string& m : nd.messages) n += m.find(fragment) != std::string::npos;
        return n;
    }
};

// The failure marked before the submission exists (Metal: its feedback handler finds it), in the middle of three in
// flight: wait throws for it alone, mapRead refuses its bytes alone, and the error is counted.
TEST_F(Failures, OnlyTheFailedSubmissionRefuses) {
    Buffer* rb[3] = {readback("failure.a"), readback("failure.b"), readback("failure.c")};
    const SubmitSerial first = copy(rb[0], 0);
    hook::failSubmission(*d, first + 1);
    const SubmitSerial failed = copy(rb[1], 1);
    const SubmitSerial last = copy(rb[2], 2);
    ASSERT_EQ(failed, first + 1);
    EXPECT_NO_THROW(d->wait(first));
    try {
        d->wait(failed);
        ADD_FAILURE() << "wait on the failed submission returned";
    } catch (const SubmissionFailed& e) {
        EXPECT_EQ(e.serial, failed);
        EXPECT_NE(std::string(e.what()).find("submission " + std::to_string(failed)), std::string::npos) << e.what();
    }
    EXPECT_NO_THROW(d->wait(last));
    EXPECT_TRUE(holds(rb[0], 1));
    EXPECT_EQ(d->mapRead(rb[1]), nullptr);
    EXPECT_TRUE(holds(rb[2], 3));
    EXPECT_EQ(messagesNaming("injected failure"), 2u);  // reported, and named by the refused read
    EXPECT_EQ(messagesNaming("mapRead: buffer 'failure.b' was last written by submission " + std::to_string(failed)), 1u);
    EXPECT_EQ(d->errorCount(), 2u);  // the failure, and the refused read
    // A second wait says so again; settle orders without a word.
    EXPECT_THROW(d->wait(failed), SubmissionFailed);
    EXPECT_NO_THROW(d->settle(failed));
}

// The failure marked once the submission has completed (Metal: after its feedback arrived) fails it from then on; a
// later submission that writes the buffer again makes it readable.
TEST_F(Failures, AFailureMarkedAfterCompletionAndARewrite) {
    Buffer* rb = readback("failure.rewritten");
    const SubmitSerial s = copy(rb, 0);
    d->settle(s);
    EXPECT_NO_THROW(d->wait(s));
    hook::failSubmission(*d, s);
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    EXPECT_EQ(d->mapRead(rb), nullptr);
    const SubmitSerial again = copy(rb, 3);
    EXPECT_NO_THROW(d->wait(again));
    EXPECT_TRUE(holds(rb, 4));
}

// The notification carries the outcome, to Device::notifyCompleted's callbacks and FrameSlots' `retired` ones; the
// slots go on rotating past a failed frame.
TEST_F(Failures, NotificationsCarryTheOutcome) {
    Buffer* rb[3] = {readback("failure.n0"), readback("failure.n1"), readback("failure.n2")};
    std::mutex m;
    std::vector<std::pair<int, SubmitOutcome>> seen;
    {
        FrameSlots slots(*d, 3);
        for (uint32_t f = 0; f < 6; ++f) {
            const uint32_t k = slots.acquire();
            CommandEncoder* enc = d->beginCommands();
            enc->copyBufferToBuffer(source, (f % 4) * kBytes, rb[k], 0, kBytes);
            const SubmitSerial s = d->submit(enc);
            if (f == 1 || f == 4) hook::failSubmission(*d, s);
            d->notifyCompleted(s, [&, f](SubmitOutcome o) {
                std::lock_guard lock(m);
                seen.emplace_back(int(f), o);
            });
            slots.release(k, s, [&, f](SubmitOutcome o) {
                std::lock_guard lock(m);
                seen.emplace_back(100 + int(f), o);
            });
        }
    }
    ASSERT_EQ(seen.size(), 12u);
    for (const auto& [who, o] : seen) {
        const int f = who % 100;
        EXPECT_EQ(o, f == 1 || f == 4 ? SubmitOutcome::Failed : SubmitOutcome::Completed) << "frame " << f;
    }
}

// A failed submission's timestamps are refused too.
TEST_F(Failures, TimestampsOfAFailedSubmissionAreRefused) {
    if (!d->caps().timestamps) GTEST_SKIP() << "no timestamps";
    Buffer* rb = readback("failure.ts");
    CommandEncoder* enc = d->beginCommands();
    const uint32_t a = enc->writeTimestamp();
    enc->copyBufferToBuffer(source, 0, rb, 0, kBytes);
    const uint32_t b = enc->writeTimestamp();
    ASSERT_NE(a, ~0u);
    ASSERT_EQ(b, a + 1);
    const SubmitSerial s = d->submit(enc);
    hook::failSubmission(*d, s);
    d->settle(s);
    std::vector<uint64_t> ns(b + 1);
    EXPECT_FALSE(d->readTimestamps(s, ns));
    EXPECT_EQ(messagesNaming("readTimestamps: submission " + std::to_string(s) + " failed"), 1u);
}

// failedBetween answers for a window of serials, whoever submitted them.
TEST_F(Failures, FailedBetweenCoversAWindowOfSerials) {
    Buffer* rb = readback("failure.window");
    const SubmitSerial a = copy(rb, 0);
    hook::failSubmission(*d, a + 1);
    const SubmitSerial b = copy(rb, 1), c = copy(rb, 2);
    ASSERT_EQ(b, a + 1);
    EXPECT_EQ(d->lastSubmitted(), c);
    EXPECT_FALSE(d->failedBetween(0, a));
    EXPECT_TRUE(d->failedBetween(a, b));
    EXPECT_TRUE(d->failedBetween(0, c));
    EXPECT_FALSE(d->failedBetween(b, c));
    EXPECT_FALSE(d->failedBetween(c, c));
}

// An upload is a write of the submission that runs it (rhi.h, SubmitOutcome): a staged writeBuffer into a readback
// buffer that rode a failed submission is refused by mapRead. On Metal a direct CPU write (nothing in flight) of the
// whole buffer is no GPU write and leaves nothing of the failed one.
TEST_F(Failures, AnUploadThatRodeAFailedSubmissionIsRefused) {
    Buffer* rb = d->createBuffer({kBytes, kBufReadback | kBufCopyDst, "failure.uploaded"});
    readbacks.push_back(rb);
    Buffer* other = readback("failure.other");
    const SubmitSerial busy = copy(other, 1);
    // A texture upload is always staged, so the buffer's then queues behind it (Metal writes directly only with no
    // upload queued and nothing in flight).
    Texture* tex = d->createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexCopyDst | kTexSampled, "failure.tex"});
    std::vector<uint8_t> texels(64, 1);
    d->writeTexture(tex, texels.data(), 16);
    std::vector<uint8_t> bytes(kBytes, 7);
    d->writeBuffer(rb, 0, bytes.data(), kBytes);
    hook::failSubmission(*d, busy + 1);
    const SubmitSerial carrier = copy(other, 2);  // the uploads ride it
    ASSERT_EQ(carrier, busy + 1);
    d->settle(carrier);
    EXPECT_EQ(d->mapRead(rb), nullptr) << "an upload that rode a failed submission was readable";
    d->writeBuffer(rb, 0, bytes.data(), kBytes);  // nothing in flight: written directly on Metal, staged on Vulkan
    d->settle(copy(other, 3));
    EXPECT_TRUE(holds(rb, 7));
    d->destroy(tex);
}

// A whole write by a failed submission stays refused through later partial writes that succeed, staged upload or GPU
// copy, until a write covers the whole buffer again (byte ranges are not tracked).
TEST_F(Failures, APartialRewriteLeavesAFailedWholeWriteRefused) {
    Buffer* rb = readback("failure.partial");
    Buffer* other = readback("failure.other");
    // A texture upload is always staged, so the buffer's then queues behind it.
    Texture* tex = d->createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexCopyDst | kTexSampled, "failure.tex"});
    std::vector<uint8_t> texels(64, 1), bytes(kBytes, 7);
    d->writeTexture(tex, texels.data(), 16);
    d->writeBuffer(rb, 0, bytes.data(), kBytes);
    hook::failSubmission(*d, d->lastSubmitted() + 1);
    d->settle(copy(other, 0));  // the whole upload rides it, and fails
    d->writeTexture(tex, texels.data(), 16);
    d->writeBuffer(rb, 0, bytes.data(), 4);  // a partial upload, staged, that succeeds
    const SubmitSerial good = copy(other, 1);
    EXPECT_NO_THROW(d->wait(good));
    EXPECT_EQ(d->mapRead(rb), nullptr) << "a partial upload made the failed whole upload's bytes readable";
    CommandEncoder* enc = d->beginCommands();
    enc->copyBufferToBuffer(source, 0, rb, 0, 4);  // a partial copy that succeeds
    EXPECT_NO_THROW(d->wait(d->submit(enc)));
    EXPECT_EQ(d->mapRead(rb), nullptr) << "a partial copy made the failed whole upload's bytes readable";
    EXPECT_GE(messagesNaming("between the last write that covered all of the buffer"), 2u);
    d->settle(copy(rb, 3));  // a whole copy
    EXPECT_TRUE(holds(rb, 4));
    d->destroy(tex);
}

// Mapped while the partial rewrite still runs: mapRead waits for it and then refuses, so no pointer to the failed
// bytes is handed out before the outcome of every surviving writer is known. The rewrite's submission first copies a
// large buffer so that it is still running at mapRead; if the thread was descheduled long enough for it to finish
// anyway, the case is tried again with a larger copy, a bounded number of times, and skipped (never failed) if no
// attempt is mapped in flight. Every attempt checks the refusal.
TEST_F(Failures, APartialRewriteMappedInFlightIsRefused) {
    Buffer* rb = readback("failure.inflight");
    bool exercised = false;
    for (uint64_t big = 128ull << 20; big <= (512ull << 20) && !exercised; big *= 2) {
        Buffer* bulk[2] = {d->createBuffer({big, kBufCopySrc | kBufCopyDst, "failure.big.src"}),
                           d->createBuffer({big, kBufCopyDst, "failure.big.dst"})};
        ASSERT_TRUE(bulk[0] && bulk[1]);
        hook::failSubmission(*d, d->lastSubmitted() + 1);
        d->settle(copy(rb, 0));  // a whole copy that fails
        CommandEncoder* enc = d->beginCommands();
        enc->copyBufferToBuffer(bulk[0], 0, bulk[1], 0, big);
        enc->copyBufferToBuffer(source, kBytes, rb, 0, 4);  // a partial copy that succeeds
        const SubmitSerial t = d->submit(enc);
        exercised = !d->completed(t);
        EXPECT_EQ(d->mapRead(rb), nullptr) << "a mapping was handed out over a failed writer's bytes";
        EXPECT_TRUE(d->completed(t)) << "mapRead returned before the rewrite completed";
        EXPECT_NO_THROW(d->wait(t));
        d->destroy(bulk[0]);
        d->destroy(bulk[1]);
    }
    if (!exercised) GTEST_SKIP() << "every rewrite, up to a 512 MiB copy, completed before mapRead: not mapped in flight";
}

#ifdef __APPLE__
// A split submission (a piece per timestamp, then the last) whose first piece's feedback carries an injected failure
// and whose last piece waits behind a gate. wait runs on a thread of its own and the gate opens once it has thrown, or
// after 1.5 s whatever it does, so the gate never holds past its 2 s (Metal releases a held queued wait silently,
// gate.h). `separate`: an empty commit stands between the first piece's queue operations and the gate's wait.
struct SplitRun {
    bool threw = false;           // wait threw SubmissionFailed (it never returned)
    bool whileHeld = false;       // and did so while the last piece was still held
    double toThrowMs = -1;        // from submit to the throw
    double afterOpenMs = -1;      // from the gate's opening to the throw (negative: it threw before)
    uint32_t reportedHeld = 0;    // the submission's commits whose feedback had arrived while held, of 2
    SubmitSerial serial = 0;
};
SplitRun runSplit(Device& d, Buffer* source, Buffer* rb, bool separate) {
    using Clock = std::chrono::steady_clock;
    SplitRun r;
    QueueGate gate(d);
    r.serial = d.lastSubmitted() + 1;
    hook::failSubmission(d, r.serial);  // its first piece's feedback carries the failure
    gate.closeBeforePiece(r.serial, 1, separate);
    CommandEncoder* enc = d.beginCommands();
    EXPECT_EQ(enc->writeTimestamp(), 0u);  // ends piece 0
    enc->copyBufferToBuffer(source, 0, rb, 0, kBytes);
    EXPECT_EQ(d.submit(enc), r.serial);
    const Clock::time_point submitted = Clock::now();
    std::mutex m;
    std::condition_variable cv;
    bool returned = false;
    Clock::time_point thrownAt{};
    std::thread waiter([&] {
        bool t = false;
        try {
            d.wait(r.serial);
        } catch (const SubmissionFailed&) {
            t = true;
        }
        const Clock::time_point at = Clock::now();
        std::lock_guard lock(m);
        returned = true;
        r.threw = t;
        thrownAt = at;
        cv.notify_all();
    });
    {
        std::unique_lock lock(m);
        cv.wait_for(lock, std::chrono::milliseconds(1500), [&] { return returned; });
        r.whileHeld = returned && r.threw && !d.completed(r.serial);
    }
    r.reportedHeld = metal_hooks::commitsReported(d, r.serial);
    const Clock::time_point opened = Clock::now();
    gate.open();
    waiter.join();
    auto ms = [](Clock::duration x) { return std::chrono::duration<double, std::milli>(x).count(); };
    r.toThrowMs = ms(thrownAt - submitted);
    r.afterOpenMs = ms(thrownAt - opened);
    return r;
}
#endif

// The binding case (C1 K2.g): a split submission fails at its first piece's error, and wait throws while its last
// piece is still held, not once every piece has run. Its command buffers are recycled only after it has really
// completed: once the gate opens it completes, and later submissions, which reuse them, run clean. The gate's wait has
// an empty commit before it: a queued wait directly behind a commit withholds that commit's feedback (rhi.h, at
// writeTimestamp), which the case below covers. (Metal only: elsewhere a submission is one batch.)
TEST_F(Failures, AFirstFailedPieceFailsTheSubmissionWhileALaterPieceIsHeld) {
#ifdef __APPLE__
    if (d->caps().backend != Backend::Metal || !d->caps().timestamps) GTEST_SKIP() << "Metal, with timestamps";
    Buffer* rb = readback("failure.split");
    const SplitRun r = runSplit(*d, source, rb, true);
    EXPECT_TRUE(r.threw) << "wait returned on a failed submission";
    EXPECT_TRUE(r.whileHeld) << "wait did not throw while the later piece was held (" << r.reportedHeld
                             << " of 2 commits had reported)";
    if (r.whileHeld)
        std::printf("[battery] split failure: wait threw %.1f ms after submit (the gate opens at 1500 ms)\n",
                    r.toThrowMs);
    d->settle(r.serial);
    EXPECT_TRUE(d->completed(r.serial));
    EXPECT_EQ(d->mapRead(rb), nullptr);
    for (uint8_t i = 0; i < 4; ++i) EXPECT_NO_THROW(d->wait(copy(rb, i % 4)));  // reusing its command buffers
    EXPECT_TRUE(holds(rb, 4));
    EXPECT_EQ(messagesNaming("injected failure"), 2u);  // reported, and named by the refused read
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// A split submission fails whenever its first piece's feedback arrives, here with the gate's wait directly behind that
// piece, which withholds its feedback until the wait passes (rhi.h, at writeTimestamp): wait never returns success, it
// throws at the latest shortly after the gate opens (a throw while it holds passes too), the submission's timestamps
// are refused, and its command buffers are recycled cleanly. How many commits had reported while the gate held is
// printed, not asserted. (Metal only.)
TEST_F(Failures, ASplitSubmissionFailsWheneverItsFirstPiecesFeedbackArrives) {
#ifdef __APPLE__
    if (d->caps().backend != Backend::Metal || !d->caps().timestamps) GTEST_SKIP() << "Metal, with timestamps";
    Buffer* rb = readback("failure.split.late");
    const SplitRun r = runSplit(*d, source, rb, false);
    EXPECT_TRUE(r.threw) << "wait returned on a failed submission";
    EXPECT_LT(r.afterOpenMs, 1000.0) << "wait did not throw within 1 s of the gate opening";
    std::printf("[battery] split failure, wait right behind the first piece: %u of 2 commits reported while held; "
                "wait threw %.1f ms after submit, %s\n",
                r.reportedHeld, r.toThrowMs, r.whileHeld ? "while held" : "after the gate opened");
    d->settle(r.serial);
    EXPECT_TRUE(d->completed(r.serial));
    std::array<uint64_t, 1> ts{7};
    EXPECT_FALSE(d->readTimestamps(r.serial, ts)) << "a failed submission's timestamps were read";
    EXPECT_EQ(ts[0], 0u);
    EXPECT_EQ(d->mapRead(rb), nullptr);
    for (uint8_t i = 0; i < 4; ++i) EXPECT_NO_THROW(d->wait(copy(rb, i % 4)));  // reusing its command buffers
    EXPECT_TRUE(holds(rb, 4));
    EXPECT_EQ(messagesNaming("injected failure"), 3u);  // reported, and named by the refused read and timestamps
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// The two facts Metal's table settling rests on (detail::confirmTables, MtlDev::outcome). First: a split submission
// counts as succeeded only once every piece of it ran. While its last piece is held behind a gate it is pending,
// though its first piece has run and reported, or failed, once that first piece's feedback carries an error; once the
// gate opens it is succeeded, or stays failed. (Metal only, with timestamps.)
TEST_F(Failures, ATableSettlingCountsOnlyASubmissionEveryPieceOfWhichRan) {
#ifdef __APPLE__
    if (d->caps().backend != Backend::Metal || !d->caps().timestamps) GTEST_SKIP() << "Metal, with timestamps";
    using Clock = std::chrono::steady_clock;
    Buffer* rb = readback("failure.settling");
    for (const bool fails : {false, true}) {
        QueueGate gate(*d);
        const SubmitSerial s = d->lastSubmitted() + 1;
        if (fails) hook::failSubmission(*d, s);
        gate.closeBeforePiece(s, 1, true);  // an empty commit first: the first piece's feedback is not withheld
        CommandEncoder* enc = d->beginCommands();
        ASSERT_EQ(enc->writeTimestamp(), 0u);  // ends piece 0
        enc->copyBufferToBuffer(source, 0, rb, 0, kBytes);
        ASSERT_EQ(d->submit(enc), s);
        const Clock::time_point until = Clock::now() + std::chrono::milliseconds(1200);
        while (metal_hooks::commitsReported(*d, s) < 1 && Clock::now() < until)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        const uint32_t reported = metal_hooks::commitsReported(*d, s);
        const int held = metal_hooks::tableOutcome(*d, s);
        const bool stillHeld = !d->completed(s);
        gate.open();
        EXPECT_EQ(reported, 1u) << "the first piece did not report while the last was held";
        EXPECT_TRUE(stillHeld) << "the last piece ran before the gate opened";
        EXPECT_EQ(held, fails ? 2 : 0) << "while its last piece was held (0 pending, 1 succeeded, 2 failed)";
        d->settle(s);
        const Clock::time_point later = Clock::now() + std::chrono::seconds(2);
        while (metal_hooks::tableOutcome(*d, s) == 0 && Clock::now() < later)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        EXPECT_EQ(metal_hooks::tableOutcome(*d, s), fails ? 2 : 1) << "once every piece ran";
    }
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// The second: an outcome, once known, is never forgotten while the device lives, so a table group left idle across
// any number of submissions confirms its settling when bound again. A succeeded and a failed submission are still
// known after 200 more. (Metal only.)
TEST_F(Failures, ATableSettlingsOutcomeIsKeptForTheDevicesLife) {
#ifdef __APPLE__
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal";
    Buffer* rb = readback("failure.kept");
    const SubmitSerial ok = copy(rb, 0);
    hook::failSubmission(*d, d->lastSubmitted() + 1);
    const SubmitSerial bad = copy(rb, 1);
    d->settle(bad);
    EXPECT_NO_THROW(d->wait(ok));
    for (int i = 0; i < 200; ++i) d->wait(copy(rb, 2));
    EXPECT_EQ(metal_hooks::tableOutcome(*d, ok), 1);
    EXPECT_EQ(metal_hooks::tableOutcome(*d, bad), 2);
#else
    GTEST_SKIP() << "Metal only";
#endif
}

// A frame of several submissions (a render, then a copy on the copy queue when there is one) is Failed when any
// failed, not only its last (FrameSlots::release over serials).
TEST_F(Failures, AFrameOfSeveralSubmissionsFailsWhenAnyFailed) {
    Buffer* mid = d->createBuffer({kBytes, kBufCopySrc | kBufCopyDst, "failure.mid"});
    Buffer* rb = readback("failure.copied");
    std::atomic<int> outcome{-1};
    {
        FrameSlots slots(*d, 1);
        const uint32_t k = slots.acquire();
        CommandEncoder* enc = d->beginCommands();
        enc->copyBufferToBuffer(source, 0, mid, 0, kBytes);
        hook::failSubmission(*d, d->lastSubmitted() + 1);
        const SubmitSerial render = d->submit(enc);
        CommandEncoder* c = d->beginCommands(d->caps().copyQueue ? Queue::Copy : Queue::Main);
        c->copyBufferToBuffer(mid, 0, rb, 0, kBytes);
        const SubmitSerial copied = d->submit(c);
        const SubmitSerial frame[] = {render, copied};
        slots.release(k, frame, [&](SubmitOutcome o) { outcome = int(o); });
    }
    EXPECT_EQ(outcome.load(), int(SubmitOutcome::Failed)) << "a failed render followed by a good copy read as completed";
    d->destroy(mid);
}

// Metal: a fault can lose the queue's completion signal. The submission's commit feedback still completes it, even as
// the device's last submission, with nothing later to signal past it: completed, settle, the notification and the
// frame slots all end, and the failure is reported.
TEST_F(Failures, ALostCompletionSignalStillCompletesTheLastSubmission) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's completion event (Vulkan loses the device)";
    Buffer* rb = readback("failure.lost");
    for (const bool failing : {false, true}) {
        const SubmitSerial s = d->lastSubmitted() + 1;
        hook::loseCompletionSignal(*d, s);
        if (failing) hook::failSubmission(*d, s);
        std::atomic<int> outcome{-1};
        {
            FrameSlots slots(*d, 1);
            const uint32_t k = slots.acquire();
            ASSERT_EQ(copy(rb, failing ? 1 : 0), s);
            slots.release(k, s, [&](SubmitOutcome o) { outcome = int(o); });
        }  // drains: returns only once the notification ran
        EXPECT_TRUE(d->completed(s));
        EXPECT_NO_THROW(d->settle(s));
        EXPECT_EQ(outcome.load(), int(failing ? SubmitOutcome::Failed : SubmitOutcome::Completed));
        if (failing) {
            EXPECT_THROW(d->wait(s), SubmissionFailed);
            EXPECT_EQ(d->mapRead(rb), nullptr);
        } else {
            EXPECT_NO_THROW(d->wait(s));
            EXPECT_TRUE(holds(rb, 1));
        }
    }
}

// Metal: feedback that never arrives fails its submission once the bound (shortened to 6 s) has passed, finally: a
// second wait does not wait again, later submissions' outcomes are known at once, and late feedback cannot reopen it.
TEST_F(Failures, FeedbackThatNeverArrivesFailsItsSubmissionOnce) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's commit feedback";
#ifdef __APPLE__
    shortenFeedbackBound(std::chrono::milliseconds(6000));  // room for the re-wait check below
#endif
    Buffer* rb = readback("failure.dropped");
    const SubmitSerial s = d->lastSubmitted() + 1;
    hook::dropFeedback(*d, s);
    ASSERT_EQ(copy(rb, 0), s);
    // From its commit: no time before it counts toward the bound (the feedback window opens no sooner).
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(5900)) << "closed before the bound";
    const auto again = std::chrono::steady_clock::now();
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    const SubmitSerial next = copy(rb, 1);
    EXPECT_NO_THROW(d->wait(next));
    // The defect this catches is a closed outcome that waits out the bound again; half the bound separates it from a
    // slow GPU or a loaded machine (a GPU restart under load once stretched this stretch to 2.2 s).
    EXPECT_LT(std::chrono::steady_clock::now() - again, std::chrono::seconds(3)) << "the closed outcome was waited for again";
    EXPECT_TRUE(holds(rb, 2));
    EXPECT_EQ(messagesNaming("did not arrive within"), 1u);
}

// A feedback missing for S, whose event signals, and then S + 1's event lost while its feedback reports a failure: no
// reader waits on either, so only the device's watchdog ends it. It closes S once the feedback bound (shortened to 2 s)
// has passed, not before (a failure), and the event rises to S + 1, observed before any wait (a wait's own time-out
// would close S too); then both waits throw.
TEST_F(Failures, AMissingFeedbackBeforeALostSignalIsClosedByTheWatchdog) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's commit feedback and completion event";
#ifdef __APPLE__
    shortenFeedbackBound();
#endif
    Buffer* rb[2] = {readback("failure.missing"), readback("failure.lostafter")};
    const SubmitSerial s = d->lastSubmitted() + 1;
    hook::dropFeedback(*d, s);
    hook::loseCompletionSignal(*d, s + 1);
    hook::failSubmission(*d, s + 1);
    ASSERT_EQ(copy(rb[0], 0), s);
    // From S's commit: no time before it counts toward the bound (the watchdog's window opens no sooner).
    const auto start = std::chrono::steady_clock::now();
    ASSERT_EQ(copy(rb[1], 1), s + 1);
    while (!d->completed(s + 1) && std::chrono::steady_clock::now() - start < std::chrono::seconds(7))
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    ASSERT_TRUE(d->completed(s + 1)) << "the watchdog did not close S within 7 s (past the feedback bound)";
    EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::milliseconds(1900)) << "closed before the bound";
    EXPECT_THROW(d->wait(s + 1), SubmissionFailed);
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    EXPECT_EQ(messagesNaming("did not arrive within"), 1u);
    EXPECT_NO_THROW(d->wait(copy(rb[0], 2)));
    EXPECT_TRUE(holds(rb[0], 3));
}

// A range whose outcomes time out closes only the gaps (Metal): A fails (injected), B's feedback never arrives, and C's
// reports success while B holds the range open (seen in, within half the bound of C's commit, before the range is
// asked: no time-out can have closed C by then). failedBetween over A..C waits out the bound and says a failure; C keeps
// its success (wait returns, its bytes read), and B alone is failed by the time-out.
TEST_F(Failures, ARangeThatTimesOutFailsOnlyTheSerialsWithoutAnOutcome) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's commit feedback";
    if (!d->caps().timestamps) GTEST_SKIP() << "C's timestamp tracks its commits' feedback";
#ifdef __APPLE__
    shortenFeedbackBound();
#endif
    Buffer* rb[3] = {readback("failure.range.a"), readback("failure.range.b"), readback("failure.range.c")};
    const SubmitSerial a = d->lastSubmitted() + 1;
    hook::failSubmission(*d, a);
    hook::dropFeedback(*d, a + 1);
    ASSERT_EQ(copy(rb[0], 0), a);
    ASSERT_EQ(copy(rb[1], 1), a + 1);
    // C: a timestamp splits it in two commits, whose feedback the device tracks (commitsReported).
    CommandEncoder* enc = d->beginCommands();
    ASSERT_EQ(enc->writeTimestamp(), 0u);
    enc->copyBufferToBuffer(source, 2 * kBytes, rb[2], 0, kBytes);
    ASSERT_EQ(d->submit(enc), a + 2);
#ifdef __APPLE__
    // Both commits' feedback in, with B still missing, within 1 s of C's commit: no time-out (2 s from no sooner than
    // that commit) can have closed C yet, so its success is recorded.
    const auto committed = std::chrono::steady_clock::now();
    while (metal_hooks::commitsReported(*d, a + 2) < 2 &&
           std::chrono::steady_clock::now() - committed < std::chrono::seconds(1))
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    ASSERT_EQ(metal_hooks::commitsReported(*d, a + 2), 2u) << "C's feedback was not in within 1 s of its commit";
    ASSERT_LT(std::chrono::steady_clock::now() - committed, std::chrono::seconds(2));
    // What a table's settling is told meanwhile (detail::confirmTables): B, its completion event passed but its
    // feedback missing, is pending, not succeeded (the event alone would settle a table a late error then fails); C,
    // every feedback in, is succeeded already, before B's gap closes; A failed.
    while (!d->completed(a + 2) && std::chrono::steady_clock::now() - committed < std::chrono::seconds(1))
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    ASSERT_TRUE(d->completed(a + 1) && d->completed(a + 2)) << "the completion event had not passed B and C";
    EXPECT_EQ(metal_hooks::tableOutcome(*d, a + 1), 0) << "B: completed, feedback missing (0 pending)";
    EXPECT_EQ(metal_hooks::tableOutcome(*d, a + 2), 1) << "C: every feedback in (1 succeeded)";
    EXPECT_EQ(metal_hooks::tableOutcome(*d, a), 2) << "A: failed (2)";
    ASSERT_LT(std::chrono::steady_clock::now() - committed, std::chrono::seconds(2)) << "B's gap may have closed";
#endif
    EXPECT_TRUE(d->failedBetween(a - 1, a + 2));
    EXPECT_EQ(messagesNaming("did not arrive within"), 1u) << "only B is closed";
    EXPECT_NO_THROW(d->wait(a + 2));
    EXPECT_TRUE(holds(rb[2], 3));
    try {
        d->wait(a + 1);
        ADD_FAILURE() << "B's wait returned";
    } catch (const SubmissionFailed& e) {
        EXPECT_NE(std::string(e.what()).find("did not arrive within"), std::string::npos) << e.what();
    }
    EXPECT_THROW(d->wait(a), SubmissionFailed);
}

// A submission whose completion signal and feedback are both lost can never complete: the device's watchdog aborts
// the process (crash-only) once nothing has moved for its bound, though a caller waits in settle and nothing else
// runs. In a child process (gtest's threadsafe death test runs the test again in a new process, its device its own).
TEST_F(Failures, AStalledDeviceIsAbortedByItsWatchdog) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's watchdog (Vulkan reports a hang as a lost device)";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    Buffer* rb = readback("failure.stalled");
    EXPECT_DEATH(
        {
            const SubmitSerial s = d->lastSubmitted() + 1;
            hook::loseCompletionSignal(*d, s);
            hook::dropFeedback(*d, s);
            copy(rb, 0);
            d->settle(s);
        },
        "watchdog: submission [0-9]+ on the device's queue is outstanding");
}

}  // namespace
}  // namespace battery
