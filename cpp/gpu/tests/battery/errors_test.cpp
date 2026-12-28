// Errors per submission, mark() and drop() on a GPU (the plan's M3, "Errors per submission"; gpu.h, Completion::errors,
// Device::mark, Recording::drop): an error is delivered with the completion NX3's table names; a failed submission's
// readback is refused. The case of an error raised inside submit has no trigger on a GPU short of a validation message
// there; the trace device's case in core_test.cpp (Errors.AreCountedAgainstTheSubmissionTheyBelongTo) stands for it.
#include "flow.h"

#include "../../src/core.h"  // detail::backendOf: the backend's validation errors, apart from a loss's counted ones

#include <atomic>
#include <condition_variable>
#include <csignal>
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
    EXPECT_EQ(at.incidents.size(), 1u);
    EXPECT_NE(at.what.find("at most 128"), std::string::npos) << at.what;
    EXPECT_EQ(at.outcome, Outcome::Failed);
    EXPECT_EQ(d->errorCount(), 1u);
    f->release();
}

// An indirect call whose arguments' use is past the pass's uses is refused by name before the driver is handed it: the
// use a caller has from a slot that its pass doesn't name (RecordContext::kNoUse, ~0u), and the first past the end.
TEST(Errors, AnIndirectCallWhoseArgumentsAreNoUseOfItsPassIsRefusedByName) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    ASSERT_TRUE(write && draw);
    Builder b;
    const uint32_t args = b.stream(64), out = b.scratch(kN * 4), target = b.texture(kTexColorTarget, Format::R32Uint, 16, 16);
    b.compute({{args, R, kStageIndirect}, {out, W, kStageCompute}});
    b.render({{args, R, kStageIndirect}, {target, W, kStageColorTarget}});
    b.lists({0, 1});
    const PassGraph g = b.build();
    size_t refused = 0;
    for (const uint32_t use : {~0u, 2u})
        for (const uint32_t pass : {0u, 1u}) {
            SCOPED_TRACE("use " + std::to_string(use) + (pass ? ", drawIndirect" : ", dispatchIndirect"));
            auto f = testkit::admit(*d, g);
            const auto bytes = f->stream(g.slots[args].key, 64).bytes;
            std::memset(bytes.data(), 0, bytes.size());
            auto r = d->record(f, g);
            EXPECT_FALSE(recordList(*r, g, pass, *f, [&](List& l, uint32_t p, Frame&) {
                Attachment to;
                to.use = 1;
                PassEncoder* e = p ? l.render(p, {&to, 1}) : l.compute(p);
                if (!e) return false;
                WritePush w{};
                DrawPush at{};
                if (p) e->drawIndirect(draw.get(), &at, sizeof at, use, 0);
                else e->dispatchIndirect(write.get(), &w, sizeof w, use, 0);
                e->end();
                return true;
            }));
            EXPECT_EQ(r->state(), RecordingState::Refused);
            EXPECT_NE(r->refusal().find(std::string(pass ? "drawIndirect" : "dispatchIndirect") + ": pass " + std::to_string(pass) +
                                        ": its arguments' use " + std::to_string(use) + " is not one of the pass's 2"),
                      std::string::npos)
                << r->refusal();
            ++refused;
            d->wait(d->mark());
            EXPECT_EQ(d->errorCount(), refused);
            f->release();
        }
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
    size_t segmentIncidents = 0;  // the segment's event's incidents (read after wait(mark()), which follows its hook)
    auto cap = Captured::on(r, {w.RB}, [&](SegmentEvent& e) { segmentIncidents = e.completion().incidents.size(); });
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
    EXPECT_EQ(segmentIncidents, 1u) << "the segment's event carries no incident for the device's verdict";
    EXPECT_EQ(done.incidents.size(), 0u) << done.what;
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

