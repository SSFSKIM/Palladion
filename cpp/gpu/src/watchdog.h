// What both GPU backends share about not waiting for ever (gpu.h, "Nothing blocks without bound"), carried from
// cpp/rhi (src/common.h, StallClock and stallAbort; written again here, since cpp/gpu links nothing of cpp/rhi).
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace palladion::gpu::detail {

// How long work may be outstanding with no progress before the device aborts the process: a GPU's own watchdog cuts
// off a command buffer that runs too long, so honest work completes something sooner. On Metal it is twice the
// commit-feedback bound, which acts first.
constexpr std::chrono::seconds kStallBound{20};
// On Metal a submission none of whose commits has begun is given six times the bound (120 s) before the queue
// is taken for dead. The bound is a judgement, not a measurement: on a 16 GB Mac bringing a daemon back from swap
// the longest wait seen through was 16 s for 0.1 s of work; the waits the old bound ended have no known length.
// A loss Metal reports ends the process at once (the feedback's handler); this bound is for a queue that says nothing.
constexpr int kServiceBoundFactor = 6;
// Under DeviceOptions::guard every access is checked, and a submission can take a hundred times as long.
constexpr std::chrono::seconds kGuardedStallBound{10 * kStallBound};
// A processor's driver translates a program while it runs it first, a large one in half a minute, draws a frame in minutes beside
// others of its kind, and has no watchdog. Whether anything checks it changes that little.
constexpr std::chrono::seconds kProcessorStallBound{30 * kStallBound};

// The CPU time this process has consumed, all its threads (ns).
uint64_t processCpuNs();

// The time this process's threads have spent runnable and not running, the run-queue wait the system reports (ns):
// Linux, the second field of each of its tasks' /proc/self/task/<tid>/schedstat, summed (a thread that has exited takes
// its figure with it), zero a figure (a young process on an idle host has never waited); macOS, runWaitFromRusage.
// Only differences of it mean anything. kNoRunWait where the system reports none or the read fails.
constexpr uint64_t kNoRunWait = ~uint64_t(0);
uint64_t processRunWaitNs();
// macOS's figure, from one proc_pid_rusage read (mach time units, converted by the timebase `numer`/`denom`): the task's
// runnable time less its CPU time (user and system), since runnable time counts time on a core as well as time waiting
// for one (a thread spinning alone for 1 s read 999.8 ms runnable and 943.7 ms of CPU). The difference is offset by
// kRunWaitOffset: at start-up the CPU time leads (exec's is counted before any runnable time), so it can be negative.
// kNoRunWait where no runnable time is reported.
constexpr uint64_t kRunWaitOffset = uint64_t(1) << 62;
uint64_t runWaitFromRusage(uint64_t runnable, uint64_t onCpu, uint32_t numer, uint32_t denom);
// Linux's figure as a watchdog reads it: each task's wait, by tid, as last read, so that the figure moves by each task's
// own increase. A thread that exits takes only the wait since the last read with it, never what it waited before
// (the plain sum, processRunWaitNs, falls by all of it). A task first seen counts in full.
class TaskWaits {
public:
    // One read's (tid, wait) pairs; the accumulated figure (zero included), or kNoRunWait where nothing was read.
    uint64_t add(const std::vector<std::pair<uint64_t, uint64_t>>& tidWaits);
    uint64_t read();  // /proc/self/task/*/schedstat

private:
    std::unordered_map<uint64_t, uint64_t> last_;
    uint64_t sum_ = 0;
};
using RunWaitSource = std::function<uint64_t()>;
// The source a watchdog relies on, decided once as it starts, where the system is shown to report a wait: Linux, this
// process's task files read and a non-zero slice count among them (runDelayCounted: the kernel keeps the count and
// the delay together, so a delay of zero beside slices is a real zero), a TaskWaits of its own; macOS, a non-zero
// runnable time, processRunWaitNs. Otherwise none, and no stall is named starved or blocked.
RunWaitSource runWaitSource();
// Linux's proof that run delay is counted: some task file was read, and the tasks have run (their slices).
bool runDelayCounted(uint64_t taskFilesRead, uint64_t slices);

// What a stalled process was doing over an interval of `wallNs`, from the CPU time it used and the time its threads
// waited to run. Both are sums over the process's threads, so either can exceed the wall time (eight threads spinning
// use eight times it); the judgement is drawn against the time the threads wanted, CPU plus wait, which does not depend
// on how many there are:
// - Blocked: they wanted less than a quarter of one thread's worth of time. They were asleep: a deadlock, or a device
//   that stopped (a sleeping process wants well under a hundredth: macOS, under 4 ms runnable over 1 s asleep).
// - Starved: at least half of what they wanted went to waiting: the host gave them no more than they waited for, the
//   host's load and no defect of the layer (four threads on one CPU wait three quarters of it).
// - Working: neither; it got most of what it wanted (a spin, or work that is too slow).
// - LittleCpu: under a quarter of a thread's worth of CPU where the wait is not known (kNoRunWait): starved and
//   blocked cannot be told apart, so neither is named. With more CPU than that it is Working. An interval of no length
//   (the bound met at the stall's first observation) names nothing either: LittleCpu, and no longer bound.
enum class StallKind { Working, Starved, Blocked, LittleCpu };
StallKind judgeStall(uint64_t wallNs, uint64_t cpuNs, uint64_t waitNs);
const char* stallKindName(StallKind k);
// A starved stall is given this many times the bound, not for ever; at that the process aborts with the same line.
constexpr int kStarvedBoundFactor = 4;

// The time observed with work outstanding and no progress. A gap between observations longer than kObservedGap (no
// one was observing, or the process was paused) is discounted: it neither counts toward the stall nor resets it.
class StallClock {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr Clock::duration kObservedGap = std::chrono::seconds(2);
    // One observation: `progress` changes whenever work moves; `outstanding`, whether any work is. True once the
    // observed stall has reached `bound`.
    // `cpuNs` is the process's CPU time now (processCpuNs), sampled with each observation so that a stall's line can say
    // how much CPU the process used over it: near the wall time times the threads working, work or starvation; near
    // zero, a deadlock.
    // `waitNs` is the process's run-queue wait now (processRunWaitNs), read with `cpuNs`, or kNoRunWait where it was not
    // read or the read failed. The first observation after the stall began is the start of the interval it is judged
    // over (judged()); one without a wait leaves the wait unknown for the rest of the stall.
    bool observe(uint64_t progress, bool outstanding, Clock::time_point now, Clock::duration bound = kStallBound,
                 uint64_t cpuNs = processCpuNs(), uint64_t waitNs = kNoRunWait) {
        const Clock::duration gap = seen_ ? now - last_ : Clock::duration{};
        const bool wasOutstanding = outstanding_;
        seen_ = true;
        last_ = now;
        outstanding_ = outstanding;
        cpuNow_ = cpuNs;
        // It accrues only while work is outstanding; it restarts at the transition from idle to outstanding, and when
        // the progress value moves.
        if (!outstanding || !wasOutstanding || progress != progress_) {
            progress_ = progress;
            stalled_ = {};
            judgedFrom_ = false, waitKnown_ = true;
            return false;
        }
        if (gap <= kObservedGap) stalled_ += gap;
        if (waitNs == kNoRunWait) waitKnown_ = false;
        if (!judgedFrom_) judgedFrom_ = true, judgedStall_ = stalled_, cpuAtStart_ = cpuNs, waitAtStart_ = waitNs;
        waitNow_ = waitNs;
        return stalled_ >= bound;
    }
    Clock::duration stalled() const { return stalled_; }
    // The figures the stall is judged on, each a difference of two of the watchdog's own reads, the first observation
    // in the stall and the latest: its wall time, CPU time and run-queue wait (ns; the wait kNoRunWait where any read in
    // the stall gave none). A wait that went down is floored at zero: a thread that exited took its own with it (Linux)
    // or the counters' granularity (macOS), and the floor errs toward not starved, so the bound is never lengthened by it.
    struct Judged {
        uint64_t wallNs, cpuNs, waitNs;
    };
    Judged judged() const {
        if (!judgedFrom_) return {0, 0, kNoRunWait};
        const uint64_t wall = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(stalled_ - judgedStall_).count());
        const uint64_t cpu = cpuNow_ > cpuAtStart_ ? cpuNow_ - cpuAtStart_ : 0;
        if (!waitKnown_) return {wall, cpu, kNoRunWait};
        return {wall, cpu, waitNow_ > waitAtStart_ ? waitNow_ - waitAtStart_ : 0};
    }

private:
    bool seen_ = false, outstanding_ = false, judgedFrom_ = false, waitKnown_ = true;
    uint64_t progress_ = 0, cpuNow_ = 0, cpuAtStart_ = 0, waitAtStart_ = 0, waitNow_ = 0;
    Clock::duration judgedStall_{};
    Clock::time_point last_{};
    Clock::duration stalled_{};
};

