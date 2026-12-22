#include "job_queue.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <functional>
#include <random>
#include <stdexcept>

namespace palladion::daemon {
namespace {

// Grants: nonzero, never repeated by one daemon (a counter), and unlike another daemon's
// (a random base), so a turn carried over from another request or daemon never matches.
std::uint64_t next_grant() {
  static const std::uint64_t base = [] {
    std::random_device rd;
    return (std::uint64_t{rd()} << 32) ^ rd();
  }();
  static std::atomic<std::uint64_t> counter{0};
  for (;;) {
    const std::uint64_t g = base + counter.fetch_add(1) * 0x9E3779B97F4A7C15ull;
    if (g != 0) return g;
  }
}

std::string seconds(SteadyClock::duration d) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.3f", std::chrono::duration<double>(d).count());
  return buf;
}

bool is_patient(const QueuedJob& job) { return job.job->patient == Patient::Yes; }

}  // namespace

// ------------------------------------------------------------------ the session

SessionChannel::SessionChannel(std::uint64_t conn, std::uint64_t request, std::function<void()> wake)
    : conn_(conn), request_(request), wake_(std::move(wake)) {}

void SessionChannel::on_first_call(std::function<void()> park) {
  std::lock_guard lock(m_);
  park_ = std::move(park);
}

void SessionChannel::set_call_timeout(std::chrono::milliseconds timeout) {
  std::lock_guard lock(m_);
  timeout_ = timeout;
}

void SessionChannel::set_stall_bound(std::chrono::milliseconds bound) {
  std::lock_guard lock(m_);
  stall_ = bound;
}

std::vector<std::uint32_t> SessionChannel::queries_per_call() const {
  std::lock_guard lock(m_);
  return served_;
}

std::string SessionChannel::name_locked() const {
  return "request " + std::to_string(request_) + ", call " + std::to_string(call_);
}

void SessionChannel::throw_ended_locked() const { throw SessionEnded(*ended_); }

void SessionChannel::check_open() const {
  std::lock_guard lock(m_);
  if (ended_) throw_ended_locked();
}

Bytes SessionChannel::frame_locked(bool value, const TurnIn* query, std::span<const std::uint8_t> payload) {
  grant_ = next_grant();
  issued_.insert(grant_);
  flatbuffers::FlatBufferBuilder fbb(256 + payload.size());
  const auto body = fbb.CreateVector(payload.data(), payload.size());
  if (value) {
    const auto read = fbb.CreateVector(query->read.data(), query->read.size());
    const auto state = fbb.CreateString(query->state);
    const auto v = wire::CreateValue(fbb, request_, call_, query->index, read, state, grant_, body);
    fbb.Finish(wire::CreateMessage(fbb, wire::Body::Value, v.Union()), wire::MessageIdentifier());
  } else {
    const auto c = wire::CreateCall(fbb, request_, call_, grant_, body);
    fbb.Finish(wire::CreateMessage(fbb, wire::Body::Call, c.Union()), wire::MessageIdentifier());
  }
  if (fbb.GetSize() > ipc::kMaxMessageBytes) {
    throw JobError(name_locked() + ": a " + (value ? "value" : "call") + " of " + std::to_string(fbb.GetSize()) +
                   " bytes is over the message limit of " + std::to_string(ipc::kMaxMessageBytes));
  }
  phase_ = Phase::Waiting;
  frame_end_.reset();
  flushed_at_.reset();
  return ipc::message_frame(fbb);
}

Bytes SessionChannel::call(std::span<const std::uint8_t> payload, const Serve& serve) {
  std::function<void()> park;
  {
    std::lock_guard lock(m_);
    if (ended_) throw_ended_locked();
    if (phase_ != Phase::Working) throw std::logic_error("Session::call while a call is in flight");
    if (!called_) {
      called_ = true;
      park.swap(park_);
    }
  }
  if (park) park();  // gives up the worker for good, before anything waits on the client

  std::unique_lock lock(m_);
  if (ended_) throw_ended_locked();
  ++call_;
  next_index_ = 0;
  asked_.clear();
  served_.push_back(0);
  charged_ = {};
  frames_.push_back(frame_locked(false, nullptr, payload));
  lock.unlock();
  wake_();
  lock.lock();
  for (;;) {
    cv_.wait(lock, [&] { return ended_.has_value() || turn_.has_value(); });
    if (ended_) throw_ended_locked();
    TurnIn turn = std::move(*turn_);
    turn_.reset();
    if (!turn.query) return std::move(turn.payload);  // offer() has made the phase Working
    lock.unlock();
    const SessionQuery query{turn.index, turn.read, turn.state, turn.payload};
    Bytes value = serve(query);  // on this thread: the job's own time, uncharged to the client
    lock.lock();
    if (ended_) throw_ended_locked();
    ++served_.back();
    frames_.push_back(frame_locked(true, &turn, value));
    lock.unlock();
    wake_();
    lock.lock();
  }
}

