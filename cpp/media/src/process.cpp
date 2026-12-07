#include "palladion/media/process.h"

#include <cerrno>
#include <condition_variable>
#include <csignal>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace palladion::media {
namespace {

constexpr size_t kTail = 8192;

void keepTail(std::string& s, const char* data, size_t n) {
    s.append(data, n);
    if (s.size() > 2 * kTail) s.erase(0, s.size() - kTail);
}

std::string describeStatus(int status) {
    if (WIFEXITED(status)) return "exited with status " + std::to_string(WEXITSTATUS(status));
    if (WIFSIGNALED(status)) return "killed by signal " + std::to_string(WTERMSIG(status));
    return "ended with wait status " + std::to_string(status);
}

// Spawns `exe` with the given descriptors as its standard input, output and error (-1: /dev/null).
pid_t spawn(const std::string& exe, const std::vector<std::string>& args, int in, int out, int err,
            const std::vector<int>& closeInChild, std::string* error) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(exe.c_str()));
    for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    const int fds[3] = {in, out, err};
    for (int i = 0; i < 3; ++i) {
        if (fds[i] >= 0)
            posix_spawn_file_actions_adddup2(&fa, fds[i], i);
        else
            posix_spawn_file_actions_addopen(&fa, i, "/dev/null", i ? O_WRONLY : O_RDONLY, 0);
    }
    for (int fd : closeInChild) posix_spawn_file_actions_addclose(&fa, fd);
    // The child starts with default signal handling, whatever the parent ignores or blocks.
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    sigset_t none, all;
    sigemptyset(&none);
    sigfillset(&all);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &all);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t pid = -1;
    const int rc = posix_spawnp(&pid, exe.c_str(), &fa, &attr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    if (rc != 0) {
        if (error) *error = "cannot start " + exe + ": " + std::strerror(rc);
        return -1;
    }
    return pid;
}

int waitFor(pid_t pid) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR) return -1;
    return status;
}

}  // namespace

struct ChildProcess::Impl {
    std::string exe;
    pid_t pid = -1;
    int in = -1, errRead = -1;
    std::thread writer, reader;
    mutable std::mutex m;
    std::condition_variable cv;
    std::deque<std::vector<uint8_t>> queue;
    bool closing = false, broken = false;
    std::string errTail, end;
    int status = -1;
    bool waited = false;

