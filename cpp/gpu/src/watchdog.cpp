#include "watchdog.h"

#include "palladion/gpu/gpu.h"  // kDeviceLostExit

#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#endif

#include <algorithm>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include <ctime>
#include <memory>

namespace palladion::gpu::detail {

uint64_t processCpuNs() {
    timespec ts{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return 0;
    return uint64_t(ts.tv_sec) * 1'000'000'000ull + uint64_t(ts.tv_nsec);
}

namespace {
// Each of this process's tasks' run-queue wait (the second field of its schedstat), as (tid, ns), and the sum of their
// slice counts (the third: times run on a CPU); false where none could be read.
bool taskWaits(std::vector<std::pair<uint64_t, uint64_t>>& out, uint64_t* slices = nullptr) {
    out.clear();
    if (slices) *slices = 0;
#if defined(__linux__)
    DIR* dir = opendir("/proc/self/task");
    if (!dir) return false;
    while (const dirent* e = readdir(dir)) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[64], text[128];
        std::snprintf(path, sizeof path, "/proc/self/task/%s/schedstat", e->d_name);
        const int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;  // the thread exited after it was listed
        const ssize_t n = read(fd, text, sizeof text - 1);
        close(fd);
        if (n <= 0) continue;
        text[n] = 0;
        unsigned long long onCpu = 0, waiting = 0, runs = 0;
        if (std::sscanf(text, "%llu %llu %llu", &onCpu, &waiting, &runs) != 3) continue;
        out.emplace_back(std::strtoull(e->d_name, nullptr, 10), waiting);
        if (slices) *slices += runs;
    }
    closedir(dir);
#endif
    return !out.empty();
}
}  // namespace

uint64_t TaskWaits::add(const std::vector<std::pair<uint64_t, uint64_t>>& tidWaits) {
    if (tidWaits.empty()) return kNoRunWait;  // nothing read; zero is a figure (a task that never waited)
    std::unordered_map<uint64_t, uint64_t> now;
    now.reserve(tidWaits.size());
    for (const auto& [tid, wait] : tidWaits) {
        const auto it = last_.find(tid);
        sum_ += it == last_.end() ? wait : wait > it->second ? wait - it->second : 0;
        now.emplace(tid, wait);
    }
    last_ = std::move(now);
    return sum_;
}

uint64_t TaskWaits::read() {
    std::vector<std::pair<uint64_t, uint64_t>> w;
    return taskWaits(w) ? add(w) : kNoRunWait;
}

uint64_t processRunWaitNs() {
    uint64_t sum = 0;
#if defined(__linux__)
    std::vector<std::pair<uint64_t, uint64_t>> w;
    if (!taskWaits(w)) return kNoRunWait;
    for (const auto& tw : w) sum += tw.second;
    return sum;  // zero is a figure here: a young process on an idle host has never waited
#elif defined(__APPLE__)
    rusage_info_v4 ri{};
    if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&ri)) != 0) return kNoRunWait;
    static const mach_timebase_info_data_t tb = [] {
        mach_timebase_info_data_t t{};
        mach_timebase_info(&t);
        return t;
    }();
    return runWaitFromRusage(ri.ri_runnable_time, ri.ri_user_time + ri.ri_system_time, tb.numer, tb.denom);
#endif
    return sum ? sum : kNoRunWait;
}

uint64_t runWaitFromRusage(uint64_t runnable, uint64_t onCpu, uint32_t numer, uint32_t denom) {
    if (runnable == 0 || denom == 0) return kNoRunWait;
    const auto toNs = [&](uint64_t t) { return int64_t((unsigned __int128)t * numer / denom); };
    return uint64_t(int64_t(kRunWaitOffset) + toNs(runnable) - toNs(onCpu));
}


bool runDelayCounted(uint64_t taskFilesRead, uint64_t slices) { return taskFilesRead > 0 && slices > 0; }

