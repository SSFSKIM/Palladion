#include "job_queue.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <functional>
#include <random>
#include <ranges>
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

constexpr auto kLooks = std::chrono::milliseconds(10);

bool is_patient(const QueuedJob& job) { return job.job->patient != Patient::No; }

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

JobQueue::JobQueue(std::string build_id, std::function<void()> wake, std::size_t processors, Turns turns,
                   std::function<Beside()> pictures_beside)
    : build_id_(std::move(build_id)), wake_(std::move(wake)), turns_(turns), pictures_beside_(std::move(pictures_beside)) {
  workers_.emplace_back(Lane::Device);
  workers_.emplace_back(Lane::Picture);
  for (std::size_t i = 0; i < std::max<std::size_t>(processors, 1); ++i) workers_.emplace_back(Lane::Processor);
}

std::size_t JobQueue::processors_here() {
  return std::clamp<std::size_t>(std::thread::hardware_concurrency() / 4, 2, 8);
}

Lane JobQueue::lane_locked(const QueuedJob& job) const {
  return job.job->lane == Lane::Picture && pictures_beside() != Beside::Now ? Lane::Device : job.job->lane;
}

bool JobQueue::may_edit_locked(std::uint64_t conn) const {
  const auto it = clients_.find(conn);
  return it != clients_.end() && !it->second.patient && !it->second.no_edit;
}

SteadyClock::time_point JobQueue::edits_until_locked() const {
  auto until = grace_until_;
  for (const auto& [conn, client] : clients_) until = std::max(until, client.holds_until);
  for (const Worker& w : workers_)
    if (!w.free() && !w.patient && may_edit_locked(w.conn)) until = std::max(until, w.since + turns_.work);
  for (const QueuedJob& j : queue_)
    if (!is_patient(j) && may_edit_locked(j.conn)) until = std::max(until, j.since + turns_.work);
  return until;
}

std::deque<QueuedJob>::iterator JobQueue::next_locked(const Worker& worker, SteadyClock::time_point now,
                                                      std::optional<SteadyClock::time_point>& again) {
  if (std::ranges::any_of(workers_, [](const Worker& w) { return !w.free() && w.alone; })) return queue_.end();
  auto patient = queue_.end(), beside = queue_.end(), other = queue_.end();  // the first of each in this lane
  for (auto it = queue_.begin(); it != queue_.end(); ++it) {
    const Lane lane = lane_locked(*it);
    if (lane == Lane::Alone) {
      if (other != queue_.end()) return other;
      const bool first = std::all_of(queue_.begin(), it, is_patient);
      return first && std::ranges::all_of(workers_, &Worker::free) ? it : queue_.end();
    }
    auto& of = is_patient(*it) ? patient : other;
    if (lane != worker.lane) continue;
    if (of == queue_.end()) of = it;
    if (it->job->patient == Patient::BesidePictures && beside == queue_.end()) beside = it;
  }
  // Nobody tells the queue when pictures begin to go beside the device's job: the pictures' worker looks while one waits.
  if (worker.lane == Lane::Picture && other == queue_.end() &&
      std::ranges::any_of(queue_, [](const QueuedJob& j) { return j.job->lane == Lane::Picture; }))
    again = now + kLooks;
  if (patient == queue_.end()) return other;
  const auto due = std::max(patient->since, owed_at_) + turns_.bound - (turn_ ? SteadyClock::duration{} : owed_);
  if (now >= due) return patient;
  if (other != queue_.end()) return other;
  if (turn_) return patient;
  const auto held = edits_until_locked();
  const auto passed = patient->since + turns_.bound;  // by masters that wait for no edit, whose turns `due` counts from
  if (now >= held || now >= passed) return patient;
  if (beside != queue_.end() && pictures_beside() != Beside::No) return beside;
  again = std::min({held, due, passed});
  return queue_.end();
}

Waiting JobQueue::waiting(const Worker& worker) {
  std::lock_guard lock(m_);
  if (!clients_.contains(worker.conn)) return Waiting::Gone;
  const auto now = SteadyClock::now();
  const bool their_turn = worker.patient && turn_ && now - worker.since < owed_;
  if (pictures_beside() != Beside::Now && !their_turn && now < edits_until_locked()) return Waiting::Edit;
  Waiting who = Waiting::Nobody;
  for (const QueuedJob& j : queue_) {
    const Lane lane = lane_locked(j);
    if (lane != Lane::Alone && lane != worker.lane) continue;
    if (!is_patient(j)) return Waiting::Edit;
    who = Waiting::PatientJob;
  }
  return who;
}

void JobQueue::left_locked(std::uint64_t conn) {
  if (!may_edit_locked(conn)) return;
  if (std::ranges::any_of(clients_, [](const auto& c) { return c.second.patient; }))
    clients_[conn].holds_until = SteadyClock::now() + turns_.quiet;
}

