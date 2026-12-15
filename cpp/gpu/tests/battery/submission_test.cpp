// Submission and completion on a GPU (the plan's M2): submit never blocks and completions arrive in serial order; the
// backend's failures under its test hooks (a failed submission; Metal's commit feedback lost, failed at its bound; a
// lost completion signal, which the watchdog ends by aborting its own process, in a child); timestamps bracket the work
// between them; the pipeline cache reloads across processes.
#include "battery.h"

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;
using Clock = std::chrono::steady_clock;

// One recording of a single compute pass of `iters` work per thread over n words, submitted; its serial.
struct Busy {
    std::shared_ptr<Frame> frame;
    std::shared_ptr<Recording> rec;
};
Serial submitBusy(Device& d, Pipeline& write, uint32_t n, uint32_t iters, std::vector<Busy>& keep, double* submitMs) {
    Builder b;
    const uint32_t S = b.scratch(n * 4);
    b.compute({{S, W, kStageCompute}});
    const PassGraph g = b.build();
    Busy x;
    x.frame = testkit::admit(d, g);
    if (!x.frame) return 0;
    x.rec = d.record(x.frame, g);
    List* l = x.rec->list(0);
    PassEncoder* e = l->compute(0);
    if (!e) return 0;
    WritePush w;
    w.dst = e->address(0), w.n = n, w.iters = iters;
    e->dispatch(&write, &w, sizeof w, n / 64);
    e->end();
    l->end();
    const SegmentRef ref{x.rec, 0};
    const auto t0 = Clock::now();
    const Serial s = d.submit({&ref, 1});
    if (submitMs) *submitMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    keep.push_back(x);
    return s;
}

TEST(Submission, NeverBlocksAndCompletesInSerialOrder) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    std::vector<Busy> keep;
    // Calibrate: one submission alone.
    constexpr uint32_t n = 1u << 18;
    const auto c0 = Clock::now();
    d->wait(submitBusy(*d, *write, n, 20000, keep, nullptr));
    const double aloneMs = std::chrono::duration<double, std::milli>(Clock::now() - c0).count();
    std::mutex m;
    std::vector<Serial> order;
    std::vector<double> submitMs;
    std::vector<Serial> serials;
    for (int i = 0; i < 6; ++i) {
        double ms = 0;
        const Serial s = submitBusy(*d, *write, n, 20000, keep, &ms);
        ASSERT_NE(s, 0u);
        serials.push_back(s);
        submitMs.push_back(ms);
        d->onComplete(s, [&, s](const Completion& c) {
            std::lock_guard<std::mutex> l(m);
            order.push_back(c.serial);
            EXPECT_EQ(c.serial, s);
        });
    }
    const Serial finishedAtReturn = d->finished();
    d->wait(serials.back());
    d->wait(d->mark());
    double worst = 0;
    for (double ms : submitMs) worst = std::max(worst, ms);
    std::printf("[gpu-battery] %s: %s; one submission alone %.1f ms; six submitted with the slowest submit taking "
                "%.2f ms; finished at return %llu of %llu\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str(), aloneMs, worst, (unsigned long long)finishedAtReturn,
                (unsigned long long)serials.back());
    EXPECT_LT(finishedAtReturn, serials.back()) << "every submission had finished when the last submit returned";
    EXPECT_LT(worst, aloneMs) << "a submit took longer than the GPU work of one submission";
    std::lock_guard<std::mutex> l(m);
    ASSERT_EQ(order.size(), serials.size());
    for (size_t i = 0; i < order.size(); ++i) EXPECT_EQ(order[i], serials[i]);
    for (Busy& b : keep) b.frame->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(Hooks, AFailedSubmissionIsFailedAndCounted) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    std::vector<Busy> keep;
    ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::FailSubmission));
    const Serial s = submitBusy(*d, *write, 4096, 0, keep, nullptr);
    try {
        d->wait(s);
        ADD_FAILURE() << "a submission the device failed completed";
    } catch (const SubmissionFailed& e) {
        EXPECT_EQ(e.outcome, Outcome::Failed);
    }
    EXPECT_EQ(d->errorCount(), 1u);
    d->wait(submitBusy(*d, *write, 4096, 0, keep, nullptr));  // the device goes on
    for (Busy& b : keep) b.frame->release();
}

