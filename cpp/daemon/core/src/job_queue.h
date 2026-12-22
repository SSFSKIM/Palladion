// The life of a job inside palladiond (owner K3; the park, C3 under contract Y8 as
// amended for the Python stepped bake): the serial queue and the one worker that runs it,
// apart from the sockets (server.cpp), and the channel of a job that calls its client.
//
//   queued --admit--> announcing --announced(true)--> running --finish--> handing off
//      |                   \--announced(false)--> dropped    --handed_off()--> (next admit)
//      \--withdraw()--> withdrawn (never runs)
//
//   A job may leave work for after its reply (JobReply::after): the worker does it while the
//   loop hands the reply off, and admits the next job when both are done.
//
//   running (a Calls::Yes job) --first call--> parked --finish--> (its Result; no gate)
//
// Admission and withdrawal take the same lock, so a request is either withdrawn or
// admitted, never both. An admitted job runs only once its whole Started is on its
// client's socket: the loop calls announced(true) then, or announced(false) when the
// connection closes or fails first and the job is dropped. So a client that receives
// no Started knows its job ran nothing. A worker job's Result must have begun to reach
// its client's socket (or that client be gone) before the next job is admitted: the loop
// calls handed_off() then. That is what lets a client whose deadline has passed look at
// its socket first and kill only when no byte of its next frame is there (FD14, Y8).
//
// The park. A job registered Calls::Yes runs on a thread of its own, and the worker waits
// for it as for any job until the job's first call to its client: then the job is parked
// and the worker admits the next job. A parked job never operates the worker's gates (its
// completion is delivered with `parked` set, and the loop neither sets nor releases a gate
// for it), keeps the daemon from being idle until it returns, and is ended by a stop
// without anyone waiting on its client. With a parked job beside the worker, "no other
// client's job can be running on its time" no longer holds for the parked job's client:
// its deadline runs only while the daemon holds the turn (Y8).
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

using SteadyClock = std::chrono::steady_clock;

// A turn from the client, as the loop read it from a Turn message.
struct TurnIn {
  std::uint64_t request = 0;
  std::uint64_t call = 0;
  std::uint64_t grant = 0;
  bool query = false;
  std::uint32_t index = 0;
  Bytes read;
  std::string state;
  Bytes payload;
};

// The channel of one Calls::Yes job to its client. The job's thread calls call(); the
// loop, the socket's only reader and writer, takes the frames it queues, tells it when
// each is flushed, offers it the turns it reads, and judges its clock. Every member is
// under the channel's own mutex.
class SessionChannel final : public Session {
 public:
  SessionChannel(std::uint64_t conn, std::uint64_t request, std::function<void()> wake);

  // Session (the job's thread).
  Bytes call(std::span<const std::uint8_t> payload, const Serve& serve) override;
  void set_call_timeout(std::chrono::milliseconds timeout) override;
  void set_stall_bound(std::chrono::milliseconds bound) override;
  std::vector<std::uint32_t> queries_per_call() const override;
  void check_open() const override;

  // Called once, on the job's thread, at its first call (the queue parks the job).
  void on_first_call(std::function<void()> park);

  // The loop.
  std::uint64_t conn() const noexcept { return conn_; }
  // The frames to write, in order; the loop appends each to the connection's output and
  // then calls queued(end), `end` being the connection's byte count once it is all written.
  std::vector<Bytes> take_frames();
  void queued(std::uint64_t end, SteadyClock::time_point now);
  // The connection has written `flushed` bytes in all; progress at `now` when it grew.
  void flushed(std::uint64_t flushed, SteadyClock::time_point now);
  // A turn read whole; `arrived` is the last moment the loop saw the connection without
  // it (what is charged to the client ends there, so the loop's own lateness is not).
  void offer(TurnIn turn, SteadyClock::time_point arrived);
  // After the loop has read what has arrived: ends the session if the client's time in
  // this call is spent, or if a frame to it has made no progress for the stall bound
  // (then returns true: the loop closes the connection, which cannot take its frames).
  bool judge(SteadyClock::time_point now);
  // When judge() next has something to decide, if anything.
  std::optional<SteadyClock::time_point> next_deadline() const;
  // Ends the session (idempotent; the first reason stands). The job's wait throws.
  void end(const std::string& reason);
  bool ended() const;
  // Whether the client holds the turn: a grant is outstanding and the session has not ended.
  bool holds_turn() const;

 private:
  enum class Phase { Working, Waiting, Serving };
  Bytes frame_locked(bool value, const TurnIn* query, std::span<const std::uint8_t> payload);
  void refuse_locked(const std::string& why);
  std::string name_locked() const;
  [[noreturn]] void throw_ended_locked() const;

