// Errors per submission, mark() and drop() on a GPU (the plan's M3, "Errors per submission"; gpu.h, Completion::errors,
// Device::mark, Recording::drop): an error is delivered with the completion NX3's table names; a failed submission's
// readback is refused. The case of an error raised inside submit has no trigger on a GPU short of a validation message
// there; the trace device's case in core_test.cpp (Errors.AreCountedAgainstTheSubmissionTheyBelongTo) stands for it.
#include "flow.h"

#include "../../src/core.h"  // detail::backendOf: the backend's validation errors, apart from a loss's counted ones

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <thread>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kN = 4096;

struct Written {
    PassGraph g;
    uint32_t RB = 0;
    Written(uint32_t segments = 1) {
        Builder b;
        RB = b.readback(kN * 4);
        b.compute({{RB, W, kStageCompute}});
        if (segments > 1) {
            const uint32_t R2 = b.readback(kN * 4);
            b.compute({{R2, W, kStageCompute}});
            b.lists({1}).segments({1});
        }
        g = b.build();
    }
};

RecordFn writeAll(Pipeline& write, uint32_t salt, uint32_t pushBytes = sizeof(WritePush)) {
    return [&write, salt, pushBytes](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        uint8_t push[256] = {};
        WritePush w;
        w.dst = e->address(0), w.n = kN, w.salt = salt;
        std::memcpy(push, &w, sizeof w);
        e->dispatch(&write, push, pushBytes, kN / 64);
        e->end();
        return true;
    };
}

// The iterations that make a busy submission (1 << 16 threads) run at least `seconds` alone on this device: long enough
// for a case to show it still running when it acts (0 if one could not be made).
uint32_t busyIters(Device& d, Pipeline& write, double seconds) {
    using Clock = std::chrono::steady_clock;
    uint32_t iters = 2000;
    for (; iters < (1u << 22); iters *= 2) {
        const auto t0 = Clock::now();
        const Busy b = submitBusy(d, write, 1u << 16, iters);
        if (!b.serial || outcomeOf(d, b.serial) != Outcome::Completed) return 0;
        if (std::chrono::duration<double>(Clock::now() - t0).count() >= seconds) break;
    }
    return iters;
}

// Validation's errors (the backend's own), apart from the errors a lost device counts: none, or the first one's id.
::testing::AssertionResult noValidationErrors(Device& d) {
    const auto ids = detail::backendOf(d).validationErrorIds();
    if (ids.empty()) return ::testing::AssertionSuccess();
    return ::testing::AssertionFailure() << ids.size() << " validation error(s), the first " << ids.front();
}

// A rule of the interface broken while recording a list: the recording is refused, and the counted error, which no
// submission of it can deliver, comes with its onDone, after the segment it had submitted completed.
TEST(Errors, ARuleBrokenWhileRecordingIsDeliveredByOnDoneWhenNoSegmentCarriesIt) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Written w(2);
    auto f = testkit::admit(*d, w.g);
    auto r = d->record(f, w.g);
    std::atomic<int> done{0};
    Completion at;
    r->onDone([&](const Completion& c) {
        at = c;
        ++done;
    });
    const Serial s0 = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 1));
    ASSERT_NE(s0, 0u);
    // A pushed block of 200 bytes (at most 128): refused, counted against the recording.
    EXPECT_FALSE(recordList(*r, w.g, 1, *f, writeAll(*write, 2, 200)));
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_EQ(outcomeOf(*d, s0), Outcome::Completed) << "the error is the recording's, not the earlier segment's";
    d->wait(d->mark());
    EXPECT_EQ(done.load(), 1);
    EXPECT_EQ(at.errors, 1u);
    EXPECT_NE(at.what.find("at most 128"), std::string::npos) << at.what;
    EXPECT_EQ(at.outcome, Outcome::Failed);
    EXPECT_EQ(d->errorCount(), 1u);
    f->release();
}

// An error with nothing in scope (a validation message on a driver thread) fails every submission outstanding when it
// is seen, or the next one if none is; the failed submission's readback is refused.
TEST(Errors, AnErrorWithNothingInScopeFailsWhatIsOutstandingOrTheNextSubmission) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Written w;
    // Outstanding: a frame behind a delayed workload.
    const Busy busy = submitBusy(*d, *write);
    auto f = testkit::admit(*d, w.g);
    auto r = d->record(f, w.g);
    auto cap = Captured::on(r, {w.RB});
    const Serial s = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 3));
    ASSERT_NE(s, 0u);
    // Each is read before the error: the delayed workload may finish first (on a device whose delay is short).
    const bool busyOutstanding = d->finished() < busy.serial;
    const bool outstanding = d->finished() < s;
    testkit::raise(*d, "an error with nothing in scope (the battery's)");
    const Outcome os = outcomeOf(*d, s);
    if (outstanding || os == Outcome::Failed) {
        EXPECT_EQ(os, Outcome::Failed);
        EXPECT_TRUE(cap->get()[0].empty()) << "a failed submission's readback was returned";
        EXPECT_TRUE(r->readback(w.RB).empty());
        if (busyOutstanding) EXPECT_EQ(outcomeOf(*d, busy.serial), Outcome::Failed) << "every outstanding submission";
    }
    // Nothing outstanding: the next submission takes it.
    d->wait(d->mark());
    testkit::raise(*d, "another, with nothing outstanding");
    auto f2 = testkit::admit(*d, w.g);
    auto r2 = d->record(f2, w.g);
    const Serial s2 = recordAndSubmit(*d, r2, w.g, 0, *f2, writeAll(*write, 4));
    EXPECT_EQ(outcomeOf(*d, s2), Outcome::Failed);
    std::printf("[gpu-battery] %s: the first error found its submission %s\n", testkit::executor().c_str(),
                outstanding ? "outstanding" : "finished (it went to the next)");
    EXPECT_GE(d->errorCount(), 2u);
    f->release();
    f2->release();
}