// What the core publishes for its backend's watchdog: stored by the core as it makes and delivers submissions, loaded by
// the watchdog's thread with no lock (the completion thread, which delivers, may be the thread that is stuck).
struct DeliveryProgress {
    std::atomic<uint64_t> firstMark{0};  // the last mark to stand first in line: already finished, no GPU work
    std::atomic<uint64_t> made{0};       // the newest serial made (a submission or a mark)
    std::atomic<uint64_t> delivered{0};  // every serial up to it delivered (its hooks and waiters called)
    std::atomic<uint64_t> count{0};      // submissions delivered since the device opened (delivery's rate)
};

// The bound on delivery (gpu.h, "Nothing blocks without bound"): a submission made and not delivered, with no delivery
// progress for the bound, aborts by name, whether or not the device has ended it. Judged on the backend's watchdog
// thread, one observation per wake, from DeliveryProgress and the device's own count of what it has ended (read with
// no lock: a semaphore's or a shared event's value), so it holds when the completion thread is the one stuck. A user's
// hook gets no exemption: a hook that runs past the bound holds delivery, and the line names that case.
class DeliveryWatch {
public:
    using Clock = StallClock::Clock;
    static constexpr Clock::duration kRateWindow = std::chrono::seconds(60);
    // `runWait`: where the process's run-queue wait is read (runWaitSource, decided as the watchdog starts; null, none).
    // It is read on this thread only while a stall runs: an observation with work outstanding and no delivery since the
    // last.
    explicit DeliveryWatch(RunWaitSource runWait = runWaitSource()) : runWait_(runWait) {}
    // Where the backend sees service separately: the latest serial it has seen begin, and the serial of a
    // commit that ended since the last observation (zero for none).
    struct Service {
        uint64_t began, moved = 0;
    };
    // The first sign of service and each end of a commit of the oldest undelivered submission start the ordinary
    // bound afresh. Once every commit of that submission has ended, only its delivery restarts the bound. Without
    // a start counter the ordinary bound runs from the outset. True at the bound, with the abort's line.
    bool observe(const DeliveryProgress& p, uint64_t deviceEnded, Clock::time_point now, char* line, size_t size,
                 const char* api, Clock::duration bound = kStallBound, uint64_t cpuNs = processCpuNs(),
                 std::optional<Service> service = {});
    // A wait for service is reported at the ordinary bound and at each doubling before the abort.
    struct Notice {
        uint64_t serial;
        double seconds;
    };
    std::optional<Notice> serviceNotice();
    // Delivered in the last whole window of kRateWindow before now (delivery's rate), and since that window ended.
    uint64_t lastWindow() const { return lastWindow_; }
    // The periodic line, from the same wake (only where deliveryLinesAsked()): once `every` has passed since the last
    // line, the count delivered since it, the serial delivered through, and the count outstanding. Nothing while nothing
    // is outstanding and nothing was delivered since the last line, so an idle device stays silent. True with the line
    // written to `line`.
    bool periodic(const DeliveryProgress& p, Clock::time_point now, char* line, size_t size, const char* api,
                  Clock::duration every = kRateWindow);

private:
    RunWaitSource runWait_;
    uint64_t lastDelivered_ = 0;
    bool waiting_ = false;
    Clock::duration reportAt_{};
    uint64_t served_ = 0;
    StallClock stall_;
    bool marked_ = false;
    Clock::time_point markAt_{};
    uint64_t markCount_ = 0, lastWindow_ = 0;
    bool lined_ = false;
    Clock::time_point lineAt_{};
    uint64_t lineCount_ = 0;
};