// A lost device ends the process (gpu.h, kDeviceLostExit), one death test per detection site, named as gpu.h lists
// them. Each loss is injected (no executor loses a device on demand) in the death test's child, on a device of its own;
// the parent opens one first only to skip where there is no device or no such injection. The child ends by the reason
// line and _exit(86): no teardown, no callback.
bool realMetal(const Device& d) { return d.facts().backend == Backend::Metal && testkit::runsKernels(d); }
// Submits one busy workload with the hook armed, then waits on it: what the loss injection needs to fire.
void submitAndWait(testkit::Hook hook) {
    std::string why;
    auto d = testkit::open(testkit::options(), &why);
    if (!d) return;
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    if (!write || !testkit::armNext(*d, hook)) return;
    const Busy b = submitBusy(*d, *write, 1u << 12, 200);
    try {
        d->wait(b.serial);
    } catch (...) {
    }
    std::this_thread::sleep_for(std::chrono::seconds(10));  // a loss on another thread ends the process before
}
constexpr const char* kLossLine = "\\[gpu\\] device lost: (vulkan|metal|trace) [A-Za-z0-9_]+ \\([A-Za-z0-9_]+/-?[0-9]+\\) serial ";

TEST(DeviceLoss, AFailedWaitEndsTheProcess) {
    PLD_GPU_OPEN(d, testkit::options());
    if (realMetal(*d)) GTEST_SKIP() << "Metal learns a loss from its feedback (AMetalLossErrorEndsTheProcess)";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(submitAndWait(testkit::Hook::LoseDevice), ::testing::ExitedWithCode(kDeviceLostExit),
                std::string(kLossLine) + "[0-9]+: .*wait");
    EXPECT_EXIT(submitAndWait(testkit::Hook::LoseDeviceUnknownResult), ::testing::ExitedWithCode(kDeviceLostExit),
                "device lost: (vulkan VK_ERROR_UNKNOWN \\(VkResult/-13\\)|trace LoseDeviceUnknownResult \\(trace/0\\)) serial "
                "[0-9]+: .*wait");
    std::printf("[gpu-battery] %s: a failed wait ended the process with its line\n", testkit::executor().c_str());
}

TEST(DeviceLoss, ARefusedBatchEndsTheProcess) {
    PLD_GPU_OPEN(d, testkit::options());
    if (realMetal(*d)) GTEST_SKIP() << "no refused batch on Metal: its commit returns nothing";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(submitAndWait(testkit::Hook::RefuseSubmission), ::testing::ExitedWithCode(kDeviceLostExit),
                std::string(kLossLine) + "[0-9]+: the queue refused the batch");
    std::printf("[gpu-battery] %s: a refused batch ended the process with its line\n", testkit::executor().c_str());
}

// The end-time observer's error, with nothing outstanding and nothing submitted after.
void observerLoses() {
    std::string why;
    auto d = testkit::open(testkit::options(), &why);
    if (!d) return;
    testkit::observeDeviceEnds(*d);
    if (!testkit::armNext(*d, testkit::Hook::LoseObservedEnd)) return;
    std::this_thread::sleep_for(std::chrono::seconds(10));
}
TEST(DeviceLoss, AnObserverErrorEndsTheProcess) {
    PLD_GPU_OPEN(d, testkit::options());
    if (d->facts().backend == Backend::Metal) GTEST_SKIP() << "Metal's ends come from its feedback, not an observer's wait";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(observerLoses(), ::testing::ExitedWithCode(kDeviceLostExit),
                std::string(kLossLine) + "unknown: the end-time observer's wait");
    std::printf("[gpu-battery] %s: the observer's error ended the process with its line\n", testkit::executor().c_str());
}

// A device fault the driver reports outside a wait or a submission, on an idle device: nothing outstanding, nothing
// submitted after, so no stall bound could ever trip. Vulkan: the stall watchdog's read of the completion counter
// returns VK_ERROR_DEVICE_LOST, and the watchdog's thread ends the process at once, not reading it as "nothing ended".
void counterReadLoses() {
    std::string why;
    auto d = testkit::open(testkit::options(), &why);
    if (!d) return;
    if (!testkit::armNext(*d, testkit::Hook::LoseCounterRead)) return;
    std::this_thread::sleep_for(std::chrono::seconds(10));
}
TEST(DeviceLoss, ADeviceFaultEndsTheProcess) {
    PLD_GPU_OPEN(d, testkit::options());
    if (d->facts().backend == Backend::Metal) GTEST_SKIP() << "Metal reads no counter outside its feedback";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(counterReadLoses(), ::testing::ExitedWithCode(kDeviceLostExit),
                std::string(kLossLine) + "unknown: the watchdog's read of the completion counter");
    std::printf("[gpu-battery] %s: a fault on an idle device ended the process with its line\n",
                testkit::executor().c_str());
}

