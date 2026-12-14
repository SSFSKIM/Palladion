// Errors per submission, mark() and drop() on a GPU (the plan's M3, "Errors per submission"; gpu.h, Completion::errors,
// Device::mark, Recording::drop): an error is delivered with the completion NX3's table names; a failed submission's
// readback is refused. The case of an error raised inside submit has no trigger on a GPU short of a validation message
// there; the trace device's case in core_test.cpp (Errors.AreCountedAgainstTheSubmissionTheyBelongTo) stands for it.
#include "flow.h"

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
TEST(Errors, ADeviceLostAsASubmissionCompletesFailsWhatIsOutstandingAndWhatComesAfter) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    if (!testkit::armNext(*d, testkit::Hook::LoseDevice)) GTEST_SKIP() << "no injected loss on this backend";
    const Busy lostAt = submitBusy(*d, *write, 1u << 16, 2000);  // lost as this completes
    ASSERT_NE(lostAt.serial, 0u);
    const Written w;
    auto f = testkit::admit(*d, w.g);
    auto r = d->record(f, w.g);
    const Serial behind = recordAndSubmit(*d, r, w.g, 0, *f, writeAll(*write, 7));  // outstanding with it, or after
    ASSERT_NE(behind, 0u);
    EXPECT_EQ(outcomeOf(*d, lostAt.serial), Outcome::Failed);
    EXPECT_EQ(outcomeOf(*d, behind), Outcome::Failed);
    // After the loss: failed, never run.
    auto f2 = testkit::admit(*d, w.g);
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
    std::printf("[gpu-battery] %s: a device lost as a submission completed: it, the one behind it and one made after "
                "all failed\n",
                testkit::executor().c_str());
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

// A new image is initialised at the head of the next submission, whoever's that submission is: the image is the
// layer's, not that submission's. A texture product made and dropped while such a submission is outstanding (a
// cancelled frame) must not destroy the image, or its memory, under it. Two shapes: an ordinary submission behind it
// carries the initialisation; a submission of empty segments alone (gpu.h, Outcome), queued behind slow work, does.
// Run under validation, a destruction under a pending command buffer is an error counted (noErrors).
TEST(ImageInitialisation, ATextureDroppedWhileTheSubmissionInitialisingItIsOutstandingWaitsForIt) {
    for (bool emptyCarrier : {false, true}) {
        SCOPED_TRACE(emptyCarrier ? "carried by a submission of empty segments alone" : "carried by an ordinary one");
        PLD_GPU_OPEN(d, testkit::options());
        Kernels k(*d);
        auto write = k.compute(shaders::basics(), "csWrite");
        ASSERT_TRUE(write);
        const ComponentDesc tex{SlotKind::Texture, 0, {Format::RGBA8Unorm, 64, 64, 1, 1, 1, kTexSampled | kTexStorage}, "t"};
        std::vector<std::shared_ptr<Frame>> frames;
        std::vector<std::shared_ptr<Recording>> keep;
        Serial carrier = 0;
        if (!emptyCarrier) {
            auto p = d->product(d->derivedBudget(), {tex}, "made and dropped");
            ASSERT_TRUE(p);
            const Busy busy = submitBusy(*d, *write, kN, 2000);  // its head initialises the product's image
            ASSERT_NE(busy.serial, 0u);
            carrier = busy.serial;
            keep.push_back(busy.rec);
            p.reset();  // dropped while that submission is outstanding
        } else {
            const Busy slow = submitBusy(*d, *write, kN, 2000);  // ahead of the carrier, so the carrier stays queued
            ASSERT_NE(slow.serial, 0u);
            keep.push_back(slow.rec);
            auto p = d->product(d->derivedBudget(), {tex}, "made and dropped");
            ASSERT_TRUE(p);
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
            Reservation r = d->need(writer);
            const Reservation rr = d->need(reader);
            r.scratch += rr.scratch, r.stream += rr.stream, r.readback += rr.readback, r.textures += rr.textures;
            Admission a = d->admit(d->frameBudget(), r);
            ASSERT_TRUE(a.frame) << a.what;
            frames.push_back(a.frame);
            auto w = d->record(a.frame, writer);
            auto rd = d->record(a.frame, reader);
            ASSERT_EQ(rd->state(), RecordingState::Recording) << rd->refusal();
            ASSERT_TRUE(recordList(*rd, reader, 0, *a.frame, writeAll(*write, 5)));
            w->drop();  // the reader's segment is empty: its submission carries the product's initialisation alone
            const SegmentRef ref{rd, 0};
            carrier = d->submit({&ref, 1});
            ASSERT_NE(carrier, 0u) << rd->refusal();
            keep.push_back(rd);
            a.frame->release();
            frames.clear();
            p.reset();  // dropped while the carrier is outstanding
        }
        d->wait(d->mark());
        EXPECT_GE(d->finished(), carrier);
        std::printf("[gpu-battery] %s: %s; a texture dropped under the submission initialising it (%s)\n",
                    testkit::executor().c_str(), testkit::validationTag(*d).c_str(),
                    emptyCarrier ? "empty segments alone" : "an ordinary submission");
        EXPECT_TRUE(testkit::noErrors(*d));
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