std::vector<Bytes> SessionChannel::take_frames() {
  std::lock_guard lock(m_);
  std::vector<Bytes> out(std::make_move_iterator(frames_.begin()), std::make_move_iterator(frames_.end()));
  frames_.clear();
  return out;
}

void SessionChannel::queued(std::uint64_t end, SteadyClock::time_point now) {
  std::lock_guard lock(m_);
  frame_end_ = end;
  flushed_at_.reset();
  progress_at_ = now;
}

void SessionChannel::flushed(std::uint64_t flushed, SteadyClock::time_point now) {
  std::lock_guard lock(m_);
  if (!frame_end_ || flushed_at_) return;
  if (flushed >= *frame_end_) {
    flushed_at_ = now;  // the client's time in this turn starts here
  } else {
    progress_at_ = now;
  }
}

void SessionChannel::refuse_locked(const std::string& why) {
  if (!ended_) ended_ = name_locked() + ": refused a turn: " + why + "; the session ends";
  cv_.notify_all();
}

void SessionChannel::offer(TurnIn turn, SteadyClock::time_point arrived) {
  std::lock_guard lock(m_);
  if (ended_) return;
  if (turn.request != request_) {
    return refuse_locked("a turn of request " + std::to_string(turn.request) + " in the session of request " +
                         std::to_string(request_));
  }
  if (phase_ == Phase::Working) {
    return refuse_locked(call_ == 0 ? "a turn before the job's first call"
                                    : "a turn after the answer to call " + std::to_string(call_));
  }
  if (phase_ == Phase::Serving) {
    return refuse_locked("a turn while the daemon holds the turn (it is serving query " +
                         std::to_string(next_index_ - 1) + ")");
  }
  if (turn.grant == 0) return refuse_locked("a turn without a grant");
  if (turn.grant != grant_) {
    return refuse_locked(issued_.contains(turn.grant)
                             ? "a turn echoing a grant already consumed or superseded (" + std::to_string(turn.grant) + ")"
                             : "a turn echoing a grant this session never sent (" + std::to_string(turn.grant) + ")");
  }
  if (turn.call != call_) {
    return refuse_locked("a turn for call " + std::to_string(turn.call) + " while call " + std::to_string(call_) +
                         " is outstanding");
  }
  // The turn is the client's only once the frame granting it is all written: a turn formed
  // from part of it (a grant read in a large frame's prefix) would let the client skip the
  // rest, and the stall bound with it.
  if (!flushed_at_) return refuse_locked("a turn before the daemon's frame granting it was all written");
  if (turn.query) {
    if (turn.index != next_index_) {
      return refuse_locked("query index " + std::to_string(turn.index) + " where " + std::to_string(next_index_) +
                           " was due");
    }
    if (turn.read.empty()) return refuse_locked("query " + std::to_string(turn.index) + " names no read");
    if (turn.state.empty()) return refuse_locked("query " + std::to_string(turn.index) + " has no state tag");
    if (!asked_.emplace(turn.read, turn.state).second) {
      return refuse_locked("query " + std::to_string(turn.index) + " repeats an earlier query's (read, state) in call " +
                           std::to_string(call_));
    }
  }
  // Accepted: the grant is consumed, and the client's interval ends where the loop last
  // saw the connection without this turn.
  grant_ = 0;
  if (flushed_at_ && arrived > *flushed_at_) charged_ += arrived - *flushed_at_;
  frame_end_.reset();
  flushed_at_.reset();
  if (turn.query) {
    next_index_ = turn.index + 1;
    phase_ = Phase::Serving;
  } else {
    phase_ = Phase::Working;
  }
  turn_ = std::move(turn);
  cv_.notify_all();
}

bool SessionChannel::judge(SteadyClock::time_point now) {
  std::lock_guard lock(m_);
  if (ended_ || phase_ != Phase::Waiting || !frame_end_) return false;
  if (!flushed_at_) {
    if (now - progress_at_ < stall_) return false;
    ended_ = name_locked() + ": the client took none of the daemon's frame for " + seconds(now - progress_at_) +
             " s (the stall bound is " + seconds(stall_) + " s); the session ends";
    cv_.notify_all();
    return true;
  }
  const auto spent = charged_ + (now - *flushed_at_);
  if (spent < timeout_) return false;
  ended_ = name_locked() + ": the client's turns took " + seconds(spent) + " s, past the per-call timeout of " +
           seconds(timeout_) + " s; the session ends";
  cv_.notify_all();
  return false;
}