    void writeLoop() {
        // A child that stops reading must not kill this process: SIGPIPE is blocked on this thread (and on Apple
        // turned off for the descriptor), so a write past the child's end fails with EPIPE instead.
        sigset_t pipe;
        sigemptyset(&pipe);
        sigaddset(&pipe, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
        for (;;) {
            std::vector<uint8_t> bytes;
            {
                std::unique_lock lock(m);
                cv.wait(lock, [&] { return !queue.empty() || closing; });
                if (queue.empty()) break;
                bytes = std::move(queue.front());
                queue.pop_front();
            }
            cv.notify_all();
            size_t done = 0;
            while (done < bytes.size() && !broken) {
                const ssize_t n = ::write(in, bytes.data() + done, bytes.size() - done);
                if (n > 0) {
                    done += size_t(n);
                } else if (n < 0 && errno != EINTR) {
                    std::lock_guard lock(m);
                    broken = true;
                    end = std::string("writing to it failed: ") + std::strerror(errno);
                }
            }
            if (broken) {
#ifndef __APPLE__
                const timespec zero{0, 0};
                sigtimedwait(&pipe, nullptr, &zero);  // the SIGPIPE pending on this thread, if any
#endif
                std::lock_guard lock(m);
                queue.clear();
                cv.notify_all();
            }
        }
        ::close(in);
        in = -1;
    }
    void readLoop() {
        char buf[4096];
        for (;;) {
            const ssize_t n = ::read(errRead, buf, sizeof buf);
            if (n > 0) {
                std::lock_guard lock(m);
                keepTail(errTail, buf, size_t(n));
            } else if (n == 0 || errno != EINTR) {
                break;
            }
        }
        ::close(errRead);
    }
};

ChildProcess::ChildProcess(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

std::unique_ptr<ChildProcess> ChildProcess::start(const std::string& exe, const std::vector<std::string>& args,
                                                  std::string* error) {
    int inPipe[2], errPipe[2];
    if (pipe(inPipe) != 0) {
        if (error) *error = std::string("pipe: ") + std::strerror(errno);
        return nullptr;
    }
    if (pipe(errPipe) != 0) {
        if (error) *error = std::string("pipe: ") + std::strerror(errno);
        ::close(inPipe[0]), ::close(inPipe[1]);
        return nullptr;
    }
    // Our ends must not leak into this child or any other.
    for (int fd : {inPipe[1], errPipe[0]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef __APPLE__
    fcntl(inPipe[1], F_SETNOSIGPIPE, 1);
#endif
    auto impl = std::make_unique<Impl>();
    impl->exe = exe;
    impl->pid = spawn(exe, args, inPipe[0], -1, errPipe[1], {inPipe[1], errPipe[0]}, error);
    ::close(inPipe[0]);
    ::close(errPipe[1]);
    if (impl->pid < 0) {
        ::close(inPipe[1]), ::close(errPipe[0]);
        return nullptr;
    }
    impl->in = inPipe[1];
    impl->errRead = errPipe[0];
    Impl* p = impl.get();
    impl->writer = std::thread([p] { p->writeLoop(); });
    impl->reader = std::thread([p] { p->readLoop(); });
    return std::unique_ptr<ChildProcess>(new ChildProcess(std::move(impl)));
}

ChildProcess::~ChildProcess() {
    if (impl_ && !impl_->waited) close();
}

bool ChildProcess::write(std::vector<uint8_t> bytes) {
    Impl& I = *impl_;
    std::unique_lock lock(I.m);
    I.cv.wait(lock, [&] { return I.queue.size() < maxQueued || I.broken; });
    if (I.broken || I.closing) return false;
    I.queue.push_back(std::move(bytes));
    I.cv.notify_all();
    return true;
}

bool ChildProcess::close() {
    Impl& I = *impl_;
    if (I.waited) return !I.broken && WIFEXITED(I.status) && WEXITSTATUS(I.status) == 0;
    {
        std::lock_guard lock(I.m);
        I.closing = true;
    }
    I.cv.notify_all();
    I.writer.join();
    I.status = waitFor(I.pid);
    I.reader.join();
    I.waited = true;
    std::lock_guard lock(I.m);
    const bool ok = !I.broken && I.status >= 0 && WIFEXITED(I.status) && WEXITSTATUS(I.status) == 0;
    const std::string how = I.status < 0 ? "could not be waited for" : describeStatus(I.status);
    I.end = I.end.empty() ? how : I.end + "; " + how;
    return ok;
}

std::string ChildProcess::diagnostics() const {
    std::lock_guard lock(impl_->m);
    std::string s = impl_->exe + (impl_->end.empty() ? " is running" : " " + impl_->end);
    if (!impl_->errTail.empty()) s += "; its standard error ends:\n" + impl_->errTail;
    return s;
}

RunResult run(const std::string& exe, const std::vector<std::string>& args) {
    RunResult r;
    int outPipe[2], errPipe[2];
    if (pipe(outPipe) != 0) return r;
    if (pipe(errPipe) != 0) {
        ::close(outPipe[0]), ::close(outPipe[1]);
        return r;
    }
    for (int fd : {outPipe[0], errPipe[0]}) fcntl(fd, F_SETFD, FD_CLOEXEC);
    std::string error;
    const pid_t pid = spawn(exe, args, -1, outPipe[1], errPipe[1], {outPipe[0], errPipe[0]}, &error);
    ::close(outPipe[1]);
    ::close(errPipe[1]);
    if (pid < 0) {
        ::close(outPipe[0]), ::close(errPipe[0]);
        r.err = error;
        return r;
    }
    // Both pipes are drained together, so a child filling one while we read the other cannot stall.
    pollfd fds[2] = {{outPipe[0], POLLIN, 0}, {errPipe[0], POLLIN, 0}};
    std::string* dst[2] = {&r.out, &r.err};
    int open = 2;
    char buf[65536];
    while (open > 0) {
        if (poll(fds, 2, -1) < 0) {
            if (errno == EINTR) continue;
            break;
        }
        for (int i = 0; i < 2; ++i) {
            if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const ssize_t n = ::read(fds[i].fd, buf, sizeof buf);
            if (n > 0) {
                dst[i]->append(buf, size_t(n));
            } else if (n == 0 || errno != EINTR) {
                ::close(fds[i].fd);
                fds[i].fd = -1;
                --open;
            }
        }
    }
    for (pollfd& p : fds)
        if (p.fd >= 0) ::close(p.fd);
    const int status = waitFor(pid);
    r.status = status >= 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return r;
}

}  // namespace palladion::media