  const std::uint64_t conn_;
  const std::uint64_t request_;
  const std::function<void()> wake_;
  mutable std::mutex m_;
  std::condition_variable cv_;
  std::function<void()> park_;
  bool called_ = false;

  std::optional<std::string> ended_;
  Phase phase_ = Phase::Working;
  std::uint64_t call_ = 0;
  std::uint64_t grant_ = 0;          // the grant the client's next turn must echo; 0 none
  std::set<std::uint64_t> issued_;   // every grant sent in this session
  std::uint32_t next_index_ = 0;
  std::set<std::pair<Bytes, std::string>> asked_;  // this call's (read, state) pairs
  std::vector<std::uint32_t> served_;
  std::optional<TurnIn> turn_;

  std::deque<Bytes> frames_;
  // The clock: the client's time in this call is `charged_`, plus, while it holds the
  // turn, the time since the daemon's frame was flushed whole.
  std::chrono::milliseconds timeout_{30000};
  std::chrono::milliseconds stall_{30000};
  SteadyClock::duration charged_{};
  std::optional<std::uint64_t> frame_end_;            // the byte count the latest frame ends at
  std::optional<SteadyClock::time_point> flushed_at_;  // when it was all written
  SteadyClock::time_point progress_at_{};              // the last write progress while it was not
};

struct QueuedJob {
  std::uint64_t conn = 0;
  std::uint64_t request = 0;
  std::string name;
  const JobRegistry::Job* job = nullptr;
  Roots roots;
  Bytes payload;
  std::vector<Bytes> resources;
  std::shared_ptr<SessionChannel> session;  // Calls::Yes jobs only
};

struct JobEvent {
  bool started = false;  // else finished
  bool parked = false;   // a finished job that had given up the worker: no gate is its
  std::uint64_t conn = 0;
  std::uint64_t request = 0;
  wire::JobStatus status = wire::JobStatus::Ok;
  std::string message;
  JobReply reply;
};

class JobQueue {
 public:
  // `wake` tells the loop that events are waiting; it is called from the worker and from
  // session threads.
  JobQueue(std::string build_id, std::function<void()> wake);
  ~JobQueue();

  // Loop thread.
  std::uint32_t push(QueuedJob job);  // returns the number of jobs running or queued ahead
  bool withdraw(std::uint64_t conn, std::uint64_t request);  // true: it was queued and never runs
  void drop(std::uint64_t conn);      // a closed connection's queued jobs never run
  void announced(bool run);           // the admitted job's Started is on its socket (run), or never will be
  void handed_off();                  // the worker job's Result is on its socket, or its client is gone
  std::deque<JobEvent> take_events();
  bool idle();                        // nothing queued, running, handing off or parked
  // Admits nothing more, and waits up to `grace` for every job to return (the loop has
  // ended every session first, so a parked job's wait on its client has ended). True when
  // none is running: every thread is then joined. False when one still runs; it is left
  // running, and the caller exits without destroying anything under it.
  bool stop(std::chrono::milliseconds grace = std::chrono::milliseconds(0));
  std::size_t parked();               // parked jobs not yet returned

  // Worker thread.
  void work();

 private:
  enum class State { Idle, Announcing, Running, HandingOff, Stopped };
  JobEvent run_job(QueuedJob& job);
  static void run_after(const std::string& job, const std::function<void()>& after);
  // The running job will not return in time (JobRequest::hung): answered for it, once, and the
  // queue stops. Its own result, should it return after all, is dropped.
  void hung(std::uint64_t conn, std::uint64_t request, std::string message);
  void run_session(QueuedJob job);
  void join_finished_locked();

  const std::string build_id_;
  const std::function<void()> wake_;
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<QueuedJob> queue_;
  std::deque<JobEvent> events_;
  State state_ = State::Idle;
  bool stop_ = false;
  bool hung_ = false;
  bool finishing_ = false;  // the worker does what its last job left for after its reply
  // Session jobs: their threads, whether each has returned, and how many are parked.
  struct SessionThread {
    std::thread thread;
    std::shared_ptr<bool> done;
  };
  std::vector<SessionThread> sessions_;
  std::size_t live_sessions_ = 0;  // started and not returned, parked or not
  std::size_t parked_ = 0;         // parked and not returned
  bool worker_session_parked_ = false;  // the worker's current session job has parked
  bool worker_session_done_ = false;    // ... or has returned without parking
};

}  // namespace palladion::daemon