// Nothing a recording holds is released while one of its lists is being recorded (gpu.h, Recording), on a device:
// a render pass is open on a later segment's texture when the device fails the earlier segment and the failure is
// delivered. The pass opens and draws before the failing submission is made, so it is open whenever the failure lands,
// whatever the scheduling. The pass's remaining draw and its end record nothing more and touch nothing freed (the
// sanitize build and validation watch it), the list does not end as one that will run, and only the armed failure is
// counted.
TEST(Hooks, AStoppedRecordingFreesNothingUnderAPassStillOpen) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    ASSERT_TRUE(write && draw);
    constexpr uint32_t n = 4096, w = 64;
    Builder b;
    const uint32_t A = b.scratch(n * 4), T = b.texture(kTexColorTarget, Format::R32Uint, w, w);
    b.compute({{A, W, kStageCompute}});    // 0: segment 0, failed by the device
    b.render({{T, W, kStageColorTarget}});  // 1: segment 1, open when the failure lands
    b.lists({1}).segments({1});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto r = d->record(f, g);
    PassEncoder* e0 = r->list(0)->compute(0);
    ASSERT_TRUE(e0);
    WritePush wp;
    wp.dst = e0->address(0), wp.n = n, wp.iters = 1;
    e0->dispatch(write.get(), &wp, sizeof wp, n / 64);
    e0->end();
    ASSERT_TRUE(r->list(0)->end());
    Attachment a;
    PassEncoder* e1 = r->list(1)->render(1, {&a, 1});
    ASSERT_TRUE(e1);
    DrawPush dp{0, 7, 0};
    e1->draw(draw.get(), &dp, sizeof dp, 3);
    if (!testkit::armNext(*d, testkit::Hook::FailSubmission)) GTEST_SKIP() << "no failure hook on this backend";
    const SegmentRef ref{r, 0};
    const Serial s0 = d->submit({&ref, 1});
    ASSERT_NE(s0, 0u);
    EXPECT_THROW(d->wait(s0), SubmissionFailed);
    EXPECT_EQ(r->state(), RecordingState::Refused) << r->refusal();
    e1->draw(draw.get(), &dp, sizeof dp, 3);  // records nothing more
    e1->end();
    EXPECT_FALSE(r->list(1)->end());
    r.reset();
    f->release();
    EXPECT_EQ(d->errorCount(), 1u) << "the armed failure alone";
}

TEST(Hooks, LostCommitFeedbackFailsAtItsBound) {
    PLD_GPU_OPEN(d, testkit::options());
    if (d->facts().backend != Backend::Metal) GTEST_SKIP() << "commit feedback is Metal's";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    std::vector<Busy> keep;
    ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::DropFeedback));
    const auto t0 = Clock::now();
    const Serial s = submitBusy(*d, *write, 4096, 0, keep, nullptr);
    std::string what;
    try {
        d->wait(s);
    } catch (const SubmissionFailed& e) {
        what = e.what();
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
    EXPECT_NE(what.find("did not arrive within"), std::string::npos) << what;
    EXPECT_GE(seconds, 9.5);
    EXPECT_LT(seconds, 20.0) << "the feedback bound acted after the watchdog's";
    for (Busy& b : keep) b.frame->release();
}

// The watchdog: a submission whose completion is never signalled, in a child process of this binary, which the
// watchdog must end by aborting (crash-only) within its bound.
TEST(Child, LoseCompletionSignal) {
    const char* v = std::getenv("PALLADION_GPU_CHILD");
    if (!v || std::string(v) != "lose") GTEST_SKIP() << "run by Hooks.ALostCompletionSignalEndsInTheWatchdog";
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    std::vector<Busy> keep;
    testkit::armNext(*d, testkit::Hook::LoseCompletionSignal);
    d->wait(submitBusy(*d, *write, 4096, 0, keep, nullptr));
    ADD_FAILURE() << "a submission whose completion was never signalled completed";
}