// Metal: a loss-class error in a submission's feedback (injected: AccessRevoked, as a revoked queue reports it).
TEST(DeviceLoss, AMetalLossErrorEndsTheProcess) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!realMetal(*d)) GTEST_SKIP() << "Metal's feedback";
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(submitAndWait(testkit::Hook::LoseDevice), ::testing::ExitedWithCode(kDeviceLostExit),
                "device lost: metal MTL4CommandQueueErrorAccessRevoked \\(MTL4CommandQueueErrorDomain/[0-9]+\\) "
                "serial [0-9]+: ");
    std::printf("[gpu-battery] %s: a Metal loss error ended the process with its line\n", testkit::executor().c_str());
}

// An exception out of a backend's submit: the line, then SIGABRT (the fault may be the layer's own). Every backend
// throws before its batch or commit (ThrowSubmission); Metal also after its commits, before their completion signal
// (ThrowSubmissionAfterCommit), with its work on the GPU as the process ends.
void submitThrowing(detail::BackendImpl::Hook hook) {
    std::string why;
    auto d = testkit::open(testkit::options(), &why);
    if (!d) return;
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    if (!write || !detail::backendOf(*d).armNext(hook)) return;
    submitBusy(*d, *write, 1u << 12, 200);  // ends the process in submit
}
TEST(DeviceLoss, AThrowingSubmitEndsTheProcess) {
    PLD_GPU_OPEN(d, testkit::options());
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(submitThrowing(detail::BackendImpl::Hook::ThrowSubmission), ::testing::KilledBySignal(SIGABRT),
                std::string(kLossLine) + "[0-9]+: the .*submit threw .*\\(testing: ThrowSubmission\\)");
    if (realMetal(*d))
        EXPECT_EXIT(submitThrowing(detail::BackendImpl::Hook::ThrowSubmissionAfterCommit),
                    ::testing::KilledBySignal(SIGABRT),
                    std::string(kLossLine) + "[0-9]+: the Metal submit threw after its commit");
    std::printf("[gpu-battery] %s: a submit that threw ended the process by SIGABRT with its line%s\n",
                testkit::executor().c_str(), realMetal(*d) ? ", before its commit and after it" : "");
}

// A texture whose view the device refuses is refused whole, as the device's refusal: no descriptor names the failed
// view, its image and memory are undone, the budget is credited, and the next texture is made and used as before.
TEST(Errors, ATextureWhoseViewTheDeviceRefusesIsRefusedWhole) {
    PLD_GPU_OPEN(d, testkit::options());
    const TextureDesc desc{Format::RGBA8Unorm, 64, 64, 1, 1, 1, kTexSampled | kTexStorage};
    if (!detail::backendOf(*d).armNext(detail::BackendImpl::Hook::FailTextureView))
        GTEST_SKIP() << "Vulkan's: no view refusal to inject on this backend";
    const uint64_t usedBefore = d->residentBudget().used();
    auto refused = d->allocateTexture(d->residentBudget(), desc, "refused view");
    EXPECT_EQ(refused->state(), RangeState::Refused);
    EXPECT_NE(refused->refusal().find("refused by the device: its view (vkCreateImageView returned "), std::string::npos)
        << refused->refusal();
    EXPECT_EQ(d->residentBudget().used(), usedBefore) << "the refused texture's charge was kept";
    auto made = d->allocateTexture(d->residentBudget(), desc, "after");
    EXPECT_EQ(made->state(), RangeState::Allocated) << made->refusal();
    refused.reset(), made.reset();
    EXPECT_NO_THROW(d->wait(d->mark()));
    EXPECT_TRUE(testkit::noErrors(*d));
    std::printf("[gpu-battery] %s: a refused texture view refused its texture whole, the next one made\n",
                testkit::executor().c_str());
}