// Whether this process asked for the periodic delivery line (PALLADION_GPU_DELIVERY_LINES=1: run_battery.sh and the
// test wrappers set it; a render's output never carries it otherwise).
bool deliveryLinesAsked();
// Whether this process asked for marks (PALLADION_MARKS=1): the Vulkan backend then writes a timestamp after each
// dispatch, draw, copy and fill (indexed draws: after each run of one pipeline's), and as the delivery watchdog ends the
// process it first prints, for each submission outstanding on the device, how many were written and the work around the
// first that was not (marksReport): where a stalled device stands. Read once as a device opens. Unset, nothing is
// recorded. Metal has no such marks and ignores it.
bool marksAsked();
// Whether this process asked what the driver made of each pipeline (PALLADION_GPU_FIGURES=1): the Vulkan backend then
// prints a line for each as it is built, `[gpu][vulkan] figures <module> <entry>: made in 412 ms ...; Register Count=80; ...`
// (what a figure means and how to read it: docs/gpu-figures.md). Read once as a device opens. Such pipelines are built and cached apart from the
// others; what they draw is the same. Metal gives no such figures and ignores it.
bool figuresAsked();
struct MarkState {
    const std::string* name;  // the work it follows
    bool done;                // the device wrote it: that work and all before it completed
};
// One submission's marks, in its order, as those lines: the totals and the first mark not done; then the marks around
// it, two entries before and two after, neighbours of one name and state as one entry with its count. `leftOut`: work
// that got no mark.
std::string marksReport(const char* api, uint64_t serial, std::span<const MarkState> marks, uint64_t leftOut);
// A watchdog's line on stderr, written only where the write cannot wait on a reader (a regular file, or fd 2 made
// non-blocking for the write): the watchdog's thread never blocks on a full pipe.
void watchdogWrite(const char* text, size_t n);