// Runs `args` (its program first) with this process's environment less PALLADION_GPU_CHILD, plus `extra`, its stdout
// and stderr to `log`; the status waitpid gave, -1 when it ran past `limit` (and was stopped, by its pid), -2 when it
// did not start.
int runProgram(std::vector<std::string> args, const std::string& log, std::chrono::seconds limit,
               const std::vector<std::string>& extra) {
    std::vector<std::string> env;
    for (char** e = environ; *e; ++e)
        if (std::strncmp(*e, "PALLADION_GPU_CHILD=", 20) != 0) env.push_back(*e);
    for (const auto& x : extra) env.push_back(x);
    std::vector<char*> argv, envp;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    for (auto& e : env) envp.push_back(e.data());
    envp.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 2, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&fa, 2, 1);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, args[0].c_str(), &fa, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) return -2;
    const auto until = Clock::now() + limit;
    int status = 0;
    while (Clock::now() < until) {
        if (waitpid(pid, &status, WNOHANG) == pid) return status;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
    return -1;
}

// Runs this binary's test `filter` with PALLADION_GPU_CHILD=`child` (and `extra` set), as runProgram.
int runChild(const std::string& filter, const std::string& child, const std::string& log,
             std::chrono::seconds limit, const std::vector<std::string>& extra = {}) {
    std::vector<std::string> env = extra;
    env.push_back("PALLADION_GPU_CHILD=" + child);
    return runProgram({::testing::internal::GetArgvs()[0], "--gtest_filter=" + filter}, log, limit, env);
}

std::string scratchDir() {
    std::string base = testkit::artifacts();
    if (base.empty()) base = (std::filesystem::temp_directory_path() / ("pld-gpu-battery-" + std::to_string(getpid()))).string();
    std::filesystem::create_directories(base);
    return base;
}

std::string slurp(const std::string& path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

TEST(Hooks, ALostCompletionSignalEndsInTheWatchdog) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    const std::string log = scratchDir() + "/watchdog-child.log";
    const auto t0 = Clock::now();
    const int status = runChild("Child.LoseCompletionSignal", "lose", log, std::chrono::seconds(60));
    const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
    const std::string out = slurp(log);
    ASSERT_NE(status, -1) << "the child ran past 60 s: the watchdog did not end it\n" << out;
    EXPECT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) << "status " << status << "\n" << out;
    EXPECT_NE(out.find("watchdog"), std::string::npos) << out;
    EXPECT_GE(seconds, 19.0);
    std::printf("[gpu-battery] %s: the watchdog ended the child after %.1f s\n", testkit::executor().c_str(), seconds);
}

// Timestamps bracket the work between them: the interval between a Timestamp pass before a kernel and one after it
// holds the kernel's GPU time (measured alone, from its completion's interval), and the completion carries its GPU
// interval. A device whose facts say it has none (KosmicKrisp, whose timestamps do not bracket) gives none.
// A long pass, then a timestamp, a kernel independent of the long pass, and a timestamp. The kernel may start only
// once the first timestamp is written (a Timestamp pass orders the queue: pass_graph.h), so the pair holds the whole
// kernel: at least about its time alone. Without that order the kernel starts beside the long pass and the pair
// holds only its tail.
// Submission timing is opt-in (DeviceOptions::submissionTiming; the plan's residue 37): off, a Completed submission's
// interval is zero and the device records no timing work of its own for it (on Vulkan no timestamp write, query or
// command buffer); on, where the device has timestamps, the interval is read.
TEST(Timestamps, ASubmissionsIntervalIsOptIn) {
    for (bool timing : {false, true}) {
        DeviceOptions o = testkit::options();
        o.submissionTiming = timing;
        PLD_GPU_OPEN(d, o);
        Kernels k(*d);
        auto write = k.compute(shaders::basics(), "csWrite");
        ASSERT_TRUE(write);
        Builder b;
        const uint32_t s = b.scratch(64 * 4);
        b.compute({{s, W, kStageCompute}});
        const PassGraph g = b.build();
        for (int i = 0; i < 3; ++i) {
            auto f = testkit::admit(*d, g);
            ASSERT_TRUE(f);
            auto r = d->record(f, g);
            PassEncoder* e = r->list(0)->compute(0);
            ASSERT_TRUE(e);
            WritePush w;
            w.dst = e->address(0), w.n = 64, w.iters = 1;
            e->dispatch(write.get(), &w, sizeof w, 1);
            e->end();
            ASSERT_TRUE(r->list(0)->end());
            const SegmentRef ref{r, 0};
            const Completion c = d->wait(d->submit({&ref, 1}));
            ASSERT_EQ(c.outcome, Outcome::Completed);
            if (!timing) {
                EXPECT_EQ(c.gpuStartNs, 0u);
                EXPECT_EQ(c.gpuEndNs, 0u);
            } else if (d->facts().timestamps) {
                EXPECT_GT(c.gpuEndNs, c.gpuStartNs) << "timing on: the interval is read";
            }
            f->release();
        }
        if (!timing) EXPECT_EQ(testkit::submissionTimingWork(*d), 0u) << "timing off recorded timing work";
        else if (d->facts().timestamps && d->facts().backend == Backend::Vulkan)
            EXPECT_EQ(testkit::submissionTimingWork(*d), 3u);
        EXPECT_TRUE(testkit::noErrors(*d));
    }
}