RunWaitSource runWaitSource() {
#if defined(__linux__)
    // The slice count and the run delay are kept together (sched_info): a task that has run with a delay of zero has
    // truly not waited (a young process on an idle host), and one that shows slices proves the delay is counted.
    std::vector<std::pair<uint64_t, uint64_t>> w;
    uint64_t slices = 0;
    if (!taskWaits(w, &slices) || !runDelayCounted(w.size(), slices)) return {};
    return [t = std::make_shared<TaskWaits>()] { return t->read(); };
#else
    if (processRunWaitNs() == kNoRunWait) return {};
    return &processRunWaitNs;
#endif
}

StallKind judgeStall(uint64_t wallNs, uint64_t cpuNs, uint64_t waitNs) {
    if (wallNs == 0) return StallKind::LittleCpu;  // no interval yet (the bound met at the stall's first observation)
    const uint64_t quarter = wallNs / 4;
    if (waitNs == kNoRunWait) return cpuNs >= quarter ? StallKind::Working : StallKind::LittleCpu;
    if (cpuNs + waitNs < quarter) return StallKind::Blocked;
    return waitNs >= cpuNs ? StallKind::Starved : StallKind::Working;
}

const char* stallKindName(StallKind k) {
    switch (k) {
    case StallKind::Working: return "working";
    case StallKind::Starved: return "starved";
    case StallKind::Blocked: return "blocked";
    case StallKind::LittleCpu: return "little CPU";
    }
    return "?";
}

bool DeliveryWatch::observe(const DeliveryProgress& p, uint64_t deviceEnded, Clock::time_point now, char* line,
                            size_t size, const char* api, Clock::duration bound, uint64_t cpuNs,
                            std::optional<Service> service) {
    const uint64_t delivered = p.delivered.load(std::memory_order_acquire);
    const uint64_t made = p.made.load(std::memory_order_acquire);
    const uint64_t count = p.count.load(std::memory_order_relaxed);
    if (!marked_) marked_ = true, markAt_ = now, markCount_ = count;
    if (now - markAt_ >= kRateWindow) lastWindow_ = count - markCount_, markAt_ = now, markCount_ = count;
    // An end is evidence of a start too: the counters are read separately, and a mark has no work to start.
    // The first sign of service restarts the clock, including the CPU and run-queue samples it judges a stall by.
    if (service) served_ = std::max({served_, service->began, service->moved, deviceEnded});
    const bool mark = service && p.firstMark.load(std::memory_order_relaxed) == delivered + 1;
    const bool waiting = made > delivered && service && !mark && served_ <= delivered;
    if ((waiting_ && !waiting) || (service && service->moved == delivered + 1)) stall_ = {};
    if (!waiting_ || delivered != lastDelivered_) reportAt_ = bound;
    waiting_ = waiting;
    if (waiting) bound *= kServiceBoundFactor;
    // The run-queue wait is read only while a stall runs (work outstanding, nothing delivered since the last wake).
    const bool stalling = made > delivered && delivered == lastDelivered_;
    lastDelivered_ = delivered;
    const uint64_t wait = stalling && runWait_ ? runWait_() : kNoRunWait;
    if (!stall_.observe(delivered, made > delivered, now, bound, cpuNs, wait)) return false;
    // Where no run-queue wait is relied on, or a read of it failed in the stall, none is judged: little CPU names
    // neither starved nor blocked, and the bound is not lengthened.
    const StallClock::Judged j = stall_.judged();
    const StallKind kind = judgeStall(j.wallNs, j.cpuNs, runWait_ ? j.waitNs : kNoRunWait);
    if (!waiting && kind == StallKind::Starved) {
        bound *= kStarvedBoundFactor;
        if (stall_.stalled() < bound) return false;
    }
    const char* state = mark                    ? "a mark awaiting delivery"
                        : deviceEnded > delivered ? "finished on the device and not delivered"
                        : waiting              ? "waiting for the device to begin"
                        : service              ? "begun on the device and not finished"
                                               : "outstanding on the device";
    deliveryStallLine(line, size, api, stall_, delivered, made, deviceEnded, lastWindow_, count - markCount_,
                      bound, kind, state);
    return true;
}