// The device's verdict (the backend's test hook): that submission is Failed and counted, its readback refused, and its
// recording's onDone says so; the device goes on.
TEST(Errors, TheDevicesVerdictFailsItsSubmissionAndItsReadbackIsRefused) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Written w;
    auto f = testkit::admit(*d, w.g);
    auto r = d->record(f, w.g);
    std::string segmentWhat;  // the segment's event's text (read after wait(mark()), which follows its hook)
    auto cap = Captured::on(r, {w.RB}, [&](SegmentEvent& e) { segmentWhat = e.completion().what; });
    Completion done;
    r->onDone([&](const Completion& c) { done = c; });
    ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::FailSubmission));
    const Serial s = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 5));
    Completion verdict;  // the submission's own, which carries the device's text (onDone's carries the recording's)
    try {
        verdict = d->wait(s);
    } catch (const SubmissionFailed& e) {
        verdict.outcome = e.outcome, verdict.what = e.what();
    }
    EXPECT_EQ(verdict.outcome, Outcome::Failed);
    d->wait(d->mark());
    EXPECT_TRUE(cap->get()[0].empty());
    EXPECT_EQ(done.outcome, Outcome::Failed);
    EXPECT_EQ(d->errorCount(), 1u);
    // The verdict's text is the submission's (gpu.h, onDone): its completion carries it, and onDone's carries the
    // recording's outcome with no error of the device's, which the submission delivered.
    EXPECT_FALSE(verdict.what.empty()) << "the submission's completion carries no text for the device's verdict";
    EXPECT_FALSE(segmentWhat.empty()) << "the segment's event carries no text for the device's verdict";
    EXPECT_EQ(done.errors, 0u) << done.what;
    EXPECT_TRUE(done.what.empty()) << done.what;
    // Metal (not its trace device) injects it at the feedback's classification, as an error that is not a loss: its
    // text names the code.
    if (testkit::runsKernels(*d) && d->facts().backend == Backend::Metal)
        EXPECT_NE(verdict.what.find("MTL4CommandQueueErrorInternal"), std::string::npos) << verdict.what;
    // The device goes on.
    auto f2 = testkit::admit(*d, w.g);
    auto r2 = d->record(f2, w.g);
    auto cap2 = Captured::on(r2, {w.RB});
    EXPECT_EQ(outcomeOf(*d, recordAndSubmit(*d, r2, w.g, 0, *f2, writeAll(*write, 6))), Outcome::Completed);
    if (testkit::runsKernels(*d)) EXPECT_EQ(words(cap2->get()[0]), written(kN, 6));
    f->release();
    f2->release();
}

// A device lost as a submission completes (the backend's completion thread learns of it; injected, since no executor
// loses a device on demand): that submission and every one outstanding with it fail, and one made after the loss is
// failed without being run, its readback refused. wait(mark()) returns. The device stays lost. On Metal the injected
// loss is reported in that submission's feedback at its commit and delivered while its own work still runs: this case
// is the one whose lost submission is still running when the loss arrives, so its command buffers are kept until the
// shared event shows that work ended.
// Vulkan learns it from a wait's result, VK_ERROR_DEVICE_LOST by name or any other error (LoseDeviceUnknownResult):
// each is a loss, so each arm reads the same.
class LossAsASubmissionCompletes : public ::testing::TestWithParam<testkit::Hook> {};
INSTANTIATE_TEST_SUITE_P(Errors, LossAsASubmissionCompletes,
                         ::testing::Values(testkit::Hook::LoseDevice, testkit::Hook::LoseDeviceUnknownResult),
                         [](const auto& i) {
                             return std::string(i.param == testkit::Hook::LoseDevice ? "NamedLoss" : "UnknownResult");
                         });