std::optional<SteadyClock::time_point> SessionChannel::next_deadline() const {
  std::lock_guard lock(m_);
  if (ended_ || phase_ != Phase::Waiting || !frame_end_) return std::nullopt;
  if (!flushed_at_) return progress_at_ + stall_;
  return *flushed_at_ + (timeout_ - charged_);
}

void SessionChannel::end(const std::string& reason) {
  {
    std::lock_guard lock(m_);
    if (!ended_) ended_ = name_locked() + ": " + reason + "; the session ends";
  }
  cv_.notify_all();
}

bool SessionChannel::ended() const {
  std::lock_guard lock(m_);
  return ended_.has_value();
}

bool SessionChannel::holds_turn() const {
  std::lock_guard lock(m_);
  return !ended_ && grant_ != 0;
}

// ------------------------------------------------------------------ the queue

JobQueue::JobQueue(std::string build_id, std::function<void()> wake, Turns turns)
    : build_id_(std::move(build_id)), wake_(std::move(wake)), turns_(turns) {}

JobQueue::~JobQueue() {
  // stop() joins every session thread before a clean exit, and any other exit is _Exit; a
  // thread still here has returned (live_sessions_ counts it until then), so joining is brief.
  for (SessionThread& s : sessions_) {
    if (s.thread.joinable()) s.thread.join();
  }
}

std::uint32_t JobQueue::push(QueuedJob job) {
  std::uint32_t ahead = 0;
  {
    std::lock_guard lock(m_);
    const bool patient = is_patient(job);
    if (patient) clients_[job.conn].patient = true;
    else clients_.try_emplace(job.conn);
    ahead = static_cast<std::uint32_t>((patient ? std::ptrdiff_t(queue_.size()) : std::ranges::count_if(queue_, std::not_fn(is_patient))) +
                                       (state_ != State::Idle && state_ != State::Stopped));
    job.since = SteadyClock::now();
    queue_.push_back(std::move(job));
  }
  cv_.notify_all();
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
  {
    std::lock_guard lock(m_);
    std::erase_if(queue_, [&](const QueuedJob& j) { return j.conn == conn; });
    const auto it = clients_.find(conn);
    if (it == clients_.end()) return;
    const auto now = SteadyClock::now();
    if (it->second.holds_until > now) grace_until_ = now + turns_.grace;
    clients_.erase(it);
  }
  cv_.notify_all();  // a patient job may have waited for it
}

std::deque<QueuedJob>::iterator JobQueue::next_locked(SteadyClock::time_point now,
                                                      std::optional<SteadyClock::time_point>& again) {
  const auto patient = std::ranges::find_if(queue_, is_patient);
  const auto edit = std::ranges::find_if_not(queue_, is_patient);
  if (patient == queue_.end()) return edit;
  const auto due = patient->since + turns_.bound;
  if (now >= due) return patient;
  if (edit != queue_.end()) return edit;
  auto held = grace_until_;
  for (const auto& [conn, client] : clients_) held = std::max(held, client.holds_until);
  if (now >= held) return patient;
  again = std::min(held, due);
  return queue_.end();
}

Waiting JobQueue::waiting() {
  std::lock_guard lock(m_);
  if (queue_.empty()) return Waiting::Nobody;
  return std::ranges::all_of(queue_, is_patient) ? Waiting::PatientJob : Waiting::Edit;
}

void JobQueue::left_locked(std::uint64_t conn) {
  const auto it = clients_.find(conn);
  if (it == clients_.end() || it->second.patient) return;  // it has hung up, or is a master
  if (std::ranges::any_of(clients_, [](const auto& c) { return c.second.patient; }))
    it->second.holds_until = SteadyClock::now() + turns_.quiet;
}

void JobQueue::announced(bool run) {
  {
    std::lock_guard lock(m_);
    if (state_ == State::Announcing) state_ = run ? State::Running : State::Idle;
  }
  cv_.notify_all();
}

void JobQueue::handed_off() {
  {
    std::lock_guard lock(m_);
    if (state_ == State::HandingOff) state_ = State::Idle;
  }
  cv_.notify_all();
}

std::deque<JobEvent> JobQueue::take_events() {
  std::deque<JobEvent> out;
  std::lock_guard lock(m_);
  out.swap(events_);
  return out;
}

bool JobQueue::idle() {
  std::lock_guard lock(m_);
  // A parked job's Result still in events_ is work not yet delivered: not idle.
  return queue_.empty() && state_ == State::Idle && live_sessions_ == 0 && events_.empty();
}

std::size_t JobQueue::parked() {
  std::lock_guard lock(m_);
  return parked_;
}