TEST(Timestamps, BracketTheWorkBetweenThem) {
    DeviceOptions o = testkit::options();
    o.submissionTiming = true;  // the submission's interval and the kernel's alone are read
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    // Sized for a GPU. A CPU executor runs the same shape at a sixteenth of the iterations: at the GPU size one
    // submission took 5 to 8 s on lavapipe, growing with the host's load, and a loaded host took it past the backend's
    // 20 s no-progress bound. Its ratio is not asserted (below), so the size changes no assertion it makes.
    constexpr uint32_t n = 1u << 18, kGpuIters = 20000, kGpuLongIters = 80000, kCpuDivisor = 16;
    const bool cpuExecutor = d->facts().executor == Executor::Cpu;
    const uint32_t iters = cpuExecutor ? kGpuIters / kCpuDivisor : kGpuIters;
    const uint32_t longIters = cpuExecutor ? kGpuLongIters / kCpuDivisor : kGpuLongIters;
    Builder b;
    const uint32_t L = b.scratch(n * 4), S = b.scratch(n * 4);
    b.compute({{L, W, kStageCompute}});  // 0: the long pass
    b.timestamp();                       // 1
    b.compute({{S, W, kStageCompute}});  // 2: the kernel, independent of 0
    b.timestamp();                       // 3
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto r = d->record(f, g);
    List* l = r->list(0);
    for (uint32_t p : {0u, 2u}) {
        PassEncoder* e = l->compute(p);
        ASSERT_TRUE(e);
        WritePush w;
        w.dst = e->address(0), w.n = n, w.iters = p == 0 ? longIters : iters;
        e->dispatch(write.get(), &w, sizeof w, n / 64);
        e->end();
        if (p == 0) ASSERT_TRUE(l->timestamp(1));
    }
    ASSERT_TRUE(l->timestamp(3));
    ASSERT_TRUE(l->end());
    const SegmentRef ref{r, 0};
    const Completion c = d->wait(d->submit({&ref, 1}));
    const auto t1 = r->timestamp(1), t3 = r->timestamp(3);
    if (!d->facts().timestamps) {
        EXPECT_FALSE(t1 || t3) << "a device without timestamps gave one";
        f->release();
        GTEST_SKIP() << testkit::executor() << ": no timestamps (the manifest's exclusions)";
    }
    ASSERT_TRUE(t1 && t3);
    EXPECT_GT(c.gpuEndNs, c.gpuStartNs);
    std::vector<Busy> keep;
    const Completion alone = d->wait(submitBusy(*d, *write, n, iters, keep, nullptr));
    const double between = double(*t3 - *t1) / 1e6, kernel = double(alone.gpuEndNs - alone.gpuStartNs) / 1e6,
                 whole = double(c.gpuEndNs - c.gpuStartNs) / 1e6;
    std::printf("[gpu-battery] %s: %s; %.3f ms between the timestamps; the kernel alone %.3f ms; the submission %.3f "
                "ms\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str(), between, kernel, whole);
    EXPECT_GT(*t3, *t1) << "the stamps are ordered, and the bracket is not empty";
    // The ratio is a timing, which a CPU executor's result is not (the layer's rule): a lavapipe run shares its cores
    // with the host's other work, and the kernel timed alone runs in another submission. Asserted on every GPU.
    if (d->facts().executor == Executor::Cpu)
        std::printf("[gpu-battery] %s: the bracket's floor (0.9 of the kernel alone) not asserted: a CPU executor's "
                    "result is not a timing (%.2f here)\n",
                    testkit::executor().c_str(), between / kernel);
    else
        EXPECT_GE(between, 0.9 * kernel) << "the timestamps did not hold the whole kernel: it started before the first";
    f->release();
    for (Busy& x : keep) x.frame->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A list that holds timestamps and is never submitted (its recording dropped) gives its entries back: more such lists
// than the timestamps in flight, then a submitted pair still reads. Shows on Metal, whose entries are the device's.
// The same submitted pair runs first on the fresh device, so a pair that never reads is told apart from entries that
// did not come back; each read prints its values and commit times. Which way a "none" fails is settled: the bracket
// check holds a zero-length commit (Brackets.AZeroLengthCommitIsInOrder, from this test's own figures on the mini), so
// the check is right and the timestamps need no work placed beside them; an entry Metal did not write is an error the
// device counts, which noErrors reports by name. The cause suspected on the mini, a dropped list's never committed
// command buffer reused, is removed (device_mtl.mm, ~MtlList), and this test is its evidence.
namespace {
// A list of two Timestamp passes, submitted; what each read gave (none, a value, or kTimestampNotYet).
std::pair<std::optional<uint64_t>, std::optional<uint64_t>> submittedPair(Device& d, const PassGraph& g, const char* when) {
    auto f = testkit::admit(d, g);
    if (!f) return {};
    auto r = d.record(f, g);
    EXPECT_TRUE(r->list(0)->timestamp(0) && r->list(0)->timestamp(1)) << r->refusal();
    EXPECT_TRUE(r->list(0)->end());
    const SegmentRef ref{r, 0};
    const Serial s = d.submit({&ref, 1});
    d.wait(s);
    const auto t0 = r->timestamp(0), t1 = r->timestamp(1);
    std::string times;
    for (const auto& [a, b] : testkit::commitTimes(d, s)) times += " [" + std::to_string(a) + ", " + std::to_string(b) + "]";
    std::printf("[gpu-battery] %s: a submitted pair %s: %s, %s; errors %llu; commits%s\n", testkit::executor().c_str(),
                when, t0 ? std::to_string(*t0).c_str() : "none", t1 ? std::to_string(*t1).c_str() : "none",
                (unsigned long long)d.errorCount(), times.empty() ? " (none kept)" : times.c_str());
    f->release();
    return {t0, t1};
}
}  // namespace

TEST(Timestamps, AListNeverSubmittedGivesItsEntriesBack) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!d->facts().timestamps) GTEST_SKIP() << testkit::executor() << ": no timestamps (the manifest's exclusions)";
    Builder b;
    b.timestamp();
    b.timestamp();
    const PassGraph g = b.build();
    const auto before = submittedPair(*d, g, "on the fresh device");
    ASSERT_TRUE(before.first && before.second) << "a submitted pair does not read even before any list was dropped";
    ASSERT_NE(*before.first, kTimestampNotYet);
    const uint32_t lists = d->facts().limits.timestampsInFlight / 2 + 16;
    for (uint32_t i = 0; i < lists; ++i) {
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        ASSERT_TRUE(r->list(0)->timestamp(0) && r->list(0)->timestamp(1)) << "list " << i << ": " << r->refusal();
        ASSERT_TRUE(r->list(0)->end());
        r->drop();
        f->release();
    }
    EXPECT_TRUE(testkit::noErrors(*d)) << "taking the dropped lists' entries";
    const auto after = submittedPair(*d, g, "after the dropped lists");
    EXPECT_TRUE(after.first && after.second) << "the dropped lists' entries did not come back";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A command buffer goes back for reuse only once committed: a submitted list that ends in a timestamp leaves an empty
// last piece, which submit does not commit, and a dropped list commits nothing (Metal; 0 elsewhere). The second pair's
// completion follows the first's release, so the first list's pieces have gone back when it is read.
TEST(Timestamps, ACommandBufferNeverCommittedIsNotReused) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!d->facts().timestamps) GTEST_SKIP() << testkit::executor() << ": no timestamps (the manifest's exclusions)";
    Builder b;
    b.timestamp();
    b.timestamp();
    const PassGraph g = b.build();
    EXPECT_TRUE(submittedPair(*d, g, "ending in a timestamp").second);
    {
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        ASSERT_TRUE(r->list(0)->timestamp(0) && r->list(0)->timestamp(1) && r->list(0)->end()) << r->refusal();
        r->drop();
        f->release();
    }
    EXPECT_TRUE(submittedPair(*d, g, "after a dropped list").second);
    EXPECT_EQ(testkit::commandBuffersRecycledUncommitted(*d), 0u);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The pipeline cache across processes: a child makes the battery's pipelines with a cache directory and reports its