std::optional<DeliveryWatch::Notice> DeliveryWatch::serviceNotice() {
    if (!waiting_ || stall_.stalled() < reportAt_) return {};
    reportAt_ *= 2;
    return Notice{lastDelivered_ + 1, std::chrono::duration<double>(stall_.stalled()).count()};
}

bool DeliveryWatch::periodic(const DeliveryProgress& p, Clock::time_point now, char* line, size_t size,
                             const char* api, Clock::duration every) {
    const uint64_t count = p.count.load(std::memory_order_relaxed);
    if (!lined_) {
        lined_ = true, lineAt_ = now, lineCount_ = count;
        return false;
    }
    if (now - lineAt_ < every) return false;
    const uint64_t delivered = p.delivered.load(std::memory_order_acquire);
    const uint64_t made = p.made.load(std::memory_order_acquire);
    const uint64_t since = count - lineCount_, outstanding = made > delivered ? made - delivered : 0;
    const double seconds = std::chrono::duration<double>(now - lineAt_).count();
    lineAt_ = now, lineCount_ = count;
    if (!since && !outstanding) return false;  // idle: silent
    std::snprintf(line, size, "[gpu][%s] delivery: %llu delivered in the last %.1f s, through serial %llu; %llu outstanding\n",
                  api, (unsigned long long)since, seconds, (unsigned long long)delivered, (unsigned long long)outstanding);
    return true;
}

bool deliveryLinesAsked() {
    const char* v = std::getenv("PALLADION_GPU_DELIVERY_LINES");
    return v && v[0] == '1' && v[1] == 0;
}

bool marksAsked() {
    const char* v = std::getenv("PALLADION_MARKS");
    return v && v[0] == '1' && v[1] == 0;
}

bool figuresAsked() {
    const char* v = std::getenv("PALLADION_GPU_FIGURES");
    return v && v[0] == '1' && v[1] == 0;
}

std::string marksReport(const char* api, uint64_t serial, std::span<const MarkState> marks, uint64_t leftOut) {
    size_t done = 0, first = marks.size();  // the first not done
    for (size_t i = 0; i < marks.size(); ++i) {
        if (marks[i].done) ++done;
        else if (first == marks.size()) first = i;
    }
    std::string out = std::string("[gpu][") + api + "] marks: submission " + std::to_string(serial) + ": " +
                      std::to_string(done) + " of " + std::to_string(marks.size()) + " done";
    if (first < marks.size()) out += "; the first not done is number " + std::to_string(first + 1) + ", " + *marks[first].name;
    if (leftOut) out += "; " + std::to_string(leftOut) + " more pieces of work got no mark";
    out += "\n";
    if (first == marks.size()) return out;
    // Runs of one name and state, as [begin, end): the one the first mark not done begins, and two on either side.
    const auto same = [&](size_t a, size_t b) { return marks[a].done == marks[b].done && *marks[a].name == *marks[b].name; };
    size_t begin = first;
    for (int runs = 0; runs < 2 && begin > 0; ++runs)
        for (--begin; begin > 0 && same(begin - 1, begin);) --begin;
    for (int after = 0; begin < marks.size() && after < 3;) {
        size_t end = begin + 1;
        while (end < marks.size() && same(begin, end)) ++end;
        out += std::string(marks[begin].done ? "    done      " : "    not done  ") + *marks[begin].name;
        if (end - begin > 1) out += " x " + std::to_string(end - begin);
        out += "\n";
        if (begin >= first) ++after;
        begin = end;
    }
    return out;
}

