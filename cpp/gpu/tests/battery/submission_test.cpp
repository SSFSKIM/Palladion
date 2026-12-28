// Submission and completion on a GPU (the plan's M2): submit never blocks and completions arrive in serial order; the
// backend's failures under its test hooks (a failed submission; Metal's commit feedback lost, failed at its bound; a
// lost completion signal, which the watchdog ends by aborting its own process, in a child); timestamps bracket the work
// between them; the pipeline cache reloads across processes.
#include "flow.h"
#include "verdicts.h"

#include "../../src/watchdog.h"  // the stall bounds

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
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

// A dispatch that outlasts the watchdog's bound, between two short ones, on a CPU driver alone: no GPU is stalled for a
// test. One thread group, so one core, for as long as the process lives.
TEST(Child, StallsInADispatch) {
    const char* v = std::getenv("PALLADION_GPU_CHILD");
    if (!v || std::string(v) != "stall") GTEST_SKIP() << "run by Hooks.AStallEndsAtItsBoundWhetherOrNotTheDriverGivesTheMarks";
    PLD_GPU_OPEN(d, testkit::options());
    ASSERT_EQ(d->facts().executor, Executor::Cpu);
    auto quick = d->computePipeline({shaders::basics(), "csWrite", "quick work"});
    auto endless = d->computePipeline({shaders::basics(), "csWrite", "endless work"});
    ASSERT_TRUE(quick && endless);
    Builder b;
    const uint32_t S = b.scratch(64 * 4);
    for (int i = 0; i < 3; ++i) b.compute({{S, W, kStageCompute}});
    const PassGraph g = b.build();
    auto f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto r = d->record(f, g);
    for (uint32_t i = 0; i < 3; ++i) {
        PassEncoder* e = r->list(0)->compute(i);
        ASSERT_TRUE(e);
        WritePush w;
        w.dst = e->address(0), w.n = 64, w.iters = i == 1 ? ~0u : 1;
        for (int k = 0; k < (i == 1 ? 1 : 200); ++k) e->dispatch(i == 1 ? endless.get() : quick.get(), &w, sizeof w, 1);
        e->end();
    }
    ASSERT_TRUE(r->list(0)->end());
    const SegmentRef ref{r, 0};
    d->wait(d->submit({&ref, 1}));
    ADD_FAILURE() << "the long dispatch ended before the watchdog's bound";
}

// Runs `args` (its program first) with this process's environment less PALLADION_GPU_CHILD, plus `extra`, its stdout
// and stderr to `log`; the status waitpid gave, -1 when it ran past `limit` (and was stopped, by its pid), -2 when it
// did not start.
int runProgram(std::vector<std::string> args, const std::string& log, std::chrono::seconds limit,
               const std::vector<std::string>& extra) {
    std::vector<std::string> env;
    const auto set = [&](const char* e) {  // by `extra`, in place of this process's
        return std::ranges::any_of(extra, [&](const std::string& x) { return std::strncmp(e, x.c_str(), x.find('=') + 1) == 0; });
    };
    for (char** e = environ; *e; ++e)
        if (std::strncmp(*e, "PALLADION_GPU_CHILD=", 20) != 0 && !set(*e)) env.push_back(*e);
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

// A child that the watchdog must end has a GPU's bound on the CPU driver too, and may take what a stall is given on a host that
// starves it (watchdog.h), and 40 s to start and to end.
const std::vector<std::string> kStallChild = {"PALLADION_MARKS=1", "PALLADION_GPU_PROCESSOR_STALL_S=" + std::to_string(detail::kStallBound.count())};
constexpr std::chrono::seconds kStallChildLimit = detail::kStarvedBoundFactor * detail::kStallBound + std::chrono::seconds(40);

TEST(Hooks, ALostCompletionSignalEndsInTheWatchdog) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    if (const char* g = std::getenv("PALLADION_GPU_GUARD"); g && std::string(g) == "1")
        GTEST_SKIP() << "the guard mode's bound is ten times as long";
    const std::string log = scratchDir() + "/watchdog-child.log";
    const auto t0 = Clock::now();
    const int status = runChild("Child.LoseCompletionSignal", "lose", log, kStallChildLimit, kStallChild);
    const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
    const std::string out = slurp(log);
    ASSERT_NE(status, -1) << "the watchdog did not end the child within what a starved stall is given and 40 s\n" << out;
    EXPECT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) << "status " << status << "\n" << out;
    EXPECT_NE(out.find("watchdog"), std::string::npos) << out;
    EXPECT_GE(seconds, 19.0);
    // Its work ended, though the signal was lost, so its one mark is done (Vulkan's where a timestamp follows its work:
    // watchdog.h, marksAsked).
    const size_t marks = out.find("] marks: submission 1: 1 of 1 done\n");
    if (testkit::executor() == "metal" || testkit::executor() == "kosmickrisp") EXPECT_EQ(marks, std::string::npos) << out;
    else EXPECT_LT(marks, out.find("] watchdog: submission 1 ")) << "the marks come before the watchdog's line\n" << out;
    std::printf("[gpu-battery] %s: the watchdog ended the child after %.1f s\n", testkit::executor().c_str(), seconds);
}

