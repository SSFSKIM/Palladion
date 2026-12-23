// palladiond (C1 FD14; owner K3): the warm daemon that builds, measures and renders.
//
//   palladiond --socket PATH [--detach] [--ready-fd N] [--lock-fd N] [--idle-exit SECONDS]
//              [--test-jobs]
//   palladiond --print-build-id
//
// Clients start it (python/palladion/client/); see contract Y8 for the socket path rule
// and the protocol. --detach starts the daemon as a new process of this image, in a new
// session, so the starter does not have to reap it (no fork without exec: a forked child
// cannot use XPC or libdispatch on macOS, and Metal's shader compiler is an XPC service);
// --ready-fd names a descriptor that gets "ready <pid>\n" once the socket listens;
// --lock-fd names the starter's locked descriptor of the start lock, held until then;
// --idle-exit (0 for never) ends a daemon nobody has used for that long; without it the
// limit is $PALLADION_DAEMON_IDLE_EXIT (whole seconds, 0 for never; a machine sets it in its
// environment file, which tools/env reads), and without either 3600. A variable that is not
// a whole number of seconds is refused at start. The ready line names the limit and its source;
// $PALLADION_FRAME_PATH=loop makes it the frame loop's alone (ipc/frame_path.h), and its start line says so;
// --test-jobs adds the test-only jobs, and --test-delay-listen waits that many seconds
// before binding (a slow start, for the start lock's tests), saying so on stderr with its
// pid first. --print-build-id prints the
// engine build id (build_id.h).
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "palladion/daemon/core/build_id.h"
#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/core/measure.h"
#include "palladion/daemon/core/server.h"
#include "palladion/daemon/ipc/frame_path.h"

