// Nothing a recording thread does waits on another thread's submission, admission or completion (NX3; the plan's M3,
// residue 36). One thread is held inside the backend's queue submission, a second inside an admission that grows the
// pool, and the completion thread inside an onSegment hook; meanwhile other threads record whole lists (open, record
// and end passes, end the lists) and commit staged copies, to the end. Then everything is let go and every piece
// completes. It fails on a device whose lock covers the backend's submission or the pool's growth.
#include "flow.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
constexpr uint32_t kN = 4096;
constexpr uint32_t kLists = 3, kPasses = 4, kCopies = 3;
constexpr uint32_t kHeldMs = 10000;  // how long a held thread, and the recorders, are waited for

// A gate a thread waits at until it is opened.
struct Gate {
    std::mutex m;
    std::condition_variable cv;
    bool open = false, reached = false;
    void wait() {
        std::unique_lock<std::mutex> l(m);
        reached = true;
        cv.notify_all();
        cv.wait(l, [&] { return open; });
    }
    bool reachedWithin(uint32_t ms) {
        std::unique_lock<std::mutex> l(m);
        return cv.wait_for(l, std::chrono::milliseconds(ms), [&] { return reached; });
    }
    void release() {
        std::lock_guard<std::mutex> l(m);
        open = true;
        cv.notify_all();
    }
};

// kLists lists of kPasses compute passes, each list writing a scratch slot of its own, in one segment.
PassGraph manyLists() {
    static_assert(kLists == 3, "the list starts below name three lists");
    Builder b;
    for (uint32_t l = 0; l < kLists; ++l) {
        const uint32_t s = b.scratch(kN * 4);
        for (uint32_t p = 0; p < kPasses; ++p) b.compute({{s, W, kStageCompute}});
    }
    b.lists({kPasses, 2 * kPasses});
    return b.build();
}

PassGraph oneWrite() {
    Builder b;
    b.compute({{b.scratch(kN * 4), W, kStageCompute}});
    return b.build();
}

RecordFn writeAll(Pipeline& write, uint32_t salt) {
    return [&write, salt](List& l, uint32_t p, Frame&) {
        PassEncoder* e = l.compute(p);
        if (!e) return false;
        WritePush w;
        w.dst = e->address(0), w.n = kN, w.salt = salt + p;
        e->dispatch(&write, &w, sizeof w, kN / 64);
        e->end();
        return true;
    };
}