// Marks never hold the watchdog's abort: while a dispatch runs, lavapipe (Mesa 25.3) does not return from the read of a
// query, so the process ends saying that they were not read. A driver that does return, as NVIDIA's, names the dispatch.
TEST(Hooks, AStallEndsAtItsBoundWhetherOrNotTheDriverGivesTheMarks) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    if (testkit::executor() != "lavapipe") GTEST_SKIP() << "a stall is made on the CPU driver alone";
    const std::string log = scratchDir() + "/marks-child.log";
    const int status = runChild("Child.StallsInADispatch", "stall", log, kStallChildLimit, kStallChild);
    const std::string out = slurp(log);
    EXPECT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT) << "status " << status << "\n" << out;
    const size_t marks = std::min(out.find("] marks: not read within 2 s"),
                                  out.find("] marks: submission 1: 200 of 401 done; the first not done is number 201, "
                                           "endless work\n"
                                           "    done      quick work x 200\n"
                                           "    not done  endless work\n"
                                           "    not done  quick work x 200\n"));
    EXPECT_LT(marks, out.find("] watchdog: submission 1 ")) << out;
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

// Two recordings of one submission with timestamps at passes of the same index: each reads its own. The second's follow
// the first's, as a timestamp orders the queue.
TEST(Timestamps, EachRecordingOfASubmissionReadsItsOwn) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    // The first has a pass more, so of its two only the opening one shares its index with one of the second's.
    std::vector<PassGraph> graphs;
    for (uint32_t kernels : {2u, 1u}) {
        Builder b;
        const uint32_t s = b.scratch(64 * 4);
        b.timestamp();
        for (uint32_t i = 0; i < kernels; ++i) b.compute({{s, i ? RW : W, kStageCompute}});
        b.timestamp();
        graphs.push_back(b.build());
    }
    std::vector<std::shared_ptr<Frame>> frames;
    std::vector<std::shared_ptr<Recording>> recordings;
    std::vector<SegmentRef> refs;
    for (const PassGraph& g : graphs) {
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        List* l = r->list(0);
        const uint32_t last = uint32_t(g.passes.size()) - 1;
        ASSERT_TRUE(l->timestamp(0));
        for (uint32_t p = 1; p < last; ++p) {
            PassEncoder* e = l->compute(p);
            ASSERT_TRUE(e) << r->refusal();
            WritePush w;
            w.dst = e->address(0), w.n = 64, w.iters = 1000;
            e->dispatch(write.get(), &w, sizeof w, 1);
            e->end();
        }
        ASSERT_TRUE(l->timestamp(last) && l->end()) << r->refusal();
        frames.push_back(f), recordings.push_back(r), refs.push_back({r, 0});
    }
    ASSERT_EQ(d->wait(d->submit(refs)).outcome, Outcome::Completed);
    if (d->facts().timestamps) {
        std::vector<uint64_t> at;
        for (size_t i = 0; i < 2; ++i)
            for (uint32_t p : {0u, uint32_t(graphs[i].passes.size()) - 1}) {
                const auto t = recordings[i]->timestamp(p);
                ASSERT_TRUE(t && *t != kTimestampNotYet) << "recording " << i << ", pass " << p;
                at.push_back(*t);
            }
        EXPECT_LT(at[0], at[1]) << "the first recording's bracket";
        EXPECT_LE(at[1], at[2]) << "the second recording begins after the first ended";
        EXPECT_LT(at[2], at[3]) << "the second recording's bracket";
    }
    for (auto& f : frames) f->release();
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

