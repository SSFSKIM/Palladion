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

#include <atomic>
#include <chrono>
#include <condition_variable>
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

// A submission split into command buffers (a piece per timestamp, then the last) fails at the first error of any
// piece: wait throws while a later piece is still held behind a gate, not once every piece has run. Its command
// buffers are recycled only after it has really completed: once the gate opens it completes, and later submissions,
// which reuse them, run clean. wait runs on a thread of its own and the gate opens after at most 1.5 s whatever it
// does, so the gate never holds past its 2 s (Metal releases a held queued wait silently, gate.h). The case says
// whether the first piece's feedback had arrived while the gate held, which separates a wait that missed the failure
// from feedback Metal did not deliver. It runs twice: the gate's wait directly after the first piece's queue
// operations, and with an empty commit between them, in case Metal reports a commit only with the queue operations
// after it. (Metal only: elsewhere a submission is one batch.)
TEST_F(Failures, AFirstFailedPieceFailsTheSubmissionWhileALaterPieceIsHeld) {
#ifdef __APPLE__
    if (d->caps().backend != Backend::Metal || !d->caps().timestamps) GTEST_SKIP() << "Metal, with timestamps";
    Buffer* rb = readback("failure.split");
    size_t injected = 0;
    for (const bool separate : {false, true}) {
        SCOPED_TRACE(separate ? "an empty commit before the gate's wait"
                              : "the gate's wait right after the first piece");
        QueueGate gate(*d);  // held under 2 s (gate.h)
        const SubmitSerial s = d->lastSubmitted() + 1;
        hook::failSubmission(*d, s);  // its first piece's feedback carries the failure
        gate.closeBeforePiece(s, 1, separate);  // its last piece waits
        CommandEncoder* enc = d->beginCommands();
        ASSERT_EQ(enc->writeTimestamp(), 0u);  // ends piece 0
        enc->copyBufferToBuffer(source, 0, rb, 0, kBytes);
        ASSERT_EQ(d->submit(enc), s);
        std::mutex m;
        std::condition_variable cv;
        bool returned = false, threw = false;
        std::thread waiter([&] {
            bool t = false;
            try {
                d->wait(s);
            } catch (const SubmissionFailed&) {
                t = true;
            }
            std::lock_guard lock(m);
            returned = true;
            threw = t;
            cv.notify_all();
        });
        bool promptly;
        {
            std::unique_lock lock(m);
            promptly = cv.wait_for(lock, std::chrono::milliseconds(1500), [&] { return returned; });
        }
        const bool held = !d->completed(s);
        const uint32_t firstIn = metal_hooks::commitsReported(*d, s);  // of 2 pieces, while the gate still holds
        gate.open();
        waiter.join();
        EXPECT_TRUE(threw) << "wait returned on a failed submission";
        EXPECT_TRUE(held) << "the gate did not hold the later piece, so the case proves nothing";
        EXPECT_TRUE(promptly && held) << "wait did not throw while the later piece was held; the first piece's "
                                      << "feedback had " << (firstIn ? "arrived" : "not arrived") << " by then ("
                                      << firstIn << " of 2)";
        d->settle(s);
        EXPECT_TRUE(d->completed(s));
        EXPECT_EQ(d->mapRead(rb), nullptr);
        for (uint8_t i = 0; i < 4; ++i) EXPECT_NO_THROW(d->wait(copy(rb, i % 4)));  // reusing its command buffers
        EXPECT_TRUE(holds(rb, 4));
        injected += 2;
        EXPECT_EQ(messagesNaming("injected failure"), injected);  // reported, and named by the refused read
    }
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

// Metal: feedback that never arrives fails its submission once the bound (10 s) has passed, finally: a second wait
// does not wait again, later submissions' outcomes are known at once, and late feedback cannot reopen it.
TEST_F(Failures, FeedbackThatNeverArrivesFailsItsSubmissionOnce) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's commit feedback";
    Buffer* rb = readback("failure.dropped");
    const SubmitSerial s = d->lastSubmitted() + 1;
    hook::dropFeedback(*d, s);
    ASSERT_EQ(copy(rb, 0), s);
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    EXPECT_GE(std::chrono::steady_clock::now() - start, std::chrono::seconds(9));
    const auto again = std::chrono::steady_clock::now();
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    const SubmitSerial next = copy(rb, 1);
    EXPECT_NO_THROW(d->wait(next));
    // The defect this catches is a closed outcome that waits out the 10 s bound again; half the bound separates it from
    // a slow GPU or a loaded machine (a GPU restart once stretched this stretch to 2.2 s).
    EXPECT_LT(std::chrono::steady_clock::now() - again, std::chrono::seconds(5)) << "the closed outcome was waited for again";
    EXPECT_TRUE(holds(rb, 2));
    EXPECT_EQ(messagesNaming("did not arrive within"), 1u);
}

// A feedback missing for S, whose event signals, and then S + 1's event lost while its feedback reports a failure: no
// reader's wait can pass S, and S + 1 has its outcome, so only the device's watchdog ends it. It closes S once the
// feedback bound has passed (a failure), and the event rises to S + 1.
TEST_F(Failures, AMissingFeedbackBeforeALostSignalIsClosedByTheWatchdog) {
    if (d->caps().backend != Backend::Metal) GTEST_SKIP() << "Metal's commit feedback and completion event";
    Buffer* rb[2] = {readback("failure.missing"), readback("failure.lostafter")};
    const SubmitSerial s = d->lastSubmitted() + 1;
    hook::dropFeedback(*d, s);
    hook::loseCompletionSignal(*d, s + 1);
    hook::failSubmission(*d, s + 1);
    ASSERT_EQ(copy(rb[0], 0), s);
    ASSERT_EQ(copy(rb[1], 1), s + 1);
    const auto start = std::chrono::steady_clock::now();
    EXPECT_THROW(d->wait(s + 1), SubmissionFailed);
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(15)) << "past the feedback bound";
    EXPECT_THROW(d->wait(s), SubmissionFailed);
    EXPECT_EQ(messagesNaming("did not arrive within"), 1u);
    EXPECT_NO_THROW(d->wait(copy(rb[0], 2)));
    EXPECT_TRUE(holds(rb[0], 3));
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