TEST_P(LossAsASubmissionCompletes, FailsWhatIsOutstandingAndWhatComesAfter) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    // Admitted before the loss: a lost device admits nothing (gpu.h, Device::wait).
    const Written w;
    auto f = testkit::admit(*d, w.g);
    auto f2 = testkit::admit(*d, w.g);
    ASSERT_TRUE(f && f2);
    if (!testkit::armNext(*d, GetParam())) GTEST_SKIP() << "no such injected loss on this backend";
    const Busy lostAt = submitBusy(*d, *write, 1u << 16, 2000);  // lost as this completes
    ASSERT_NE(lostAt.serial, 0u);
    auto r = d->record(f, w.g);
    const Serial behind = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 7));  // outstanding with it, or after
    ASSERT_NE(behind, 0u);
    EXPECT_EQ(outcomeOf(*d, lostAt.serial), Outcome::Failed);
    EXPECT_EQ(outcomeOf(*d, behind), Outcome::Failed);
    // After the loss: failed, never run; and no frame is admitted.
    const Admission late = d->admit(d->frameBudget(), d->need(w.g));
    EXPECT_FALSE(late.frame) << "a lost device admitted a frame";
    EXPECT_TRUE(late.never) << late.what;
    auto r2 = d->record(f2, w.g);
    auto cap = Captured::on(r2, {w.RB});
    Completion done;
    r2->onDone([&](const Completion& c) { done = c; });
    const Serial after = recordAndSubmit(*d, r2, w.g, 0, *f2, writeAll(*write, 8));
    ASSERT_NE(after, 0u);
    Completion seen;
    try {
        seen = d->wait(after);
    } catch (const SubmissionFailed& e) {
        seen.outcome = e.outcome, seen.what = e.what();
    }
    EXPECT_EQ(seen.outcome, Outcome::Failed);
    EXPECT_NE(seen.what.find("lost"), std::string::npos) << seen.what;
    EXPECT_NO_THROW(d->wait(d->mark()));
    EXPECT_TRUE(cap->get()[0].empty()) << "a submission made after the loss returned its readback";
    EXPECT_EQ(done.outcome, Outcome::Failed);
    f->release();
    f2->release();
    std::printf("[gpu-battery] %s: a device lost as a submission completed (%s): it, the one behind it and one made "
                "after all failed\n",
                testkit::executor().c_str(), GetParam() == testkit::Hook::LoseDevice ? "named loss" : "unknown result");
}

// Metal: a submit that throws is a lost device (gpu.h, Device::wait), before its first commit or after its commits
// and before their completion signal. Nothing escapes submit; the thrown submission fails naming the throw, and what is
// made after it is refused. What the throwing submit held is kept until the close, and the close waits only for work
// that reached the queue: a submission that never committed is not waited for, and one that did is signalled behind its
// commits, so the close ends with its work, not at the feedback's bound (10 s), and prints no "did not signal" line.
class SubmitThatThrows : public ::testing::TestWithParam<detail::BackendImpl::Hook> {};
INSTANTIATE_TEST_SUITE_P(Errors, SubmitThatThrows,
                         ::testing::Values(detail::BackendImpl::Hook::ThrowSubmission,
                                           detail::BackendImpl::Hook::ThrowSubmissionAfterCommit),
                         [](const auto& i) {
                             return std::string(i.param == detail::BackendImpl::Hook::ThrowSubmission ? "BeforeCommit"
                                                                                                      : "AfterCommit");
                         });
TEST_P(SubmitThatThrows, IsALostDeviceAndTheCloseWaitsOnlyForWhatReachedTheQueue) {
    PLD_GPU_OPEN(d, testkit::options());
    // The trace device arms ThrowSubmission too, but completes nothing on its own in a flow (core_test drives its case).
    if (testkit::executor() != "metal") GTEST_SKIP() << "Metal's case";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const Written w;
    auto f = testkit::admit(*d, w.g);
    ASSERT_TRUE(f);
    auto r = d->record(f, w.g);
    if (!detail::backendOf(*d).armNext(GetParam())) GTEST_SKIP() << "no injected throw on this backend";
    Serial thrown = 0;
    ASSERT_NO_THROW(thrown = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 9)));
    ASSERT_NE(thrown, 0u);
    const Admission late = d->admit(d->frameBudget(), d->need(w.g));
    EXPECT_TRUE(late.never && !late.frame) << "an admission after the throw: " << late.what;
    Completion seen;
    try {
        seen = d->wait(thrown);
    } catch (const SubmissionFailed& e) {
        seen.outcome = e.outcome, seen.what = e.what();
    }
    EXPECT_EQ(seen.outcome, Outcome::Failed);
    EXPECT_NE(seen.what.find("submit threw"), std::string::npos) << seen.what;
    EXPECT_NO_THROW(d->wait(d->mark()));
    f->release();
    r.reset();
    EXPECT_TRUE(noValidationErrors(*d));
    ::testing::internal::CaptureStderr();
    const auto t0 = std::chrono::steady_clock::now();
    d.reset();
    const double closeS = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const std::string closing = ::testing::internal::GetCapturedStderr();
    std::fputs(closing.c_str(), stderr);
    EXPECT_LT(closeS, 5.0) << "the close waited for a submission that cannot signal";
    EXPECT_EQ(closing.find("did not signal"), std::string::npos) << closing;
    std::printf("[gpu-battery] %s: a submit that threw %s: it failed, admission answers lost, the close took %.3f s\n",
                testkit::executor().c_str(),
                GetParam() == detail::BackendImpl::Hook::ThrowSubmission ? "before its commit" : "after its commits",
                closeS);
}