bool JobQueue::stop(std::chrono::milliseconds grace) {
  std::vector<SessionThread> threads;
  {
    std::unique_lock lock(m_);
    stop_ = true;
    cv_.notify_all();
    if (state_ == State::Running) return false;  // the worker's job cannot be interrupted: no grace
    cv_.wait_for(lock, grace, [&] { return state_ == State::Running || live_sessions_ == 0; });
    if (state_ == State::Running || live_sessions_ > 0) return false;
    threads.swap(sessions_);
  }
  for (SessionThread& s : threads) s.thread.join();  // each has returned: none waits on a client
  return true;
}

void JobQueue::join_finished_locked() {
  for (auto it = sessions_.begin(); it != sessions_.end();) {
    if (*it->done) {
      it->thread.join();  // it has returned; only its last instructions remain
      it = sessions_.erase(it);
    } else {
      ++it;
    }
  }
}

JobEvent JobQueue::run_job(QueuedJob& job) {
  JobEvent done;
  done.conn = job.conn;
  done.request = job.request;
  const std::function<void(std::string)> report = [&](std::string why) { hung(job.conn, job.request, std::move(why)); };
  const std::function<Waiting()> waiting = [this] { return this->waiting(); };
  try {
    const JobRequest request{job.name, job.roots, job.payload, job.resources, build_id_, job.session.get(), &report, &waiting};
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
  return done;
}

void JobQueue::hung(std::uint64_t conn, std::uint64_t request, std::string message) {
  {
    std::lock_guard lock(m_);
    if (hung_) return;
    hung_ = stop_ = true;
    JobEvent event;
    event.conn = conn;
    event.request = request;
    event.status = wire::JobStatus::Failed;
    event.message = std::move(message);
    event.reply.shutdown = true;
    events_.push_back(std::move(event));
  }
  wake_();
}

// A Calls::Yes job runs on a thread of its own. The worker waits for it, as it waits for
// any job it runs, until the job either returns or makes its first call; then the job is
// parked, and the worker goes on to the next.
void JobQueue::run_session(QueuedJob job) {
  const auto parked = std::make_shared<bool>(false);
  const auto done = std::make_shared<bool>(false);
  {
    std::lock_guard lock(m_);
    worker_session_parked_ = false;
    worker_session_done_ = false;
    ++live_sessions_;
  }
  job.session->on_first_call([this, parked, conn = job.conn] {
    {
      std::lock_guard lock(m_);
      *parked = true;
      worker_session_parked_ = true;
      ++parked_;
      left_locked(conn);
    }
    cv_.notify_all();
  });
  // Launched and registered under the lock: its completion takes the lock too, so it can
  // never become visible (to stop(), above all) before the thread is in sessions_.
  std::unique_lock lock(m_);
  std::thread thread([this, job = std::move(job), parked, done]() mutable {
    JobEvent event = run_job(job);
    event.reply.shutdown = false;  // only the worker's own shutdown job stops the daemon
    {
      std::lock_guard done_lock(m_);
      --live_sessions_;
      *done = true;
      left_locked(event.conn);
      if (*parked) {
        --parked_;
        event.parked = true;
      } else {
        worker_session_done_ = true;
        if (state_ == State::Running) state_ = State::HandingOff;
      }
      if (!hung_) events_.push_back(std::move(event));
    }
    cv_.notify_all();
    wake_();
  });
  sessions_.push_back(SessionThread{std::move(thread), done});
  cv_.wait(lock, [&] { return worker_session_parked_ || worker_session_done_; });
  if (worker_session_parked_ && state_ == State::Running) state_ = State::Idle;
}

void JobQueue::work() {
  for (;;) {
    QueuedJob job;
    {
      std::unique_lock lock(m_);
      auto next = queue_.end();
      for (;;) {
        if (stop_) {
          state_ = State::Stopped;
          return;
        }
        std::optional<SteadyClock::time_point> again;
        next = state_ == State::Idle ? next_locked(SteadyClock::now(), again) : queue_.end();
        if (next != queue_.end()) break;
        if (again) cv_.wait_until(lock, *again);
        else cv_.wait(lock);
      }
      join_finished_locked();
      job = std::move(*next);
      queue_.erase(next);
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
    if (job.session) {
      run_session(std::move(job));
      continue;
    }
    JobEvent done = run_job(job);
    const bool shutdown = done.status == wire::JobStatus::Ok && done.reply.shutdown;
    {
      std::lock_guard lock(m_);
      left_locked(done.conn);
      if (!hung_) events_.push_back(std::move(done));
      state_ = shutdown ? State::Stopped : State::HandingOff;
      if (shutdown) stop_ = true;
    }
    wake_();
    if (shutdown) return;
  }
}

}  // namespace palladion::daemon