// hits and misses and what making them cost (testkit::CacheStats); the second child finds them all, and the third as
// many as the second (a hit survives the second's rewrite of the cache). A fourth, run after the first, makes the same
// pipelines with the cache off (PALLADION_GPU_CACHE_DIR empty): beside the first, what the cache costs a process that
// misses, in its creations and in its close (where the cache is written). On Metal only under API validation (shader
// validation instruments pipelines, and an archive of instrumented ones does not load again: the script runs this
// case so).
TEST(Child, MakePipelines) {
    const char* v = std::getenv("PALLADION_GPU_CHILD");
    if (!v || std::string(v) != "cache") GTEST_SKIP() << "run by PipelineCache.ReloadsAcrossProcesses";
    DeviceOptions o = testkit::options();
    const char* dir = std::getenv("PALLADION_GPU_CACHE_DIR");
    o.pipelineCache = dir ? dir : "";
    std::chrono::steady_clock::time_point closing;
    {
        PLD_GPU_OPEN(d, o);
        const auto t0 = std::chrono::steady_clock::now();
        Kernels k(*d);
        for (const char* e : {"csWrite", "csScaleAdd"}) ASSERT_TRUE(k.compute(shaders::basics(), e));
        for (const char* e : {"csPointers", "csBump"}) ASSERT_TRUE(k.compute(shaders::forms(), e));
        ASSERT_TRUE(k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint));
        const double wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const auto s = testkit::pipelineCacheStats(*d);
        std::printf("pipeline-cache hits %llu misses %llu; wall %.2f ms; front ends %llu, %.2f ms; builds hit %llu, "
                    "%.2f ms, missed %llu, %.2f ms; archive lookups %llu, %.2f ms; driver %.2f ms\n",
                    (unsigned long long)s.hits, (unsigned long long)s.misses, wallMs, (unsigned long long)s.frontEnds,
                    s.frontEndNs / 1e6, (unsigned long long)s.hitBuilds, s.hitBuildNs / 1e6,
                    (unsigned long long)s.missBuilds, s.missBuildNs / 1e6, (unsigned long long)s.archiveLookups,
                    s.archiveLookupNs / 1e6, s.driverNs / 1e6);
        EXPECT_EQ(s.hitBuilds + s.missBuilds, 5u) << "one pipeline-state creation per pipeline";
        EXPECT_TRUE(testkit::noErrors(*d));
        closing = std::chrono::steady_clock::now();
    }  // the cache is written as the device closes
    std::printf("pipeline-cache close %.2f ms\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - closing).count());
}

