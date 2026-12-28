// The life of a job inside palladiond (owner K3; the park, C3 under contract Y8 as
// amended for the Python stepped bake): the queue and the workers that run it, apart from the
// sockets (server.cpp), and the channel of a job that calls its client.
//
// The lanes (Lane, in jobs.h). Each worker belongs to one lane and runs one job at a time: the
// device's lane has one worker, the pictures' one, the processor's several, so what needs no GPU never
// waits for what does. A job of the pictures' lane is one of the device's unless pictures go beside the
// device's job now, which is asked at every turn. One queue holds every job in arrival order. A worker takes the first job that
// waits in its lane, so jobs of a lane start in the order they arrived (but for the patient ones,
// below); a job of Lane::Alone starts when it is the first of all and no worker has work, and
// what is behind it starts when it is over. Each worker has its own passage through the states below:
//
//   queued --admit--> announcing --announced(true)--> running --finish--> handing off
//      |                   \--announced(false)--> dropped    --handed_off()--> (next admit)
//      \--withdraw()--> withdrawn (never runs)
//
//   A job may leave work for after its reply (JobReply::after): its worker does it while the
//   loop hands the reply off, and takes its next job when both are done.
//
//   running (a Calls::Yes job) --first call--> parked --finish--> (its Result; no gate)
//
// Admission and withdrawal take the same lock, so a request is either withdrawn or
// admitted, never both. An admitted job runs only once its whole Started is on its
// client's socket: the loop calls announced(true) then, or announced(false) when the
// connection closes or fails first and the job is dropped. So a client that receives
// no Started knows its job ran nothing. A worker job's Result must have begun to reach
// its client's socket (or that client be gone) before that worker takes its next job: the loop
// calls handed_off() then. That is what lets a client whose deadline has passed look at
// its socket first and kill only when no byte of its next frame is there (FD14, Y8). The kill
// ends the jobs beside it too, as any death of the daemon does: their clients follow Y8's rule
// for a job lost after its Started.
//
// The park. A job registered Calls::Yes runs on a thread of its own, and its worker waits
// for it as for any job until the job's first call to its client: then the job is parked
// and the worker takes its next job. A parked job never operates the worker's gates (its
// completion is delivered with `parked` set, and the loop neither sets nor releases a gate
// for it), keeps the daemon from being idle until it returns, and is ended by a stop
// without anyone waiting on its client. Other clients' jobs run on a parked job's time, so
// its client's deadline runs only while the daemon holds the turn (Y8).
//
// Whose turn it is (Turns). A job registered Patient::Yes, a master's, gives way: it starts when
// no other waits in its lane and no client is in the middle of an edit. An edit is several
// requests (each measurement of a text, the build, the picture) with its client's own work between
// them, and only the picture needs the device; a master that took the device meanwhile would keep it
// for seconds just when the picture is asked for. So a client that is no master is in the middle of
// an edit
//   - while a job of its own waits or runs in another lane, for `work` from its start at most (a
//     long lint is no edit);
//   - from the end of its job until it hangs up or has asked for nothing for `quiet`.
// A master that runs hears of both (JobRequest::waiting) and makes room at its next cut.
// A client may say that it is no edit (Hello.no_edit): a film's scene that did not change, which is built
// again beside the film's own master, only to be sure of it.
//
// That alone would leave a master nothing beside a client that never pauses. So the queue counts what the
// masters are owed: it grows while a patient job waits and none runs, by the time that takes, and shrinks
// while one runs. When it reaches `bound`, the masters have their turn until nothing is owed: only a job
// that waits for their lane itself is then an edit to them, so the picture of one still waits for a cut at
// most, and beside work in the other lane alone they have half of the device at worst. The count is the
// queue's, not a job's: a master that yields and asks again goes on where it was.
//
// While pictures go beside the device's job (Beside) no edit holds a master up: it hears of none, only of another
// patient job. Such a master (Patient::BesidePictures) starts at once too, a picture that waits already going before it.
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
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

// How long a patient job is held up for the clients of the others.
struct Turns {
  std::chrono::milliseconds quiet{2000};   // since the last job of a client that is still there
  std::chrono::milliseconds grace{150};    // since such a client hung up: one preview is several processes, one after another
  std::chrono::milliseconds bound{10000};  // in all, over the jobs of every master: then they have a turn as long as that
  std::chrono::milliseconds work{5000};    // since a job began, or came, that needs another lane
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
  bool no_edit = false;                     // its client's word (Hello.no_edit)
  bool notes = false;                       // Submit's
  std::uint64_t arrival = 0;                // set by push(), as is
  SteadyClock::time_point since{};          // when it came
};

struct JobEvent {
  bool started = false;  // else finished,
  bool note = false;     // or neither: `message` is a word of the running job's to its client (JobRequest::note)
  bool parked = false;   // a finished job that had given up its worker: no gate is its
  std::size_t worker = 0;  // whose job it is, unless it parked
  std::uint64_t conn = 0;
  std::uint64_t request = 0;
  wire::JobStatus status = wire::JobStatus::Ok;
  std::string message;
  JobReply reply;
};

class JobQueue {
 public:
  // `wake` tells the loop that events are waiting; it is called from the workers and from
  // session threads. `processors`: how many jobs of Lane::Processor run at once.
  // `pictures_beside`: JobRegistry's.
  JobQueue(std::string build_id, std::function<void()> wake, std::size_t processors, Turns turns = {},
           std::function<Beside()> pictures_beside = {});
  ~JobQueue();

