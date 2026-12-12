#include "watchdog.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace palladion::gpu::detail {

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
