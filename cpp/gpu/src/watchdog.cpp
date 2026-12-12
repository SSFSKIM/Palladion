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

int stallLine(char* out, size_t size, const char* api, const StallClock& stall, uint64_t done, uint64_t submitted) {
    return std::snprintf(out, size,
                         "[gpu][%s] watchdog: submission %llu is outstanding with no progress observed for %.1f s "
                         "(completed through %llu, last submitted %llu; bound %lld s; the process used %.1f s of CPU over "
                         "the stall): aborting (crash-only)\n",
                         api, (unsigned long long)(done + 1), std::chrono::duration<double>(stall.stalled()).count(),
                         (unsigned long long)done, (unsigned long long)submitted, (long long)kStallBound.count(),
                         double(stall.cpuOverStall()) / 1e9);
}

void stallAbort(const char* format, ...) {
    char text[512];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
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
    if (n > 0 && (regular || nonBlocking))
        (void)!write(STDERR_FILENO, text, std::min<size_t>(size_t(n), sizeof text - 1));
    if (nonBlocking) (void)fcntl(STDERR_FILENO, F_SETFL, flags);
    std::abort();
}

}  // namespace palladion::gpu::detail
