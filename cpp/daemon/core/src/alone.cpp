#include "palladion/daemon/core/alone.h"

#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string_view>
#include <utility>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define PLD_ALONE_SANITIZED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define PLD_ALONE_SANITIZED 1
#endif

extern "C" char** environ;

namespace palladion::daemon {
namespace {

constexpr unsigned kSeconds = 60;  // the largest of 880 real files takes under one
[[maybe_unused]] constexpr rlim_t kMemory = rlim_t(12) << 30;  // on Linux
#if defined(__APPLE__)
// The image as this process began.
struct stat image_now() {
  struct stat st{};
  if (const std::string path = own_image(); path.empty() || ::stat(path.c_str(), &st) != 0) st = {};
  return st;
}
const struct stat kImage = image_now();
#endif

// Whether own_image() is still what this process runs: on macOS another build, or nothing, may have its path by now.
bool image_stays() {
#if defined(__APPLE__)
  const struct stat now = image_now();
  return now.st_ino != 0 && now.st_ino == kImage.st_ino && now.st_dev == kImage.st_dev && now.st_size == kImage.st_size &&
         now.st_mtimespec.tv_sec == kImage.st_mtimespec.tv_sec && now.st_mtimespec.tv_nsec == kImage.st_mtimespec.tv_nsec;
#else
  return true;
#endif
}

constexpr int kRefused = 3;  // the job's own error, whose message is on stdout

std::uint64_t little(const std::uint8_t* p, int bytes) {
  std::uint64_t v = 0;
  for (int i = bytes; i-- > 0;) v = v << 8 | p[i];
  return v;
}

void put_little(Bytes& out, std::uint64_t v, int bytes) {
  for (int i = 0; i < bytes; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

struct Pipe {
  int from = -1, to = -1;
  Pipe() {
    int fd[2];
    if (::pipe(fd) != 0) throw JobError(std::string("no pipe to a process of its own: ") + std::strerror(errno));
    from = fd[0], to = fd[1];
    for (const int f : fd) ::fcntl(f, F_SETFD, FD_CLOEXEC);
  }
  ~Pipe() { shut(from), shut(to); }
  Pipe(const Pipe&) = delete;
  Pipe& operator=(const Pipe&) = delete;
  static void shut(int& fd) {
    if (fd >= 0) ::close(std::exchange(fd, -1));
  }
};

pid_t start(const std::string& job, int in, int out) {
  const std::string image = own_image();
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  posix_spawn_file_actions_init(&actions);
  posix_spawnattr_init(&attr);
  posix_spawn_file_actions_adddup2(&actions, in, 0);
  posix_spawn_file_actions_adddup2(&actions, out, 1);
  short flags = POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK;
#if defined(__APPLE__)
  flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
  posix_spawn_file_actions_addinherit_np(&actions, 2);
#else
  posix_spawn_file_actions_addclosefrom_np(&actions, 3);
#endif
  sigset_t none, usual;
  sigemptyset(&none);
  sigemptyset(&usual);
  for (const int s : {SIGALRM, SIGPIPE}) sigaddset(&usual, s);
  posix_spawnattr_setsigmask(&attr, &none);
  posix_spawnattr_setsigdefault(&attr, &usual);
  posix_spawnattr_setflags(&attr, flags);
  std::array<std::string, 3> args{image, kAloneOption, job};
  std::array<char*, 4> argv{args[0].data(), args[1].data(), args[2].data(), nullptr};
  pid_t pid = 0;
  const int rc = ::posix_spawn(&pid, image.c_str(), &actions, &attr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  posix_spawnattr_destroy(&attr);
  if (rc != 0) throw JobError(job + ": cannot start a process of its own: " + std::strerror(rc));
  return pid;
}

}  // namespace

std::string own_image() {
#if defined(__linux__)
  return "/proc/self/exe";
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
  char real[PATH_MAX];
  return ::realpath(path.c_str(), real) ? std::string(real) : std::string();
#else
#error "palladiond builds on Linux and macOS only (root I6)"
#endif
}

JobReply ask_alone(const JobRequest& q, const std::string& code, JobReply (*work)(const JobRequest&)) {
  if (!image_stays()) return work(q);
  const std::string job(q.job);
  Pipe ask, answer;
  const pid_t pid = start(job, ask.from, answer.to);
  Pipe::shut(ask.from);
  Pipe::shut(answer.to);
  // It reads all of the request before it writes, so neither waits for the other. Where it ends sooner, its status says why.
  bool sent = write_all(ask.to, ask_head(q.payload, q.resources)) && write_all(ask.to, q.payload);
  for (const Bytes& r : q.resources) sent = sent && write_all(ask.to, r);
  Pipe::shut(ask.to);
  Bytes out;
  const bool heard = read_all(answer.from, out);
  Pipe::shut(answer.from);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFSIGNALED(status)) {
    const int signal = WTERMSIG(status);
    if (signal == SIGALRM) throw JobError(code + ": it takes more than " + std::to_string(kSeconds) + " seconds");
    throw JobError(code + ": the process at work on it was ended by signal " + std::to_string(signal) +
                   ", as when it asks for more memory than there is");
  }
  if (WIFEXITED(status) && WEXITSTATUS(status) == kRefused) throw JobError(std::string(out.begin(), out.end()));
  std::vector<Bytes> parts = read_ask(out);
  if (!sent || !heard || status != 0 || parts.empty()) throw JobError(job + ": its own process gave no answer");
  JobReply reply;
  reply.payload = std::move(parts[0]);
  reply.resources.assign(std::make_move_iterator(parts.begin() + 1), std::make_move_iterator(parts.end()));
  return reply;
}

int run_alone(const char* job, JobReply (*work)(const JobRequest&)) {
  const rlimit no_core{0, 0};
  ::setrlimit(RLIMIT_CORE, &no_core);
#if defined(__linux__) && !defined(PLD_ALONE_SANITIZED)  // whose shadow memory is more than any limit
  const rlimit memory{kMemory, kMemory};
  ::setrlimit(RLIMIT_AS, &memory);
#endif
  ::alarm(kSeconds);
  Bytes in;
  if (!read_all(STDIN_FILENO, in)) return 2;
  const std::vector<Bytes> parts = read_ask(in);
  if (parts.empty()) return 2;
  try {
    const Roots roots;
    const JobReply reply = work(JobRequest{job, roots, parts[0], std::span(parts).subspan(1), {}});
    bool written = write_all(STDOUT_FILENO, ask_head(reply.payload, reply.resources)) && write_all(STDOUT_FILENO, reply.payload);
    for (const Bytes& r : reply.resources) written = written && write_all(STDOUT_FILENO, r);
    return written ? 0 : 1;
  } catch (const JobError& e) {  // another, as where memory runs out, ends the process by a signal
    const std::string_view why = e.what();
    write_all(STDOUT_FILENO, {reinterpret_cast<const std::uint8_t*>(why.data()), why.size()});
    return kRefused;
  }
}

Bytes ask_head(std::span<const std::uint8_t> payload, std::span<const Bytes> resources) {
  Bytes head;
  put_little(head, payload.size(), 4);
  put_little(head, resources.size(), 4);
  for (const Bytes& r : resources) put_little(head, r.size(), 8);
  return head;
}

std::vector<Bytes> read_ask(std::span<const std::uint8_t> in) {
  if (in.size() < 8) return {};
  const std::uint64_t count = little(in.data() + 4, 4);
  if (count > (in.size() - 8) / 8) return {};
  std::vector<std::uint64_t> sizes{little(in.data(), 4)};
  for (std::uint64_t i = 0; i < count; ++i) sizes.push_back(little(in.data() + 8 + 8 * i, 8));
  std::span<const std::uint8_t> rest = in.subspan(8 + 8 * count);
  std::vector<Bytes> parts;
  for (const std::uint64_t size : sizes) {
    if (size > rest.size()) return {};
    parts.emplace_back(rest.begin(), rest.begin() + std::ptrdiff_t(size));
    rest = rest.subspan(size);
  }
  return rest.empty() ? parts : std::vector<Bytes>{};
}

bool read_all(int fd, Bytes& out) {
  std::uint8_t buf[1 << 16];
  for (;;) {
    const ssize_t n = ::read(fd, buf, sizeof buf);
    if (n == 0) return true;
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    out.insert(out.end(), buf, buf + n);
  }
}

bool write_all(int fd, std::span<const std::uint8_t> data) {
  while (!data.empty()) {
    const ssize_t n = ::write(fd, data.data(), data.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    data = data.subspan(static_cast<std::size_t>(n));
  }
  return true;
}

}  // namespace palladion::daemon
