// palladiond's job registration (C1 FD14, contract Y8; owner K3, extended by K9).
//
// A job is a name, a verifier for its payload, and a function. The daemon verifies a
// Submit's payload with the job's verifier before queuing it, runs jobs one at a time
// on its worker thread in arrival order, and sends the function's reply (or its
// failure) back to the client that submitted it. A job reads and writes only through
// the roots its request carries: the daemon holds no project state between jobs, so
// clients from different worktrees can share it (FD14).
//
// A job runs only after its Started is on its client's socket, so a client that loses
// the daemon before reading Started knows the job ran nothing and sends it again. A job
// that dies with its daemon after Started is run again only if it was registered
// Replay::Yes (contract Y8 has the client's rule).
//
// JobRequest::build_id is the engine build id (build_id.h): the BLAKE3-256 of the
// running daemon's image, which FD6's render epoch hashes.
//
// Jobs of another library (K9's cpp/daemon/jobs/) register themselves: in one of its
// source files, at namespace scope,
//
//   void register_build_jobs(palladion::daemon::JobRegistry& r) {
//     r.add_flatbuffer<my::wire::BuildRequest>("build", palladion::daemon::Replay::Yes,
//                                              [](const palladion::daemon::JobRequest& q) { ... });
//   }
//   PALLADION_DAEMON_JOBS(register_build_jobs);
//
// palladiond links pld_daemon_jobs whole (cpp/daemon/core/CMakeLists.txt), so every
// object file of that library, and with it every registration, is in the daemon.
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/daemon/ipc/wire.h"

namespace palladion::daemon {

using Bytes = std::vector<std::uint8_t>;

// The roots a request carries (wire::Roots): absolute paths, empty when not given.
struct Roots {
  std::filesystem::path project;
  std::filesystem::path cache;  // frames/, typeset/, pipelines/, luts/ beneath it (FD14)
  std::filesystem::path blobs;  // the blob store (C6's layout)
  std::filesystem::path output;
};

struct JobRequest {
  std::string_view job;
  const Roots& roots;
  std::span<const std::uint8_t> payload;  // already passed the job's verifier
  std::span<const Bytes> resources;       // the request's resource frames, in order
  std::string_view build_id;              // the engine build id (build_id.h), 64 hex digits
};

struct JobReply {
  Bytes payload;
  std::vector<Bytes> resources;  // sent as resource frames after the Result
  bool shutdown = false;         // the daemon exits once this reply is sent
};

// What a job throws to fail: the client gets status Failed with this message. Any
// other exception is reported as Internal, a daemon bug.
struct JobError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Whether a client may run a job again after its daemon died while running it, once.
// A job is Replay::Yes only if every effect it has is content-addressed, or appears by
// atomic rename with bytes fixed by the request: then running it twice, or half of it
// and then all of it, leaves what running it once leaves. Any other job is Replay::No.
enum class Replay : bool { No, Yes };

using PayloadVerifier = std::function<bool(std::span<const std::uint8_t>)>;
using JobFunction = std::function<JobReply(const JobRequest&)>;

class JobRegistry {
 public:
  struct Job {
    Replay replay;
    PayloadVerifier verify;
    JobFunction run;
  };

  // Registers a job; throws std::logic_error if the name is taken or empty.
  void add(std::string name, Replay replay, PayloadVerifier verify, JobFunction run);

  // A job whose payload is a FlatBuffer with root table T (no file identifier).
  template <class T>
  void add_flatbuffer(std::string name, Replay replay, JobFunction run) {
    add(std::move(name), replay, [](std::span<const std::uint8_t> p) { return ipc::verify_root<T>(p); },
        std::move(run));
  }

  const Job* find(std::string_view name) const;
  std::vector<std::string> names() const;             // sorted
  std::vector<std::string> replayable_names() const;  // sorted, the Replay::Yes ones

 private:
  std::map<std::string, Job, std::less<>> jobs_;
};

// A verifier for a job whose payload is empty or raw bytes it checks itself.
bool any_payload(std::span<const std::uint8_t> payload) noexcept;

// The daemon's own jobs: `measure` (measure.h) and `shutdown`; with `test_jobs`, also
// the test-only jobs `test.echo`, `test.hold`, `test.hold_once`, `test.hang`,
// `test.pause_store` and `test.throwing_verifier` (palladiond --test-jobs).
void register_builtin_jobs(JobRegistry& registry, bool test_jobs);

// Self-registration of linked job libraries (PALLADION_DAEMON_JOBS).
using JobRegistrar = void (*)(JobRegistry&);
int add_registrar(JobRegistrar registrar) noexcept;
// Runs every registrar linked into this executable, in an unspecified order.
void run_registrars(JobRegistry& registry);

}  // namespace palladion::daemon

#define PALLADION_DAEMON_JOBS_CAT2(a, b) a##b
#define PALLADION_DAEMON_JOBS_CAT(a, b) PALLADION_DAEMON_JOBS_CAT2(a, b)
// Registers `function` (void(JobRegistry&)) with every palladiond this file links into.
#define PALLADION_DAEMON_JOBS(function)                                                  \
  [[maybe_unused]] static const int PALLADION_DAEMON_JOBS_CAT(pld_daemon_jobs_, __LINE__) = \
      ::palladion::daemon::add_registrar(&(function))