void JobQueue::waited_locked(const QueuedJob& patient, SteadyClock::time_point now) {
  owed_ = std::min<SteadyClock::duration>(owed_ + (now - std::max(patient.since, owed_at_)), turns_.bound);
  owed_at_ = now;
  if (owed_ == turns_.bound) turn_ = true;
}

void JobQueue::ran_locked(SteadyClock::time_point since, SteadyClock::time_point now) {
  owed_ = std::max<SteadyClock::duration>(owed_ - (now - since), {});
  owed_at_ = now;
  if (owed_ == SteadyClock::duration{}) turn_ = false;
}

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
    Client& client = clients_[job.conn];
    client.patient |= patient;
    client.no_edit = job.no_edit;
    const Lane lane = lane_locked(job);
    const auto counts = [&](Lane other) { return lane == Lane::Alone || other == Lane::Alone || other == lane; };
    for (const Worker& w : workers_) ahead += counts(w.lane) && !w.free() && w.state != State::Stopped;
    for (const QueuedJob& j : queue_) ahead += counts(lane_locked(j)) && (patient || !is_patient(j));
    job.arrival = ++arrivals_;
    job.since = SteadyClock::now();
    queue_.push_back(std::move(job));
  }
  cv_.notify_all();
  return ahead;
}

bool JobQueue::withdraw(std::uint64_t conn, std::uint64_t request) {
  {
    std::lock_guard lock(m_);
    const auto it = std::find_if(queue_.begin(), queue_.end(),
                                 [&](const QueuedJob& j) { return j.conn == conn && j.request == request; });
    if (it == queue_.end()) return false;
    queue_.erase(it);
  }
  cv_.notify_all();  // what it held back may start now
  return true;
}

void JobQueue::drop(std::uint64_t conn) {
  {
    std::lock_guard lock(m_);
    std::erase_if(queue_, [&](const QueuedJob& j) { return j.conn == conn; });
    if (const auto it = clients_.find(conn); it != clients_.end()) {
      const auto now = SteadyClock::now();
      if (it->second.holds_until > now) grace_until_ = now + turns_.grace;
      clients_.erase(it);
      if (std::ranges::none_of(clients_, [](const auto& c) { return c.second.patient; })) owed_ = {}, turn_ = false;
    }
  }
  cv_.notify_all();  // what it held back may start now
}

void JobQueue::announced(std::size_t worker, bool run) {
  {
    std::lock_guard lock(m_);
    State& state = workers_[worker].state;
    if (state == State::Announcing) state = run ? State::Running : State::Idle;
  }
  cv_.notify_all();
}