// The stamps a backend's observer of device ends writes (BackendImpl::observeDeviceEnds: a wait-only thread that takes no
// lock of the layer's and calls nothing of the core) and its delivering thread reads, by serial. The last `N` serials'
// stamps are kept. A stamp is read only if its slot names the serial on both sides of the read (the writer clears the
// slot's serial first), so a stamp overwritten by a serial N later, never written (the observer started late, or lost
// the race to the reader), or being written reads as none (0), never as a wrong time. More than N serials outstanding
// at once lose the oldest ones' stamps that way. Its premise: each serial is put at most once in a ring's lifetime (a
// device never reuses a serial), which is what makes a read right or none.
template <size_t N>
class EndStamps {
public:
    void put(uint64_t serial, uint64_t ns) {
        Slot& e = slots_[serial % N];
        e.serial.store(0);  // being written: a reader in between finds none
        e.ns.store(ns);
        e.serial.store(serial);
    }
    uint64_t get(uint64_t serial) const {
        const Slot& e = slots_[serial % N];
        if (e.serial.load() != serial) return 0;
        const uint64_t ns = e.ns.load();
        return e.serial.load() == serial ? ns : 0;
    }

private:
    struct Slot {
        std::atomic<uint64_t> serial{0}, ns{0};
    };
    std::array<Slot, N> slots_;
};

// The delivery watchdog's line (`api`: "vulkan", "metal" or "trace"), into `out` (snprintf's return).
// `bound` is the bound that was reached; `kind` names what the process did over the stall (judgeStall).
int deliveryStallLine(char* out, size_t size, const char* api, const StallClock& stall, uint64_t delivered,
                      uint64_t made, uint64_t deviceEnded, uint64_t lastWindow, uint64_t sinceWindow,
                      StallClock::Clock::duration bound, StallKind kind, const char* state);

// The stall abort: a best-effort diagnostic on stderr that cannot block (a full pipe drops it), then SIGABRT, raised so
// that it takes no stdio lock (status 134, as abort()). On an
// Apple GPU an abort does not free a command buffer that loops: the process can stay in its exiting state, holding the
// GPU, for many minutes (gpu.h); the battery's script refuses to start behind such a process.
[[noreturn]] void stallAbort(const char* format, ...) __attribute__((format(printf, 1, 2)));

// A lost device ends the process (gpu.h, kDeviceLostExit), on the thread that detected it: one reason line, written
// with a single unbuffered write that cannot block (watchdogWrite), then _exit(kDeviceLostExit). No exit handler,
// static destructor or GPU teardown runs, no callback is called and no lock is taken: it may run under any lock of the
// layer's, or after a heap fault, so the line is built in a fixed stack buffer. The line:
//   [gpu] device lost: <backend> <result> (<domain>/<code>) serial <n|unknown>: <detail>
// `serial` 0 is unknown.
[[noreturn]] void deviceLost(const char* backend, const char* result, const char* domain, long code, uint64_t serial,
                             const char* detail);
// As deviceLost, for a loss whose fault may be the layer's own (an exception out of a backend's submit): the same line,
// then SIGABRT as stallAbort raises it (raiseAbort), for a dump.
[[noreturn]] void deviceLostByFault(const char* backend, const char* result, const char* domain, long code,
                                    uint64_t serial, const char* detail);
// SIGABRT's default action, unblocked and raised, taking no lock (stallAbort's end).
[[noreturn]] void raiseAbort();


}  // namespace palladion::gpu::detail
