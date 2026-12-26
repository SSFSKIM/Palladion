// palladiond's socket loop (owner K3). The loop owns every socket: it accepts, reads and
// verifies frames, answers handshakes, queues and withdraws requests, and writes
// replies. Job lifecycle lives in JobQueue (job_queue.h), which has the worker threads.
#include "palladion/daemon/core/server.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <ctime>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "job_queue.h"
#include "palladion/daemon/ipc/socket.h"

namespace palladion::daemon {
namespace {

namespace wire = palladion::daemon::wire;
using Clock = std::chrono::steady_clock;

// The per-call clock's sampling (Server::run's poll): the longest single wait while a client
// holds a turn, and how late past its timeout a wait may end before its wakeup counts as
// delayed. A turn arriving while the daemon is descheduled for less than their sum may be
// charged that much; never more.
constexpr auto kSessionSample = std::chrono::milliseconds(10);
constexpr auto kWakeSlack = std::chrono::milliseconds(2);
// The largest Withdraw admitted while a client holds a session's turn: a canonical one is under
// 64 bytes.
constexpr std::size_t kMaxSessionWithdraw = 256;

// The protocol id (ipc::protocol_id) of the builds before C3's layout_boxes changed measure.fbs:
// the one protocol whose age relative to this daemon is known. Ids are hashes and carry no
// order, so any other id that is not this daemon's may be older or newer (the client's twin is
// PREDECESSOR_PROTOCOL in python/palladion/client/client.py).
constexpr std::string_view kPredecessorProtocol =
    "2d3fa6d745aa92912f4f01fe96870b8cbb2533537e8b8d496e59d04c98e0fc78";

// Why a client of protocol `theirs` is refused by this daemon of protocol `mine`, and what to do.
std::string protocol_skew(const std::string& theirs, const std::string& mine, const std::string& build) {
  if (theirs == kPredecessorProtocol) {
    return "the client speaks the protocol from before layout_boxes (" + theirs + ") and this daemon speaks " +
           mine + ", so the client is the older side: use the client of this daemon's build (" + build +
           ", from the checkout this palladiond was built from), or a palladiond built from the client's checkout, "
           "and restart the daemon from that build";
  }
  return "the client speaks protocol " + theirs + " and this daemon speaks " + mine +
         "; neither is a protocol whose age this daemon knows, so it cannot tell which side is older: use a client "
         "and a palladiond from the same checkout and build, and restart the daemon from that build";
}

int g_signal_pipe = -1;

void on_signal(int) {
  const char c = 's';
  [[maybe_unused]] const ssize_t n = ::write(g_signal_pipe, &c, 1);
}

void say(const char* fmt, auto... args) {
  char stamp[32];
  const std::time_t now = std::time(nullptr);
  std::tm tm{};
  ::localtime_r(&now, &tm);
  std::strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%S", &tm);
  std::fprintf(stderr, "%s palladiond[%d]: ", stamp, static_cast<int>(::getpid()));
  if constexpr (sizeof...(args) == 0) {
    std::fputs(fmt, stderr);
  } else {
    std::fprintf(stderr, fmt, args...);
  }
  std::fputc('\n', stderr);
  std::fflush(stderr);
}

struct Pending {  // a Submit waiting for its resource frames
  std::uint64_t request = 0;
  std::string job;
  Roots roots;
  Bytes payload;
  std::vector<std::uint64_t> sizes;
  std::vector<Bytes> resources;
  bool notes = false;
};

struct Conn {
  int fd = -1;
  bool greeted = false;
  bool no_edit = false;  // Hello's
  std::optional<std::uint64_t> request;  // queued or running, not yet answered
  bool withdrew = false;  // a Withdraw of `request` has been read (the cancel is admitted once in a session)
  bool closing = false;  // after a protocol error or refusal: read nothing more, close once flushed
  ipc::FrameReader reader;
  Bytes out;
  std::size_t out_pos = 0;
  std::uint64_t queued_total = 0;   // bytes ever put in `out`
  std::uint64_t flushed_total = 0;  // bytes ever written to the socket
  std::optional<Pending> pending;
  // The channel of this connection's request when its job calls its client (Calls::Yes),
  // from its Submit until its Result is queued.
  std::shared_ptr<SessionChannel> session;
  // The moment from which what the socket holds unread is credited as arrived: the last
  // moment it was seen empty, or the prompt wakeup that found it readable (Server::run's
  // poll). A turn read whole later is charged up to it: the loop's own lateness in reading
  // at most kSessionSample + kWakeSlack, and a builder's own time whole (Y8's per-call clock).
  Clock::time_point seen_empty = Clock::now();
  Clock::time_point read_from{};  // seen_empty as the current read began
};

class Server {
 public:
  explicit Server(const ServerOptions& o)
      : o_(o),
        jobs_(o.build_id, [this] { wake(); }, o.processors ? o.processors : JobQueue::processors_here(), {},
              [&registry = *o.jobs] { return registry.pictures_beside(); }),
        gates_(jobs_.workers()) {}
  int run();