// A placed texture whose view the device refuses, inside the core's record (under the device's lock): the recording
// is refused, and the image made for it is not destroyed there (no driver call that need not be is made under a layer
// lock): it goes at the backend's next free or at the close, before any memory, and every texture made is released.
TEST(Errors, APlacedTextureWhoseViewIsRefusedIsUndoneOutsideTheLock) {
    PLD_GPU_OPEN(d, testkit::options());
    Builder b;
    const uint32_t T = b.texture(kTexSampled | kTexStorage, Format::RGBA8Unorm, 64, 64);
    b.compute({{T, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    if (!detail::backendOf(*d).armNext(detail::BackendImpl::Hook::FailTextureView))
        GTEST_SKIP() << "Vulkan's: no view refusal to inject on this backend";
    testkit::resetDriverCounts();
    auto r = d->record(f, g);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_NE(r->refusal().find("the device refused its texture"), std::string::npos) << r->refusal();
    EXPECT_EQ(r->refusalKind(), RefusalKind::Physical) << "a growth does not answer the device's refusal";
    EXPECT_EQ(r->refusalShortfall(), 0u);
    const testkit::DriverCounts at = testkit::driverCounts();
    EXPECT_EQ(at.releasedOnFramePath(testkit::DriverClass::Texture), 0u)
        << "the refused placement's image was destroyed inside record, under the device's lock: " << at.describe();
    r.reset();
    f->release();
    EXPECT_NO_THROW(d->wait(d->mark()));
    EXPECT_TRUE(testkit::noErrors(*d));
    f.reset();  // the frame let go before the device closes (gpu.h, Device), as every object it made
    d.reset();  // the close undoes what was kept
    const testkit::DriverCounts end = testkit::driverCounts();
    uint64_t made = 0, released = 0;
    for (size_t role = 0; role < testkit::kRoles; ++role)
        made += end.madeOf[size_t(testkit::DriverClass::Texture)][role],
            released += end.releasedOf[size_t(testkit::DriverClass::Texture)][role];
    EXPECT_EQ(made, released) << "a texture made was never released: " << end.describe();
    std::printf("[gpu-battery] %s: a refused placement's image was undone outside the lock\n", testkit::executor().c_str());
}

// A render pass whose attachment view the device refuses (not a loss) refuses its recording by name, with nothing begun;
// the failed view is not kept, so a later recording of the same target makes its own and renders.
TEST(Errors, ARenderPassWhoseAttachmentViewIsRefusedRefusesItsRecording) {
    PLD_GPU_OPEN(d, testkit::options());
    Builder b;
    const uint32_t T = b.texture(kTexColorTarget, Format::RGBA8Unorm, 64, 64);
    b.render({{T, W, kStageColorTarget}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    const auto clear = [](List& l, uint32_t p, Frame&) {
        Attachment a;
        PassEncoder* e = l.render(p, {&a, 1});
        if (!e) return false;
        e->end();
        return true;
    };
    auto r = d->record(f, g);
    if (!detail::backendOf(*d).armNext(detail::BackendImpl::Hook::FailTextureView))
        GTEST_SKIP() << "Vulkan's: no view refusal to inject on this backend";
    EXPECT_FALSE(recordList(*r, g, 0, *f, clear));
    EXPECT_EQ(r->state(), RecordingState::Refused) << "a pass was begun on a view the device refused";
    EXPECT_NE(r->refusal().find("refused by the device"), std::string::npos) << r->refusal();
    EXPECT_NE(r->refusal().find("vkCreateImageView"), std::string::npos) << r->refusal();
    // Injected as a driver out of memory: physical, as the same fault at the texture's placement is.
    EXPECT_EQ(r->refusalKind(), RefusalKind::Physical) << r->refusal();
    EXPECT_EQ(r->refusalShortfall(), 0u);
    r.reset();
    auto again = d->record(f, g);
    const Serial s = recordAndSubmit(*d, again, g, 0, *f, clear);
    ASSERT_NE(s, 0u) << again->refusal();
    EXPECT_EQ(outcomeOf(*d, s), Outcome::Completed);
    again.reset();
    f->release();
    EXPECT_NO_THROW(d->wait(d->mark()));
    EXPECT_TRUE(testkit::noErrors(*d));
    std::printf("[gpu-battery] %s: a refused attachment view refused its recording\n", testkit::executor().c_str());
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
        r.also(d->need(reader));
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

// The driver's releases of a class so far, every role's (testkit::driverCounts): what the image cases read around a
// reclaim, since validation does not see an image destroyed under a flight whose only use of it is the head's layout
// barrier.
uint64_t releasedOf(testkit::DriverClass c) {
    const testkit::DriverCounts k = testkit::driverCounts();
    uint64_t n = 0;
    for (size_t r = 0; r < testkit::kRoles; ++r) n += k.releasedOf[size_t(c)][r];
    return n;
}
// A flight kept pending whatever the GPU's speed: a first, short submission whose onSegment hook holds the delivering
// thread until open(), as Budget.MemoryDroppedUnderWorkInFlightIsHeldUntilItEndsThenAWaiterIsCalled does. Deliveries
// and the backends' ends are in serial order on that thread (Vulkan unpins a submission's initialised images, and
// Metal stores its ended serial, on it, before the core is told), so a submission made after the hook runs stays
// unended to the backend and to the core until open(). Its destructor opens, so a case that returns early still drains.
struct DeliveryHold {
    struct State {
        std::mutex m;
        std::condition_variable cv;
        bool in = false, let = false;
    };
    std::shared_ptr<State> s = std::make_shared<State>();
    Busy first;
    ~DeliveryHold() { open(); }
    void open() {
        std::lock_guard<std::mutex> l(s->m);
        s->let = true;
        s->cv.notify_all();
    }
    // Submits the first submission and returns once its hook holds the delivering thread; else why not, by name.
    std::string hold(Device& d, Pipeline& write) {
        first = submitBusy(d, write, 1u << 12, 10, [st = s](SegmentEvent&) {
            std::unique_lock<std::mutex> l(st->m);
            st->in = true;
            st->cv.notify_all();
            st->cv.wait(l, [&] { return st->let; });
        });
        if (!first.serial) return "the holding submission was not submitted";
        std::unique_lock<std::mutex> l(s->m);
        if (!s->cv.wait_for(l, std::chrono::seconds(10), [&] { return s->in; }))
            return "the holding submission's hook did not run within 10 s";
        return {};
    }
};

// A new image is moved to the general layout at the head of the next submission, whoever's that submission is: the
// image is the layer's, not that submission's, and its flight names the image and its memory without holding them.
// A product made and dropped before its first use (a cancelled frame), with an owner's reclaim forced while that
// flight is pending (held so by a DeliveryHold), must not destroy the image or its memory under it (validation's
// destroy-in-use); once the flight ends, the next reclaim frees them.
TEST(ImageInitialisation, AProductDroppedBeforeItsFirstUseWaitsForTheSubmissionInitialisingIt) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;  // the owner's reclaim decides when the step runs
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue to show a flight pending on";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    testkit::Drained drainedFirst(d);
    DeliveryHold held;  // after drainedFirst: opened before the drain
    if (const std::string why = held.hold(*d, *write); !why.empty()) FAIL() << why;
    const ComponentDesc tex{SlotKind::Texture, 0, {Format::RGBA8Unorm, 1024, 1024, 1, 1, 1, kTexSampled | kTexStorage},
                            "t"};
    auto p = d->product(d->derivedBudget(), {tex}, "made and dropped");
    ASSERT_EQ(p->state(), ProductState::Empty) << p->refusal();
    const Busy busy = submitBusy(*d, *write, 1u << 12, 10);  // unrelated; its head initialises the product's image
    ASSERT_NE(busy.serial, 0u);
    p.reset();  // dropped before its first use
    const uint64_t textures = releasedOf(testkit::DriverClass::Texture);
    const uint64_t memory = releasedOf(testkit::DriverClass::Memory);
    ASSERT_LT(d->finished(), busy.serial) << "the flight initialising the image ended before the reclaim, held";
    // An owner's reclaim while that flight is pending: nothing of the image is released by it.
    ASSERT_TRUE(d->reclaim());
    const char* how = "under the flight initialising it, held pending";
    EXPECT_EQ(releasedOf(testkit::DriverClass::Texture), textures) << "the image was freed " << how;
    // The image's memory, where it has its own (Vulkan: the image's VkDeviceMemory). A Metal private texture is one
    // object with no separate allocation, so its release is the Texture count's alone.
    const bool ownMemory = d->facts().backend != Backend::Metal;
    if (ownMemory) EXPECT_EQ(releasedOf(testkit::DriverClass::Memory), memory) << "the image's memory was freed " << how;
    held.open();
    EXPECT_EQ(outcomeSaying(*d, held.first.serial, "the holding submission (product dropped)"), Outcome::Completed);
    EXPECT_EQ(outcomeSaying(*d, busy.serial, "the busy submission (product dropped)"), Outcome::Completed);
    ASSERT_TRUE(d->reclaim());  // and after it: freed now (the check above is not vacuous)
    EXPECT_GT(releasedOf(testkit::DriverClass::Texture), textures) << "the image was never freed";
    if (ownMemory) EXPECT_GT(releasedOf(testkit::DriverClass::Memory), memory) << "the image's memory was never freed";
    std::printf("[gpu-battery] %s: %s; a product dropped before its first use, reclaimed under the flight initialising "
                "its image\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Products' textures lie in shared blocks of memory where the device gives an image none of its own (Vulkan): a film with
// a lens makes many a frame, and each allocation takes the driver a third of a millisecond. A place given back is taken
// again, a large texture has memory of its own, and when the last texture has gone nothing is held.
TEST(ImageMemory, ProductsTexturesShareBlocksAndGiveThemBack) {
    DeviceOptions o = testkit::options();
    o.reclaimThread = false;
    PLD_GPU_OPEN(d, o);
    if (d->facts().backend != Backend::Vulkan || !testkit::runsKernels(*d)) GTEST_SKIP() << "Vulkan's blocks";
    const auto madeOf = [] {
        const testkit::DriverCounts k = testkit::driverCounts();
        uint64_t n = 0;
        for (size_t r = 0; r < testkit::kRoles; ++r) n += k.madeOf[size_t(testkit::DriverClass::Memory)][r];
        return n;
    };
    const auto product = [&](uint32_t side) {
        auto p = d->product(d->derivedBudget(), {{SlotKind::Texture, 0, {Format::RGBA8Unorm, side, side, 1, 1, 1, kTexSampled | kTexStorage}, "t"}}, "shared");
        EXPECT_EQ(p->state(), ProductState::Empty) << p->refusal();
        return p;
    };
    const uint64_t made = madeOf(), released = releasedOf(testkit::DriverClass::Memory);
    std::vector<decltype(product(1))> all;
    for (uint32_t i = 0; i < 24; ++i) all.push_back(product(i % 3 ? 512 : 300));  // 1 MB or .36 MB each
    EXPECT_EQ(madeOf() - made, 1u);
    for (size_t i = 0; i < all.size(); i += 2) all[i].reset();
    ASSERT_TRUE(d->reclaim());
    for (size_t i = 0; i < all.size(); i += 2) all[i] = product(i % 3 ? 512 : 300);
    EXPECT_EQ(madeOf() - made, 1u) << "a place given back was not taken again";
    all.push_back(product(2048));  // 16 MB
    EXPECT_EQ(madeOf() - made, 2u) << "a large texture has memory of its own";
    all.clear();
    d->wait(d->mark());
    ASSERT_TRUE(d->reclaim());
    EXPECT_EQ(releasedOf(testkit::DriverClass::Memory) - released, madeOf() - made) << "a block was held with nothing in it";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The same for a texture placed in an arena, freed by the reclaim step under the pool's pressure: a frame's recording
// places it and is dropped unsubmitted (a cancelled frame), an unrelated submission's head initialises it, and the
// frame's chunk goes idle with the image kept in it. An admission of another shape at the pool's bound waits and marks
// pressure, and the owner's reclaim frees idle chunks while that submission is pending (held so by a DeliveryHold). The
// image and its arena stay until the submission ends: no room comes back before, the waiting admission is a wait
// (never false), and it is admitted once the flight has retired and the step has run again.
TEST(ImageInitialisation, APlacedTextureFreedUnderArenaPressureWaitsForTheSubmissionInitialisingIt) {
    DeviceOptions o = testkit::options();
    o.budgets.frame = 8ull << 20;
    o.reclaimThread = false;
    o.queueMemory = false;  // an image in the queue's memory is initialised by its own recording, by no other submission
    PLD_GPU_OPEN(d, o);
    if (!testkit::runsKernels(*d)) GTEST_SKIP() << "no queue to show a flight pending on";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    testkit::Drained drainedFirst(d);
    DeliveryHold held;  // after drainedFirst: opened before the drain
    if (const std::string why = held.hold(*d, *write); !why.empty()) FAIL() << why;
    Builder tb;
    const uint32_t T = tb.texture(kTexStorage | kTexSampled, Format::RGBA8Unorm, 1024, 1024);
    tb.compute({{T, W, kStageCompute}});
    const PassGraph tg = tb.build();
    auto fa = testkit::admit(*d, tg);
    ASSERT_TRUE(fa);
    auto ra = d->record(fa, tg);  // places the image
    ASSERT_EQ(ra->state(), RecordingState::Recording) << ra->refusal();
    const Busy busy = submitBusy(*d, *write, 1u << 12, 10);  // its head initialises the placed image
    ASSERT_NE(busy.serial, 0u);
    ra->drop();
    ra.reset();
    fa->release();
    fa.reset();
    Reservation want;
    want.scratch = 4ull << 20;
    Admission b = d->admit(d->frameBudget(), want);
    ASSERT_FALSE(b.frame) << "the pool's bound did not hold";
    EXPECT_FALSE(b.refused.never()) << b.what;
    // The image only: the pressure step frees other idle chunks' memory under the flight, rightly.
    const uint64_t textures = releasedOf(testkit::DriverClass::Texture);
    ASSERT_LT(d->finished(), busy.serial) << "the flight initialising the image ended before the reclaim, held";
    const uint64_t marks = detail::roomMarks(*d, d->frameBudget());
    ASSERT_TRUE(d->reclaim());  // under pressure: the idle chunk, the image kept in it first
    EXPECT_EQ(releasedOf(testkit::DriverClass::Texture), textures)
        << "the placed image was freed under the flight initialising it, held pending";
    EXPECT_EQ(detail::roomMarks(*d, d->frameBudget()), marks) << "room came back while the image's initialisation was queued";
    b = d->admit(d->frameBudget(), want);
    EXPECT_FALSE(b.frame) << "admitted while the image's initialisation was queued";
    EXPECT_FALSE(b.refused.never()) << b.what;
    if (b.frame) b.frame->release();
    held.open();
    EXPECT_EQ(outcomeSaying(*d, held.first.serial, "the holding submission (placed texture)"), Outcome::Completed);
    EXPECT_EQ(outcomeSaying(*d, busy.serial, "the busy submission (placed texture)"), Outcome::Completed);
    EXPECT_NO_THROW(d->wait(d->mark()));
    ASSERT_TRUE(d->reclaim());
    b = d->admit(d->frameBudget(), want);
    EXPECT_TRUE(b.frame) << "not admitted once the flight retired: " << b.what;
    if (b.frame) b.frame->release();
    EXPECT_GT(releasedOf(testkit::DriverClass::Texture), textures) << "the placed image was never freed";
    std::printf("[gpu-battery] %s: %s; a placed texture freed under arena pressure while the flight initialising it ran\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
