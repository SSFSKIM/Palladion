#include "job_queue.h"

#include <sys/file.h>

#include <algorithm>
#include <cerrno>

namespace palladion::daemon {

JobQueue::JobQueue(std::string build_id, std::function<void()> wake, int execution_lock)
    : build_id_(std::move(build_id)), wake_(std::move(wake)), execution_lock_(execution_lock) {}

namespace {

void flock_retrying(int fd, int op) {
  if (fd < 0) return;
  while (::flock(fd, op) != 0 && errno == EINTR) {
  }
}

}  // namespace

std::uint32_t JobQueue::push(QueuedJob job) {
  std::uint32_t ahead = 0;
  {
    std::lock_guard lock(m_);
    ahead = static_cast<std::uint32_t>(queue_.size() + (state_ != State::Idle && state_ != State::Stopped));
    queue_.push_back(std::move(job));
  }
  cv_.notify_one();
  return ahead;
}

bool JobQueue::withdraw(std::uint64_t conn, std::uint64_t request) {
  std::lock_guard lock(m_);
  const auto it = std::find_if(queue_.begin(), queue_.end(),
                               [&](const QueuedJob& j) { return j.conn == conn && j.request == request; });
  if (it == queue_.end()) return false;
  queue_.erase(it);
  return true;
}

void JobQueue::drop(std::uint64_t conn) {
  std::lock_guard lock(m_);
  std::erase_if(queue_, [&](const QueuedJob& j) { return j.conn == conn; });
}

void JobQueue::announced(bool run) {
  {
    std::lock_guard lock(m_);
    if (state_ == State::Announcing) state_ = run ? State::Running : State::Idle;
  }
  cv_.notify_one();
}

void JobQueue::handed_off() {
  {
    std::lock_guard lock(m_);
    if (state_ == State::HandingOff) state_ = State::Idle;
  }
  cv_.notify_one();
}

std::deque<JobEvent> JobQueue::take_events() {
  std::deque<JobEvent> out;
  std::lock_guard lock(m_);
  out.swap(events_);
  return out;
}

bool JobQueue::idle() {
  std::lock_guard lock(m_);
  return queue_.empty() && state_ == State::Idle;
}

bool JobQueue::stop() {
  bool running = false;
  {
    std::lock_guard lock(m_);
    stop_ = true;
    running = state_ == State::Running;
  }
  cv_.notify_one();
  return !running;
}

void JobQueue::work() {
  for (;;) {
    QueuedJob job;
    {
      std::unique_lock lock(m_);
      cv_.wait(lock, [&] { return stop_ || (state_ == State::Idle && !queue_.empty()); });
      if (stop_) {
        state_ = State::Stopped;
        return;
      }
      job = std::move(queue_.front());
      queue_.pop_front();
      state_ = State::Announcing;
      JobEvent started;
      started.started = true;
      started.conn = job.conn;
      started.request = job.request;
      events_.push_back(std::move(started));
    }
    wake_();
    {
      std::unique_lock lock(m_);
      cv_.wait(lock, [&] { return stop_ || state_ != State::Announcing; });
      if (state_ == State::Announcing) {  // stopped before its Started was out: it never runs
        state_ = State::Stopped;
        return;
      }
      if (state_ == State::Idle) continue;  // its Started never reached its client: dropped
    }
    JobEvent done;
    done.conn = job.conn;
    done.request = job.request;
    // A client killing this daemon as unresponsive holds the execution lock while it
    // does: the job does not begin until it is free, so no job dies half-way that way.
    flock_retrying(execution_lock_, LOCK_EX);
    try {
      const JobRequest request{job.name, job.roots, job.payload, job.resources, build_id_};
      done.reply = job.job->run(request);
    } catch (const JobError& e) {
      done.status = wire::JobStatus::Failed;
      done.message = e.what();
    } catch (const std::exception& e) {
      done.status = wire::JobStatus::Internal;
      done.message = "job " + job.name + " threw: " + e.what();
    } catch (...) {
      done.status = wire::JobStatus::Internal;
      done.message = "job " + job.name + " threw something that is not a std::exception";
    }
    flock_retrying(execution_lock_, LOCK_UN);
    const bool shutdown = done.status == wire::JobStatus::Ok && done.reply.shutdown;
    {
      std::lock_guard lock(m_);
      events_.push_back(std::move(done));
      state_ = shutdown ? State::Stopped : State::HandingOff;
      if (shutdown) stop_ = true;
    }
    wake_();
    if (shutdown) return;
  }
}

}  // namespace palladion::daemon