// Metal: a loss reported on a submission that is not the oldest outstanding (a revoked queue reports it on what comes
// after) is delivered while the oldest still runs, not after it ends nor at the watchdog's bound: the oldest and it
// fail together. The oldest's length is measured first, alone (at least 0.6 s, so half of it is three times the event
// wait's 100 ms poll; doubling keeps the longest near 1.2 s, well short of the multi-second command buffers that earn
// a real timeout), and the loss must arrive within half of it.
TEST(Errors, ALossReportedBehindABusySubmissionIsDeliveredWithoutWaitingForIt) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!testkit::runsKernels(*d) || d->facts().backend != Backend::Metal)
        GTEST_SKIP() << "Metal's feedback of a later submission: no other backend reports a loss before the oldest "
                        "ends";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    using Clock = std::chrono::steady_clock;
    uint32_t iters = 2000;
    double alone = 0;  // seconds
    for (; iters <= (1u << 22); iters *= 2) {
        const auto t0 = Clock::now();
        const Busy b = submitBusy(*d, *write, 1u << 16, iters);
        ASSERT_NE(b.serial, 0u);
        ASSERT_EQ(outcomeOf(*d, b.serial), Outcome::Completed);
        alone = std::chrono::duration<double>(Clock::now() - t0).count();
        if (alone >= 0.6) break;
    }
    ASSERT_GE(alone, 0.6) << "no busy submission ran 0.6 s";
    const auto t0 = Clock::now();
    const Busy oldest = submitBusy(*d, *write, 1u << 16, iters);
    ASSERT_NE(oldest.serial, 0u);
    ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::LoseDevice));
    const Written w;
    auto f = testkit::admit(*d, w.g);
    auto r = d->record(f, w.g);
    const Serial behind = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 9));
    ASSERT_NE(behind, 0u);
    Completion seen;
    try {
        seen = d->wait(behind);
    } catch (const SubmissionFailed& e) {
        seen.outcome = e.outcome, seen.what = e.what();
    }
    const double took = std::chrono::duration<double>(Clock::now() - t0).count();
    EXPECT_EQ(seen.outcome, Outcome::Failed);
    EXPECT_NE(seen.what.find("MTL4CommandQueueErrorAccessRevoked"), std::string::npos) << seen.what;
    EXPECT_EQ(outcomeOf(*d, oldest.serial), Outcome::Failed);
    EXPECT_LT(took, alone / 2) << "the loss waited for the oldest submission (alone it ran " << alone << " s)";
    EXPECT_NO_THROW(d->wait(d->mark()));
    f->release();
    std::printf("[gpu-battery] %s: a loss reported behind a busy submission (%.3f s alone) was delivered in %.3f s\n",
                testkit::executor().c_str(), alone, took);
}

// mark() completes after everything submitted before it, from any thread, at no GPU cost; drop() of a recording with a
// segment in flight ends it, submits nothing more of it, and calls onDone after that segment's completion.
TEST(Interface, MarkFollowsEverythingSubmittedBeforeAndDropWaitsForWhatIsInFlight) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    std::vector<Busy> busy;
    std::vector<std::thread> threads;
    std::mutex m;
    for (int t = 0; t < 3; ++t)
        threads.emplace_back([&] {
            const Busy b = submitBusy(*d, *write, 1u << 16, 5000);
            std::lock_guard<std::mutex> l(m);
            busy.push_back(b);
        });
    for (auto& t : threads) t.join();
    Serial latest = 0;
    for (const Busy& b : busy) latest = std::max(latest, b.serial);
    const Serial mk = d->mark();
    EXPECT_GT(mk, latest);
    // onComplete runs on the completion thread, which may still be running it when wait(mk) returns: its own result.
    std::promise<Serial> seenAt;
    auto seen = seenAt.get_future();
    d->onComplete(mk, [&](const Completion&) { seenAt.set_value(d->finished()); });
    d->wait(mk);
    ASSERT_EQ(seen.wait_for(std::chrono::seconds(30)), std::future_status::ready);
    EXPECT_GE(seen.get(), mk);
    for (const Busy& b : busy) EXPECT_EQ(outcomeOf(*d, b.serial), Outcome::Completed);
    // drop() with a segment in flight.
    const Busy ahead = submitBusy(*d, *write);
    const Written w(2);
    auto f = testkit::admit(*d, w.g);
    auto r = d->record(f, w.g);
    auto cap = Captured::on(r, {w.RB});
    std::atomic<bool> done{false};
    r->onDone([&](const Completion&) { done = true; });
    const Serial s0 = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 8));
    ASSERT_NE(s0, 0u);
    r->drop();
    const bool early = done.load() && d->finished() < s0;
    EXPECT_FALSE(early) << "onDone before the submitted segment completed";
    EXPECT_EQ(r->state(), RecordingState::Dropped);
    const SegmentRef ref{r, 1};
    EXPECT_EQ(d->submit({&ref, 1}), 0u) << "a dropped recording submits nothing more";
    EXPECT_EQ(outcomeOf(*d, s0), Outcome::Completed);
    d->wait(d->mark());
    EXPECT_TRUE(done.load());
    if (testkit::runsKernels(*d)) EXPECT_EQ(words(cap->get()[0]), written(kN, 8));
    f->release();
    (void)ahead;
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A case run on the devices testkit opens itself (derivedEqualsOracle) that returns with its work outstanding, as one
// that ends at a failed assertion does, is reported as that case's failure: each device is drained before it closes
// (the close's contract, gpu.h, Device), so the process goes on.
TEST(Errors, ACaseThatReturnsWithItsWorkOutstandingIsReportedNotFatal) {
    PLD_GPU_OPEN(probe, testkit::options());  // skips where no device opens
    probe.reset();
    // Its outstanding work is a fill, which needs no pipeline: a pipeline destroyed while its submission is in flight
    // is the caller's misuse, which validation counts, and the case's own failure is the one to read.
    const testkit::Case leaves = [](Device& d) {
        constexpr uint32_t kBytes = 64u << 20;
        Builder b;
        b.fill(b.scratch(kBytes));
        const PassGraph g = b.build();
        auto f = testkit::admit(d, g);
        if (!f) return testkit::Captures{};
        auto r = d.record(f, g);
        List* l = r->list(0);
        if (l->fill(0, 0, kBytes, 0x5a5a5a5au) && l->end()) {
            const SegmentRef ref{r, 0};
            (void)d.submit({&ref, 1});
        }
        f->release();
        return testkit::Captures{};  // its frame and recording go here, undelivered
    };
    const ::testing::AssertionResult r = testkit::derivedEqualsOracle(leaves);
    EXPECT_FALSE(r);
    EXPECT_NE(std::string(r.message()).find("captured nothing"), std::string::npos) << r.message();
}