namespace {

int usage(const char* why) {
  std::fprintf(stderr,
               "palladiond: %s\nusage: palladiond --socket PATH [--detach] [--ready-fd N] [--lock-fd N] "
               "[--idle-exit SECONDS] [--test-jobs]\n       palladiond --print-build-id\n",
               why);
  return 2;
}

// The file of the image this process runs, to start again. On Linux /proc/self/exe is
// that image even if its path has since been replaced; on macOS the path is resolved
// once, and a file replaced in between gives the new process another build id, which
// the client's handshake refuses.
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

extern "C" char** environ;

// --detach: run this image again with the same arguments, less --detach, in a new
// session. The ready and lock descriptors are passed as 3 and 4 (or 3 alone); every
// other descriptor but stdin, stdout and stderr is closed in the new process, and one
// of those three that is closed here (or is the ready or lock descriptor) is /dev/null
// there, so the daemon always holds 0, 1 and 2. The lock
// descriptor shares the starter's lock, so the lock is held throughout. Returns the
// exit status for this process: 0 once the new process is running its image.
int start_detached(int argc, char** argv, int ready_fd, int lock_fd) {
  const std::string image = own_image();
  if (image.empty()) {
    std::fprintf(stderr, "palladiond: cannot name its own executable to start it\n");
    return 1;
  }
  std::vector<std::string> args{argv[0]};
  for (int i = 1; i < argc; ++i) {
    const std::string_view a = argv[i];
    if (a == "--detach") continue;
    if ((a == "--ready-fd" || a == "--lock-fd") && i + 1 < argc) {
      ++i;
      continue;
    }
    args.emplace_back(a);
  }
  posix_spawn_file_actions_t actions;
  posix_spawnattr_t attr;
  posix_spawn_file_actions_init(&actions);
  posix_spawnattr_init(&attr);
  short flags = POSIX_SPAWN_SETSID;
#if defined(__APPLE__)
  flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;  // nothing is inherited but what is named below
#endif
  for (int fd = 0; fd <= 2; ++fd) {
    if (fd == ready_fd || fd == lock_fd || ::fcntl(fd, F_GETFD) < 0) {
      posix_spawn_file_actions_addopen(&actions, fd, "/dev/null", O_RDWR, 0);
    } else {
#if defined(__APPLE__)
      posix_spawn_file_actions_addinherit_np(&actions, fd);  // inheriting a closed one fails the spawn
#endif
    }
  }
  posix_spawnattr_setflags(&attr, flags);
  int next = 3;
  for (const auto& [fd, flag] : {std::pair{ready_fd, "--ready-fd"}, std::pair{lock_fd, "--lock-fd"}}) {
    if (fd < 0) continue;
    // Above the targets first, so that one dup2 cannot overwrite the other's source.
    const int high = ::fcntl(fd, F_DUPFD_CLOEXEC, 16);
    if (high < 0) {
      std::fprintf(stderr, "palladiond: %s %d: %s\n", flag, fd, std::strerror(errno));
      return 1;
    }
    posix_spawn_file_actions_adddup2(&actions, high, next);
    args.emplace_back(flag);
    args.push_back(std::to_string(next++));
  }
#if defined(__linux__)
  posix_spawn_file_actions_addclosefrom_np(&actions, next);
#endif
  std::vector<char*> cargs;
  for (auto& a : args) cargs.push_back(a.data());
  cargs.push_back(nullptr);
  pid_t pid = 0;
  const int rc = ::posix_spawn(&pid, image.c_str(), &actions, &attr, cargs.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  posix_spawnattr_destroy(&attr);
  if (rc != 0) {
    std::fprintf(stderr, "palladiond: starting %s: %s\n", image.c_str(), std::strerror(rc));
    return 1;
  }
  return 0;
}

bool parse_int(const char* s, long& out) {
  char* end = nullptr;
  out = std::strtol(s, &end, 10);
  return end && *end == '\0' && end != s && out >= 0;
}

constexpr const char* kIdleExitVar = "PALLADION_DAEMON_IDLE_EXIT";

// The idle limit from the environment when --idle-exit is not given: false, saying why, for a
// value that is not a whole number of seconds (digits only, at most a year's worth); an unset
// or empty variable leaves the default.
bool idle_exit_from_env(palladion::daemon::ServerOptions& options) {
  const char* v = std::getenv(kIdleExitVar);
  if (v == nullptr || *v == '\0') return true;
  const std::string_view text = v;
  constexpr long kMax = 366L * 24 * 3600;
  long n = 0;
  bool ok = text.size() <= 9;
  for (char c : text) ok = ok && c >= '0' && c <= '9';
  if (ok) n = std::strtol(v, nullptr, 10);
  if (!ok || n > kMax) {
    // The value bounded: a client shows the log's tail, which must still name the variable.
    const bool cut = text.size() > 40;
    std::fprintf(stderr,
                 "palladiond: %s=%.40s%s is not a whole number of seconds from 0 (never) to %ld; correct or unset "
                 "%s (a machine sets it in ~/.config/palladion/machine.env); the daemon was not started\n",
                 kIdleExitVar, v, cut ? "..." : "", kMax, kIdleExitVar);
    return false;
  }
  options.idle_exit = std::chrono::seconds(n);
  options.idle_exit_source = kIdleExitVar;
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace palladion::daemon;
  if (const std::string why = typeset_abi_mismatch(); !why.empty()) {
    std::fprintf(stderr, "palladiond: %s\n", why.c_str());
    return 1;
  }
  ServerOptions options;
  bool detach = false;
  bool test_jobs = false;
  long delay_listen = 0;
  bool print_build_id = false;
  for (int i = 1; i < argc; ++i) {
    const std::string_view a = argv[i];
    const bool has_value = i + 1 < argc;
    long n = 0;
    if (a == "--print-build-id") {
      print_build_id = true;
    } else if (a == "--detach") {
      detach = true;
    } else if (a == "--test-jobs") {
      test_jobs = true;
    } else if (a == "--test-processors" && has_value && parse_int(argv[i + 1], n) && n > 0) {
      options.processors = static_cast<std::size_t>(n);
      ++i;
    } else if (a == "--test-delay-listen" && has_value && parse_int(argv[i + 1], n)) {
      delay_listen = n;
      ++i;
    } else if (a == "--lock-fd" && has_value && parse_int(argv[i + 1], n)) {
      options.lock_fd = static_cast<int>(n);
      ++i;
    } else if (a == "--socket" && has_value) {
      options.socket = argv[++i];
    } else if (a == "--ready-fd" && has_value && parse_int(argv[i + 1], n)) {
      options.ready_fd = static_cast<int>(n);
      ++i;
    } else if (a == "--idle-exit" && has_value && parse_int(argv[i + 1], n)) {
      options.idle_exit = std::chrono::seconds(n);
      options.idle_exit_source = "--idle-exit";
      ++i;
    } else {
      return usage(("unknown or incomplete argument " + std::string(a)).c_str());
    }
  }

  if (!print_build_id && options.socket.empty()) return usage("--socket is required");
  // Read before --detach, so the starter's own status refuses a bad value.
  if (!print_build_id && options.idle_exit_source != "--idle-exit" && !idle_exit_from_env(options)) return 2;
  if (!print_build_id) {
    try {
      options.frame_path = ipc::name_of(ipc::frame_path_from_env());
    } catch (const std::invalid_argument& e) {
      std::fprintf(stderr, "palladiond: %s; the daemon was not started\n", e.what());
      return 2;
    }
  }
  // The starter waits for this process to exit and reads the ready line the new one writes.
  if (detach && !print_build_id) return start_detached(argc, argv, options.ready_fd, options.lock_fd);

  std::string build_id;
  try {
    build_id = to_hex(build_id_of_self());
  } catch (const std::exception& e) {
    std::fprintf(stderr, "palladiond: cannot name its own image: %s\n", e.what());
    return 1;
  }
  if (print_build_id) {
    std::printf("%s\n", build_id.c_str());
    return 0;
  }

  if (delay_listen > 0) {
    std::fprintf(stderr, "palladiond[%d]: waiting %ld s before it listens (--test-delay-listen)\n",
                 static_cast<int>(::getpid()), delay_listen);
    std::this_thread::sleep_for(std::chrono::seconds(delay_listen));
  }

  JobRegistry registry;
  try {
    register_builtin_jobs(registry, test_jobs);
    run_registrars(registry);
    if (test_jobs) registry.beside_the_first_job(nullptr);  // the many daemons of the server's tests draw nothing
  } catch (const std::exception& e) {
    std::fprintf(stderr, "palladiond: registering jobs: %s\n", e.what());
    return 1;
  }
  options.build_id = build_id;
  options.jobs = &registry;
  const int rc = serve(options);
  // The frame loop's device and its encoder are never destroyed (loop_request.h), and at exit NVIDIA's library joins
  // threads of its own that wait, for ever, for every open encoder session to be closed. The process's end releases all of
  // it and waits for nobody.
  if (ends_at_once()) {
    std::fflush(nullptr);
    std::_Exit(rc);
  }
  return rc;
}