void JobQueue::handed_off(std::size_t worker) {
  {
    std::lock_guard lock(m_);
    State& state = workers_[worker].state;
    if (state == State::HandingOff) state = State::Idle;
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
  return queue_.empty() && std::ranges::all_of(workers_, &Worker::free) && live_sessions_ == 0 && events_.empty();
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
    const auto running = [&] {
      return std::ranges::any_of(workers_, [](const Worker& w) { return w.state == State::Running; });
    };
    const auto over = [&] { return live_sessions_ == 0 && std::ranges::none_of(workers_, &Worker::finishing); };
    if (running()) return false;  // a worker's job cannot be interrupted: no grace
    cv_.wait_for(lock, grace, [&] { return running() || over(); });
    if (running() || !over()) return false;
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

JobEvent JobQueue::run_job(QueuedJob& job, std::size_t worker) {
  JobEvent done;
  done.worker = worker;
  done.conn = job.conn;
  done.request = job.request;
  const std::function<void(std::string)> report = [&](std::string why) { hung(worker, job.conn, job.request, std::move(why)); };
  const std::function<Waiting()> waiting = [this, &own = workers_[worker]] { return this->waiting(own); };
  const std::function<void(std::string)> note = [&](std::string text) {
    {
      std::lock_guard lock(m_);
      if (hung_) return;
      JobEvent event;
      event.note = true;
      event.conn = job.conn, event.request = job.request;
      event.message = std::move(text);
      events_.push_back(std::move(event));
    }
    wake_();
  };
  try {
    const JobRequest request{job.name, job.roots, job.payload, job.resources, build_id_, job.session.get(), &report, &waiting, job.arrival,
                             job.notes ? &note : nullptr};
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

void JobQueue::run_after(const std::string& job, const std::function<void()>& after) {
  std::string why = "something that is not a std::exception";
  try {
    after();
    return;
  } catch (const std::exception& e) {
    why = e.what();
  } catch (...) {
  }
  std::fprintf(stderr, "palladiond: job %s, after its reply: %s\n", job.c_str(), why.c_str());
}

void JobQueue::hung(std::size_t worker, std::uint64_t conn, std::uint64_t request, std::string message) {
  {
    std::lock_guard lock(m_);
    if (hung_) return;
    hung_ = stop_ = true;
    JobEvent event;
    event.worker = worker;
    event.conn = conn;
    event.request = request;
    event.status = wire::JobStatus::Failed;
    event.message = std::move(message);
    event.reply.shutdown = true;
    events_.push_back(std::move(event));
  }
  wake_();
}

// A Calls::Yes job runs on a thread of its own. Its worker waits for it, as it waits for
// any job it runs, until the job either returns or makes its first call; then the job is
// parked, and the worker goes on to its next.
void JobQueue::run_session(QueuedJob job, std::size_t worker) {
  Worker& own = workers_[worker];
  const auto parked = std::make_shared<bool>(false);
  const auto done = std::make_shared<bool>(false);
  {
    std::lock_guard lock(m_);
    own.session_parked = false;
    own.session_done = false;
    ++live_sessions_;
  }
  job.session->on_first_call([this, &own, parked, conn = job.conn] {
    {
      std::lock_guard lock(m_);
      *parked = true;
      own.session_parked = true;
      ++parked_;
      left_locked(conn);
    }
    cv_.notify_all();
  });
  // Launched and registered under the lock: its completion takes the lock too, so it can
  // never become visible (to stop(), above all) before the thread is in sessions_.
  std::unique_lock lock(m_);
  std::thread thread([this, &own, worker, job = std::move(job), parked, done]() mutable {
    JobEvent event = run_job(job, worker);
    event.reply.shutdown = false;  // only a worker's own shutdown job stops the daemon
    if (event.reply.after) run_after(job.name, std::exchange(event.reply.after, nullptr));
    {
      std::lock_guard done_lock(m_);
      --live_sessions_;
      *done = true;
      left_locked(event.conn);
      if (*parked) {
        --parked_;
        event.parked = true;
      } else {
        own.session_done = true;
        if (own.state == State::Running) own.state = State::HandingOff;
      }
      if (!hung_) events_.push_back(std::move(event));
    }
    cv_.notify_all();
    wake_();
  });
  sessions_.push_back(SessionThread{std::move(thread), done});
  cv_.wait(lock, [&] { return own.session_parked || own.session_done; });
  if (own.session_parked && own.state == State::Running) own.state = State::Idle;
  lock.unlock();
  cv_.notify_all();  // for a job that waits until no worker has work
}

void JobQueue::work(std::size_t worker) {
  Worker& own = workers_[worker];
  State& state = own.state;
  for (;;) {
    QueuedJob job;
    {
      std::unique_lock lock(m_);
      auto next = queue_.end();
      for (;;) {
        if (stop_) {
          state = State::Stopped;
          return;
        }
        std::optional<SteadyClock::time_point> again;
        if (state == State::Idle) next = next_locked(own, SteadyClock::now(), again);
        if (state == State::Idle && next != queue_.end()) break;
        if (again) cv_.wait_until(lock, *again);
        else cv_.wait(lock);
      }
      join_finished_locked();
      own.alone = lane_locked(*next) == Lane::Alone;
      job = std::move(*next);
      queue_.erase(next);
      state = State::Announcing;
      own.conn = job.conn;
      own.patient = is_patient(job);
      own.since = SteadyClock::now();
      if (own.patient) waited_locked(job, own.since);
      JobEvent started;
      started.started = true;
      started.worker = worker;
      started.conn = job.conn;
      started.request = job.request;
      events_.push_back(std::move(started));
    }
    wake_();
    {
      std::unique_lock lock(m_);
      cv_.wait(lock, [&] { return stop_ || state != State::Announcing; });
      if (state == State::Announcing) {  // stopped before its Started was out: it never runs
        state = State::Stopped;
        return;
      }
      if (state == State::Idle) continue;  // its Started never reached its client: dropped
    }
    if (job.session) {
      run_session(std::move(job), worker);
      continue;
    }
    JobEvent done = run_job(job, worker);
    const bool shutdown = done.status == wire::JobStatus::Ok && done.reply.shutdown;
    std::function<void()> after = std::exchange(done.reply.after, nullptr);
    {
      std::lock_guard lock(m_);
      left_locked(done.conn);
      if (own.patient) ran_locked(own.since, SteadyClock::now());
      if (hung_) after = nullptr;
      else events_.push_back(std::move(done));
      state = shutdown ? State::Stopped : State::HandingOff;
      if (shutdown) stop_ = true;
      own.finishing = bool(after);
    }
    wake_();
    if (after) {
      run_after(job.name, after);
      after = nullptr;  // with what it holds
      {
        std::lock_guard lock(m_);
        own.finishing = false;
      }
      cv_.notify_all();
      wake_();  // the loop may have found the queue at work when it asked whether it is idle
    }
    if (shutdown) return;
  }
}

}  // namespace palladion::daemon