// A submission of empty segments alone (gpu.h, Outcome: accepted as Invalidated, nothing run) is an ordinary
// submission with no command buffers: it completes in serial order between two real ones, and alone on an idle device,
// and its hooks run delivering on the completion thread, never the submitter's, with no backend error.
TEST(EmptySubmissions, CompleteInSerialOrderBetweenRealOnesAndAloneHooksOnTheCompletionThread) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const std::thread::id submitter = std::this_thread::get_id();
    std::mutex m;
    std::vector<Serial> order;
    std::vector<std::thread::id> hookThreads;
    // Drained before the state its callbacks touch goes, at a failed assertion too (PLD_GPU_OPEN's guard comes earlier).
    testkit::Drained drainedFirst(d);
    // A writer of a kept slot and a reader that carries it, in one frame; the writer dropped before its submit, so the
    // reader's segment is empty (its slot's last write will never be written).
    Builder wb;
    const uint32_t K = wb.scratch(kN * 4, 9);
    wb.slot(K).kept = true;
    wb.compute({{K, W, kStageCompute}});
    const PassGraph writer = wb.build();
    Builder rb;
    const uint32_t C = rb.scratch(kN * 4, 9), O = rb.scratch(kN * 4);
    rb.slot(C).carried = true;
    rb.compute({{O, W, kStageCompute}, {C, R, kStageCompute}});
    const PassGraph reader = rb.build();
    const auto emptyOne = [&](std::vector<std::shared_ptr<Frame>>& frames,
                              std::vector<std::shared_ptr<Recording>>& keep) -> Serial {
        Reservation r = d->need(writer);
        const Reservation rr = d->need(reader);
        r.scratch += rr.scratch, r.stream += rr.stream, r.readback += rr.readback, r.textures += rr.textures;
        Admission a = d->admit(d->frameBudget(), r);
        if (!a.frame) return 0;
        frames.push_back(a.frame);
        auto w = d->record(a.frame, writer);
        auto rd = d->record(a.frame, reader);
        if (rd->state() != RecordingState::Recording) return 0;
        rd->onSegment([&](SegmentEvent& e) {
            std::lock_guard<std::mutex> l(m);
            hookThreads.push_back(std::this_thread::get_id());
            EXPECT_EQ(e.completion().outcome, Outcome::Invalidated);
        });
        keep.push_back(w), keep.push_back(rd);
        if (!recordList(*rd, reader, 0, *a.frame, writeAll(*write, 3))) return 0;
        w->drop();
        const SegmentRef ref{rd, 0};
        return d->submit({&ref, 1});
    };
    const auto note = [&](Serial s) {
        d->onComplete(s, [&, s](const Completion& c) {
            std::lock_guard<std::mutex> l(m);
            order.push_back(c.serial);
            EXPECT_EQ(c.serial, s);
        });
    };
    std::vector<std::shared_ptr<Frame>> frames;
    std::vector<std::shared_ptr<Recording>> keep;
    // Between two real ones.
    const Busy first = submitBusy(*d, *write, kN, 2000);
    ASSERT_NE(first.serial, 0u);
    note(first.serial);
    const Serial between = emptyOne(frames, keep);
    ASSERT_NE(between, 0u);
    note(between);
    const Busy last = submitBusy(*d, *write, kN, 0);
    ASSERT_NE(last.serial, 0u);
    note(last.serial);
    EXPECT_EQ(outcomeOf(*d, between), Outcome::Invalidated);
    EXPECT_EQ(outcomeOf(*d, last.serial), Outcome::Completed);
    d->wait(d->mark());
    // Alone, on an idle device.
    const Serial alone = emptyOne(frames, keep);
    ASSERT_NE(alone, 0u);
    note(alone);
    EXPECT_EQ(outcomeOf(*d, alone), Outcome::Invalidated);
    d->wait(d->mark());
    {
        std::lock_guard<std::mutex> l(m);
        EXPECT_EQ(order, (std::vector<Serial>{first.serial, between, last.serial, alone}));
        ASSERT_EQ(hookThreads.size(), 2u);
        for (const std::thread::id t : hookThreads) EXPECT_NE(t, submitter) << "a hook ran on the submitter's thread";
    }
    for (auto& f : frames) f->release();
    std::printf("[gpu-battery] %s: %s; empty submissions %llu and %llu delivered in serial order\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str(), (unsigned long long)between,
                (unsigned long long)alone);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A loss only the end-time observer sees (its wait fails with nothing outstanding, and nothing is submitted after) is