// The allocator's rule (device_mtl.mm, poolAllocator): a command allocator goes back for reuse, which resets it, only
// once no command buffer begun from it lives (Metal asks each to be complete before the reset; the validation layer
// keeps state on one until it goes). Under validation the device records each allocator's command buffers and checks
// both doors, an allocator put back for reuse and one taken for it (testkit::allocatorRule). Submitted lists of three
// command buffers each (two timestamps split them) and a dropped list's give theirs back with neither door counted; the
// red arm (Hook::PoolAllocatorBeforeItsCommandBuffers) gives one submission's allocators back before their command
// buffers, the order before the rule, and the check sees it. Metal under validation only: without it a command buffer
// goes back to its own pool (nothing is recorded), and the other backends have no command allocator.
TEST(Timestamps, AnAllocatorGoesBackOnlyOnceItsCommandBuffersAreGone) {
    if (testkit::executor() != "metal") GTEST_SKIP() << testkit::executor() << ": no command allocators (Metal's rule)";
    PLD_GPU_OPEN(d, testkit::options());
    if (!d->validationState().on())
        GTEST_SKIP() << "metal without validation: command buffers are pooled, none recorded";
    if (!d->facts().timestamps) GTEST_SKIP() << testkit::executor() << ": no timestamps (the manifest's exclusions)";
    Builder b;
    b.timestamp();
    b.timestamp();
    const PassGraph g = b.build();
    for (int i = 0; i < 4; ++i) EXPECT_TRUE(submittedPair(*d, g, "under the allocator's rule").second);
    {
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        ASSERT_TRUE(r->list(0)->timestamp(0) && r->list(0)->timestamp(1) && r->list(0)->end()) << r->refusal();
        r->drop();
        f->release();
    }
    EXPECT_TRUE(submittedPair(*d, g, "after a dropped list").second);
    const testkit::AllocatorRule ruled = testkit::allocatorRule(*d);
    EXPECT_EQ(ruled.pooledWithLive, 0u) << "an allocator went back for reuse while a command buffer from it lived";
    EXPECT_EQ(ruled.takenWithLive, 0u) << "an allocator was taken for reuse while a command buffer begun from it lived";
    std::printf("[gpu-battery] %s: allocators that waited for their command buffers to go: %llu (%llu waiting)\n",
                testkit::executor().c_str(), (unsigned long long)ruled.waited, (unsigned long long)ruled.waiting);
    ASSERT_TRUE(testkit::armNext(*d, testkit::Hook::PoolAllocatorBeforeItsCommandBuffers));
    EXPECT_TRUE(submittedPair(*d, g, "its allocator given back first (the red arm)").second);
    EXPECT_GE(testkit::allocatorRule(*d).pooledWithLive, 1u)
        << "the red arm gave an allocator back before its command buffers, and the check did not see it";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The rule when Metal keeps a command buffer past the completion (as it may): with the device holding a reference to
// each command buffer it gives back (testkit::holdCommandBuffers), every submission's allocator waits, and the lists
// after it take fresh ones, more of them waiting than any bound would keep (80); none is put back or taken while a
// command buffer begun from it lives. Let go, they go back: fewer wait (the rule's own count settles first, as a take
// would), and only Metal's own references can keep one waiting, which on every one of them would leak allocators under
// validation. Metal under validation.
TEST(Timestamps, AnAllocatorWaitsWhileACommandBufferBegunFromItLives) {
    if (testkit::executor() != "metal") GTEST_SKIP() << testkit::executor() << ": no command allocators (Metal's rule)";
    PLD_GPU_OPEN(d, testkit::options());
    if (!d->validationState().on())
        GTEST_SKIP() << "metal without validation: command buffers are pooled, none recorded";
    if (!d->facts().timestamps) GTEST_SKIP() << testkit::executor() << ": no timestamps (the manifest's exclusions)";
    Builder b;
    b.timestamp();
    b.timestamp();
    const PassGraph g = b.build();
    EXPECT_TRUE(submittedPair(*d, g, "before the hold").second);
    const testkit::AllocatorRule before = testkit::allocatorRule(*d);
    ASSERT_TRUE(testkit::holdCommandBuffers(*d, true));
    constexpr uint64_t kHeld = 80;
    for (uint64_t i = 0; i < kHeld; ++i) ASSERT_TRUE(submittedPair(*d, g, "their command buffers held").second) << i;
    const testkit::AllocatorRule holding = testkit::allocatorRule(*d);
    EXPECT_GE(holding.waiting, kHeld) << "allocators whose command buffers live did not wait";
    EXPECT_GE(holding.waited - before.waited, kHeld);
    EXPECT_EQ(holding.pooledWithLive, before.pooledWithLive) << "an allocator went back for reuse while one lived";
    EXPECT_EQ(holding.takenWithLive, before.takenWithLive) << "an allocator was taken for reuse while one lived";
    ASSERT_TRUE(testkit::holdCommandBuffers(*d, false));
    EXPECT_TRUE(submittedPair(*d, g, "after the hold").second);
    const testkit::AllocatorRule after = testkit::allocatorRule(*d);
    EXPECT_LT(after.waiting, holding.waiting) << "no allocator went back once its command buffers were let go";
    EXPECT_EQ(after.pooledWithLive, before.pooledWithLive);
    EXPECT_EQ(after.takenWithLive, before.takenWithLive);
    std::printf("[gpu-battery] %s: %llu allocators waited under the hold, %llu after it\n", testkit::executor().c_str(),
                (unsigned long long)holding.waiting, (unsigned long long)after.waiting);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The pipeline cache across processes: a child makes the battery's pipelines with a cache directory and reports its
// hits and misses, what making them cost and the cache it opened with (testkit::CacheStats); the second child finds
// them all, and the third as many as the second (the second, which added nothing, leaves the file as it was). Where the backend
// reports the cache it opened with (Vulkan), the file must be there after the first child and taken by the second and
// third, and a driver that sets no application-cache hit bit while taking it is a reported skip with its driver times
// (battery/verdicts.h, cacheVerdict: the plan's L40S row). A fourth, run after the first, makes the same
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
        std::printf("pipeline-cache initial reported %d accepted %d loaded %llu held %llu\n", int(s.initialReported),
                    int(s.initialAccepted), (unsigned long long)s.initialBytes, (unsigned long long)s.initialHeldBytes);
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
    // the system's own caches, as runs 1 and 2 do). After each, the cache directory's files and their bytes.
    std::array<CacheProcess, 4> p;
    std::string lines[4];
    for (int run : {0, 3, 1, 2}) {
        const std::string log = scratchDir() + "/pipeline-cache-" + std::to_string(run) + ".log";
        const int status = runChild("Child.MakePipelines", "cache", log, std::chrono::seconds(120),
                                    {"PALLADION_GPU_CACHE_DIR=" + (run == 3 ? std::string() : dir)});
        const std::string out = slurp(log);
        ASSERT_TRUE(status >= 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) << out;
        CacheProcess& c = p[size_t(run)];
        unsigned long long h = 0, m = 0, loaded = 0, held = 0;
        const size_t at = out.find("pipeline-cache hits");
        ASSERT_NE(at, std::string::npos) << out;
        ASSERT_EQ(std::sscanf(out.c_str() + at, "pipeline-cache hits %llu misses %llu", &h, &m), 2) << out;
        c.hits = h, c.misses = m;
        lines[run] = out.substr(at, out.find('\n', at) - at);
        if (const size_t d = lines[run].rfind("; driver "); d != std::string::npos)
            c.driverMs = std::atof(lines[run].c_str() + d + 9);
        const size_t init = out.find("pipeline-cache initial");
        ASSERT_NE(init, std::string::npos) << out;
        int reported = 0, accepted = 0;
        ASSERT_EQ(std::sscanf(out.c_str() + init, "pipeline-cache initial reported %d accepted %d loaded %llu held %llu",
                              &reported, &accepted, &loaded, &held),
                  4)
            << out;
        c.initialReported = reported, c.initialAccepted = accepted, c.initialBytes = loaded, c.initialHeldBytes = held;
        if (const size_t cl = out.find("pipeline-cache close"); cl != std::string::npos)
            lines[run] += "; " + out.substr(cl + 15, out.find('\n', cl) - cl - 15);
        std::error_code ec;
        for (const auto& e : std::filesystem::recursive_directory_iterator(dir, ec))
            if (e.is_regular_file()) c.dirFiles++, c.dirBytes += e.file_size();
        lines[run] += c.initialReported
                          ? "; initial data: loaded " + std::to_string(c.initialBytes) + " bytes, " +
                                (c.initialAccepted ? "accepted" : c.initialBytes ? "refused" : "none") + ", held " +
                                std::to_string(c.initialHeldBytes) + " bytes"
                          : std::string("; initial data not reported");
        lines[run] += "; kept after it: " + std::to_string(c.dirBytes) + " bytes in " +
                      std::to_string(c.dirFiles) + " file(s)";
    }
    for (int run = 0; run < 3; ++run) {
        std::printf("[gpu-battery] %s: pipeline cache, process %d: %s\n", testkit::executor().c_str(), run + 1,
                    lines[run].c_str());
        if (run == 0)
            std::printf("[gpu-battery] %s: pipeline cache off, beside process 1 (run after it): %s\n",
                        testkit::executor().c_str(), lines[3].c_str());
    }
    if (p[1].initialReported) {
        RecordProperty("pipeline_cache_loaded_bytes", std::to_string(p[1].initialBytes));
        RecordProperty("pipeline_cache_accepted", int(p[1].initialAccepted && p[2].initialAccepted));
    }
    const CacheVerdict v = cacheVerdict(p);
    for (const std::string& f : v.failures) ADD_FAILURE() << f;
    if (!v.skip.empty()) {
        std::filesystem::remove_all(dir);
        GTEST_SKIP() << v.skip;
    }
    std::filesystem::remove_all(dir);
}

// What processes keep is taken by those after them, whatever each made before. NVIDIA's driver packs by a dictionary of its own once a
// process has made some 30 MB, and holds one: without a common one a third process compiled what one of two had kept, without a word
// (palladion/gpu/kept_pipeline.h). So two begin on an empty folder at once and make that much each. What the later of them packed by its own
// dictionary is not there for the third, which leaves it for the fourth.
TEST(Child, MakeManyPipelines) {
    const char* v = std::getenv("PALLADION_GPU_CHILD");
    if (!v || std::string(v) != "many") GTEST_SKIP() << "run by PipelineCache.WhatProcessesKeptTheNextTakes";
    const auto make = [](Device& d, uint32_t from, uint32_t to) {
        std::atomic<uint32_t> next{from}, refused{0};
        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t)
            threads.emplace_back([&] {
                for (uint32_t i; (i = next++) < to;)
                    refused += !d.computePipeline({.module = shaders::basics(), .entry = "csConstants", .label = "constants", .constants = {{"kAdds", 1000 + i}}});
            });
        for (std::thread& t : threads) t.join();
        EXPECT_EQ(refused.load(), 0u);
    };
    const uint32_t from = uint32_t(std::atoi(std::getenv("PALLADION_GPU_MANY_FROM"))), to = uint32_t(std::atoi(std::getenv("PALLADION_GPU_MANY_TO")));
    DeviceOptions o = testkit::options();
    if (const char* other = std::getenv("PALLADION_GPU_OTHER_DIR")) {  // the process has a dictionary before it comes to the folder
        o.pipelineCache = other;
        PLD_GPU_OPEN(d, o);
        make(*d, 2 * to, 3 * to);
    }
    o.pipelineCache = std::getenv("PALLADION_GPU_CACHE_DIR");
    PLD_GPU_OPEN(d, o);
    make(*d, from, to);
    const Device::PipelineCounts n = d->pipelineCounts();
    std::printf("many: compiled %llu kept %llu\n", (unsigned long long)n.compiled, (unsigned long long)n.kept);
    EXPECT_EQ(n.missed, 0u) << "given to the driver as kept, and not found";
    EXPECT_TRUE(testkit::noErrors(*d));
}