  // Loop thread.
  std::uint32_t push(QueuedJob job);  // returns the number of jobs running or queued ahead of it in its lane
  bool withdraw(std::uint64_t conn, std::uint64_t request);  // true: it was queued and never runs
  void drop(std::uint64_t conn);      // a closed connection: its queued jobs never run, and it asks for nothing more
  void announced(std::size_t worker, bool run);  // the admitted job's Started is on its socket (run), or never will be
  void handed_off(std::size_t worker);           // the worker job's Result is on its socket, or its client is gone
  std::deque<JobEvent> take_events();
  bool idle();                        // nothing queued, running, handing off or parked
  // Admits nothing more, and waits up to `grace` for every job to return (the loop has
  // ended every session first, so a parked job's wait on its client has ended). True when
  // none is running: every thread is then joined. False when one still runs; it is left
  // running, and the caller exits without destroying anything under it.
  bool stop(std::chrono::milliseconds grace = std::chrono::milliseconds(0));
  std::size_t parked();               // parked jobs not yet returned

  // Every worker has a thread, which calls work() with its number, from 0.
  std::size_t workers() const noexcept { return workers_.size(); }
  void work(std::size_t worker);

  // A quarter of the machine's processors, at least 2 and at most 8: a build keeps one busy and
  // briefly all of them, the frames being drawn beside it need theirs, and a long lint must
  // not keep an edit's text waiting.
  static std::size_t processors_here();

 private:
  enum class State { Idle, Announcing, Running, HandingOff, Stopped };
  struct Worker {
    explicit Worker(Lane of) : lane(of) {}
    const Lane lane;
    State state = State::Idle;
    bool finishing = false;  // does what its last job left for after its reply
    bool session_parked = false;  // its current session job has parked
    bool session_done = false;    // ... or has returned without parking
    std::uint64_t conn = 0;       // whose job it has, unless it is free,
    bool patient = false;         // whether that is a patient one,
    bool alone = false;           // or one of Lane::Alone,
    SteadyClock::time_point since{};  // and when it took it
    bool free() const { return state == State::Idle && !finishing; }
  };
  Beside pictures_beside() const { return pictures_beside_ ? pictures_beside_() : Beside::No; }
  // The admission rule, whole, in three questions. Which lane a queued job waits in now: asked again
  // whenever a worker is free, so an answer may depend on what runs.
  Lane lane_locked(const QueuedJob& job) const;
  // Until when a patient job gives way to clients in the middle of an edit, if nothing changes.
  SteadyClock::time_point edits_until_locked() const;
  // Which job a free worker takes at `now`, or the end of the queue; then `again` is when time alone
  // may give it one.
  std::deque<QueuedJob>::iterator next_locked(const Worker& worker, SteadyClock::time_point now,
                                              std::optional<SteadyClock::time_point>& again);
  Waiting waiting(const Worker& worker);
  // Whether the client is there, is no master, and has not said that it is no edit.
  bool may_edit_locked(std::uint64_t conn) const;
  // A job no longer has its worker: from now its client is in the middle of an edit, unless it is a master's.
  void left_locked(std::uint64_t conn);
  // A patient job is admitted, or has ended: what the masters are owed then.
  void waited_locked(const QueuedJob& patient, SteadyClock::time_point now);
  void ran_locked(SteadyClock::time_point since, SteadyClock::time_point now);
  JobEvent run_job(QueuedJob& job, std::size_t worker);
  static void run_after(const std::string& job, const std::function<void()>& after);
  // The running job will not return in time (JobRequest::hung): answered for it, once, and the
  // queue stops. Its own result, should it return after all, is dropped.
  void hung(std::size_t worker, std::uint64_t conn, std::uint64_t request, std::string message);
  void run_session(QueuedJob job, std::size_t worker);
  void join_finished_locked();

  const std::string build_id_;
  const std::function<void()> wake_;
  const Turns turns_;
  const std::function<Beside()> pictures_beside_;
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<QueuedJob> queue_;
  // The connections that have asked for a job and are still there.
  struct Client {
    bool patient = false;                   // it has asked for a patient job: a master
    bool no_edit = false;                   // it said so
    SteadyClock::time_point holds_until{};  // it is in the middle of an edit until then, unless it asks again
  };
  std::map<std::uint64_t, Client> clients_;
  SteadyClock::time_point grace_until_{};
  SteadyClock::duration owed_{};            // to the masters, `bound` at most,
  SteadyClock::time_point owed_at_{};       // as counted when a patient job last started or ended
  bool turn_ = false;                       // it reached `bound`, and has not been paid since
  std::deque<JobEvent> events_;
  std::vector<Worker> workers_;  // as many as there ever are
  std::uint64_t arrivals_ = 0;
  bool stop_ = false;
  bool hung_ = false;
  // Session jobs: their threads, whether each has returned, and how many are parked.
  struct SessionThread {
    std::thread thread;
    std::shared_ptr<bool> done;
  };
  std::vector<SessionThread> sessions_;
  std::size_t live_sessions_ = 0;  // started and not returned, parked or not
  std::size_t parked_ = 0;         // parked and not returned
};

}  // namespace palladion::daemon