// a lost device all the same: the completion thread runs the loss routine, and an admission then answers never.
TEST(Errors, ALossOnlyTheObserverSeesIsALostDevice) {
    PLD_GPU_OPEN(d, testkit::options());
    testkit::observeDeviceEnds(*d);
    if (!testkit::armNext(*d, testkit::Hook::LoseObservedEnd)) GTEST_SKIP() << "no end-time observer on this backend";
    Reservation r;
    r.scratch = 8192;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    Admission a;
    for (;;) {
        a = d->admit(d->frameBudget(), r);
        if (a.frame) a.frame->release(), a.frame.reset();
        if (a.never || std::chrono::steady_clock::now() > until) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(a.never) << "a loss the observer saw with nothing outstanding was never run: " << a.what;
    EXPECT_GE(d->errorCount(), 1u);
    std::printf("[gpu-battery] %s: %s; a loss only the observer saw was run with nothing outstanding\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
}

// A queue that refuses a batch (Vulkan: any error of vkQueueSubmit2, here injected as a driver out of memory) is a lost
// device. What was running when it refused is failed with it, not delivered as it ends, and nothing is signalled for the
// refused batch from the CPU: such a signal would pass the work queued before it, and what that work holds would be
// freed under it. A submission made after fails at once. Validation stays clean.
TEST(Errors, AQueueThatRefusesABatchIsALostDevice) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue to refuse a batch";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const uint32_t iters = busyIters(*d, *write, 0.5);
    ASSERT_NE(iters, 0u);
    const Written w;
    auto f = testkit::admit(*d, w.g);
    auto f2 = testkit::admit(*d, w.g);  // before the loss: a lost device admits nothing
    ASSERT_TRUE(f && f2);
    auto r = d->record(f, w.g);
    auto r2 = d->record(f2, w.g);
    const Busy running = submitBusy(*d, *write, 1u << 16, iters);
    ASSERT_NE(running.serial, 0u);
    if (!testkit::armNext(*d, testkit::Hook::RefuseSubmission)) {
        d->wait(running.serial);
        GTEST_SKIP() << "no refused batch on this backend";
    }
    // Shown outstanding just before the refusal; after it, a prompt loss may deliver it at once (its outcome is the
    // postcondition).
    ASSERT_LT(d->finished(), running.serial) << "the busy submission ended before the refusal (too short to show it)";
    const Serial refused = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 3));
    ASSERT_NE(refused, 0u);
    const Serial after = recordAndSubmit(*d, r2, w.g, 0, *f2, writeAll(*write, 4));
    ASSERT_NE(after, 0u);
    EXPECT_EQ(outcomeOf(*d, running.serial), Outcome::Failed) << "the submission running when the queue refused a "
                                                                  "batch behind it was delivered as it ended";
    EXPECT_EQ(outcomeOf(*d, refused), Outcome::Failed);
    Completion seen;
    try {
        seen = d->wait(after);
    } catch (const SubmissionFailed& e) {
        seen.outcome = e.outcome, seen.what = e.what();
    }
    EXPECT_EQ(seen.outcome, Outcome::Failed);
    EXPECT_NE(seen.what.find("lost"), std::string::npos) << seen.what;
    EXPECT_NO_THROW(d->wait(d->mark()));
    f->release();
    f2->release();
    std::printf("[gpu-battery] %s: %s; a queue that refused a batch: the submission running before it, it and one made "
                "after all failed\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(noValidationErrors(*d));
}

