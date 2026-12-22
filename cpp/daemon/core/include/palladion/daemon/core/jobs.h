// palladiond's job registration (C1 FD14, contract Y8; owner K3, extended by K9).
//
// A job is a name, a verifier for its payload, and a function. The daemon verifies a
// Submit's payload with the job's verifier before queuing it, runs jobs one at a time
// on its worker thread in arrival order (one registered Patient::Yes, a master's, gives
// way to the others), and sends the function's reply (or its
// failure) back to the client that submitted it. A job reads and writes only through
// the roots its request carries: the daemon holds no project state between jobs, so
// clients from different worktrees can share it (FD14). A job registered Calls::Yes (the
// session of the Python stepped bake, C3) may call its client and wait for the answer; it
// gives up the worker at its first call and runs on beside it (Calls, Session below).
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
#include <chrono>
#include <cstdint>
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

class Session;

// Who waits for the worker while a job runs: a job that does not give way (an edit's, as a rule), or
// only others that do.
enum class Waiting { Nobody, PatientJob, Edit };

struct JobRequest {
  std::string_view job;
  const Roots& roots;
  std::span<const std::uint8_t> payload;  // already passed the job's verifier
  std::span<const Bytes> resources;       // the request's resource frames, in order
  std::string_view build_id;              // the engine build id (build_id.h), 64 hex digits
  Session* session = nullptr;             // the channel to the client: set for Calls::Yes jobs only
  // Called, from any thread, when a part of the job that nothing can interrupt has run past its
  // bound: the client gets status Failed with the message, and the daemon exits with the job
  // still running. Its other clients find it gone and start it again, as after a shutdown.
  const std::function<void(std::string)>* hung = nullptr;
  // Who waits for the worker now. A long job that can stop between two pieces of its work, and be
  // asked for the rest, looks here to let another through.
  const std::function<Waiting()>* waiting = nullptr;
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

// Whether a job may call the client that submitted it (contract Y8, as amended for the
// Python stepped bake). A property of the registration, never of a job's name. A job
// registered Calls::Yes gets a Session in its request; it runs on the serial worker until
// its first call, then gives up the worker for good and runs on beside it (parked) until it
// returns. It must hold nothing another job needs when it calls: no device, renderer or
// frame state, no lock another job waits on.
enum class Calls : bool { No, Yes };

// Whether a job gives way to the jobs that do not. For the parts of a long piece of work nobody watches,
// a master's: an author who edits meanwhile sees a picture without waiting for the master. A patient job
// starts when no other waits and no client is between two requests of an edit, or when it has waited for
// 10 s (Turns, job_queue.h).
enum class Patient : bool { No, Yes };

// One read query of a call: its index within the call and what it reads, (read, state):
// `read` in the job's own encoding, `state` a tag of the job's closed set. The daemon
// checks only the envelope (the index, both written and not empty, the pair not asked
// before in this call, compared byte for byte, so the job must refuse any spelling of a
// read that is not its one canonical form); the job judges the rest and refuses what it
// cannot serve by throwing JobError.
struct SessionQuery {
  std::uint32_t index = 0;
  std::span<const std::uint8_t> read;
  std::string_view state;
  std::span<const std::uint8_t> payload;
};

// What Session::call throws when the session is over before the call's answer: a turn
// refused by name, the per-call timeout, a stalled transfer to the client, its closed
// connection, or the daemon stopping. The job fails with this message.
struct SessionEnded : JobError {
  using JobError::JobError;
};

// The channel of a Calls::Yes job to its client. One call is in flight at a time; calls
// are numbered from 1. Used only from the job's own thread.
class Session {
 public:
  using Serve = std::function<Bytes(const SessionQuery&)>;
  virtual ~Session() = default;

  // Sends a call and waits for its answer, which it returns. Each query the client sends
  // first is served on this thread by `serve` (its value's payload; JobError refuses it
  // and fails the job) before the wait goes on. The first call gives up the worker.
  // Throws SessionEnded.
  virtual Bytes call(std::span<const std::uint8_t> payload, const Serve& serve) = 0;

  // The per-call timeout: the client's turns of one call, summed, each from the completed
  // flush of the daemon's frame to the complete receipt of the client's turn. 30 s unless
  // set (per build).
  virtual void set_call_timeout(std::chrono::milliseconds timeout) = 0;
  // How long a frame to the client may make no progress (the client not reading) before
  // the session fails. 30 s unless set.
  virtual void set_stall_bound(std::chrono::milliseconds bound) = 0;

  // The queries served in each call so far, in call order.
  virtual std::vector<std::uint32_t> queries_per_call() const = 0;

  // Throws SessionEnded if the session is over (its client gone, a turn refused, the
  // daemon stopping). A job calls it just before its commit point (an atomic publication):
  // a session that ended before the commit publishes nothing; one lost after it may leave
  // one complete publication, never a partial one.
  virtual void check_open() const = 0;
};

using PayloadVerifier = std::function<bool(std::span<const std::uint8_t>)>;
using JobFunction = std::function<JobReply(const JobRequest&)>;

class JobRegistry {
 public:
  struct Job {
    Replay replay;
    PayloadVerifier verify;
    JobFunction run;
    Calls calls = Calls::No;
    Patient patient = Patient::No;
  };

  // Registers a job; throws std::logic_error if the name is taken or empty.
  void add(std::string name, Replay replay, PayloadVerifier verify, JobFunction run, Calls calls = Calls::No,
           Patient patient = Patient::No);

  // A job whose payload is a FlatBuffer with root table T (no file identifier).
  template <class T>
  void add_flatbuffer(std::string name, Replay replay, JobFunction run, Calls calls = Calls::No,
                      Patient patient = Patient::No) {
    add(std::move(name), replay, [](std::span<const std::uint8_t> p) { return ipc::verify_root<T>(p); },
        std::move(run), calls, patient);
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
// the test-only jobs `test.echo`, `test.hold`, `test.hold_once`, `test.patient`, `test.hang`,
// `test.pause_store` and `test.throwing_verifier` (palladiond --test-jobs).
void register_builtin_jobs(JobRegistry& registry, bool test_jobs);

// Called by a job that leaves behind what no static destructor or library's own exit may meet: the daemon then ends by
// _Exit, waiting for nobody. From any thread.
void end_at_once() noexcept;
bool ends_at_once() noexcept;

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
