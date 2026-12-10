// palladiond's socket loop (owner K3). The loop owns every socket: it accepts, reads and
// verifies frames, answers handshakes, queues and withdraws requests, and writes
// replies. Job lifecycle lives in JobQueue (job_queue.h), which runs on one worker.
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
#include <thread>

#include "job_queue.h"
#include "palladion/daemon/ipc/socket.h"

namespace palladion::daemon {
namespace {

namespace wire = palladion::daemon::wire;
using Clock = std::chrono::steady_clock;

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
};

struct Conn {
  int fd = -1;
  bool greeted = false;
  std::optional<std::uint64_t> request;  // queued or running, not yet answered
  bool closing = false;  // after a protocol error or refusal: read nothing more, close once flushed
  ipc::FrameReader reader;
  Bytes out;
  std::size_t out_pos = 0;
  std::uint64_t queued_total = 0;   // bytes ever put in `out`
  std::uint64_t flushed_total = 0;  // bytes ever written to the socket
  std::optional<Pending> pending;
};

class Server {
 public:
  explicit Server(const ServerOptions& o) : o_(o), jobs_(o.build_id, [this] { wake(); }) {}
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
  void check_gate();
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
  std::optional<std::uint64_t> shutdown_conn_;
  // What the worker waits for on a socket: the whole Started of the admitted job before
  // it runs, or the first byte of the finished job's Result before the next is admitted.
  struct Gate {
    std::uint64_t conn;
    std::uint64_t until;  // the connection's flushed_total once that much is written
    bool announce;        // Started (announced()), else Result (handed_off())
  };
  std::optional<Gate> gate_;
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
  c.request = p.request;
  const std::uint64_t request = p.request;
  const std::uint32_t ahead = jobs_.push(QueuedJob{id, request, std::move(p.job), job, std::move(p.roots),
                                                   std::move(p.payload), std::move(p.resources)});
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
      const std::string reason = want_build != o_.build_id
          ? "the client expects build " + want_build + "; this daemon is build " + o_.build_id
          : "the client speaks protocol " + want_protocol + "; this daemon speaks " + protocol;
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
    return;
  }
  if (const wire::Withdraw* w = m.body_as_Withdraw()) {
    // Decided under the queue's lock: a request still queued never runs; one already
    // admitted is not withdrawn and answers as usual.
    if (c.request && *c.request == w->request() && jobs_.withdraw(id, w->request())) {
      c.request.reset();
      send_result(c, w->request(), wire::JobStatus::Withdrawn, "withdrawn before it started", nullptr);
    }
    return;
  }
  const wire::Submit* submit = m.body_as_Submit();
  if (!submit) {
    return protocol_error(id, c, std::string("a client may send only Submit and Withdraw after Hello, not ") +
                                     wire::EnumNameBody(m.body_type()));
  }
  if (c.request) return protocol_error(id, c, "a Submit while this connection's request is unanswered");
  last_activity_ = Clock::now();
  Pending p;
  p.request = submit->request();
  p.job = submit->job() ? submit->job()->str() : "";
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
  on_message(id, c, *m);
}

void Server::read_conn(std::uint64_t id, Conn& c) {
  std::uint8_t buf[1 << 16];
  while (!c.closing) {
    const ssize_t n = ::read(c.fd, buf, sizeof buf);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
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
  while (c.out_pos < c.out.size()) {
    const ssize_t n = ::write(c.fd, c.out.data() + c.out_pos, c.out.size() - c.out_pos);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
    if (n <= 0) {  // the peer is gone: what is left can never be delivered
      c.flushed_total += c.out.size() - c.out_pos;
      c.out.clear();
      c.out_pos = 0;
      c.closing = true;
      return;
    }
    c.out_pos += static_cast<std::size_t>(n);
    c.flushed_total += static_cast<std::uint64_t>(n);
  }
  c.out.clear();
  c.out_pos = 0;
}

void Server::close_conn(std::uint64_t id) {
  const auto it = conns_.find(id);
  if (it == conns_.end()) return;
  ::close(it->second.fd);
  conns_.erase(it);
  jobs_.drop(id);  // what it still had queued never runs; a running job finishes unanswered
  check_gate();
}

void Server::check_gate() {
  if (!gate_) return;
  const auto it = conns_.find(gate_->conn);
  const bool gone = it == conns_.end() || it->second.closing;  // closed, failed, or broke the protocol
  if (gate_->announce) {
    // A job runs only once its client has its Started; it is dropped if it never will.
    if (gone) {
      gate_.reset();
      jobs_.announced(false);
    } else if (it->second.flushed_total >= gate_->until) {
      gate_.reset();
      jobs_.announced(true);
    }
  } else if (gone || it->second.flushed_total >= gate_->until) {
    gate_.reset();
    jobs_.handed_off();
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
        jobs_.announced(false);  // its client is gone before it could be told
        continue;
      }
      flatbuffers::FlatBufferBuilder fbb;
      const auto body = wire::CreateStarted(fbb, e.request);
      fbb.Finish(wire::CreateMessage(fbb, wire::Body::Started, body.Union()), wire::MessageIdentifier());
      send(it->second, fbb);
      gate_ = Gate{e.conn, it->second.queued_total, true};
      flush(it->second);
      check_gate();
      continue;
    }
    last_activity_ = Clock::now();
    if (e.status != wire::JobStatus::Ok) {
      say("request %llu: %s: %s", static_cast<unsigned long long>(e.request), wire::EnumNameJobStatus(e.status),
          e.message.c_str());
    }
    if (e.reply.shutdown && e.status == wire::JobStatus::Ok) {
      stopping_ = true;
      if (it != conns_.end()) shutdown_conn_ = e.conn;
    }
    if (it == conns_.end()) {
      jobs_.handed_off();
      continue;
    }
    it->second.request.reset();
    // The next job is admitted once the first byte of this Result is on the socket: from
    // then on the client sees its answer waiting (FD14's kill rule), and a client slow to
    // read the rest of a large answer does not hold the queue.
    gate_ = Gate{e.conn, it->second.queued_total + 1, false};
    send_result(it->second, e.request, e.status, e.message, e.status == wire::JobStatus::Ok ? &e.reply : nullptr);
    flush(it->second);
    check_gate();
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

  std::thread worker([this] { jobs_.work(); });
  say("serving build %s at %s, idle exit %lld s (%s)", o_.build_id.c_str(), o_.socket.c_str(),
      static_cast<long long>(o_.idle_exit.count()), o_.idle_exit_source.c_str());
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
    const int r = ::poll(fds.data(), fds.size(), 1000);
    if (r < 0 && errno != EINTR) {
      say("poll: %s", std::strerror(errno));
      why = "poll failed";
      break;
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
    // Write what is waiting, close what is finished, and open the worker's gate.
    for (auto it = conns_.begin(); it != conns_.end();) {
      Conn& c = it->second;
      const std::uint64_t id = it->first;
      ++it;
      if (c.out_pos < c.out.size()) flush(c);
      if (c.closing && c.out_pos >= c.out.size()) close_conn(id);
    }
    check_gate();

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
      if (it == conns_.end() || it->second.out_pos >= it->second.out.size()) {
        why = "the shutdown job";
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
  if (!jobs_.stop()) {
    // A job is still running and cannot be interrupted (Typst has no cancellation).
    std::fflush(stderr);
    std::_Exit(0);
  }
  worker.join();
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