TEST(PipelineCache, ReloadsAcrossProcesses) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    if (testkit::executor() == "metal" && std::getenv("MTL_SHADER_VALIDATION") &&
        std::string(std::getenv("MTL_SHADER_VALIDATION")) == "1")
        GTEST_SKIP() << "Metal's cache is off under shader validation; the script runs this case under API validation";
    {
        PLD_GPU_OPEN(d, testkit::options());
        if (const std::string why = testkit::exclusion(*d, "pipelineCache"); !why.empty())
            GTEST_SKIP() << testkit::executor() << ": the manifest's exclusion pipelineCache: " << why;
    }
    const std::string dir = scratchDir() + "/pipeline-cache";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    // Runs 0 to 2 with the cache, in order; run 3, the cache off, comes after run 0 (so it finds what run 0 left in
    // the system's own caches, as runs 1 and 2 do).
    uint64_t hits[4] = {}, misses[4] = {};
    std::string lines[4];
    for (int run : {0, 3, 1, 2}) {
        const std::string log = scratchDir() + "/pipeline-cache-" + std::to_string(run) + ".log";
        const int status = runChild("Child.MakePipelines", "cache", log, std::chrono::seconds(120),
                                    {"PALLADION_GPU_CACHE_DIR=" + (run == 3 ? std::string() : dir)});
        const std::string out = slurp(log);
        ASSERT_TRUE(status >= 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) << out;
        unsigned long long h = 0, m = 0;
        const size_t at = out.find("pipeline-cache hits");
        ASSERT_NE(at, std::string::npos) << out;
        ASSERT_EQ(std::sscanf(out.c_str() + at, "pipeline-cache hits %llu misses %llu", &h, &m), 2) << out;
        hits[run] = h, misses[run] = m;
        lines[run] = out.substr(at, out.find('\n', at) - at);
        if (const size_t c = out.find("pipeline-cache close"); c != std::string::npos)
            lines[run] += "; " + out.substr(c + 15, out.find('\n', c) - c - 15);
    }
    for (int run = 0; run < 3; ++run) {
        std::printf("[gpu-battery] %s: pipeline cache, process %d: %s\n", testkit::executor().c_str(), run + 1,
                    lines[run].c_str());
        if (run == 0)
            std::printf("[gpu-battery] %s: pipeline cache off, beside process 1 (run after it): %s\n",
                        testkit::executor().c_str(), lines[3].c_str());
    }
    EXPECT_EQ(hits[3], 0u) << "a process with the cache off found pipelines in it";
    if (hits[0] + misses[0] + hits[1] + misses[1] == 0)
        GTEST_SKIP() << "the driver reports no pipeline creation feedback (VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT)";
    EXPECT_GT(misses[0], 0u);
    EXPECT_GT(hits[1], 0u) << "the second process found nothing the first one cached";
    EXPECT_EQ(misses[1], 0u);
    EXPECT_EQ(hits[2], hits[1]) << "the third process found fewer than the second: a hit did not survive the rewrite";
    EXPECT_EQ(misses[2], 0u);
    std::filesystem::remove_all(dir);
}