TEST(Recording, NothingARecorderDoesWaitsOnAnotherThreadsSubmissionAdmissionOrCompletion) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    const PassGraph one = oneWrite(), many = manyLists();

    // What the recorders will use, made before anything is held: a recording of many lists, and staged copies.
    auto fr = testkit::admit(*d, many);
    ASSERT_TRUE(fr);
    auto rr = d->record(fr, many);
    ASSERT_EQ(rr->state(), RecordingState::Recording) << rr->refusal();
    std::vector<std::shared_ptr<ResidentRange>> ranges;
    std::vector<std::unique_ptr<Staged>> staged;
    for (uint32_t i = 0; i < kCopies; ++i) {
        ranges.push_back(d->allocate(d->residentBudget(), kN * 4, "range " + std::to_string(i)));
        ASSERT_NE(ranges.back()->state(), RangeState::Refused);
        staged.push_back(d->stage(ranges.back()));
        ASSERT_TRUE(staged.back());
        std::memset(staged.back()->bytes().data(), int(i + 1), staged.back()->bytes().size());
    }

    // 1. The completion thread, inside a hook.
    Gate hook;
    auto fh = testkit::admit(*d, one);
    ASSERT_TRUE(fh);
    auto rh = d->record(fh, one);
    rh->onSegment([&](SegmentEvent&) { hook.wait(); });
    const Serial sh = recordAndSubmit(*d, rh, one, 0, *fh, writeAll(*write, 1));
    ASSERT_NE(sh, 0u) << rh->refusal();
    const bool inHook = hook.reachedWithin(kHeldMs);
    EXPECT_TRUE(inHook) << "the completion thread never reached the hook";

    // 2. A thread inside the backend's queue submission.
    auto fs = testkit::admit(*d, one);
    ASSERT_TRUE(fs);
    auto rs = d->record(fs, one);
    ASSERT_TRUE(recordList(*rs, one, 0, *fs, writeAll(*write, 2))) << rs->refusal();
    testkit::park(*d, testkit::Park::Submission);
    std::atomic<Serial> ss{0};
    std::thread submitter([&] {
        const SegmentRef ref{rs, 0};
        ss = d->submit({&ref, 1});
    });
    const bool inSubmit = testkit::parked(*d, testkit::Park::Submission, kHeldMs);
    EXPECT_TRUE(inSubmit) << "the submitting thread never reached the backend's queue submission";

    // 3. A thread inside an admission that grows the pool: a size no idle chunk has.
    Reservation big;
    big.scratch = 3 * (uint64_t(1) << 20) + 7 * 4096;
    testkit::park(*d, testkit::Park::Growth);
    std::shared_ptr<Frame> fa;
    std::thread admitter([&] { fa = d->admit(d->frameBudget(), big).frame; });
    const bool inAdmission = testkit::parked(*d, testkit::Park::Growth, kHeldMs);
    EXPECT_TRUE(inAdmission) << "the admitting thread never reached the pool's growth (it waits on another thread)";

    // 4. Meanwhile: whole lists recorded on threads of their own, and the staged copies committed, to the end.
    std::atomic<uint32_t> finished{0};
    std::vector<std::thread> recorders;
    std::vector<char> listOk(kLists, 0), copyOk(kCopies, 0);
    for (uint32_t l = 0; l < kLists; ++l)
        recorders.emplace_back([&, l] {
            listOk[l] = recordList(*rr, many, l, *fr, writeAll(*write, 10 * (l + 1)));
            ++finished;
        });
    for (uint32_t i = 0; i < kCopies; ++i)
        recorders.emplace_back([&, i] {
            copyOk[i] = staged[i]->commit();
            ++finished;
        });
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(kHeldMs);
    while (finished.load() < kLists + kCopies && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const uint32_t doneWhileHeld = finished.load();
    EXPECT_EQ(doneWhileHeld, kLists + kCopies)
        << "recording threads waited on a held submission, admission or completion (" << doneWhileHeld << " of "
        << kLists + kCopies << " finished)";
    std::printf("[gpu-battery] %s: held in the hook %d, in the submission %d, in the admission %d; %u of %u recorders "
                "finished while held\n",
                testkit::executor().c_str(), int(inHook), int(inSubmit), int(inAdmission), doneWhileHeld,
                kLists + kCopies);

    // 5. Everything let go: every piece completes.
    testkit::unpark(*d, testkit::Park::Submission);
    testkit::unpark(*d, testkit::Park::Growth);
    hook.release();
    submitter.join();
    admitter.join();
    for (auto& t : recorders) t.join();
    for (uint32_t l = 0; l < kLists; ++l) EXPECT_TRUE(listOk[l]) << "list " << l << ": " << rr->refusal();
    for (uint32_t i = 0; i < kCopies; ++i) EXPECT_TRUE(copyOk[i]) << "copy " << i;
    ASSERT_NE(ss.load(), 0u) << rs->refusal();
    EXPECT_TRUE(fa) << "the held admission was not admitted";
    const SegmentRef ref{rr, 0};
    const Serial sr = d->submit({&ref, 1});
    ASSERT_NE(sr, 0u) << rr->refusal();
    EXPECT_EQ(outcomeOf(*d, sh), Outcome::Completed);
    EXPECT_EQ(outcomeOf(*d, ss.load()), Outcome::Completed);
    EXPECT_EQ(outcomeOf(*d, sr), Outcome::Completed);
    for (const auto& r : ranges) EXPECT_EQ(r->state(), RangeState::Published) << "a committed copy did not complete";
    for (auto& f : {fr, fh, fs}) f->release();
    if (fa) fa->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