TEST(PipelineCache, WhatProcessesKeptTheNextTakes) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    {
        PLD_GPU_OPEN(d, testkit::options());
        if (d->facts().adapter.find("NVIDIA") == std::string::npos) GTEST_SKIP() << testkit::executor() << ": its driver draws no dictionary";
    }
    const std::string dir = scratchDir() + "/pipeline-cache-many";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const int many = 5000;
    const auto child = [&](int from, int to, int run, const std::string& other = {}, const std::string& in = {}) {
        const std::string log = scratchDir() + "/pipeline-cache-many-" + std::to_string(run) + ".log";
        std::vector<std::string> env{"PALLADION_GPU_CACHE_DIR=" + (in.empty() ? dir : in), "PALLADION_GPU_MANY_FROM=" + std::to_string(from),
                                     "PALLADION_GPU_MANY_TO=" + std::to_string(to)};
        if (!other.empty()) env.push_back("PALLADION_GPU_OTHER_DIR=" + other);
        // The driver keeps a store of its own on the disk, and a process begins with the dictionary that it finds there: then no two
        // have different ones. Without it each draws its own.
        env.push_back("__GL_SHADER_DISK_CACHE=0");
        const int status = runChild("Child.MakeManyPipelines", "many", log, std::chrono::seconds(300), env);
        const std::string out = slurp(log);
        EXPECT_TRUE(status >= 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0) << out;
        std::pair<int, int> n{-1, -1};
        if (const size_t at = out.find("many: compiled"); at != std::string::npos)
            std::sscanf(out.c_str() + at, "many: compiled %d kept %d", &n.first, &n.second);
        return n;
    };
    std::pair<int, int> first, second;
    std::thread beside([&] { second = child(many, 2 * many, 1); });
    first = child(0, many, 0);
    beside.join();
    EXPECT_EQ(first, std::pair(many, 0));
    EXPECT_EQ(second, std::pair(many, 0));
    const std::pair<int, int> third = child(0, 2 * many, 2);
    EXPECT_EQ(third.first + third.second, 2 * many);
    EXPECT_EQ(child(0, 2 * many, 3), std::pair(0, 2 * many)) << "a kept pipeline was compiled again";
    uintmax_t bytes = 0;
    std::filesystem::path seed;
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir))
        if (e.is_regular_file() && (bytes += e.file_size(), e.path().extension() == ".seed")) seed = e.path();
    if (!seed.empty()) {
        // One that had drawn another before compiles what that folder has by its own, and spoils nothing.
        const std::string other = dir + "-other";
        std::filesystem::create_directories(other);
        const std::pair<int, int> with = child(0, many, 4, other);
        EXPECT_GT(with.first, 0);
        EXPECT_EQ(with.first + with.second, many);
        EXPECT_EQ(child(0, 2 * many, 5), std::pair(0, 2 * many)) << "a process with another dictionary spoilt the folder";
        std::filesystem::remove_all(other);
        // A seed that a process can't read, by a fault of its own that passes, is neither taken away nor replaced: it compiles, and the
        // next has all again. In a copy, since the files that it writes meanwhile need no seed.
        if (::geteuid() != 0) {  // whom no mode stops
            const std::string copy = dir + "-copy";
            std::filesystem::remove_all(copy);
            std::filesystem::copy(dir, copy, std::filesystem::copy_options::recursive);
            const std::filesystem::path its = copy / std::filesystem::relative(seed, dir);
            const std::filesystem::perms was = std::filesystem::status(its).permissions();
            std::filesystem::permissions(its, std::filesystem::perms::none);
            const std::pair<int, int> without = child(0, 2 * many, 6, {}, copy);
            EXPECT_GT(without.first, 0);
            EXPECT_EQ(without.first + without.second, 2 * many);
            EXPECT_TRUE(std::filesystem::exists(its));
            std::filesystem::permissions(its, was);
            EXPECT_EQ(slurp(its.string()), slurp(seed.string()));
            EXPECT_EQ(child(0, 2 * many, 7, {}, copy), std::pair(0, 2 * many)) << "what a process without the seed left isn't taken";
            std::filesystem::remove_all(copy);
        }
        // A damaged seed is no seed: the next to draw one leaves it, and what was packed by the lost one is made and kept again.
        std::filesystem::resize_file(seed, std::filesystem::file_size(seed) / 2);
        const std::pair<int, int> again = child(0, 2 * many, 8);
        EXPECT_GT(again.first, 0);
        EXPECT_EQ(again.first + again.second, 2 * many);
        const std::pair<int, int> after = child(0, 2 * many, 9);
        EXPECT_EQ(after, std::pair(0, 2 * many)) << "a damaged seed was not made good";
    }
    std::printf("[gpu-battery] %s: %d pipelines kept by two processes at once: a third compiled %d, a fourth none; %llu bytes, %s\n",
                testkit::executor().c_str(), 2 * many, third.first, (unsigned long long)bytes,
                seed.empty() ? "the driver drew no dictionary" : "a dictionary shared");
    std::filesystem::remove_all(dir);
}