// After a loss nothing native is freed before the device closes (gpu.h, Device::wait). A product made before a
// refused batch (which takes its image's initialisation as it is made) and dropped after the loss stays with the device
// through the owner's reclaims, parked, and goes at the close, after the queue has ended: validation at the device's
// destruction reports nothing left (the run's log carries no "after the device closed" line).
TEST(Errors, WhatALostDeviceIsLetGoIsParkedUntilItCloses) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the owner's reclaim decides when the step runs
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue to refuse a batch";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const uint32_t iters = busyIters(*d, *write, 0.5);
    ASSERT_NE(iters, 0u);
    testkit::Drained drainedFirst(d);
    const Written w;
    auto f = testkit::admit(*d, w.g);
    ASSERT_TRUE(f);
    auto r = d->record(f, w.g);
    const Busy running = submitBusy(*d, *write, 1u << 16, iters);
    ASSERT_NE(running.serial, 0u);
    const ComponentDesc tex{SlotKind::Texture, 0, {Format::RGBA8Unorm, 256, 256, 1, 1, 1, kTexSampled | kTexStorage},
                            "t"};
    auto p = d->product(d->derivedBudget(), {tex}, "taken by the refused batch");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    if (!testkit::armNext(*d, testkit::Hook::RefuseSubmission)) {
        d->wait(running.serial);
        GTEST_SKIP() << "no refused batch on this backend";
    }
    const Serial refused = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 5));  // takes the product's image
    ASSERT_NE(refused, 0u);
    EXPECT_EQ(outcomeOf(*d, refused), Outcome::Failed);
    EXPECT_EQ(outcomeOf(*d, running.serial), Outcome::Failed);
    f->release();
    r.reset();
    const uint64_t retiredBefore = detail::coreOf(*d).reclaimStats().retired;
    p.reset();
    for (int step = 0; step < 3; ++step) ASSERT_TRUE(d->reclaim());
    EXPECT_GT(detail::coreOf(*d).reclaimStats().retired, retiredBefore)
        << "the product a lost device let go was not parked: something freed it before the close";
    std::printf("[gpu-battery] %s: %s; what a lost device let go stayed parked through three reclaims; it goes at the "
                "close\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(noValidationErrors(*d));
}

