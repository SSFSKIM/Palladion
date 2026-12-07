// The life of a job inside palladiond (owner K3): the serial queue and the one worker
// that runs it, apart from the sockets (server.cpp).
//
//   queued --admit--> announcing --announced(true)--> running --finish--> handing off
//      |                   \--announced(false)--> dropped    --handed_off()--> (next admit)
//      \--withdraw()--> withdrawn (never runs)
//
// Admission and withdrawal take the same lock, so a request is either withdrawn or
// admitted, never both. An admitted job runs only once its whole Started is on its
// client's socket: the loop calls announced(true) then, or announced(false) when the
// connection closes or fails first and the job is dropped. So a client that receives
// no Started knows its job ran nothing. A finished job's Result must
// have begun to reach its client's socket (or that client be gone) before the next job
// is admitted: the loop calls handed_off() then. That is what lets a client whose
// deadline has passed look at its socket first and kill only when no byte of its Result
// is there: no other client's job can be running on its time (FD14, contract Y8).
//
// The worker holds an flock on the execution lock (`<socket>.executing`) for exactly the
// span of a job's function, and must take it before the function begins. A client that
// is not a job's owner kills an unresponsive daemon only while it holds that lock
// itself, so it never kills a daemon in the middle of a job (contract Y8).
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "palladion/daemon/core/jobs.h"

namespace palladion::daemon {

struct QueuedJob {
  std::uint64_t conn = 0;
  std::uint64_t request = 0;
  std::string name;
  const JobRegistry::Job* job = nullptr;
  Roots roots;
  Bytes payload;
  std::vector<Bytes> resources;
};

struct JobEvent {
  bool started = false;  // else finished
  std::uint64_t conn = 0;
  std::uint64_t request = 0;
  wire::JobStatus status = wire::JobStatus::Ok;
  std::string message;
  JobReply reply;
};

class JobQueue {
 public:
  // `wake` tells the loop that events are waiting; it is called from the worker.
  // `execution_lock` is the open execution lock file, or -1 for none (tests).
  JobQueue(std::string build_id, std::function<void()> wake, int execution_lock = -1);

  // Loop thread.
  std::uint32_t push(QueuedJob job);  // returns the number of jobs running or queued ahead
  bool withdraw(std::uint64_t conn, std::uint64_t request);  // true: it was queued and never runs
  void drop(std::uint64_t conn);      // a closed connection's queued jobs never run
  void announced(bool run);           // the admitted job's Started is on its socket (run), or never will be
  void handed_off();                  // the finished job's Result is on its socket, or its client is gone
  std::deque<JobEvent> take_events();
  bool idle();                        // nothing queued, running or handing off
  bool stop();                        // admit nothing more; true when no job is running

  // Worker thread.
  void work();

 private:
  enum class State { Idle, Announcing, Running, HandingOff, Stopped };
  const std::string build_id_;
  const std::function<void()> wake_;
  const int execution_lock_;
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<QueuedJob> queue_;
  std::deque<JobEvent> events_;
  State state_ = State::Idle;
  bool stop_ = false;
};

}  // namespace palladion::daemon
