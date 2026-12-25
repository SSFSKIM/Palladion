// The native client of palladiond (C1 FD14, contract Y8 as K3.c states it; owner K9): what the
// `palladion` binary uses to reach the daemon, with no Python. It keeps Y8's client rules as the
// Python client (python/palladion/client) keeps them:
//
// - the runtime directory ($PALLADION_RUNTIME_DIR, else /tmp/palladion-<uid>) must be this
//   user's and grant no group or other permission, checked before connecting, starting or
//   stopping; a daemon refusing to bind for that reason exits 1, which is reported, not retried;
// - a daemon is started under the start lock beside the socket (`<socket>.lock`), by
//   `palladiond --socket P --detach --ready-fd N --lock-fd L`;
// - the handshake checks the build id and protocol, the peer's uid on every connect, and that
//   the Welcome's pid is the kernel's pid for the peer;
// - a connect is bounded by hello_timeout, every write by stall_timeout without progress;
// - a job lost before its Started (the daemon's drained end of stream) ran nothing and is sent
//   again, at most three times; a write that fails proves nothing unless the stream then drains
//   to its end with nothing but a Queued for the request before it, each message within
//   stall_timeout; anything else is OutcomeUnknown and the job is not sent again;
// - a job lost after its Started is run again once if the daemon registered it Replay::Yes;
//   a `shutdown` that loses its daemon has what it asked for, and nothing is started;
// - after a job's Started only its Result may come; from a frame's first byte on, an answer is
//   bounded by stall_timeout without progress;
// - a request over the frame limits is refused before anything is sent;
// - this client sets no deadline, so it never kills a daemon for a job: only stop() kills, and
//   only the process the kernel names at the other end of stop's own connection.
//
// Every start, loss, replay and kill is a line given to `report`.
#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace palladion::daemon::cli {

namespace fs = std::filesystem;

struct DaemonError : std::runtime_error {
  enum class Kind { General, BuildMismatch, JobFailed, DaemonDied, OutcomeUnknown, AnswerStalled, Protocol };
  Kind kind;
  DaemonError(Kind k, const std::string& m) : std::runtime_error(m), kind(k) {}
  explicit DaemonError(const std::string& m) : DaemonError(Kind::General, m) {}
};

/// The blob store's root by C6's rule (palladion_materializer.blobstore.local.blob_root):
/// $PALLADION_BLOB_ROOT, else $PALLADION_HOME/blobs, with PALLADION_HOME defaulting to
/// ${XDG_DATA_HOME:-~/.local/share}/palladion, `~` read as Python's os.path.expanduser reads it (HOME,
/// even empty, else the password database).
fs::path default_blob_root();

struct Roots {
  fs::path project, cache, blobs, output;
  /// The project root, its cache root by FD14 ($PALLADION_CACHE_DIR, else
  /// <project>/.palladion-cache), the blob store `blobs` (default_blob_root() when empty) and
  /// `output`; every path made absolute.
  static Roots for_project(const fs::path& project, const fs::path& output = {}, const fs::path& blobs = {});
};

struct ClientOptions {
  fs::path daemon;  // palladiond; default_daemon() when empty
  fs::path socket;  // socket_path(build id) when empty
  std::vector<std::string> daemon_args;  // appended to a started daemon's command line
  Roots roots;
  std::function<void(const std::string&)> report;  // stderr when empty
  /// ("queued", ahead) and ("started", 0) for the call in flight. One that throws abandons the
  /// call: the connection is closed (a queued job is withdrawn; a started one runs on
  /// unanswered), nothing is sent again, and the exception propagates.
  std::function<void(const std::string&, std::uint64_t)> progress;
  /// What the daemon says of the call that runs, for the person who waits (wire's Note): a clause whose subject is the job.
  /// None are asked for where this is empty. One that throws abandons the call, as progress does.
  std::function<void(const std::string&)> note;
  double start_timeout = 60, hello_timeout = 30, stall_timeout = 30;
  bool replay = true;
};