// What archive serialisation leaves in Apple's cache. Each serialisation leaves a gpuarchiver-<hex> staging folder that
// nothing reclaims (the mini, run 20261213-003422: one per process, the all-hit one included), so the device serialises
// only after a miss. The archive child (archive_child.cpp, a bundle identifier of its own) closes its device after one
// pipeline; its folder of Apple's com.apple.gpuarchiver is counted before it runs, after a first process (no archive: a
// miss, serialised) and after a second (the archive loaded: a hit, nothing serialised, so no new folder). Counts only,
// printed and recorded: nothing there is removed, and no path is printed. Metal only, and not under shader validation
// (the cache is off there; the script runs the PipelineCache cases under the debug layer alone).
TEST(PipelineCache, ASerialiseInAPrivateCacheFolderIsCounted) {
#if !defined(__APPLE__)
    GTEST_SKIP() << "Metal's archive";
#else
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    if (testkit::executor() != "metal") GTEST_SKIP() << "Metal's archive";
    if (std::getenv("MTL_SHADER_VALIDATION") && std::string(std::getenv("MTL_SHADER_VALIDATION")) == "1")
        GTEST_SKIP() << "Metal's cache is off under shader validation; the script runs this case under API validation";
    const std::filesystem::path child =
        std::filesystem::path(::testing::internal::GetArgvs()[0]).parent_path() / "pld-gpu-archive-child";
    ASSERT_TRUE(std::filesystem::exists(child)) << "the archive child is built beside this binary";
    char root[1024] = {};
    ASSERT_GT(confstr(_CS_DARWIN_USER_CACHE_DIR, root, sizeof root), 0u) << "no user cache directory";
    const std::filesystem::path folder =
        std::filesystem::path(root) / "org.palladion.gpu-archive-child" / "com.apple.gpuarchiver";
    const auto count = [&] {
        uint64_t n = 0;
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(folder, ec))
            n += e.is_directory() && e.path().filename().string().rfind("gpuarchiver-", 0) == 0;
        return n;
    };
    const std::string dir = scratchDir() + "/archive-count";
    std::filesystem::remove_all(dir);  // the case's own scratch directory, not Apple's
    std::filesystem::create_directories(dir);
    uint64_t counts[3] = {count(), 0, 0};
    std::string lines[2];
    for (int run = 0; run < 2; ++run) {
        const std::string log = scratchDir() + "/archive-count-" + std::to_string(run) + ".log";
        const int status = runProgram({child.string(), dir}, log, std::chrono::seconds(120), {});
        const std::string out = slurp(log);
        ASSERT_TRUE(status >= 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) << out;
        const size_t at = out.find("archive child: ");
        ASSERT_NE(at, std::string::npos) << out;
        lines[run] = out.substr(at, out.find('\n', at) - at);
        counts[run + 1] = count();
    }
    std::printf("[gpu-battery] %s: Apple's gpuarchiver folders in the archive child's own cache folder: %llu before, "
                "%llu after a first process (%s), %llu after a second (%s)\n",
                testkit::executor().c_str(), (unsigned long long)counts[0], (unsigned long long)counts[1],
                lines[0].c_str(), (unsigned long long)counts[2], lines[1].c_str());
    RecordProperty("gpuarchiver_folders_added_by_two_processes", int(counts[2] - counts[0]));
    EXPECT_EQ(counts[2], counts[1]) << "the all-hit process serialised its archive";
    EXPECT_NE(lines[1].find("misses 0"), std::string::npos) << "the second process missed: " << lines[1];
    std::filesystem::remove_all(dir);
