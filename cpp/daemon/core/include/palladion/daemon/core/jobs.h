// palladiond's job registration (C1 FD14, contract Y8; owner K3, extended by K9).
//
// A job is a name, a verifier for its payload, and a function. The daemon verifies a
// Submit's payload with the job's verifier before queuing it, runs it on a worker thread of
// its lane (Lane, below), where jobs start in arrival order (one registered Patient::Yes, a
// master's, gives way to the others), and sends the function's reply
// (or its failure) back to the client that submitted it. A job reads and writes only through
// the roots its request carries: the daemon holds no project state between jobs, so
// clients from different worktrees can share it (FD14). A job registered Calls::Yes (the
// session of the Python stepped bake, C3) may call its client and wait for the answer; it
// gives up its worker at its first call and runs on beside it (Calls, Session below).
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

// Who waits for a job's worker while the job runs: a job that does not give way or a client in the middle of an
// edit, or only jobs that do give way. Gone: the job's own client hung up, so nobody waits for the job itself.
enum class Waiting { Nobody, PatientJob, Edit, Gone };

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
  // Who waits for this job's worker now. A long job that can stop between two pieces of its work, and
  // be asked for the rest, looks here to let another through.
  const std::function<Waiting()>* waiting = nullptr;
  // Its place among all the daemon's requests: a later request has a larger one, whatever its lane.
  std::uint64_t arrival = 0;
  // Tells who waits for the job, while it runs, why it takes longer than it would, or that this is over: a clause whose
  // subject is the job ("waits: ..."). From any thread, until the job returns. Null where the client asked for none.
  const std::function<void(std::string)>* note = nullptr;
};

struct JobReply {
  Bytes payload;
  std::vector<Bytes> resources;  // sent as resource frames after the Result
  bool shutdown = false;         // the daemon exits once this reply is sent
  // Work of the job's that its client need not wait for: run by the job's worker with the reply on its way, and over
  // before that worker's next job starts. It says itself, in the log, what fails. A stopping daemon gives it a moment and then ends.
  // Of a Calls::Yes job: run before the reply.
  std::function<void()> after;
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
// registered Calls::Yes gets a Session in its request; it runs on a worker of its lane until
// its first call, then gives up the worker for good and runs on beside it (parked) until it
// returns. It must hold nothing another job needs when it calls: no device, renderer or
// frame state, no lock another job waits on.
enum class Calls : bool { No, Yes };

// What a job needs to itself, and so whom it waits for. A property of the registration, never
// of a job's name; which lane a queued job waits in is asked when a worker could take it
// (JobQueue::lane_locked).
enum class Lane : std::uint8_t {
  // The daemon's GPU: all that draws, encodes, or reads what the device says of itself (a render
  // epoch). One at a time, so what these jobs share needs no lock against each other. The default.
  Device,
  // The GPU too, for what somebody waits to see: it waits with the device's jobs, but goes beside the one that runs while
  // that one's renderer draws pictures ahead of its own frames (Beside). One at a time then as well.
  Picture,
  // The processor alone: never waits for the device. Several at once, beside each other and beside
  // the device's job, so such a job shares only what is made for several threads, opens no device,
  // and publishes a file so that the latest request's stays (publish_in_order, in the jobs library).
  Processor,
  // Nothing beside it but parked sessions: it starts when every job before it is over (a patient one
  // that has not started gives way to it), and none behind it starts first.
  Alone,
};

// Whether pictures go beside the device's job.
enum class Beside : std::uint8_t {
  No,
  Soon,  // no; but the next Patient::BesidePictures job is one that lets them
  Now,
};

// Whether a job gives way to the jobs that do not. For the parts of a long piece of work nobody watches,
// a master's: an author who edits meanwhile sees a picture without waiting for the master. A patient job
// starts when no other waits in its lane and no client is in the middle of an edit; once the masters have been
// held up for 10 s they have a turn as long, in which only a job for their lane goes first (Turns, job_queue.h).
// BesidePictures: the same, but where pictures go beside it (Beside) no edit holds it up.
enum class Patient : std::uint8_t { No, Yes, BesidePictures };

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
    Lane lane = Lane::Device;
  };

  // Registers a job; throws std::logic_error if the name is taken or empty.
  void add(std::string name, Replay replay, PayloadVerifier verify, JobFunction run, Calls calls = Calls::No,
           Patient patient = Patient::No, Lane lane = Lane::Device);

  // A job whose payload is a FlatBuffer with root table T (no file identifier).
  template <class T>
  void add_flatbuffer(std::string name, Replay replay, JobFunction run, Calls calls = Calls::No,
                      Patient patient = Patient::No, Lane lane = Lane::Device) {
    add(std::move(name), replay, [](std::span<const std::uint8_t> p) { return ipc::verify_root<T>(p); },
        std::move(run), calls, patient, lane);
  }
  template <class T>
  void add_flatbuffer(std::string name, Replay replay, JobFunction run, Lane lane) {
    add_flatbuffer<T>(std::move(name), replay, std::move(run), Calls::No, Patient::No, lane);
  }

  // Who answers Beside. The queue asks at every turn, under its lock, from any thread, so it returns at once. No, where
  // nobody is set.
  void pictures_beside(std::function<Beside()> when) { pictures_beside_ = std::move(when); }
  Beside pictures_beside() const { return pictures_beside_ ? pictures_beside_() : Beside::No; }

  // Work of a library's that a new daemon starts beside its first job: `begin` gets the cache root of the first submission
  // that has one, and the daemon's build id. Called once, on the server's own thread, so it returns at once.
  void beside_the_first_job(std::function<void(const std::filesystem::path& cache, std::string_view build_id)> begin) {
    begin_ = std::move(begin);
  }
  const auto& at_first_job() const { return begin_; }

  const Job* find(std::string_view name) const;
  std::vector<std::string> names() const;             // sorted
  std::vector<std::string> replayable_names() const;  // sorted, the Replay::Yes ones

 private:
  std::map<std::string, Job, std::less<>> jobs_;
  std::function<Beside()> pictures_beside_;
  std::function<void(const std::filesystem::path&, std::string_view)> begin_;
};

// A verifier for a job whose payload is empty or raw bytes it checks itself.
bool any_payload(std::span<const std::uint8_t> payload) noexcept;

// The daemon's own jobs: `measure` (measure.h), `import_svg`, `trace_picture` and `shape` (vector.h), and `shutdown`; with `test_jobs`, also
// the test-only jobs `test.echo`, `test.hold`, `test.note`, `test.hold_once`, `test.hold_after`, `test.patient`, `test.hang`,
// `test.processor.echo`, `test.processor.hold`, `test.processor.hang`, `test.processor.hung`,
// `test.pause_store` and `test.throwing_verifier` (palladiond --test-jobs).
void register_builtin_jobs(JobRegistry& registry, bool test_jobs);

// Called by a job that leaves behind what no static destructor or library's own exit may meet: the daemon then ends by
// _Exit, waiting for nobody. From any thread. `false` takes one call back: what it was about is over.
void end_at_once(bool so = true) noexcept;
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