 private:
  void accept_all();
  void read_conn(std::uint64_t id, Conn& c);
  std::string check_header(const Conn& c, ipc::FrameType type, std::uint32_t length) const;
  void on_frame(std::uint64_t id, Conn& c, ipc::Frame& f);
  void on_message(std::uint64_t id, Conn& c, const wire::Message& m);
  void dispatch(std::uint64_t id, Conn& c, Pending p);
  void handle_events();
  void send(Conn& c, const flatbuffers::FlatBufferBuilder& fbb);
  void send_result(Conn& c, std::uint64_t request, wire::JobStatus status, const std::string& message,
                   const JobReply* reply);
  void protocol_error(std::uint64_t id, Conn& c, const std::string& why);
  void flush(Conn& c);
  void close_conn(std::uint64_t id);
  void on_turn(Conn& c, const wire::Turn& t);
  void pump_sessions();
  void judge_sessions();
  int poll_timeout_ms() const;
  void check_gates();
  bool socket_is_ours() const;
  void wake();

  const ServerOptions& o_;
  JobQueue jobs_;
  int listen_fd_ = -1;
  int wake_[2] = {-1, -1};
  int signal_[2] = {-1, -1};
  dev_t sock_dev_ = 0;
  ino_t sock_ino_ = 0;

  std::map<std::uint64_t, Conn> conns_;
  std::uint64_t next_conn_ = 1;
  Clock::time_point last_activity_ = Clock::now();
  bool stopping_ = false;
  bool begun_ = false;  // JobRegistry::beside_the_first_job
  const char* stopping_why_ = "the shutdown job";
  // After a job that did not end: how long its client may take to read the answer. The daemon must
  // go, since what is stuck in it still uses a core.
  std::optional<Clock::time_point> stop_by_;
  std::optional<std::uint64_t> shutdown_conn_;
  // What a worker waits for on a socket: the whole Started of its admitted job before
  // it runs, or the first byte of its finished job's Result before it takes the next.
  // Only the worker's own jobs set or release it: a parked job's Result never does.
  struct Gate {
    std::uint64_t conn;
    std::uint64_t until;  // the connection's flushed_total once that much is written
    bool announce;        // Started (announced()), else Result (handed_off())
  };
  std::vector<std::optional<Gate>> gates_;  // by worker
};

void Server::wake() {
  const char c = 'w';
  [[maybe_unused]] const ssize_t n = ::write(wake_[1], &c, 1);
}

bool Server::socket_is_ours() const {
  struct stat st{};
  return ::lstat(o_.socket.c_str(), &st) == 0 && st.st_dev == sock_dev_ && st.st_ino == sock_ino_;
}

void Server::send(Conn& c, const flatbuffers::FlatBufferBuilder& fbb) {
  const auto frame = ipc::message_frame(fbb);
  c.out.insert(c.out.end(), frame.begin(), frame.end());
  c.queued_total += frame.size();
}

void Server::send_result(Conn& c, std::uint64_t request, wire::JobStatus status, const std::string& message,
                         const JobReply* reply) {
  flatbuffers::FlatBufferBuilder fbb;
  std::vector<std::uint64_t> sizes;
  bool fits = true;
  if (reply) {
    for (const Bytes& r : reply->resources) {
      sizes.push_back(r.size());
      fits = fits && r.size() <= ipc::kMaxResourceBytes;
    }
  }
  auto build = [&](wire::JobStatus st, const std::string& msg, const JobReply* rep) {
    fbb.Clear();
    const auto body = wire::CreateResultDirect(fbb, request, st, msg.c_str(), rep ? &rep->payload : nullptr,
                                               rep ? &sizes : nullptr);
    fbb.Finish(wire::CreateMessage(fbb, wire::Body::Result, body.Union()), wire::MessageIdentifier());
  };
  build(status, message, reply);
  if (!fits || fbb.GetSize() > ipc::kMaxMessageBytes) {
    // The same limits bind replies as requests: a job's answer that cannot be framed is
    // a daemon bug, reported as such.
    reply = nullptr;
    build(wire::JobStatus::Internal, "the reply is larger than a frame can carry", nullptr);
  }
  send(c, fbb);
  if (reply) {
    for (const Bytes& r : reply->resources) {
      const auto frame = ipc::encode_frame(ipc::FrameType::Resource, r);
      c.out.insert(c.out.end(), frame.begin(), frame.end());
      c.queued_total += frame.size();
    }
  }
}

void Server::protocol_error(std::uint64_t id, Conn& c, const std::string& why) {
  say("connection %llu: protocol error: %s", static_cast<unsigned long long>(id), why.c_str());
  if (c.session) c.session->end("the client broke the protocol (" + why + ")");
  flatbuffers::FlatBufferBuilder fbb;
  const auto body = wire::CreateProtocolErrorDirect(fbb, why.c_str());
  fbb.Finish(wire::CreateMessage(fbb, wire::Body::ProtocolError, body.Union()), wire::MessageIdentifier());
  send(c, fbb);
  c.closing = true;
}

void Server::dispatch(std::uint64_t id, Conn& c, Pending p) {
  const JobRegistry::Job* job = o_.jobs->find(p.job);
  if (!job) {
    send_result(c, p.request, wire::JobStatus::UnknownJob, "no job named \"" + p.job + "\" in this daemon", nullptr);
    return;
  }
  // A verifier runs here, in the loop: what it throws fails this submission only.
  std::string refused;
  try {
    if (!job->verify(p.payload)) refused = "the payload of job " + p.job + " fails its verifier";
  } catch (const std::exception& e) {
    refused = "the verifier of job " + p.job + " threw: " + e.what();
  } catch (...) {
    refused = "the verifier of job " + p.job + " threw something that is not a std::exception";
  }
  if (!refused.empty()) {
    send_result(c, p.request, wire::JobStatus::BadPayload, refused, nullptr);
    return;
  }
  for (const auto* root : {&p.roots.project, &p.roots.cache, &p.roots.blobs, &p.roots.output}) {
    if (!root->empty() && !root->is_absolute()) {
      send_result(c, p.request, wire::JobStatus::BadPayload, "a root that is not absolute: " + root->native(), nullptr);
      return;
    }
  }
  if (!begun_ && !p.roots.cache.empty()) {
    begun_ = true;
    if (const auto& begin = o_.jobs->at_first_job()) begin(p.roots.cache, o_.build_id);
  }
  c.request = p.request;
  c.withdrew = false;
  const std::uint64_t request = p.request;
  if (job->calls == Calls::Yes) c.session = std::make_shared<SessionChannel>(id, request, [this] { wake(); });
  const std::uint32_t ahead = jobs_.push(QueuedJob{id, request, std::move(p.job), job, std::move(p.roots),
                                                   std::move(p.payload), std::move(p.resources), c.session, c.no_edit, p.notes});
  flatbuffers::FlatBufferBuilder fbb;
  const auto body = wire::CreateQueued(fbb, request, ahead);
  fbb.Finish(wire::CreateMessage(fbb, wire::Body::Queued, body.Union()), wire::MessageIdentifier());
  send(c, fbb);
}

void Server::on_message(std::uint64_t id, Conn& c, const wire::Message& m) {
  if (!c.greeted) {
    const wire::Hello* hello = m.body_as_Hello();
    if (!hello) return protocol_error(id, c, "the first message must be Hello");
    const std::string want_build = hello->build_id() ? hello->build_id()->str() : "";
    const std::string want_protocol = hello->protocol() ? hello->protocol()->str() : "";
    const std::string protocol(ipc::protocol_id());
    flatbuffers::FlatBufferBuilder fbb;
    if (want_build != o_.build_id || want_protocol != protocol) {
      // The protocol first: across an upgrade it is what says which side to replace.
      std::string reason;
      if (want_protocol != protocol) reason = protocol_skew(want_protocol, protocol, o_.build_id);
      if (want_build != o_.build_id) {
        reason += (reason.empty() ? "" : "; and ") + std::string("the client expects build ") + want_build +
                  "; this daemon is build " + o_.build_id;
      }
      say("connection %llu refused: %s", static_cast<unsigned long long>(id), reason.c_str());
      const auto body = wire::CreateRefusedDirect(fbb, reason.c_str(), o_.build_id.c_str(), protocol.c_str());
      fbb.Finish(wire::CreateMessage(fbb, wire::Body::Refused, body.Union()), wire::MessageIdentifier());
      send(c, fbb);
      c.closing = true;
      return;
    }
    std::vector<flatbuffers::Offset<flatbuffers::String>> names, replayable;
    for (const auto& n : o_.jobs->names()) names.push_back(fbb.CreateString(n));
    for (const auto& n : o_.jobs->replayable_names()) replayable.push_back(fbb.CreateString(n));
    const auto welcome = wire::CreateWelcomeDirect(fbb, o_.build_id.c_str(), protocol.c_str(),
                                                   static_cast<std::uint32_t>(::getpid()), &names, &replayable);
    fbb.Finish(wire::CreateMessage(fbb, wire::Body::Welcome, welcome.Union()), wire::MessageIdentifier());
    send(c, fbb);
    c.greeted = true;
    c.no_edit = hello->no_edit();
    return;
  }
  if (const wire::Withdraw* w = m.body_as_Withdraw()) {
    // While the client holds a session's turn, only that turn and the session's own Withdraw
    // (the cancel, which may race the job's start) are admitted, the cancel once (C12's ruling).
    // Anything else is refused by name and ends that session's job alone. So nothing a client
    // sends can keep its socket from emptying while it computes, and the per-call clock credits
    // its turn no earlier than the loop last saw the socket empty (Y8), whatever else it sends.
    const bool own = c.request && *c.request == w->request();
    if (c.session && c.session->holds_turn() && (!own || c.withdrew)) {
      c.session->end("refused " + std::string(own ? "a second Withdraw" : "a Withdraw") + " of request " +
                     std::to_string(w->request()) + " while its client holds the turn (only the turn and one "
                     "Withdraw of the session's own request are admitted then)");
      return;
    }
    if (own) c.withdrew = true;
    // Decided under the queue's lock: a request still queued never runs; one already
    // admitted is not withdrawn and answers as usual.
    if (own && jobs_.withdraw(id, w->request())) {
      c.request.reset();
      c.session.reset();
      send_result(c, w->request(), wire::JobStatus::Withdrawn, "withdrawn before it started", nullptr);
    }
    return;
  }
  if (const wire::Turn* t = m.body_as_Turn()) {
    if (!c.session) {
      return protocol_error(id, c, "a Turn (request " + std::to_string(t->request()) + ", call " +
                                       std::to_string(t->call()) + ") while no job of this connection calls its client");
    }
    return on_turn(c, *t);
  }
  const wire::Submit* submit = m.body_as_Submit();
  if (!submit) {
    return protocol_error(id, c, std::string("a client may send only Submit, Withdraw and Turn after Hello, not ") +
                                     wire::EnumNameBody(m.body_type()));
  }
  if (c.request) return protocol_error(id, c, "a Submit while this connection's request is unanswered");
  last_activity_ = Clock::now();
  Pending p;
  p.request = submit->request();
  p.job = submit->job() ? submit->job()->str() : "";
  p.notes = submit->notes();
  if (const wire::Roots* r = submit->roots()) {
    auto str = [](const flatbuffers::String* s) { return s ? s->str() : std::string(); };
    p.roots = Roots{str(r->project()), str(r->cache()), str(r->blobs()), str(r->output())};
  }
  if (submit->payload()) p.payload.assign(submit->payload()->begin(), submit->payload()->end());
  if (submit->resources()) {
    for (std::uint64_t size : *submit->resources()) {
      if (size > ipc::kMaxResourceBytes) return protocol_error(id, c, "a resource larger than a frame can carry");
      p.sizes.push_back(size);
    }
  }
  if (p.sizes.empty()) return dispatch(id, c, std::move(p));
  c.pending = std::move(p);
}

std::string Server::check_header(const Conn& c, ipc::FrameType type, std::uint32_t length) const {
  if (c.pending) {
    const std::uint64_t want = c.pending->sizes[c.pending->resources.size()];
    if (type != ipc::FrameType::Resource) return "a message where an announced resource frame was due";
    if (length != want) {
      return "a resource frame of " + std::to_string(length) + " bytes where " + std::to_string(want) +
             " were announced";
    }
    return {};
  }
  if (type == ipc::FrameType::Resource) return "a resource frame no message announced";
  return {};
}

void Server::on_frame(std::uint64_t id, Conn& c, ipc::Frame& f) {
  if (f.type == ipc::FrameType::Resource) {  // check_header() admitted it: it is announced and sized
    Pending& p = *c.pending;
    p.resources.push_back(std::move(f.body));
    if (p.resources.size() == p.sizes.size()) {
      Pending done = std::move(*c.pending);
      c.pending.reset();
      dispatch(id, c, std::move(done));
    }
    return;
  }
  std::string error;
  const wire::Message* m = ipc::verify_message(f.body, error);
  if (!m) return protocol_error(id, c, error);
  // The one cancel admitted while the client holds a session's turn (on_message) is one small
  // frame: a Withdraw padded to many reads would keep the socket from emptying as a stream would.
  if (m->body_type() == wire::Body::Withdraw && f.body.size() > kMaxSessionWithdraw && c.session &&
      c.session->holds_turn()) {
    c.session->end("refused a Withdraw of " + std::to_string(f.body.size()) +
                   " bytes while its client holds the turn (a Withdraw then is at most " +
                   std::to_string(kMaxSessionWithdraw) + " bytes)");
    return;
  }
  on_message(id, c, *m);
}

void Server::read_conn(std::uint64_t id, Conn& c) {
  c.read_from = c.seen_empty;  // what this read completes arrived after this moment
  std::uint8_t buf[1 << 16];
  while (!c.closing) {
    const auto before = Clock::now();  // an empty read proves the socket empty no earlier than this
    const ssize_t n = ::read(c.fd, buf, sizeof buf);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      c.seen_empty = before;
      return;
    }
    if (n <= 0) {
      close_conn(id);
      return;
    }
    c.reader.feed(std::span(buf, static_cast<std::size_t>(n)));
    ipc::Frame f;
    std::string error;
    const auto check = [&](ipc::FrameType type, std::uint32_t length) { return check_header(c, type, length); };
    while (!c.closing) {
      const auto status = c.reader.next(f, error, check);
      if (status == ipc::FrameReader::Status::NeedMore) break;
      if (status == ipc::FrameReader::Status::Malformed) {
        protocol_error(id, c, error);
        break;
      }
      on_frame(id, c, f);
    }
  }
}

void Server::flush(Conn& c) {
  const std::uint64_t before = c.flushed_total;
  while (c.out_pos < c.out.size()) {
    const ssize_t n = ::write(c.fd, c.out.data() + c.out_pos, c.out.size() - c.out_pos);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
    if (n <= 0) {  // the peer is gone: what is left can never be delivered
      c.flushed_total += c.out.size() - c.out_pos;
      c.out.clear();
      c.out_pos = 0;
      c.closing = true;
      if (c.session) c.session->end("the connection to the client failed");
      return;
    }
    c.out_pos += static_cast<std::size_t>(n);
    c.flushed_total += static_cast<std::uint64_t>(n);
  }
  if (c.out_pos >= c.out.size()) {
    c.out.clear();
    c.out_pos = 0;
  }
  // A session's clock starts once its frame is all written (Y8): the time is taken after
  // the write that completed it returned.
  if (c.session && c.flushed_total != before) c.session->flushed(c.flushed_total, Clock::now());
}

void Server::close_conn(std::uint64_t id) {
  const auto it = conns_.find(id);
  if (it == conns_.end()) return;
  if (it->second.session) it->second.session->end("the client closed its connection");
  ::close(it->second.fd);
  conns_.erase(it);
  jobs_.drop(id);  // what it still had queued never runs; a running job finishes unanswered
  check_gates();
}

void Server::on_turn(Conn& c, const wire::Turn& t) {
  TurnIn in;
  in.request = t.request();
  in.call = t.call();
  in.grant = t.grant();
  if (const wire::Query* q = t.query()) {
    in.query = true;
    in.index = q->index();
    if (q->read()) in.read.assign(q->read()->begin(), q->read()->end());
    if (q->state()) in.state = q->state()->str();
  }
  if (t.payload()) in.payload.assign(t.payload()->begin(), t.payload()->end());
  c.session->offer(std::move(in), c.read_from);
}

// The frames session jobs have queued go out in order; each one's clock is told where it
// ends in its connection's stream.
void Server::pump_sessions() {
  for (auto& [id, c] : conns_) {
    if (!c.session || c.closing) continue;
    for (Bytes& frame : c.session->take_frames()) {
      c.out.insert(c.out.end(), frame.begin(), frame.end());
      c.queued_total += frame.size();
      c.session->queued(c.queued_total, Clock::now());
    }
  }
}

// Judged only after reading what has arrived (Y8: a turn that has arrived whole when its
// deadline is judged is on time, however late the loop comes to read it; one only partly
// arrived is late): a session whose deadline has come has its connection read once more,
// without waiting, first. A session whose frame to its client has stalled ends, and its
// connection, which cannot take the frame, is closed.
void Server::judge_sessions() {
  std::vector<std::uint64_t> due;
  const auto before = Clock::now();
  for (auto& [id, c] : conns_) {
    if (!c.session) continue;
    if (const auto d = c.session->next_deadline(); d && *d <= before) due.push_back(id);
  }
  std::vector<std::uint64_t> stalled;
  for (std::uint64_t id : due) {
    auto it = conns_.find(id);
    if (it == conns_.end()) continue;
    if (!it->second.closing) read_conn(id, it->second);
    it = conns_.find(id);
    if (it == conns_.end() || !it->second.session) continue;
    if (it->second.session->judge(Clock::now())) stalled.push_back(id);
  }
  for (std::uint64_t id : stalled) {
    say("connection %llu: its client stopped reading a session's frame; closing it", static_cast<unsigned long long>(id));
    close_conn(id);
  }
}

int Server::poll_timeout_ms() const {
  // While a client holds a turn, the loop waits at most kSessionSample at once, so that a
  // delayed wakeup longer than that shows (see the poll in run()).
  auto until = Clock::now() + std::chrono::seconds(1);
  for (const auto& [id, c] : conns_) {
    if (!c.session) continue;
    if (const auto d = c.session->next_deadline()) until = std::min({until, *d, Clock::now() + kSessionSample});
  }
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
  return static_cast<int>(std::clamp<long long>(left, 0, 1000));
}

void Server::check_gates() {
  for (std::size_t worker = 0; worker < gates_.size(); ++worker) {
    std::optional<Gate>& gate = gates_[worker];
    if (!gate) continue;
    const auto it = conns_.find(gate->conn);
    const bool gone = it == conns_.end() || it->second.closing;  // closed, failed, or broke the protocol
    const bool written = !gone && it->second.flushed_total >= gate->until;
    if (!gone && !written) continue;
    const bool announce = gate->announce;
    gate.reset();
    // A job runs only once its client has its Started; it is dropped if it never will.
    if (announce) jobs_.announced(worker, written);
    else jobs_.handed_off(worker);
  }
}

void Server::accept_all() {
  for (;;) {
    const int fd = ::accept(listen_fd_, nullptr, nullptr);
    if (fd < 0) {
      if (errno == EINTR) continue;
      return;  // EAGAIN, or a transient failure (EMFILE) the next poll retries
    }
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    ipc::set_nonblocking(fd);
#if defined(SO_NOSIGPIPE)
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    conns_[next_conn_++].fd = fd;
  }
}

void Server::handle_events() {
  for (JobEvent& e : jobs_.take_events()) {
    const auto it = conns_.find(e.conn);
    if (e.started) {
      if (it == conns_.end()) {
        jobs_.announced(e.worker, false);  // its client is gone before it could be told
        continue;
      }
      flatbuffers::FlatBufferBuilder fbb;
      const auto body = wire::CreateStarted(fbb, e.request);
      fbb.Finish(wire::CreateMessage(fbb, wire::Body::Started, body.Union()), wire::MessageIdentifier());
      send(it->second, fbb);
      gates_[e.worker] = Gate{e.conn, it->second.queued_total, true};
      flush(it->second);
      check_gates();
      continue;
    }
    if (e.note) {
      if (it == conns_.end() || it->second.closing) continue;
      flatbuffers::FlatBufferBuilder fbb;
      const auto body = wire::CreateNoteDirect(fbb, e.request, e.message.c_str());
      fbb.Finish(wire::CreateMessage(fbb, wire::Body::Note, body.Union()), wire::MessageIdentifier());
      send(it->second, fbb);
      flush(it->second);
      continue;
    }
    last_activity_ = Clock::now();
    if (e.status != wire::JobStatus::Ok) {
      say("request %llu: %s: %s", static_cast<unsigned long long>(e.request), wire::EnumNameJobStatus(e.status),
          e.message.c_str());
    }
    if (e.reply.shutdown) {
      stopping_ = true;
      if (e.status != wire::JobStatus::Ok) {
        stopping_why_ = "a job that did not end";
        stop_by_ = Clock::now() + std::chrono::seconds(5);
      }
      if (it != conns_.end()) shutdown_conn_ = e.conn;
    }
    if (it == conns_.end()) {
      if (!e.parked) jobs_.handed_off(e.worker);  // a parked job never releases the worker's gate
      continue;
    }
    it->second.request.reset();
    it->second.session.reset();  // a Turn from here on is a protocol error
    if (e.parked) {
      // No worker is waiting on this Result (the job gave its own up at its first call):
      // it is sent, and no gate is set, replaced or released.
      send_result(it->second, e.request, e.status, e.message, e.status == wire::JobStatus::Ok ? &e.reply : nullptr);
      flush(it->second);
      continue;
    }
    // The worker takes its next job once the first byte of this Result is on the socket: from
    // then on the client sees its answer waiting (FD14's kill rule), and a client slow to
    // read the rest of a large answer does not hold the worker.
    gates_[e.worker] = Gate{e.conn, it->second.queued_total + 1, false};
    send_result(it->second, e.request, e.status, e.message, e.status == wire::JobStatus::Ok ? &e.reply : nullptr);
    flush(it->second);
    check_gates();
  }
}

int Server::run() {
  std::string error;
  listen_fd_ = ipc::listen_unix(o_.socket, error);
  if (listen_fd_ < 0) {
    say("cannot listen: %s", error.c_str());
    return 1;
  }
  struct stat st{};
  ::lstat(o_.socket.c_str(), &st);
  sock_dev_ = st.st_dev;
  sock_ino_ = st.st_ino;

  if (::pipe(wake_) != 0 || ::pipe(signal_) != 0) {
    say("pipe: %s", std::strerror(errno));
    return 1;
  }
  for (int fd : {wake_[0], wake_[1], signal_[0], signal_[1]}) {
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    ipc::set_nonblocking(fd);
  }
  g_signal_pipe = signal_[1];
  ::signal(SIGPIPE, SIG_IGN);
  ::signal(SIGTERM, on_signal);
  ::signal(SIGINT, on_signal);

  std::vector<std::thread> workers;
  for (std::size_t i = 0; i < jobs_.workers(); ++i) workers.emplace_back([this, i] { jobs_.work(i); });
  say("serving build %s at %s, idle exit %lld s (%s), frame path %s", o_.build_id.c_str(), o_.socket.c_str(),
      static_cast<long long>(o_.idle_exit.count()), o_.idle_exit_source.c_str(), o_.frame_path.c_str());
  if (o_.ready_fd >= 0) {
    const std::string line = "ready " + std::to_string(::getpid()) + " idle-exit " +
                             std::to_string(o_.idle_exit.count()) + " " + o_.idle_exit_source + "\n";
    [[maybe_unused]] const ssize_t n = ::write(o_.ready_fd, line.data(), line.size());
    ::close(o_.ready_fd);
  }
  // The start lock the starter handed over: holding it until now kept every other
  // starter waiting while this daemon bound and began to listen.
  if (o_.lock_fd >= 0) ::close(o_.lock_fd);

  const char* why = nullptr;
  bool listening = true;
  while (true) {
    std::vector<pollfd> fds;
    std::vector<std::uint64_t> ids;
    fds.push_back({wake_[0], POLLIN, 0});
    fds.push_back({signal_[0], POLLIN, 0});
    if (listening) fds.push_back({listen_fd_, POLLIN, 0});
    const std::size_t first_conn = fds.size();
    for (auto& [id, c] : conns_) {
      short events = c.closing ? 0 : POLLIN;  // nothing more is read after a protocol error
      if (c.out_pos < c.out.size()) events |= POLLOUT;
      fds.push_back({c.fd, events, 0});
      ids.push_back(id);
    }
    // When a connection's unread bytes are credited as arrived is what ends a client's
    // interval (Y8's per-call clock). The loop cannot see when bytes arrived, only when it
    // looked, so it dates each observation by its own clock readings around it:
    //   - A poll that takes no time (the snapshot) comes first. A socket it finds readable
    //     keeps the credit it had: its bytes came after the loop last saw it empty.
    //   - Then a wait, cut to kSessionSample while a client holds a turn. One that times out
    //     made its last check after its timeout had run, so every socket was empty then.
    //   - A wait that ends on readiness promptly (within its timeout plus kWakeSlack, counted
    //     from the snapshot, so a delay anywhere since then shows) observed what it did at its
    //     wakeup: a socket found readable is credited then, one found unreadable was empty
    //     then.
    //   - One that ends later was delayed somewhere: a socket found readable is credited at
    //     the snapshot (empty then), one found unreadable was empty when the wait began.
    // So a builder's own time is charged but for the loop's scheduling latency, and the
    // daemon's own delay at most kSessionSample + kWakeSlack a turn (Y8's row).
    const auto snapshot = Clock::now();
    int r = ::poll(fds.data(), fds.size(), 0);
    Clock::time_point empty_at = snapshot;     // when every socket found unreadable was empty
    Clock::time_point readable_at = snapshot;  // the credit of what a wait found readable
    bool waited = false;
    if (r == 0) {
      waited = true;
      const auto before = Clock::now();
      const int wait_ms = poll_timeout_ms();
      r = ::poll(fds.data(), fds.size(), wait_ms);
      const auto woke = Clock::now();
      const auto timeout = std::chrono::milliseconds(wait_ms);
      if (r == 0) {
        empty_at = std::min(woke, before + timeout);
      } else if (woke - snapshot <= timeout + kWakeSlack) {
        empty_at = readable_at = woke;
      } else {
        empty_at = before;
      }
    }
    if (r < 0 && errno != EINTR) {
      say("poll: %s", std::strerror(errno));
      why = "poll failed";
      break;
    }
    for (std::size_t i = first_conn; r >= 0 && i < fds.size(); ++i) {  // an interrupted poll proves nothing
      const auto it = conns_.find(ids[i - first_conn]);
      if (it == conns_.end()) continue;
      if (!(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) {
        it->second.seen_empty = empty_at;
      } else if (waited) {  // empty at the snapshot, readable after the wait
        it->second.seen_empty = readable_at;
      }
    }
    if (fds[1].revents) {
      why = "a signal";
      break;
    }
    if (fds[0].revents) {
      char drain[256];
      while (::read(wake_[0], drain, sizeof drain) > 0) {
      }
      handle_events();
    }
    if (listening && fds[2].revents) accept_all();
    for (std::size_t i = first_conn; i < fds.size(); ++i) {
      const std::uint64_t id = ids[i - first_conn];
      auto it = conns_.find(id);
      if (it == conns_.end()) continue;
      const short rev = fds[i].revents;
      if (!it->second.closing && (rev & (POLLIN | POLLHUP | POLLERR))) read_conn(id, it->second);
      else if (it->second.closing && (rev & (POLLHUP | POLLERR))) close_conn(id);
    }
    // Write what is waiting (the sessions' frames included), close what is finished, judge
    // the sessions' clocks, and open the workers' gates.
    pump_sessions();
    for (auto it = conns_.begin(); it != conns_.end();) {
      Conn& c = it->second;
      const std::uint64_t id = it->first;
      ++it;
      if (c.out_pos < c.out.size()) flush(c);
      if (c.closing && c.out_pos >= c.out.size()) close_conn(id);
    }
    judge_sessions();
    check_gates();

    if (stopping_) {
      if (listening) {
        listening = false;
        if (socket_is_ours()) ::unlink(o_.socket.c_str());
        ::close(listen_fd_);
        // Jobs queued behind the shutdown are dropped with their connections.
        std::vector<std::uint64_t> others;
        for (auto& [id, c] : conns_) {
          if (!shutdown_conn_ || id != *shutdown_conn_) others.push_back(id);
        }
        for (std::uint64_t id : others) close_conn(id);
      }
      const auto it = shutdown_conn_ ? conns_.find(*shutdown_conn_) : conns_.end();
      if (it == conns_.end() || it->second.out_pos >= it->second.out.size() || (stop_by_ && Clock::now() >= *stop_by_)) {
        why = stopping_why_;
        break;
      }
      continue;
    }
    if (o_.idle_exit.count() > 0 && jobs_.idle() && Clock::now() - last_activity_ >= o_.idle_exit) {
      why = "the idle limit";
      break;
    }
    if (!socket_is_ours()) {
      why = "its socket path was removed or taken";
      break;
    }
  }

  say("exiting on %s", why);
  if (listening) {
    if (socket_is_ours()) ::unlink(o_.socket.c_str());
    ::close(listen_fd_);
  }
  // Every session ends at once: a parked job's wait on its client throws, so no thread
  // waits on a builder. The queue then gives the jobs a moment to return.
  for (auto& [id, c] : conns_) {
    if (c.session) c.session->end("the daemon is stopping (" + std::string(why) + ")");
  }
  if (!jobs_.stop(std::chrono::seconds(2))) {
    // A job is still running and cannot be interrupted (Typst has no cancellation; a
    // parked job may be between calls). Nothing is destroyed under it: the process ends.
    // A publication it had begun leaves at most its private temporary, never a partial
    // destination (ir::write_file_atomic).
    say("a job still runs; exiting without waiting for it");
    std::fflush(stderr);
    std::_Exit(0);
  }
  for (std::thread& t : workers) t.join();
  for (auto& [id, c] : conns_) ::close(c.fd);
  conns_.clear();
  return 0;
}

}  // namespace

int serve(const ServerOptions& options) {
  Server server(options);
  return server.run();
}

}  // namespace palladion::daemon
