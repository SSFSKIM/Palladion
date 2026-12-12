#include "watchdog.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include <ctime>

namespace palladion::gpu::detail {

uint64_t processCpuNs() {
    timespec ts{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0) return 0;
    return uint64_t(ts.tv_sec) * 1'000'000'000ull + uint64_t(ts.tv_nsec);
}

bool DeliveryWatch::observe(const DeliveryProgress& p, uint64_t deviceEnded, Clock::time_point now, char* line,
                            size_t size, const char* api, Clock::duration bound, uint64_t cpuNs) {
    const uint64_t delivered = p.delivered.load(std::memory_order_acquire);
    const uint64_t made = p.made.load(std::memory_order_acquire);
    const uint64_t count = p.count.load(std::memory_order_relaxed);
    if (!marked_) marked_ = true, markAt_ = now, markCount_ = count;
    if (now - markAt_ >= kRateWindow) lastWindow_ = count - markCount_, markAt_ = now, markCount_ = count;
    if (!stall_.observe(delivered, made > delivered, now, bound, cpuNs)) return false;
    deliveryStallLine(line, size, api, stall_, delivered, made, deviceEnded, lastWindow_, count - markCount_, bound);
    return true;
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

int deliveryStallLine(char* out, size_t size, const char* api, const StallClock& stall, uint64_t delivered,
                      uint64_t made, uint64_t deviceEnded, uint64_t lastWindow, uint64_t sinceWindow,
                      StallClock::Clock::duration bound) {
    const uint64_t oldest = delivered + 1;
    return std::snprintf(
        out, size,
        "[gpu][%s] watchdog: submission %llu is %s, with no delivery progress for %.1f s (delivered through %llu, made "
        "through %llu, the device ended through %llu; %llu delivered in the last minute, %llu since; bound %.0f s; the "
        "process used %.1f s of CPU over the stall): aborting (crash-only)\n",
        api, (unsigned long long)oldest,
        deviceEnded >= oldest ? "finished on the device and not delivered" : "outstanding on the device",
        std::chrono::duration<double>(stall.stalled()).count(), (unsigned long long)delivered,
        (unsigned long long)made, (unsigned long long)deviceEnded, (unsigned long long)lastWindow,
        (unsigned long long)sinceWindow, std::chrono::duration<double>(bound).count(),
        double(stall.cpuOverStall()) / 1e9);
}

void stallAbort(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    if (n > 0) watchdogWrite(text, std::min<size_t>(size_t(n), sizeof text - 1));
    std::abort();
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