#endif
}

// What warming costs on this executor, untimed and indicative (the plan's pipeline-cost item): the same compute
// pipelines made on a fresh device with no cache from one thread, then on another fresh device from four threads at
// once (each thread the whole set, so four threads ask for every module together), with the wall time and the timers'
// figures. On Metal a module's library is compiled once per device whatever the threads asking (MtlBackend::library):
// the front ends equal the distinct modules. Vulkan makes a shader module for each pipeline: there they equal the
// creations. Creation only; nothing is submitted.
TEST(PipelineCost, WarmedFromOneThreadAndFromFour) {
    struct Want {
        std::shared_ptr<const ShaderModule> m;
        const char* entry;
    };
    const std::vector<Want> set = {{shaders::basics(), "csWrite"},      {shaders::basics(), "csScaleAdd"},
                                   {shaders::forms(), "csPointers"},    {shaders::forms(), "csBump"},
                                   {shaders::differential(), "csMix"}, {shaders::differential(), "csArgs"}};
    const uint64_t modules = 3;
    for (uint32_t threads : {1u, 4u}) {
        PLD_GPU_OPEN(d, testkit::options());  // no pipeline cache
        std::atomic<uint64_t> made{0};
        const auto t0 = std::chrono::steady_clock::now();
        std::vector<std::thread> ts;
        for (uint32_t t = 0; t < threads; ++t)
            ts.emplace_back([&] {
                for (const Want& w : set) made += bool(d->computePipeline({w.m, w.entry, w.entry}));
            });
        for (std::thread& t : ts) t.join();
        const double wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        const auto s = testkit::pipelineCacheStats(*d);
        std::printf("[gpu-battery] %s: pipelines warmed from %u thread(s), %llu made: wall %.2f ms; front ends %llu, "
                    "%.2f ms; builds %llu, %.2f ms; driver %.2f ms\n",
                    testkit::executor().c_str(), threads, (unsigned long long)made.load(), wallMs,
                    (unsigned long long)s.frontEnds, s.frontEndNs / 1e6, (unsigned long long)(s.hitBuilds + s.missBuilds),
                    (s.hitBuildNs + s.missBuildNs) / 1e6, s.driverNs / 1e6);
        const uint64_t want = uint64_t(threads) * set.size();
        EXPECT_EQ(made.load(), want);
        EXPECT_EQ(s.hitBuilds + s.missBuilds, want);
        if (testkit::executor() == "metal")
            EXPECT_EQ(s.frontEnds, modules) << "a module's library compiled more than once on one device";
        else if (testkit::executor().rfind("trace", 0) != 0)
            EXPECT_EQ(s.frontEnds, want) << "a shader module made for each pipeline";
        EXPECT_TRUE(testkit::noErrors(*d));
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
