// palladiond (C1 FD14; owner K3): the warm daemon that builds, measures and renders.
//
//   palladiond --socket PATH [--detach] [--ready-fd N] [--lock-fd N] [--idle-exit SECONDS]
//              [--test-jobs]
//   palladiond --print-build-id
//   palladiond --write-build-id PATH
//
// Clients start it (python/palladion/client/); see contract Y8 for the socket path rule
// and the protocol. --detach forks once so the starter does not have to reap it;
// --ready-fd names a descriptor that gets "ready <pid>\n" once the socket listens;
// --lock-fd names the starter's locked descriptor of the start lock, held until then;
// --idle-exit (default 3600, 0 for never) ends a daemon nobody has used for that long;
// --test-jobs adds the test-only jobs, and --test-delay-listen waits that many seconds
// before binding (a slow start, for the start lock's tests). --print-build-id prints the engine build id;
// --write-build-id writes the sidecar the build puts beside the binary (build_id.h).
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>

#include "palladion/daemon/core/build_id.h"
#include "palladion/daemon/core/jobs.h"
#include "palladion/daemon/core/server.h"

namespace {

int usage(const char* why) {
  std::fprintf(stderr,
               "palladiond: %s\nusage: palladiond --socket PATH [--detach] [--ready-fd N] [--lock-fd N] "
               "[--idle-exit SECONDS] [--test-jobs]\n       palladiond --print-build-id\n"
               "       palladiond --write-build-id PATH\n",
               why);
  return 2;
}

bool parse_int(const char* s, long& out) {
  char* end = nullptr;
  out = std::strtol(s, &end, 10);
  return end && *end == '\0' && end != s && out >= 0;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace palladion::daemon;
  ServerOptions options;
  bool detach = false;
  bool test_jobs = false;
  long delay_listen = 0;
  bool print_build_id = false;
  std::filesystem::path sidecar;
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
    } else if (a == "--test-delay-listen" && has_value && parse_int(argv[i + 1], n)) {
      delay_listen = n;
      ++i;
    } else if (a == "--write-build-id" && has_value) {
      sidecar = argv[++i];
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
      ++i;
    } else {
      return usage(("unknown or incomplete argument " + std::string(a)).c_str());
    }
  }

  std::string build_id;
  try {
    if (!sidecar.empty()) {
      write_build_id_sidecar(sidecar);
      return 0;
    }
    build_id = to_hex(build_id_of_self());
  } catch (const std::exception& e) {
    std::fprintf(stderr, "palladiond: cannot name its own image: %s\n", e.what());
    return 1;
  }
  if (print_build_id) {
    std::printf("%s\n", build_id.c_str());
    return 0;
  }
  if (options.socket.empty()) return usage("--socket is required");

  if (detach) {
    // Before any thread exists. The starter waits for this parent and reads the ready line.
    const pid_t pid = ::fork();
    if (pid < 0) {
      std::perror("palladiond: fork");
      return 1;
    }
    if (pid > 0) std::_Exit(0);
    ::setsid();
  }

  if (delay_listen > 0) std::this_thread::sleep_for(std::chrono::seconds(delay_listen));

  JobRegistry registry;
  try {
    register_builtin_jobs(registry, test_jobs);
    run_registrars(registry);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "palladiond: registering jobs: %s\n", e.what());
    return 1;
  }
  options.build_id = build_id;
  options.jobs = &registry;
  return serve(options);
}