// What a device made is there for the next one at once, while it stays open: a file for each pipeline. One cut short, or
// changed inside, is offered to no driver: that pipeline is made anew, without an error, and its file is whole again.
TEST(PipelineCache, KeptByAnOpenDeviceAndMadeAnewWhereAFileIsDamaged) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    namespace fs = std::filesystem;
    const std::string dir = scratchDir() + "/pipeline-cache-open";
    DeviceOptions o = testkit::options();
    o.pipelineCache = dir;
    fs::remove_all(dir);
    fs::create_directories(dir);
    const auto made = [](Device& d) {
        Kernels k(d);
        for (const char* e : {"csWrite", "csScaleAdd"}) EXPECT_TRUE(k.compute(shaders::basics(), e));
        EXPECT_TRUE(k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint));
        EXPECT_TRUE(testkit::noErrors(d));
        return testkit::pipelineCacheStats(d);
    };
    PLD_GPU_OPEN(first, o);
    if (const std::string why = testkit::exclusion(*first, "pipelineCache"); !why.empty())
        GTEST_SKIP() << testkit::executor() << ": the manifest's exclusion pipelineCache: " << why;
    made(*first);
    if (!testkit::pipelineCacheStats(*first).initialReported)
        GTEST_SKIP() << testkit::executor() << ": its cache is written only at the close";
    // The pipelines'. Beside them lies the driver's dictionary where it has one by now: from this process's earlier cases, or from its own
    // store on the disk.
    const auto files = [&] {
        std::map<fs::path, std::string> out;
        for (const auto& e : fs::recursive_directory_iterator(dir))
            if (e.is_regular_file() && e.path().extension() != ".seed") out[e.path()] = slurp(e.path().string());
        return out;
    };
    const auto whole = files();
    ASSERT_EQ(whole.size(), 3u);
    const auto opened = [&] {
        testkit::CacheStats s;
        [&] {
            PLD_GPU_OPEN(d, o);
            s = made(*d);
        }();
        return s;
    };
    const testkit::CacheStats found = opened();
    EXPECT_TRUE(found.initialAccepted);
    EXPECT_TRUE(found.misses == 0 || found.hits == 0) << found.hits << " hits, " << found.misses << " misses";
    EXPECT_EQ(files(), whole);
    const auto& [path, bytes] = *whole.begin();
    std::string changed = bytes;
    changed[changed.size() / 2] ^= 1;
    for (const std::string& damaged : {bytes.substr(0, bytes.size() / 2), changed}) {
        std::ofstream(path, std::ios::binary | std::ios::trunc) << damaged;
        const testkit::CacheStats s = opened();
        EXPECT_LT(s.initialBytes, found.initialBytes) << "a damaged file reached the driver";
        EXPECT_EQ(s.hits, found.hits ? found.hits - 1 : 0);
        EXPECT_NE(slurp(path.string()), damaged) << "the damaged file was left";
        EXPECT_EQ(opened().hits, found.hits);
    }
    if (found.hits) {  // whole, and offered, and another pipeline's: a driver that finds nothing in it says so, and it is counted
        fs::copy_file(std::next(whole.begin())->first, path, fs::copy_options::overwrite_existing);
        PLD_GPU_OPEN(d, o);
        made(*d);
        EXPECT_EQ(d->pipelineCounts().missed, 1u);
        EXPECT_EQ(d->pipelineCounts().kept, 2u);
    }
    std::printf("[gpu-battery] %s: 3 pipelines kept while open: %llu hits, %llu misses\n", testkit::executor().c_str(),
                (unsigned long long)found.hits, (unsigned long long)found.misses);
    fs::remove_all(dir);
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