// After a loss the device frees nothing the queue may still run: what is let go waits for evidence that the queue's
// work ended (the timeline), and without it stays until the device closes. Here the loss is injected as a short
// submission completes while a slow one behind it, which writes a product, still runs (as a real queue may after its
// device reports a loss). The product is dropped and the owner reclaims while that work runs: nothing is destroyed
// under it, so validation stays clean.
TEST(Errors, AfterALossNothingIsFreedUnderWorkTheQueueMayStillRun) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the owner's reclaim decides when the step runs
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue that runs on after a loss";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const uint32_t iters = busyIters(*d, *write, 0.5);
    ASSERT_NE(iters, 0u);
    testkit::Drained drainedFirst(d);
    if (!testkit::armNext(*d, testkit::Hook::LoseDevice)) GTEST_SKIP() << "no injected loss on this backend";
    // Lost as this completes: long enough that the slow one is queued behind it first.
    const Busy lostAt = submitBusy(*d, *write, 1u << 16, std::max(iters / 4, 1u));
    ASSERT_NE(lostAt.serial, 0u);
    auto p = d->product(d->derivedBudget(), {{SlotKind::Bytes, (1u << 16) * 4, {}, "written"}}, "written while lost");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    Builder b;
    const uint32_t P = b.product(true, (1u << 16) * 4);
    b.compute({{P, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    std::weak_ptr<Product> held = p;
    std::shared_ptr<Recording> r;
    {
        Bindings bind;  // scoped: the binding holds the product too
        bind.slots.resize(g.slots.size());
        bind.slots[P].product = p;
        r = d->record(f, g, bind);
    }
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    ASSERT_TRUE(recordList(*r, g, 0, *f, [&](List& l, uint32_t pass, Frame&) {
        PassEncoder* e = l.compute(pass);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(0), w.n = 1u << 16, w.iters = iters;
        e->dispatch(write.get(), &w, sizeof w, (1u << 16) / 64);
        e->end();
        return true;
    }));
    const SegmentRef ref{r, 0};
    const Serial running = d->submit({&ref, 1});
    ASSERT_NE(running, 0u);
    ASSERT_LT(d->finished(), lostAt.serial) << "the loss came before the slow submission was queued (too short)";
    EXPECT_EQ(outcomeOf(*d, lostAt.serial), Outcome::Failed);
    EXPECT_EQ(outcomeOf(*d, running), Outcome::Failed);
    f->release();
    r.reset();
    const uint64_t retiredBefore = detail::coreOf(*d).reclaimStats().retired;
    p.reset();
    ASSERT_TRUE(held.expired()) << "something still holds the product: its destruction is not exercised";
    ASSERT_TRUE(d->reclaim());  // while the slow submission may still run on the queue
    EXPECT_GT(detail::coreOf(*d).reclaimStats().retired, retiredBefore) << "the product's memory was not parked";
    EXPECT_NO_THROW(d->wait(d->mark()));
    std::printf("[gpu-battery] %s: %s; after an injected loss, a product the queue's work still wrote was dropped and "
                "reclaimed\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(noValidationErrors(*d));
}

// A new image is moved to the general layout at the head of the next submission, whoever's that submission is: the
// image is the layer's, not that submission's, and its flight names the image and its memory without holding them.
// A product made and dropped before its first use (a cancelled frame), with an owner's reclaim forced while that
// flight is shown pending, must not destroy the image or its memory under it (validation's destroy-in-use).
TEST(ImageInitialisation, AProductDroppedBeforeItsFirstUseWaitsForTheSubmissionInitialisingIt) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the owner's reclaim decides when the step runs
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue to show a flight pending on";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const uint32_t iters = busyIters(*d, *write, 0.5);
    ASSERT_NE(iters, 0u);
    testkit::Drained drainedFirst(d);
    const ComponentDesc tex{SlotKind::Texture, 0, {Format::RGBA8Unorm, 1024, 1024, 1, 1, 1, kTexSampled | kTexStorage},
                            "t"};
    auto p = d->product(d->derivedBudget(), {tex}, "made and dropped");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    const Busy busy = submitBusy(*d, *write, 1u << 16, iters);  // unrelated; its head initialises the product's image
    ASSERT_NE(busy.serial, 0u);
    p.reset();  // dropped before its first use
    ASSERT_LT(d->finished(), busy.serial) << "the busy submission ended before the reclaim (too short to show it)";
    ASSERT_TRUE(d->reclaim());  // an owner's reclaim while that flight is pending
    EXPECT_EQ(outcomeOf(*d, busy.serial), Outcome::Completed);
    ASSERT_TRUE(d->reclaim());  // and after it
    std::printf("[gpu-battery] %s: %s; a product dropped before its first use, reclaimed under the flight initialising "
                "its image\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The same for a texture placed in an arena, freed by the reclaim step under the pool's pressure: a frame's recording
// places it and is dropped unsubmitted (a cancelled frame), an unrelated submission's head initialises it, and the
// frame's chunk goes idle with the image kept in it. An admission of another shape at the pool's bound waits and marks
// pressure, and the owner's reclaim frees idle chunks while that submission runs. The image and its arena stay until
// the submission ends: no room comes back before, the waiting admission is a wait (never false), and it is admitted
// once the flight has retired and the step has run again.
TEST(ImageInitialisation, APlacedTextureFreedUnderArenaPressureWaitsForTheSubmissionInitialisingIt) {
    DeviceOptions o = testkit::options();
    o.budgets.frame = 8ull << 20;
    o.reclaimThread = false;
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue to show a flight pending on";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const uint32_t iters = busyIters(*d, *write, 0.5);
    ASSERT_NE(iters, 0u);
    testkit::Drained drainedFirst(d);
    Builder tb;
    const uint32_t T = tb.texture(kTexStorage | kTexSampled, Format::RGBA8Unorm, 1024, 1024);
    tb.compute({{T, W, kStageCompute}});
    const PassGraph tg = tb.build();
    auto fa = testkit::admit(*d, tg);
    ASSERT_TRUE(fa);
    auto ra = d->record(fa, tg);  // places the image
    ASSERT_EQ(ra->state(), RecordingState::Recording) << ra->refusal();
    const Busy busy = submitBusy(*d, *write, 1u << 16, iters);  // its head initialises the placed image
    ASSERT_NE(busy.serial, 0u);
    ra->drop();
    ra.reset();
    fa->release();
    fa.reset();
    Reservation want;
    want.scratch = 4ull << 20;
    Admission b = d->admit(d->frameBudget(), want);
    ASSERT_FALSE(b.frame) << "the pool's bound did not hold";
    EXPECT_FALSE(b.never) << b.what;
    ASSERT_LT(d->finished(), busy.serial) << "the busy submission ended before the reclaim (too short to show it)";
    const uint64_t epoch = d->frameBudget().roomEpoch();
    ASSERT_TRUE(d->reclaim());  // under pressure: the idle chunk, the image kept in it first
    if (d->finished() < busy.serial) {
        EXPECT_EQ(d->frameBudget().roomEpoch(), epoch) << "room came back while the image's initialisation was queued";
        b = d->admit(d->frameBudget(), want);
        EXPECT_FALSE(b.frame) << "admitted while the image's initialisation was queued";
        EXPECT_FALSE(b.never) << b.what;
        if (b.frame) b.frame->release();
    }
    EXPECT_EQ(outcomeOf(*d, busy.serial), Outcome::Completed);
    EXPECT_NO_THROW(d->wait(d->mark()));
    ASSERT_TRUE(d->reclaim());
    b = d->admit(d->frameBudget(), want);
    EXPECT_TRUE(b.frame) << "not admitted once the flight retired: " << b.what;
    if (b.frame) b.frame->release();
    std::printf("[gpu-battery] %s: %s; a placed texture freed under arena pressure while the flight initialising it ran\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