int deliveryStallLine(char* out, size_t size, const char* api, const StallClock& stall, uint64_t delivered,
                      uint64_t made, uint64_t deviceEnded, uint64_t lastWindow, uint64_t sinceWindow,
                      StallClock::Clock::duration bound, StallKind kind, const char* state) {
    const uint64_t oldest = delivered + 1;
    char waited[96];
    const uint64_t wait = stall.judged().waitNs;
    if (kind == StallKind::LittleCpu || wait == kNoRunWait) std::snprintf(waited, sizeof waited, "no run-queue wait known");
    else std::snprintf(waited, sizeof waited, "its threads waited %.1f s to run", double(wait) / 1e9);
    return std::snprintf(
        out, size,
        "[gpu][%s] watchdog: submission %llu is %s, with no delivery progress for %.1f s (delivered through %llu, made "
        "through %llu, the device ended through %llu; %llu delivered in the last minute, %llu since; bound %.0f s%s; the "
        "process used %.1f s of CPU over the stall and %s: %s): aborting (crash-only)\n",
        api, (unsigned long long)oldest, state,
        std::chrono::duration<double>(stall.stalled()).count(), (unsigned long long)delivered,
        (unsigned long long)made, (unsigned long long)deviceEnded, (unsigned long long)lastWindow,
        (unsigned long long)sinceWindow, std::chrono::duration<double>(bound).count(),
        kind == StallKind::Starved ? ", given to a starved process" : "", double(stall.judged().cpuNs) / 1e9, waited,
        stallKindName(kind));
}

void stallAbort(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (n > 0) watchdogWrite(text, std::min<size_t>(size_t(n), sizeof text - 1));
    raiseAbort();
}

namespace {
// The loss's reason line (deviceLost), built in a fixed stack buffer and written once.
void writeLossLine(const char* backend, const char* result, const char* domain, long code, uint64_t serial,
                   const char* detail) {
    char text[1024];
    char at[32];
    if (serial) std::snprintf(at, sizeof at, "%llu", (unsigned long long)serial);
    else std::snprintf(at, sizeof at, "unknown");
    const int n = std::snprintf(text, sizeof text, "[gpu] device lost: %s %s (%s/%ld) serial %s: %s\n", backend, result,
                                domain, code, at, detail ? detail : "");
    if (n > 0) {
        size_t len = std::min<size_t>(size_t(n), sizeof text - 1);
        text[len - 1] = '\n';  // one line, also when cut short
        watchdogWrite(text, len);
    }
}
}  // namespace

void deviceLost(const char* backend, const char* result, const char* domain, long code, uint64_t serial,
                const char* detail) {
    writeLossLine(backend, result, domain, code, serial, detail);
    _exit(kDeviceLostExit);
}

void deviceLostByFault(const char* backend, const char* result, const char* domain, long code, uint64_t serial,
                       const char* detail) {
    writeLossLine(backend, result, domain, code, serial, detail);
    raiseAbort();
}

void raiseAbort() {
    // Not std::abort(): an abort may flush stdio (POSIX allows it, and macOS's does), and a flush can wait on a stream's
    // lock another thread holds, on the one path that must always end the process. SIGABRT's default action, raised
    // here with nothing blocking or catching it, ends it as abort() would (status 134, an abort's crash report, which
    // the battery's script and anything reading exit codes expect) and takes no lock.
    std::signal(SIGABRT, SIG_DFL);
    sigset_t abrt;
    sigemptyset(&abrt);
    sigaddset(&abrt, SIGABRT);
    pthread_sigmask(SIG_UNBLOCK, &abrt, nullptr);
    std::raise(SIGABRT);
    _exit(134);  // not reached: the signal's default action ends the process
}


void watchdogWrite(const char* text, size_t n) {
    // Written only where the write cannot wait on a reader: a regular file, or anything else once fd 2 is made
    // non-blocking (cpp/rhi's rule, carried). SIGPIPE is blocked on this thread, so a reader that has gone only fails
    // the write.
    sigset_t sigpipe;
    sigemptyset(&sigpipe);
    sigaddset(&sigpipe, SIGPIPE);
    (void)pthread_sigmask(SIG_BLOCK, &sigpipe, nullptr);
    struct stat st{};
    const bool regular = fstat(STDERR_FILENO, &st) == 0 && S_ISREG(st.st_mode);
    const int flags = regular ? -1 : fcntl(STDERR_FILENO, F_GETFL);
    const bool nonBlocking = flags != -1 && fcntl(STDERR_FILENO, F_SETFL, flags | O_NONBLOCK) != -1;
    if (regular || nonBlocking) (void)!write(STDERR_FILENO, text, n);
    if (nonBlocking) (void)fcntl(STDERR_FILENO, F_SETFL, flags);
}

}  // namespace palladion::gpu::detail
