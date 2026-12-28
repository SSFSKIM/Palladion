#include "preview.h"

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <sys/event.h>
#else
#include <sched.h>
#include <sys/syscall.h>
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "palladion/daemon/cli/client.h"
#include "palladion/daemon/ipc/socket.h"

extern "C" char** environ;

namespace palladion::daemon::cli {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr auto kAnswerWithin = 10s;  // the keeper's yes or no; a spare still loading is waited for
constexpr char kCommit = 0;  // the caller's word that this run is the keeper's; its later bytes are signals
constexpr auto kDaemonWithin = 60s;  // from the keeper's start, whose caller may be starting the daemon
constexpr auto kDaemonBackWithin = 2s;  // a run under way starts another when it loses one
constexpr std::size_t kLargestRequest = 16 << 20;
constexpr std::size_t kMostDescriptors = 64;

// The line `python3 -c` runs: it notes what a Python has before its script, and finds the SDK
// without importing it.
constexpr const char* kBoot =
    "import sys; FRESH = set(sys.modules); import importlib.util as u; p = u.find_spec('palladion').submodule_search_locations[0] + '/runner/spare.py'; "
    "f = open(p, 'rb'); text = f.read(); f.close(); exec(compile(text, p, 'exec'))";

struct Fd {
  int fd = -1;
  Fd() = default;
  explicit Fd(int f) : fd(f) {}
  Fd(Fd&& o) noexcept : fd(std::exchange(o.fd, -1)) {}
  Fd& operator=(Fd&& o) noexcept {
    std::swap(fd, o.fd);
    return *this;
  }
  ~Fd() { reset(); }
  void reset() {
    if (fd >= 0) ::close(fd);
    fd = -1;
  }
  explicit operator bool() const { return fd >= 0; }
};

void cloexec(int fd) { ::fcntl(fd, F_SETFD, FD_CLOEXEC); }

Fd unix_socket() {
  Fd s(::socket(AF_UNIX, SOCK_STREAM, 0));
  if (s) cloexec(s.fd);
#ifdef __APPLE__
  int one = 1;
  if (s) ::setsockopt(s.fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  return s;
}

bool address(const std::string& path, sockaddr_un& a) {
  if (path.size() > ipc::kMaxSocketPath) return false;
  a = {};
  a.sun_family = AF_UNIX;
  std::memcpy(a.sun_path, path.c_str(), path.size());
  return true;
}

bool write_all(int fd, std::string_view s) {
  while (!s.empty()) {
    const ssize_t n = ::write(fd, s.data(), s.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    s.remove_prefix(std::size_t(n));
  }
  return true;
}

// Reads up to `most` bytes; 0 at the end of the stream or on a failure.
std::size_t read_some(int fd, char* to, std::size_t most) {
  for (;;) {
    const ssize_t n = ::read(fd, to, most);
    if (n >= 0) return std::size_t(n);
    if (errno != EINTR) return 0;
  }
}

// ------------------------------------------------------------------ messages

// A message is its length (8 bytes, little endian), then strings that each end in a NUL. The
// caller's: its key, then what spare.py reads. It carries the caller's inheritable descriptors.
//
// The caller's connection then goes: `ready` (a spare is kept for it), its commit, `started`, and in
// the end `exit <wait status>`. Until it commits, nothing runs, and it may go and run the script itself;
// after that only the keeper's `fresh` or `leaving`, which say that the script did not start, let it.
std::string framed(const std::vector<std::string>& strings) {
  std::string body;
  for (const std::string& s : strings) body.append(s).push_back('\0');
  std::string out(8, '\0');
  for (int i = 0; i < 8; ++i) out[std::size_t(i)] = char(std::uint64_t(body.size()) >> (8 * i));
  return out + body;
}

bool send_with_descriptors(int to, std::string_view message, const std::vector<int>& fds) {
  iovec iov{const_cast<char*>(message.data()), message.size()};
  alignas(cmsghdr) char control[CMSG_SPACE(kMostDescriptors * sizeof(int))] = {};
  msghdr m{};
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  m.msg_control = control;
  m.msg_controllen = decltype(m.msg_controllen)(CMSG_SPACE(fds.size() * sizeof(int)));
  cmsghdr* c = CMSG_FIRSTHDR(&m);
  c->cmsg_level = SOL_SOCKET;
  c->cmsg_type = SCM_RIGHTS;
  c->cmsg_len = decltype(c->cmsg_len)(CMSG_LEN(fds.size() * sizeof(int)));
  std::memcpy(CMSG_DATA(c), fds.data(), fds.size() * sizeof(int));
  ssize_t n;
  while ((n = ::sendmsg(to, &m, 0)) < 0 && errno == EINTR) {
  }
  return n > 0 && write_all(to, message.substr(std::size_t(n)));
}

struct Request {
  Fd caller;
  std::vector<Fd> descriptors;
  std::vector<std::string> strings;  // less the key
  bool offered = false;  // told `ready`: its commit is awaited
};

// One caller's message, or nothing when it is not one. The caller sends it whole at once.
std::optional<Request> receive(Fd caller, std::string& key) {
  timeval limit{2, 0};
  ::setsockopt(caller.fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
  std::vector<char> part(1 << 16);
  iovec iov{part.data(), part.size()};
  alignas(cmsghdr) char control[CMSG_SPACE(kMostDescriptors * sizeof(int))] = {};
  msghdr m{};
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  m.msg_control = control;
  m.msg_controllen = sizeof control;
  ssize_t n;
  while ((n = ::recvmsg(caller.fd, &m, 0)) < 0 && errno == EINTR) {
  }
  Request q;
  if (n <= 0) return std::nullopt;
  for (cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
    std::vector<int> fds((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
    std::memcpy(fds.data(), CMSG_DATA(c), fds.size() * sizeof(int));
    for (const int fd : fds) cloexec(fd), q.descriptors.emplace_back(fd);
  }
  std::string data(part.data(), std::size_t(n));
  auto length = [&] {
    std::uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= std::uint64_t(std::uint8_t(data[std::size_t(i)])) << (8 * i);
    return v;
  };
  while (data.size() < 8 || data.size() - 8 < length()) {
    if (data.size() >= 8 && length() > kLargestRequest) return std::nullopt;
    const std::size_t got = read_some(caller.fd, part.data(), part.size());
    if (!got) return std::nullopt;
    data.append(part.data(), got);
  }
  if (data.size() - 8 != length() || data.size() == 8 || (m.msg_flags & MSG_CTRUNC) || data.back() != '\0') return std::nullopt;
  for (std::size_t at = 8; at < data.size(); at += q.strings.back().size() + 1) q.strings.emplace_back(data.c_str() + at);
  if (q.strings.size() < 6) return std::nullopt;
  key = std::move(q.strings.front());
  q.strings.erase(q.strings.begin());
  q.caller = std::move(caller);
  return q;
}

// ------------------------------------------------------------------ what a spare is good for

// The first `python3` on PATH, as a shell finds it; `at_home` when no entry read to find it depends
// on the working directory, which a spare's start does not share.
std::string python3(bool& at_home) {
  const char* path = std::getenv("PATH");
  std::string_view rest = path ? path : "/usr/bin:/bin";
  at_home = true;
  for (;;) {
    const auto end = rest.find(':');
    const std::string_view entry = rest.substr(0, end);
    if (!entry.starts_with('/')) at_home = false;
    const std::string at = fs::path(entry.empty() ? "." : entry) / "python3";
    struct stat s {};
    if (::stat(at.c_str(), &s) == 0 && S_ISREG(s.st_mode) && ::access(at.c_str(), X_OK) == 0) return at;
    if (end == std::string_view::npos) return {};
    rest.remove_prefix(end + 1);
  }
}

struct Stamp {
  long long inode = 0, size = 0, mtime = 0, ctime = 0;
  bool operator==(const Stamp&) const = default;
};

std::optional<Stamp> stamp(const std::string& path) {
  struct stat s {};
  if (::stat(path.c_str(), &s) != 0) return std::nullopt;
#ifdef __APPLE__
  const timespec m = s.st_mtimespec, c = s.st_ctimespec;
#else
  const timespec m = s.st_mtim, c = s.st_ctim;
#endif
  auto ns = [](const timespec& t) { return (long long)t.tv_sec * 1'000'000'000 + t.tv_nsec; };
  return Stamp{(long long)s.st_ino, (long long)s.st_size, ns(m), ns(c)};
}

// The variables that a Python, its C library, numpy's threads or the SDK's import read, before a
// spare is given its caller's environment. test_preview.py holds what the SDK's import reads to it.
bool read_at_start(std::string_view entry) {
  static constexpr std::string_view kPrefixes[] = {
      "PYTHON", "_PYTHON", "__PYVENV", "LD_",   "DYLD_", "GLIBC_", "MALLOC_", "LANG=", "LANGUAGE=", "LC_",  "TZ=",      "HOME=",
      "OPENBLAS_", "GOTO_", "OMP_", "MKL_",  "BLIS_",  "VECLIB_", "NPY_",  "NUMPY_",    "SCIPY_", "KMP_", "COVERAGE_",
      "PALLADION_EXPR_NODES=", "SOURCE_DATE_EPOCH=", "ARCHFLAGS="};  // the last is sysconfig's, on macOS
  return std::ranges::any_of(kPrefixes, [&](std::string_view p) { return entry.starts_with(p); });
}

// What a process has from its start and cannot be given later: two callers with equal keys get
// the same Python. Empty when this caller's run must be a fresh one.
std::string start_key(const std::string& python) {
  const auto binary = stamp(python);
  if (!binary) return {};
  std::string key = "palladion spare 1\n" + python;
  for (const long long v : {binary->inode, binary->size, binary->mtime, binary->ctime}) key += ' ' + std::to_string(v);
  std::vector<std::string_view> entries;
  for (char** e = environ; e && *e; ++e)
    if (read_at_start(*e)) entries.emplace_back(*e);
  std::ranges::sort(entries);
  for (const std::string_view e : entries) {
    if (e.starts_with("PYTHONINSPECT=") || e.starts_with("PYTHONVERBOSE=") || e.starts_with("PYTHONPROFILEIMPORTTIME="))
      return {};  // they print, or prompt, at the start or the end
    if (e.starts_with("PYTHONPATH=")) {  // a relative entry is the working directory's
      for (std::string_view rest = e.substr(11);;) {
        if (!rest.starts_with('/')) return {};
        const auto colon = rest.find(':');
        if (colon == std::string_view::npos) break;
        rest.remove_prefix(colon + 1);
      }
    }
    key.append("\n").append(e);
  }
  const mode_t mask = ::umask(0);
  ::umask(mask);
  key += "\numask " + std::to_string(mask) + " nice " + std::to_string(::getpriority(PRIO_PROCESS, 0));
  for (const int r : {RLIMIT_AS, RLIMIT_CORE, RLIMIT_CPU, RLIMIT_DATA, RLIMIT_FSIZE, RLIMIT_MEMLOCK, RLIMIT_NOFILE,
                      RLIMIT_NPROC, RLIMIT_STACK}) {
    rlimit l{};
    ::getrlimit(decltype(RLIMIT_AS)(r), &l);
    key += ' ' + std::to_string(l.rlim_cur) + '/' + std::to_string(l.rlim_max);
  }
#ifdef __linux__
  cpu_set_t cpus;
  if (::sched_getaffinity(0, sizeof cpus, &cpus) != 0) return {};
  key += " cpus";
  for (int i = 0; i < CPU_SETSIZE; ++i)
    if (CPU_ISSET(i, &cpus)) key += ' ' + std::to_string(i);
#endif
  return key;
}

// ------------------------------------------------------------------ the keeper

int g_child_ended = -1;  // the write end of the keeper's own pipe

struct Spare {
  pid_t pid = -1;
  Fd channel;
  Fd said;  // what the load printed; nothing, or the spare is not used
  std::string lines;
  bool ready = false;
  std::vector<std::pair<std::string, Stamp>> files;
};

class Keeper {
 public:
  explicit Keeper(std::string socket)
      : socket_(std::move(socket)), python_(own_python()), key_(start_key(python_)), client_(quick()) {}

  int run() {
    if (key_.empty() || !lock() || !listen()) return 1;
    int p[2];
    if (::pipe(p) != 0) return 1;
    for (const int fd : p) cloexec(fd), ::fcntl(fd, F_SETFL, O_NONBLOCK);
    g_child_ended = p[1];
    struct sigaction a {};
    a.sa_handler = [](int) {
      const int e = errno;
      [[maybe_unused]] const ssize_t n = ::write(g_child_ended, "", 1);
      errno = e;
    };
    a.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    ::sigaction(SIGCHLD, &a, nullptr);
    sigset_t none;  // the first caller may have blocked it
    sigemptyset(&none);
    ::sigprocmask(SIG_SETMASK, &none, nullptr);
    start_spare();
    while (!done()) step(p[0]);
    return 0;
  }

 private:
  static std::string own_python() {
    bool at_home = false;
    std::string python = python3(at_home);
    return at_home ? python : std::string();
  }

  static ClientOptions quick() {
    ClientOptions o;
    o.hello_timeout = 2;
    o.report = [](const std::string&) {};
    return o;
  }

  bool done() const { return !listen_ && runs_.empty(); }

  // One lock per socket path, held while this keeper serves it. A keeper that is leaving gives it
  // up before it answers, so the next one's wait here is short.
  bool lock() {
    lock_ = Fd(::open((socket_ + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600));
    for (const auto end = Clock::now() + 1s; lock_ && ::flock(lock_.fd, LOCK_EX | LOCK_NB) != 0; ::usleep(5000))
      if (Clock::now() > end) return false;
    return bool(lock_);
  }

  bool listen() {
    sockaddr_un a;
    if (!address(socket_, a)) return false;
    ::unlink(socket_.c_str());
    listen_ = unix_socket();
    if (!listen_ || ::bind(listen_.fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::listen(listen_.fd, 16) != 0)
      return false;
    ::fcntl(listen_.fd, F_SETFL, O_NONBLOCK);
    return true;
  }

  // Serves nobody else; the runs under way go on, and the process ends with the last.
  void leave(const char* why) {
    if (!listen_) return;
    std::fprintf(stderr, "leaving: %s\n", why);
    ::unlink(socket_.c_str());
    listen_.reset();
    lock_.reset();
    if (spare_.pid > 0) ::kill(spare_.pid, SIGKILL);
    spare_ = {};
    refuse_waiting("leaving\n");
  }

  // Before its commit a caller may be refused at any time; after it, only while its script has
  // certainly not started.
  void refuse_waiting(const char* how = "fresh\n") {
    if (waiting_) write_all(waiting_->caller.fd, how);
    waiting_.reset();
  }

  void start_spare() {
    if (spare_.pid > 0 || !listen_) return;
    int pair[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, pair) != 0) return;
    Fd mine(pair[0]), its(pair[1]);
    cloexec(mine.fd), cloexec(its.fd);
    std::string said = socket_ + ".said.XXXXXX";
    Fd out(::mkstemp(said.data()));
    if (!out) return;
    ::unlink(said.c_str());
    cloexec(out.fd);
    Fd null(::open("/dev/null", O_RDONLY | O_CLOEXEC));
    const std::string used = socket_ + ".used";  // what a run leaves to the next spare (spare.py's `_Used`)
    const char* const argv[] = {"python3", "-c", kBoot, used.c_str(), nullptr};
    const pid_t pid = ::fork();
    if (pid < 0) return;
    if (pid == 0) {
      for (int s = 1; s < NSIG; ++s) ::signal(s, SIG_DFL);
      // The keeper's descriptors are all above 3 but for its own streams (keep_spare).
      if (::dup2(null.fd, 0) < 0 || ::dup2(out.fd, 1) < 0 || ::dup2(out.fd, 2) < 0 || ::dup2(its.fd, 3) < 0) ::_exit(127);
      ::execv(python_.c_str(), const_cast<char* const*>(argv));
      ::_exit(127);
    }
    spare_ = {};
    spare_.pid = pid;
    spare_.channel = std::move(mine);
    spare_.said = std::move(out);
  }

  void step(int child_ended) {
    std::vector<pollfd> p{{child_ended, POLLIN, 0}, {listen_.fd, POLLIN, 0}, {daemon_.fd, POLLIN, 0},
                          {spare_.ready ? -1 : spare_.channel.fd, POLLIN, 0}};
    p.push_back({waiting_ ? waiting_->caller.fd : -1, POLLIN, 0});
    const std::size_t first_run = p.size();
    std::vector<pid_t> pids;
    for (const auto& [pid, caller] : runs_) {
      p.push_back({caller.fd, POLLIN, 0});
      pids.push_back(pid);
    }
    if (::poll(p.data(), nfds_t(p.size()), listen_ && !daemon_ ? 250 : -1) < 0) return;
    char drain[64];
    if (p[0].revents) {
      while (::read(child_ended, drain, sizeof drain) > 0) {
      }
    }
    // A caller's bytes are signals for its run; its end is the run's.
    for (std::size_t i = first_run; i < p.size(); ++i) {
      if (!p[i].revents) continue;
      const std::size_t n = read_some(p[i].fd, drain, sizeof drain);
      const pid_t pid = pids[i - first_run];  // still ours: reaped only below
      if (!n) {
        ::kill(pid, SIGKILL);
        runs_[pid].reset();
      }
      for (std::size_t k = 0; k < n; ++k) ::kill(pid, drain[k]);
    }
    if (p[3].revents) hear_spare();
    else if (p[4].revents) hear_waiting();
    reap();
    if (listen_ && !daemon_) seek_daemon();
    else if (p[2].revents) daemon_.reset(), daemon_until_ = Clock::now() + (runs_.empty() ? 0s : kDaemonBackWithin);
    if (listen_ && p[1].revents) {
      Fd caller(::accept(listen_.fd, nullptr, nullptr));
      if (caller) {
        cloexec(caller.fd);
        ::fcntl(caller.fd, F_SETFL, ::fcntl(caller.fd, F_GETFL) & ~O_NONBLOCK);  // macOS hands on the listener's
        answer(std::move(caller));
      }
    }
  }

  void reap() {
    int status = 0;
    for (pid_t pid; (pid = ::waitpid(-1, &status, WNOHANG)) > 0;) {
      if (pid == spare_.pid) {
        spare_.pid = -1;  // no longer its number
        give_up_spare("it ended before it was used");
      } else if (const auto it = runs_.find(pid); it != runs_.end()) {
        if (it->second) write_all(it->second.fd, "exit " + std::to_string(status) + "\n");
        runs_.erase(it);
        start_spare();
      }
    }
  }

  // The spare cannot be used: the caller waiting for it, if any, has a fresh run. The next one is
  // started for the next caller that finds none, so a load that always fails is not tried in a loop.
  void give_up_spare(const std::string& why) {
    std::string said(4096, '\0');
    if (spare_.said) said.resize(std::size_t(std::max<ssize_t>(0, ::pread(spare_.said.fd, said.data(), said.size(), 0))));
    std::fprintf(stderr, "no spare: %s\n%s", why.c_str(), said.c_str());
    if (spare_.pid > 0) ::kill(spare_.pid, SIGKILL);
    spare_ = {};
    refuse_waiting();
  }

  void hear_spare() {
    char part[1 << 14];
    const std::size_t n = read_some(spare_.channel.fd, part, sizeof part);
    if (!n) return give_up_spare("its load failed");
    spare_.lines.append(part, n);
    std::size_t at = 0;
    for (std::size_t end; (end = spare_.lines.find('\n', at)) != std::string::npos; at = end + 1) {
      const std::string line = spare_.lines.substr(at, end - at);
      if (line == "ready") {
        struct stat s {};
        if (::fstat(spare_.said.fd, &s) != 0 || s.st_size) return give_up_spare("its load printed something a run must show");
        spare_.ready = true;
      } else {
        Stamp s;
        int used = 0;
        if (std::sscanf(line.c_str(), "file %lld %lld %lld %lld %n", &s.inode, &s.size, &s.mtime, &s.ctime, &used) != 4 || !used)
          return give_up_spare("it said: " + line);
        spare_.files.emplace_back(line.substr(std::size_t(used)), s);
      }
    }
    spare_.lines.erase(0, at);
    offer();
  }

  void answer(Fd caller) {
    std::string key;
    std::optional<Request> q = receive(std::move(caller), key);
    if (!q) return;
    if (key != key_) {
      leave("a caller with another Python, environment or limits");
      write_all(q->caller.fd, "leaving\n");
    } else if (spare_.pid > 0 && !waiting_) {
      waiting_ = std::move(q);
      offer();
    } else {
      write_all(q->caller.fd, "fresh\n");
      start_spare();
    }
  }

  void offer() {
    if (!spare_.ready || !waiting_ || waiting_->offered) return;
    const auto changed = std::ranges::find_if(spare_.files, [](const auto& f) { return stamp(f.first) != f.second; });
    if (changed != spare_.files.end()) return leave((changed->first + " changed").c_str());
    waiting_->offered = write_all(waiting_->caller.fd, "ready\n");
  }

  // The waiting caller's commit, or its end: it gave up, and the spare is the next one's.
  void hear_waiting() {
    char c = 1;
    if (!read_some(waiting_->caller.fd, &c, 1) || c != kCommit || !waiting_->offered) return waiting_.reset();
    std::vector<int> fds;
    for (const Fd& f : waiting_->descriptors) fds.push_back(f.fd);
    // The spare starts the script once it has the whole message, so a failure here is no start.
    if (!send_with_descriptors(spare_.channel.fd, framed(waiting_->strings), fds))
      return give_up_spare("it could not be given its script");
    write_all(waiting_->caller.fd, "started\n");
    std::fprintf(stderr, "run %d: %s\n", int(spare_.pid), waiting_->strings[3].c_str());
    runs_[spare_.pid] = std::move(waiting_->caller);
    waiting_.reset();
    spare_ = {};
  }

  // Finds the daemon this keeper stands beside, or leaves when there has been none for its time.
  void seek_daemon() {
    try {
      if (client_.running()) {
        const int pid = client_.pid();
        client_.close();
        daemon_ = watch(pid);
        if (daemon_) return;
      }
    } catch (const DaemonError& e) {
      std::fprintf(stderr, "the daemon: %s\n", e.what());
    }
    if (Clock::now() > daemon_until_) leave("its daemon is gone");
  }

  // A descriptor that polls readable once the process has ended.
  static Fd watch(pid_t pid) {
#ifdef __APPLE__
    Fd q(::kqueue());
    struct kevent e;
    EV_SET(&e, pid, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, nullptr);
    if (q) cloexec(q.fd);
    return q && ::kevent(q.fd, &e, 1, nullptr, 0, nullptr) == 0 ? std::move(q) : Fd();
#else
    return Fd(int(::syscall(SYS_pidfd_open, pid, 0)));
#endif
  }

  const std::string socket_, python_, key_;
  Client client_;  // to find the daemon and its pid; it starts none
  Fd lock_, listen_, daemon_;
  Clock::time_point daemon_until_ = Clock::now() + kDaemonWithin;
  Spare spare_;
  std::optional<Request> waiting_;
  std::map<pid_t, Fd> runs_;
};

// ------------------------------------------------------------------ the command

constexpr const char* kPreviewUsage =
    "usage: palladion preview <script> [--at SECONDS] [--strip [A-B]] [--no-sheet] [the script's other flags]\n"
    "  --at SECONDS  the frame shown at this time, written first, as <stem>.frame.png\n"
    "  --strip       how the scene moves, or its frames A to B, in place of the contact sheet: how fast the picture\n"
    "                goes, and the last strip beside this one\n"
    "  --no-sheet    leave out the contact sheet\n";

[[noreturn]] void run_fresh(const std::string& python, const std::vector<std::string>& args) {
  std::vector<const char*> argv{"python3"};
  for (const std::string& a : args) argv.push_back(a.c_str());
  argv.push_back(nullptr);
  ::signal(SIGPIPE, SIG_DFL);
  ::execv(python.c_str(), const_cast<char* const*>(argv.data()));
  std::fprintf(stderr, "palladion: cannot run %s: %s\n", python.c_str(), std::strerror(errno));
  std::exit(1);
}

// Starts a keeper that is nobody's child here and holds none of this process's descriptors.
void start_keeper(const std::string& socket) {
  const std::string self = self_path(), log = socket + ".log";
  const char* const argv[] = {"palladion", "spare-keeper", socket.c_str(), nullptr};
  const pid_t between = ::fork();
  if (between < 0) return;
  if (between == 0) {
    ::setsid();
    if (::fork() != 0) ::_exit(0);
    const int null = ::open("/dev/null", O_RDONLY), out = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (null < 0 || out < 0) ::_exit(1);
    // The caller's streams may be 0 to 2 still: these replace them.
    ::dup2(null, 0), ::dup2(out, 1), ::dup2(out, 2);
    ::execv(self.c_str(), const_cast<char* const*>(argv));
    ::_exit(127);
  }
  while (::waitpid(between, nullptr, 0) < 0 && errno == EINTR) {
  }
}

// This process's descriptors that a program it became would have.
std::vector<int> inheritable() {
  std::vector<int> fds;
  if (DIR* d = ::opendir("/dev/fd")) {
    while (const dirent* e = ::readdir(d)) {
      if (e->d_name[0] == '.') continue;
      const int fd = std::atoi(e->d_name), flags = ::fcntl(fd, F_GETFD);
      if (fd != ::dirfd(d) && flags >= 0 && !(flags & FD_CLOEXEC)) fds.push_back(fd);
    }
    ::closedir(d);
  }
  std::ranges::sort(fds);
  return fds;
}

std::string spaced(const std::vector<int>& numbers) {
  std::string s;
  for (const int n : numbers) s.append(s.empty() ? "" : " ").append(std::to_string(n));
  return s;
}

// The signals this process ignores, and those it blocks, which a program it became would too.
// Without SIGPIPE: this command ignores it itself, and so does every Python.
std::string signal_state() {
  std::vector<int> ignored, blocked;
  sigset_t mask;
  ::sigprocmask(SIG_SETMASK, nullptr, &mask);
  for (int n = 1; n < NSIG; ++n) {
    struct sigaction a {};
    if (n != SIGPIPE && ::sigaction(n, nullptr, &a) == 0 && a.sa_handler == SIG_IGN) ignored.push_back(n);
    if (sigismember(&mask, n) == 1) blocked.push_back(n);
  }
  return spaced(ignored) + ";" + spaced(blocked);
}

int g_keeper = -1;
volatile std::sig_atomic_t g_forwarded = 0;  // the last one sent on

void forward(int signal) {
  const int e = errno;
  const char s = char(signal);
  [[maybe_unused]] const ssize_t n = ::write(g_keeper, &s, 1);
  g_forwarded = signal;
  errno = e;
}

constexpr int kForwarded[] = {SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGUSR1, SIGUSR2};

// While it lives, this process's signals go to the run. One it was started to ignore (nohup)
// stays ignored.
class Forwarding {
 public:
  // Its signals wait from here until begin(), so that none comes between the word that starts the
  // run and the forwarding.
  Forwarding() {
    sigset_t these;
    sigemptyset(&these);
    for (const int n : kForwarded) sigaddset(&these, n);
    ::sigprocmask(SIG_BLOCK, &these, &mask_);
  }
  void begin(int keeper) {
    g_keeper = keeper;
    struct sigaction f {};
    f.sa_handler = forward;
    f.sa_flags = SA_RESTART;
    for (std::size_t i = 0; i < std::size(kForwarded); ++i) {
      ::sigaction(kForwarded[i], nullptr, &old_[i]);
      if (old_[i].sa_handler != SIG_IGN) ::sigaction(kForwarded[i], &f, nullptr);
    }
    begun_ = true;
    ::sigprocmask(SIG_SETMASK, &mask_, nullptr);
  }
  ~Forwarding() {
    if (begun_)
      for (std::size_t i = 0; i < std::size(kForwarded); ++i) ::sigaction(kForwarded[i], &old_[i], nullptr);
    ::sigprocmask(SIG_SETMASK, &mask_, nullptr);
  }

 private:
  sigset_t mask_{};
  bool begun_ = false;
  struct sigaction old_[std::size(kForwarded)] {};
};

// Gives the run to the keeper's spare and waits for its end: its wait status, or nothing when
// the script did not start (`leave`: there is no keeper, or it left, and another is wanted).
std::optional<int> run_in_spare(const std::string& socket, const std::string& key, const std::string& cwd,
                                const std::vector<std::string>& args, bool& leave) {
  leave = false;
  const std::vector<int> fds = inheritable();
  if (fds.size() < 3 || fds[2] != 2) return std::nullopt;  // one of the streams is closed
  rlimit most{};  // the spare gives them their numbers by way of as many free ones above
  if (fds.size() > kMostDescriptors || ::getrlimit(RLIMIT_NOFILE, &most) != 0 || rlim_t(fds.back()) + fds.size() >= most.rlim_cur)
    return std::nullopt;
  Fd keeper = unix_socket();
  sockaddr_un a;
  if (!keeper || !address(socket, a) || ::connect(keeper.fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
    leave = true;
    return std::nullopt;
  }
  std::vector<std::string> strings{key, cwd, spaced(fds), signal_state(), args[0], std::to_string(args.size() - 1)};
  strings.insert(strings.end(), args.begin() + 1, args.end());
  for (char** e = environ; e && *e; ++e)
    if (std::strchr(*e, '=')) strings.emplace_back(*e);
  if (!send_with_descriptors(keeper.fd, framed(strings), fds)) return std::nullopt;
  const auto end = Clock::now() + kAnswerWithin;
  std::string text;
  // One line from the keeper; empty at the end of the stream, or when `end` is given and passed.
  auto line = [&](std::optional<Clock::time_point> until) -> std::string {
    for (char part[64];;) {
      if (const auto at = text.find('\n'); at != std::string::npos) {
        std::string l = text.substr(0, at);
        text.erase(0, at + 1);
        return l;
      }
      if (until) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*until - Clock::now()).count();
        pollfd p{keeper.fd, POLLIN, 0};
        const int r = left > 0 ? ::poll(&p, 1, int(left)) : 0;
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return {};
      }
      const std::size_t n = read_some(keeper.fd, part, sizeof part);
      if (!n) return {};
      text.append(part, n);
    }
  };
  if (const std::string said = line(end); said != "ready") {
    leave = said == "leaving";
    return std::nullopt;
  }
  std::optional<Forwarding> forwarding(std::in_place);
  if (!write_all(keeper.fd, std::string_view(&kCommit, 1))) return std::nullopt;
  forwarding->begin(keeper.fd);
  std::string said = line(std::nullopt);
  if (said == "fresh" || said == "leaving") {
    forwarding.reset();
    if (g_forwarded) ::raise(g_forwarded);  // it reached no run: this process takes it
    return std::nullopt;
  }
  if (said == "started") {
    // They are the run's now: a pipe that it closes, or reads to the end, must not be held here.
    if (const Fd null(::open("/dev/null", O_RDWR | O_CLOEXEC)); null) ::dup2(null.fd, 0), ::dup2(null.fd, 1);
    for (const int fd : fds)
      if (fd > 2) ::close(fd);
    said = line(std::nullopt);
  }
  if (said.starts_with("exit ")) return std::atoi(said.c_str() + 5);
  std::fprintf(stderr, "palladion: lost the run: the spare builder's keeper ended (%s.log)\n", socket.c_str());
  return 1 << 8;
}

}  // namespace

int preview(int argc, char** argv) {
  std::vector<std::string> args;
  bool sheet = true;
  for (int i = 0; i < argc; ++i) {
    const std::string_view a = argv[i];
    if (i == 0 && (a == "-h" || a == "--help")) return std::fputs(kPreviewUsage, stdout), 0;
    if (a == "--no-sheet") sheet = false;
    else args.emplace_back(a);
    if (a == "--strip" || a.starts_with("--strip=")) sheet = false;  // it is one, of the moments asked for
  }
  if (args.empty() || args[0].starts_with('-')) return std::fputs(kPreviewUsage, stderr), 2;
  if (sheet) args.insert(args.begin() + 1, "--sheet");
  bool at_home = false;
  const std::string python = python3(at_home);
  if (python.empty()) return std::fputs("palladion: no python3 on PATH\n", stderr), 1;

  const std::string key = at_home ? start_key(python) : std::string();
  std::error_code ec;
  const std::string cwd = fs::current_path(ec);
  struct stat s {};
  const bool plain = !key.empty() && !ec && ::stat(args[0].c_str(), &s) == 0 && S_ISREG(s.st_mode) &&
                     ::access(args[0].c_str(), R_OK) == 0;
  if (!plain) run_fresh(python, args);
  try {
    Client client(ClientOptions{});
    client.prepare_runtime_dir();
    const fs::path& daemon = client.socket();
    // One beside each daemon, whose name after "palladiond-" it shares.
    const std::string socket = daemon.parent_path() / ("spare-" + daemon.filename().string().substr(sizeof "palladiond-" - 1));
    bool leave = false;
    if (const std::optional<int> status = run_in_spare(socket, key, cwd, args, leave)) {
      if (!WIFSIGNALED(*status)) return WEXITSTATUS(*status);
      const rlimit none{0, 0};
      ::setrlimit(RLIMIT_CORE, &none);  // the run left its own
      ::signal(WTERMSIG(*status), SIG_DFL);
      ::raise(WTERMSIG(*status));
      return 128 + WTERMSIG(*status);
    }
    if (leave) start_keeper(socket);
  } catch (const DaemonError&) {
    // No daemon to be had here: the script's own client says so.
  }
  run_fresh(python, args);
}

int keep_spare(int argc, char** argv) {
  if (argc != 1) return 2;
  // Nothing inherited but 0, 1 and 2: a pipe the first caller's own caller reads to its end, for one.
  std::vector<int> open;
  if (DIR* d = ::opendir("/dev/fd")) {
    while (const dirent* e = ::readdir(d))
      if (const int fd = std::atoi(e->d_name); fd > 2 && fd != ::dirfd(d)) open.push_back(fd);
    ::closedir(d);
  }
  for (const int fd : open) ::close(fd);
  // 3 is the spare's channel in the spare: nothing of the keeper's may have that number.
  ::dup2(0, 3);
  cloexec(3);
  ::signal(SIGPIPE, SIG_IGN);
  ::signal(SIGHUP, SIG_IGN);
  try {
    Keeper keeper(argv[0]);  // before the move: the environment may name relative paths
    if (::chdir("/") != 0) return 1;
    return keeper.run();
  } catch (const DaemonError& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
}

}  // namespace palladion::daemon::cli