struct Reply {
  std::vector<std::uint8_t> payload;
  std::vector<std::vector<std::uint8_t>> resources;
};

/// This process's executable.
fs::path self_path();
/// $PALLADION_DAEMON, else `palladiond` beside this executable.
fs::path default_daemon();
/// The daemon's engine build id, computed by the binary itself (`--print-build-id`), or the id
/// remembered in the runtime directory for those same bytes (the Python client's rule and entries).
std::string build_id_of(const fs::path& daemon);
fs::path runtime_dir();
/// The socket of the daemon of `build_id` that this process's environment asks for (ipc/frame_path.h). DaemonError
/// for a value of the variable that names no renderer.
fs::path socket_path(const std::string& build_id, const fs::path& directory = {});

namespace testing {
struct Seam;  // src/testing.h: the probe's, not the product's
}

class Client {
 public:
  explicit Client(ClientOptions options);
  ~Client();
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  /// Connects, starting a daemon if nobody listens. Idempotent.
  void connect();
  /// Makes the runtime directory if there is none, and refuses one that is not this user's and
  /// private, as `connect` does.
  void prepare_runtime_dir() { check_runtime_dir(true); }
  /// Whether a daemon of this build answers at the socket now, without starting one: a fresh
  /// connection and handshake, whatever this client held before.
  bool running();
  /// Runs a job and returns its reply; a job that failed is DaemonError{JobFailed}. A root that
  /// is not absolute, or a request over the frame limits, is DaemonError{Protocol} and nothing
  /// is sent.
  Reply call(const std::string& job, std::span<const std::uint8_t> payload,
             const std::vector<std::vector<std::uint8_t>>& resources = {});
  /// Y8's explicit stop: asks for shutdown, waits `wait` seconds, then SIGKILLs the process at
  /// the other end of its own connection as the kernel names it. Starts nothing. A `wait` that is
  /// negative, not finite or over 1e9 s is refused before anything is sent.
  void stop(double wait = 10);
  void close();

  const std::string& build_id() const { return build_id_; }
  const fs::path& socket() const { return socket_; }
  int pid() const { return pid_; }
  const std::vector<std::string>& jobs() const { return jobs_; }

 private:
  struct Lost {};         // the daemon's drained end of stream
  struct Broken {};       // any other failure of the connection
  struct Timeout {};      // a deadline passed
  struct Stalled {};      // no byte within stall_timeout
  struct LostRunning {};  // the stream ended after the job's Started

  void check_runtime_dir(bool create);
  int try_connect(double timeout);
  int start();
  int spawn(int lock_fd, std::string& limit);
  std::string log_tail() const;
  std::string lost_the_gpu() const;  // client.py's _lost_the_gpu
  fs::path log_path() const;
  int handshake(int fd);  // 1 connected, 0 the daemon vanished, -1 no answer in time
  std::string unresponsive(const std::string& what, double seconds) const;
  void send(std::span<const std::uint8_t> bytes, double stall);
  void fill(std::size_t need, std::optional<std::chrono::steady_clock::time_point> end, double stall);
  std::vector<std::uint8_t> recv_frame(std::optional<std::chrono::steady_clock::time_point> end, int expect_type,
                                       std::uint64_t expect_size, double stall);
  bool drained_without_started(std::uint64_t request, std::string& why);
  std::size_t buffered() const { return rbuf_.size() - rpos_; }
  Reply await(const std::string& job, std::uint64_t request);
  void report(const std::string& line) const;

  friend struct testing::Seam;
  std::function<void()> stop_expired_;  // testing::on_stop_expired's barrier; empty in the product

  ClientOptions o_;
  std::string build_id_;
  fs::path socket_;
  int fd_ = -1;
  int pid_ = 0;
  std::vector<std::string> jobs_, replayable_;
  std::vector<std::uint8_t> rbuf_;  // bytes received; those from rpos_ on are not yet taken as a frame
  std::size_t rpos_ = 0;
  std::uint64_t request_ = 0;
};

}  // namespace palladion::daemon::cli