// The Metal per-commit feedback probe (on demand, PALLADION_GPU_TIMEOUT_PROBE=1; the mini only, in a booked span or as
// a gate job, never in gpu-battery): a real commit-feedback error, Metal's watchdog Timeout, reaches the record as one
// incident with Metal's native domain and code, naming the commit that reported it. One fault per process, so no
// process collects the repeated timeouts that make the system revoke its GPU access (AccessRevoked, a loss): two child
// runs, each one submission of two recordings split into two commits by a Timestamp pass that ends the first, the long
// kernel in the first commit in one child and in the second in the other, the other commit an innocent producer. Its
// timeout is deliberate: this case is exempt by name from rule 8's "#341" reading (no Timeout seen in a run). Hang
// rule: each child has a stated bound, prints flushed lines, is stopped by its own pid past the bound, and its last line
// is reported; a child that meets a loss reports it by name and the case fails, with no retry.
double timeoutProbeSeconds() {
    const char* v = std::getenv("PALLADION_GPU_TIMEOUT_PROBE_S");
    // One dispatch of about 1 s ended in Timeout 30% of the time on the mini, and one of 0.5 s once in 20 under shader
    // validation (the plan's dispatch-length probe, 2026-12-14): 5 s unbroken is far past the limit.
    const double s = v ? std::atof(v) : 5.0;
    return s > 0 ? s : 5.0;
}

TEST(Child, ATimeoutInOneCommit) {
    const char* v = std::getenv("PALLADION_GPU_CHILD");
    const std::string which = v ? v : "";
    if (which != "timeout-first" && which != "timeout-second")
        GTEST_SKIP() << "run by TimeoutProbe.ATimeoutIsOneIncidentOfTheCommitThatReportedIt";
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // every line out as printed: the last one says where it stood
    const bool longFirst = which == "timeout-first";
    DeviceOptions o = testkit::options();
    o.submissionTiming = true;  // the calibration reads a submission's interval
    PLD_GPU_OPEN(d, o);
    ASSERT_TRUE(d->facts().timestamps) << "no timestamps: no Timestamp pass splits the commits";
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    std::printf("[timeout-probe] %s: validation %s\n", which.c_str(), testkit::validationTag(*d).c_str());
    constexpr uint32_t kThreads = 1u << 16, kWords = 4096;
    // A dispatch of `iters` over kThreads words, in pass `pass` of `l`; its GPU time alone, as hang_test.cpp's.
    const auto load = [&](List& l, uint32_t pass, uint32_t iters, uint32_t n) {
        PassEncoder* e = l.compute(pass);
        ASSERT_TRUE(e);
        WritePush w;
        w.dst = e->address(0), w.n = n, w.iters = iters, w.salt = 9;
        e->dispatch(write.get(), &w, sizeof w, (n + 63) / 64);
        e->end();
    };
    Builder lb;
    const uint32_t ls = lb.scratch(kThreads * 4);
    lb.compute({{ls, W, kStageCompute}});
    const PassGraph alone = lb.build();
    const auto timeOne = [&](uint32_t iters) -> uint64_t {
        auto f = testkit::admit(*d, alone);
        if (!f) return 0;
        auto r = d->record(f, alone);
        load(*r->list(0), 0, iters, kThreads);
        r->list(0)->end();
        const SegmentRef ref{r, 0};
        const Completion c = d->wait(d->submit({&ref, 1}));
        f->release();
        return c.gpuEndNs - c.gpuStartNs;
    };
    uint32_t it = 1024;
    uint64_t t = 0;
    while (it <= (1u << 26) && (t = timeOne(it)) < 10'000'000) it *= 2;
    ASSERT_GE(t, 10'000'000u) << "no load up to " << (1u << 26) << " iterations read 10 ms";
    const double perIter = double(t) / 1e9 / double(it);
    const double target = timeoutProbeSeconds();
    const uint32_t longIters = uint32_t(std::min(target / perIter, double(UINT32_MAX)));
    std::printf("[timeout-probe] %s: calibrated %.3f ms per %u iterations; the long kernel one dispatch of %u, about "
                "%.1f s unbroken\n", which.c_str(), double(t) / 1e6, it, longIters, double(longIters) * perIter);
    ASSERT_EQ(d->errorCount(), 0u);
    // The innocent producer alone: the bytes it gives when nothing beside it fails.
    Builder pb;
    const uint32_t P = pb.product(true, kWords * 4);
    pb.compute({{P, W, kStageCompute}});
    if (!longFirst) pb.timestamp();
    const PassGraph producer = pb.build();
    Builder rb;
    const uint32_t RP = rb.product(false, kWords * 4), RB = rb.readback(kWords * 4);
    rb.copy(RP, RB);
    const PassGraph reader = rb.build();
    const auto product = [&](const char* label) {
        return d->product(d->derivedBudget(), {{SlotKind::Bytes, kWords * 4, {}, "words"}}, label);
    };
    const auto bind = [](const PassGraph& g, uint32_t slot, const std::shared_ptr<Product>& p) {
        Bindings b;
        b.slots.resize(g.slots.size());
        b.slots[slot].product = p;
        return b;
    };
    const auto produce = [&](const std::shared_ptr<Frame>& f, const std::shared_ptr<Product>& p) {
        auto r = d->record(f, producer, bind(producer, P, p));
        load(*r->list(0), 0, 1, kWords);
        if (!longFirst) EXPECT_TRUE(r->list(0)->timestamp(1));
        EXPECT_TRUE(r->list(0)->end());
        return r;
    };
    const auto bytesOf = [&](const std::shared_ptr<Product>& p) {
        auto f = testkit::admit(*d, reader);
        auto r = d->record(f, reader, bind(reader, RP, p));
        auto cap = Captured::on(r, {RB});
        EXPECT_TRUE(r->list(0)->copy(0, 0, 0, kWords * 4));
        EXPECT_TRUE(r->list(0)->end());
        const SegmentRef ref{r, 0};
        const Serial s = d->submit({&ref, 1});
        const Outcome out = s ? outcomeOf(*d, s) : Outcome::Failed;
        f->release();
        return out == Outcome::Completed ? words(cap->get()[0]) : std::vector<uint32_t>{};
    };
    std::vector<uint32_t> aloneWords;
    {
        auto p0 = product("alone");
        auto f = testkit::admit(*d, producer);
        auto r = produce(f, p0);
        const SegmentRef ref{r, 0};
        ASSERT_EQ(outcomeOf(*d, d->submit({&ref, 1})), Outcome::Completed);
        f->release();
        aloneWords = bytesOf(p0);
        ASSERT_FALSE(aloneWords.empty());
    }
    // The long recording: one dispatch, ending in the Timestamp pass when it is the first commit.
    Builder gb;
    const uint32_t gs = gb.scratch(kThreads * 4);
    gb.compute({{gs, W, kStageCompute}});
    if (longFirst) gb.timestamp();
    const PassGraph longGraph = gb.build();
    auto fl = testkit::admit(*d, longGraph), fp = testkit::admit(*d, producer);
    ASSERT_TRUE(fl && fp);
    auto rl = d->record(fl, longGraph);
    load(*rl->list(0), 0, longIters, kThreads);
    if (longFirst) ASSERT_TRUE(rl->list(0)->timestamp(1));
    ASSERT_TRUE(rl->list(0)->end());
    auto innocentP = product("innocent");
    auto ri = produce(fp, innocentP);
    std::atomic<int> innocentOutcome{-1}, longOutcome{-1};
    ri->onSegment([&](SegmentEvent& e) { innocentOutcome = int(e.completion().outcome); });
    rl->onSegment([&](SegmentEvent& e) { longOutcome = int(e.completion().outcome); });
    const uint64_t before = d->errorCount();
    std::vector<SegmentRef> pack;
    if (longFirst) pack = {{rl, 0}, {ri, 0}};
    else pack = {{ri, 0}, {rl, 0}};
    const auto t0 = std::chrono::steady_clock::now();
    const Serial s = d->submit(pack);
    ASSERT_NE(s, 0u) << rl->refusal() << ri->refusal();
    std::printf("[timeout-probe] %s: submitted serial %llu, the long kernel in commit %d of 2\n", which.c_str(),
                (unsigned long long)s, longFirst ? 1 : 2);
    Outcome outcome = Outcome::Completed;
    try {
        outcome = d->wait(s).outcome;
    } catch (const SubmissionFailed& e) {
        outcome = e.outcome;
    }
    d->wait(d->mark());
    std::printf("[timeout-probe] %s: outcome %s after %.1f s\n", which.c_str(),
                outcome == Outcome::Completed ? "Completed" : outcome == Outcome::Failed ? "Failed" : "Invalidated",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    const IncidentRead rd = d->errors(before);
    for (const Incident& i : rd.incidents)
        std::printf("[timeout-probe] %s: incident #%llu %s %s %lld (%s) serials %zu: %s\n", which.c_str(),
                    (unsigned long long)i.id, incidentSourceName(i.source), incidentDomainName(i.domain),
                    (long long)i.code, i.codeName.c_str(), i.serials.size(), i.text.c_str());
    // The watchdog is not deterministic for one long dispatch on the mini (2026-12-14: both children were ended at
    // about 0.1 s at 19:01Z; at 20:32Z one completed its 5 s dispatch in 5.5 s): a submission that completes with
    // nothing counted drew no fault. Its clean side is still asserted (both segments Completed, no incident, the later
    // submission clean, no loss), and the child then reports a skip; the parent counts the children that drew one.
    const bool noFault = rd.incidents.empty() && outcome == Outcome::Completed;
    if (noFault) {
        std::printf("[timeout-probe] %s: no fault arrived (the dispatch completed with no incident)\n", which.c_str());
        EXPECT_EQ(longOutcome.load(), int(Outcome::Completed));
        EXPECT_EQ(innocentOutcome.load(), int(Outcome::Completed));
        EXPECT_EQ(innocentP->state(), ProductState::Complete);
    } else {
        ASSERT_EQ(rd.incidents.size(), 1u) << "one fault, one incident";
        const Incident& i = rd.incidents[0];
        EXPECT_TRUE(i.metalTimeout()) << "not Metal's Timeout as a native value";
        EXPECT_EQ(i.serials, std::vector<Serial>{s});
        const std::string carried = longFirst ? "(commit 1 of 2)" : "(commit 2 of 2)";
        EXPECT_NE(i.text.find(carried), std::string::npos) << "not attributed to the commit that carried the long kernel";
        EXPECT_EQ(outcome, Outcome::Failed);
        // An incident counted against a submission is every one of its segments' (gpu.h, SegmentEvent): the innocent
        // recording's segment is Failed with the long one's, and its product is Failed.
        std::printf("[timeout-probe] %s: segments: the long recording's outcome %d, the innocent one's %d; the innocent "
                    "product %s\n", which.c_str(), longOutcome.load(), innocentOutcome.load(),
                    innocentP->state() == ProductState::Failed ? "Failed" : "not Failed");
        EXPECT_EQ(longOutcome.load(), int(Outcome::Failed));
        EXPECT_EQ(innocentOutcome.load(), int(Outcome::Failed));
        EXPECT_EQ(innocentP->state(), ProductState::Failed);
    }
    fl->release(), fp->release();
    // The fault, if one came, stays inside its submission: a later submission of the same producer completes, with no
    // incident, and gives the bytes it gives alone.
    const uint64_t counted = before + (noFault ? 0 : 1);
    {
        auto again = product("after");
        auto f = testkit::admit(*d, producer);
        ASSERT_TRUE(f);
        auto r = produce(f, again);
        const SegmentRef ref{r, 0};
        const Serial sa = d->submit({&ref, 1});
        ASSERT_NE(sa, 0u) << r->refusal();
        EXPECT_EQ(outcomeOf(*d, sa), Outcome::Completed);
        f->release();
        EXPECT_EQ(bytesOf(again), aloneWords) << "a later submission's bytes differ from the producer's alone";
        EXPECT_EQ(d->errorCount(), counted) << "an incident outside the faulted submission";
        std::printf("[timeout-probe] %s: a later submission %s\n", which.c_str(),
                    d->errorCount() == counted ? "completed clean" : "counted an error");
    }
    if (noFault) {
        std::printf("[timeout-probe] %s: no fault arrived; the clean side held, no loss\n", which.c_str());
        GTEST_SKIP() << "no fault arrived: the watchdog did not end the dispatch";
    }
    std::printf("[timeout-probe] %s: done, no loss\n", which.c_str());
}

TEST(TimeoutProbe, ATimeoutIsOneIncidentOfTheCommitThatReportedIt) {
    if (std::getenv("PALLADION_GPU_CHILD")) GTEST_SKIP() << "in a child";
    const char* on = std::getenv("PALLADION_GPU_TIMEOUT_PROBE");
    if (!on || std::string(on) != "1") GTEST_SKIP() << "on demand: PALLADION_GPU_TIMEOUT_PROBE=1 (Metal, the mini)";
    if (testkit::executor() != "metal") GTEST_SKIP() << "Metal's commit feedback";
    const auto bound = std::chrono::seconds(int(timeoutProbeSeconds()) + 90);
    int faulted = 0;  // children that drew a Timeout and checked the contract on it
    for (const char* which : {"timeout-first", "timeout-second"}) {
        const std::string log = scratchDir() + "/" + which + ".log";
        const auto t0 = Clock::now();
        const int status = runChild("Child.ATimeoutInOneCommit", which, log, bound);
        const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
        const std::string out = slurp(log);
        std::string last;
        for (size_t a = 0, b; a < out.size(); a = b + 1) {
            b = out.find('\n', a);
            if (b == std::string::npos) b = out.size();
            if (b > a) last = out.substr(a, b - a);
        }
        for (size_t a = 0, b; a < out.size(); a = b + 1) {  // its probe lines first, here: the run's log keeps them
            b = out.find('\n', a);
            if (b == std::string::npos) b = out.size();
            if (out.compare(a, 15, "[timeout-probe]") == 0) std::printf("%s\n", out.substr(a, b - a).c_str());
        }
        std::printf("[gpu-battery] %s: %s child: status %d after %.1f s (bound %lld s); its last line: %s\n",
                    testkit::executor().c_str(), which, status, seconds, (long long)bound.count(), last.c_str());
        std::fflush(stdout);
        ASSERT_NE(status, -2) << which << ": the child did not start";
        ASSERT_NE(status, -1) << which << ": ran past its bound and was stopped by its pid\n" << out;
        if (out.find("[gpu] device lost") != std::string::npos ||
            (WIFEXITED(status) && WEXITSTATUS(status) == kDeviceLostExit))
            FAIL() << which << ": the child lost the device (no retry)\n" << out;
        EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << which << ": status " << status << "\n" << out;
        if (out.find("no fault arrived; the clean side held") != std::string::npos) continue;  // no fault to judge
        EXPECT_NE(out.find("done, no loss"), std::string::npos) << which << "\n" << out;
        ++faulted;
    }
    std::printf("[gpu-battery] %s: the probe: %d of 2 children drew a Timeout%s\n", testkit::executor().c_str(), faulted,
                faulted ? "" : ": INCONCLUSIVE");
    // A verdict needs a fault: a run in which no child drew one is INCONCLUSIVE, and fails, so that no one reads it as
    // a pass.
    if (faulted == 0) ADD_FAILURE() << "INCONCLUSIVE: no child drew a Timeout, so nothing of the contract was checked";
}

}  // namespace
}  // namespace palladion::gpu::battery
