#include "palladion/daemon/cli/client.h"

#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <sys/ucred.h>
#endif

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <optional>
#include <regex>
#include <sstream>
#include <string_view>

#include "palladion/daemon/ipc/frame.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/daemon/ipc/socket.h"
#include "palladion/daemon/ipc/wire.h"

namespace palladion::daemon::cli {

namespace wire = palladion::daemon::wire;
namespace ipc = palladion::daemon::ipc;
using Clock = std::chrono::steady_clock;
using K = DaemonError::Kind;

namespace {

std::string errno_text(int e) { return std::strerror(e); }

// A duration as people write it: 0.5, 30.
std::string secs(double seconds) {
  char b[32];
  std::snprintf(b, sizeof b, "%g", seconds);
  return b;
}

Clock::time_point after(double seconds) {
  return Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
}

int ms_until(Clock::time_point end) {
  const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
  return left <= 0 ? 0 : int(std::min<long long>(left, 1 << 30));
}

int ms_of(double seconds) { return int(std::clamp(seconds * 1000, 0.0, double(1 << 30))); }

// `fd` when it is above the standard descriptors, else a copy of it above them (the original is
// closed); -1, with errno, when there is none. A process started with stdin, stdout or stderr
// closed gets those numbers from open() and pipe(), and a child's redirection of 0, 1 and 2
// would then overwrite a descriptor it was meant to inherit.
int above_stdio(int fd, bool cloexec) {
  if (fd < 0) return fd;
  if (fd > 2) {
    if (cloexec) fcntl(fd, F_SETFD, FD_CLOEXEC);
    return fd;
  }
  const int moved = fcntl(fd, cloexec ? F_DUPFD_CLOEXEC : F_DUPFD, 3);
  const int e = errno;
  ::close(fd);
  errno = e;
  return moved;
}

// A pipe whose ends are both above the standard descriptors, or false with errno.
bool pipe_above_stdio(int p[2], bool cloexec_read, bool cloexec_write) {
  if (pipe(p) != 0) return false;
  p[0] = above_stdio(p[0], cloexec_read);
  const int e = errno;
  p[1] = above_stdio(p[1], cloexec_write);
  if (p[0] >= 0 && p[1] >= 0) return true;
  const int e2 = p[0] < 0 ? e : errno;
  if (p[0] >= 0) ::close(p[0]);
  if (p[1] >= 0) ::close(p[1]);
  errno = e2;
  return false;
}

// (pid, uid) of the process at the other end of a connected Unix socket.
bool peer(int fd, int& pid, uid_t& uid) {
#ifdef __APPLE__
  pid_t p = 0;
  socklen_t len = sizeof p;
  if (getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &p, &len) != 0) return false;
  gid_t g;
  if (getpeereid(fd, &uid, &g) != 0) return false;
  pid = p;
  return true;
#else
  ucred c{};
  socklen_t len = sizeof c;
  if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &c, &len) != 0) return false;
  pid = c.pid;
  uid = c.uid;
  return true;
#endif
}

}  // namespace

fs::path self_path() {
#ifdef __APPLE__
  char buf[4096];
  uint32_t n = sizeof buf;
  if (_NSGetExecutablePath(buf, &n) == 0) return fs::weakly_canonical(buf);
  return {};
#else
  std::error_code ec;
  return fs::read_symlink("/proc/self/exe", ec);
#endif
}

namespace {

std::vector<std::uint8_t> message(const std::function<flatbuffers::Offset<wire::Message>(flatbuffers::FlatBufferBuilder&)>& make) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(make(fbb), wire::MessageIdentifier());
  return ipc::message_frame(fbb);
}

std::vector<std::uint8_t> hello(const std::string& build_id, const std::string& who) {
  return message([&](flatbuffers::FlatBufferBuilder& f) {
    const std::string proto(ipc::protocol_id());
    auto h = wire::CreateHelloDirect(f, build_id.c_str(), proto.c_str(), who.c_str());
    return wire::CreateMessage(f, wire::Body::Hello, h.Union());
  });
}

std::vector<std::uint8_t> submit(std::uint64_t request, const std::string& job, const Roots& roots,
                                 std::span<const std::uint8_t> payload, const std::vector<std::uint64_t>& sizes, bool notes) {
  return message([&](flatbuffers::FlatBufferBuilder& f) {
    auto r = wire::CreateRootsDirect(f, roots.project.empty() ? nullptr : roots.project.c_str(),
                                     roots.cache.empty() ? nullptr : roots.cache.c_str(),
                                     roots.blobs.empty() ? nullptr : roots.blobs.c_str(),
                                     roots.output.empty() ? nullptr : roots.output.c_str());
    std::vector<std::uint8_t> p(payload.begin(), payload.end());
    auto s = wire::CreateSubmitDirect(f, request, job.c_str(), r, &p, &sizes, notes);
    return wire::CreateMessage(f, wire::Body::Submit, s.Union());
  });
}

const char* status_name(wire::JobStatus s) { return wire::EnumNameJobStatus(s); }

std::string body_name(const wire::Message& m) { return wire::EnumNameBody(m.body_type()); }

// Why a Welcome is not one this client may use, as the error to raise: another build or
// protocol (BuildMismatch), or a pid other than the kernel's for the connection's peer.
std::optional<DaemonError> welcome_fault(const wire::Welcome& w, int peer_pid, const fs::path& socket,
                                         const std::string& build_id) {
  const std::string b = w.build_id() ? w.build_id()->str() : "", p = w.protocol() ? w.protocol()->str() : "";
  if (b != build_id || p != ipc::protocol_id())
    return DaemonError(K::BuildMismatch, "the daemon at " + socket.string() + " is build " + b + ", protocol " + p +
                                             "; this client wants build " + build_id + ", protocol " +
                                             std::string(ipc::protocol_id()));
  if (int(w.pid()) != peer_pid)
    return DaemonError("the daemon at " + socket.string() + " says it is pid " + std::to_string(w.pid()) +
                       ", but the socket's peer is pid " + std::to_string(peer_pid));
  return std::nullopt;
}

}  // namespace

// ------------------------------------------------------------------ free functions

// `~` as Python's os.path.expanduser reads it, so the store this client names is the one C6's
// Python names (blobstore/local.py): $HOME with trailing slashes dropped ("/" if that leaves
// nothing) when HOME is set, even to the empty string; else the password database's home for
// this uid; else "~" itself, unexpanded, as Python leaves it.
static std::string python_home() {
  if (const char* h = std::getenv("HOME")) {
    std::string home = h;
    while (!home.empty() && home.back() == '/') home.pop_back();
    return home.empty() ? "/" : home;
  }
  if (const passwd* pw = getpwuid(getuid()); pw != nullptr && pw->pw_dir != nullptr) {
    std::string home = pw->pw_dir;
    while (!home.empty() && home.back() == '/') home.pop_back();
    return home.empty() ? "/" : home;
  }
  return "~";
}

fs::path default_blob_root() {
  auto env = [](const char* name) -> std::string {
    const char* v = std::getenv(name);
    return v ? v : "";
  };
  if (const std::string b = env("PALLADION_BLOB_ROOT"); !b.empty()) return b;
  if (const std::string h = env("PALLADION_HOME"); !h.empty()) return fs::path(h) / "blobs";
  std::string data = env("XDG_DATA_HOME");
  if (data.empty()) data = (fs::path(python_home()) / ".local" / "share").string();
  return fs::path(data) / "palladion" / "blobs";
}

Roots Roots::for_project(const fs::path& project, const fs::path& output, const fs::path& blobs) {
  Roots r;
  r.project = fs::absolute(project).lexically_normal();
  const char* c = std::getenv("PALLADION_CACHE_DIR");
  r.cache = c && *c ? fs::absolute(c).lexically_normal() : r.project / ".palladion-cache";
  if (!output.empty()) r.output = fs::absolute(output).lexically_normal();
  r.blobs = fs::absolute(blobs.empty() ? default_blob_root() : blobs).lexically_normal();
  return r;
}

fs::path default_daemon() {
  if (const char* d = std::getenv("PALLADION_DAEMON"); d && *d) return d;
  return self_path().parent_path() / "palladiond";
}

namespace {

// The remembered build id, by the rule and in the format of the Python client's
// (python/palladion/client/client.py, after build_id_of, which states why each part holds and
// its limits): an entry `build-id-<FNV-1a 64 of the binary's resolved path, 16 hex>` in the
// runtime directory, holding the line
//
//     palladion-build-id 1 <st_dev> <st_ino> <st_size> <st_mtime_ns> <st_ctime_ns> <id> <resolved path>
//
// written only when the binary's key read the same before and after the hash and its mtime and
// ctime were older by kRacyMarginNs than the entry's temporary, created before the hash; trusted
// only when the directory is this user's and mode 700, the entry a regular file of this user's,
// its path the binary's resolved path, its id 64 lowercase hex, the binary's key now the recorded
// one, and the binary's mtime and ctime older than the entry's own mtime by the margin. Each
// comparison is between file-system stamps the kernel set, never a clock read here.
constexpr long long kRacyMarginNs = 2'000'000'000;
constexpr std::string_view kEntryMagic = "palladion-build-id 1";

long long mtime_ns(const struct stat& st) {
#ifdef __APPLE__
  return (long long)st.st_mtimespec.tv_sec * 1'000'000'000 + st.st_mtimespec.tv_nsec;
#else
  return (long long)st.st_mtim.tv_sec * 1'000'000'000 + st.st_mtim.tv_nsec;
#endif
}

long long ctime_ns(const struct stat& st) {
#ifdef __APPLE__
  return (long long)st.st_ctimespec.tv_sec * 1'000'000'000 + st.st_ctimespec.tv_nsec;
#else
  return (long long)st.st_ctim.tv_sec * 1'000'000'000 + st.st_ctim.tv_nsec;
#endif
}

struct BinaryKey {
  std::string text;  // the five fields as the entry holds them (dev as Python renders it: unsigned)
  long long newest = 0;  // the later of mtime and ctime, in ns
  bool operator==(const BinaryKey& o) const { return text == o.text; }
};

// As this kernel reports it; on a network file system, the server's stamps and, under an attribute
// cache, possibly an old key for a binary another host rebuilt (an accepted limit, as client.py's
// _binary_key states).
std::optional<BinaryKey> binary_key(const fs::path& path) {
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0) return std::nullopt;
  BinaryKey k;
  k.text = std::to_string((unsigned long long)st.st_dev) + ' ' + std::to_string((unsigned long long)st.st_ino) + ' ' +
           std::to_string((long long)st.st_size) + ' ' + std::to_string(mtime_ns(st)) + ' ' +
           std::to_string(ctime_ns(st));
  k.newest = std::max(mtime_ns(st), ctime_ns(st));
  return k;
}

fs::path build_id_entry(const std::string& resolved, const fs::path& directory) {
  std::uint64_t h = 0xCBF29CE484222325ull;
  for (const unsigned char c : resolved) h = (h ^ c) * 0x100000001B3ull;
  char name[32];
  std::snprintf(name, sizeof name, "build-id-%016llx", (unsigned long long)h);
  return directory / name;
}

bool private_dir(const fs::path& directory) {
  struct stat st {};
  return ::stat(directory.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && st.st_uid == getuid() && !(st.st_mode & 077);
}

bool lower_hex_id(std::string_view s) {
  return s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::optional<std::string> remembered_id(const std::string& resolved, const fs::path& directory) {
  if (!private_dir(directory)) return std::nullopt;
  // O_NONBLOCK: a FIFO planted at the name must not block the open
  const int fd = ::open(build_id_entry(resolved, directory).c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return std::nullopt;
  struct stat st {};
  std::string data;
  bool ok = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == getuid() && st.st_size <= 8192;
  if (ok) {
    char buf[8193];
    for (ssize_t n; (n = ::read(fd, buf, sizeof buf)) != 0;) {
      if (n < 0 && errno == EINTR) continue;
      if (n < 0 || data.size() + std::size_t(n) > 8192) {
        ok = false;
        break;
      }
      data.append(buf, std::size_t(n));
    }
  }
  ::close(fd);
  if (!ok || data.empty() || data.back() != '\n') return std::nullopt;
  data.pop_back();
  // magic (two words), five key fields, the id, then the path, which may hold spaces
  std::string_view rest = data;
  std::string_view fields[8];
  for (int i = 0; i < 8; ++i) {
    const auto sp = rest.find(' ');
    if (sp == std::string_view::npos) return std::nullopt;
    fields[i] = rest.substr(0, sp);
    rest.remove_prefix(sp + 1);
  }
  if (std::string(fields[0]) + ' ' + std::string(fields[1]) != kEntryMagic || rest != resolved || !lower_hex_id(fields[7]))
    return std::nullopt;
  const std::string key = std::string(fields[2]) + ' ' + std::string(fields[3]) + ' ' + std::string(fields[4]) + ' ' +
                          std::string(fields[5]) + ' ' + std::string(fields[6]);
  const auto now = binary_key(resolved);
  // Blind to one ordering, an accepted limit: the clock stepped back into the exact tick of the
  // binary's last change, then a same-size rewrite in place within it (client.py states it).
  if (!now || now->text != key || now->newest > mtime_ns(st) - kRacyMarginNs) return std::nullopt;
  return std::string(fields[7]);
}

// An entry being written: its temporary, created before the hash so that its creation stamp
// dates the hash's start; published by a rename, or removed. Any failure leaves no entry, and the
// id is hashed again next time.
class EntryWrite {
 public:
  EntryWrite(const std::string& resolved, const fs::path& directory) : resolved_(resolved) {
    if (::mkdir(directory.c_str(), 0700) != 0 && errno != EEXIST) return;
    if (!private_dir(directory)) return;
    entry_ = build_id_entry(resolved, directory);
    const fs::path tmp = entry_.string() + ".tmp." + std::to_string(getpid()) + "." +
                         std::to_string(Clock::now().time_since_epoch().count());
    fd_ = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd_ < 0) return;  // not ours to remove
    tmp_ = tmp;
    struct stat st {};
    if (::fstat(fd_, &st) != 0) {
      discard();
      return;
    }
    started_ns_ = mtime_ns(st);
  }
  EntryWrite(const EntryWrite&) = delete;
  EntryWrite& operator=(const EntryWrite&) = delete;
  ~EntryWrite() { discard(); }

  void publish(const std::optional<BinaryKey>& before, const std::optional<BinaryKey>& after, const std::string& id) {
    if (fd_ < 0 || !before || !(after == before) || before->newest > started_ns_ - kRacyMarginNs) return;
    const std::string line = std::string(kEntryMagic) + ' ' + before->text + ' ' + id + ' ' + resolved_ + '\n';
    std::size_t done = 0;
    while (done < line.size()) {
      const ssize_t n = ::write(fd_, line.data() + done, line.size() - done);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return;
      done += std::size_t(n);
    }
    const bool closed = ::close(fd_) == 0;
    fd_ = -1;
    if (closed && ::rename(tmp_.c_str(), entry_.c_str()) == 0) tmp_.clear();
  }

 private:
  void discard() {
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    if (!tmp_.empty()) ::unlink(tmp_.c_str());
    tmp_.clear();
  }

  const std::string& resolved_;
  fs::path entry_, tmp_;
  int fd_ = -1;
  long long started_ns_ = 0;
};

}  // namespace

std::string build_id_of(const fs::path& daemon) {
  if (!fs::exists(daemon))
    throw DaemonError("no palladiond at " + daemon.string() + ": build it, or name one with $PALLADION_DAEMON");
  std::string resolved;
  // realpath gives the disk's spelling on a case-insensitive volume where Python's Path.resolve
  // keeps the caller's: such a path gets one entry from each client, each correct (an accepted
  // limit: only their sharing is lost).
  if (char* r = ::realpath(daemon.c_str(), nullptr)) {
    resolved = r;
    std::free(r);
  }
  const fs::path directory = runtime_dir();
  const bool remember = !resolved.empty();  // an unresolvable path is hashed, never remembered
  if (remember)
    if (auto id = remembered_id(resolved, directory)) return *id;
  std::optional<EntryWrite> entry;  // before the hash: its stamp dates the hash's start
  std::optional<BinaryKey> before;
  if (remember) {
    entry.emplace(resolved, directory);
    before = binary_key(resolved);
  }
  const std::string exe = remember ? resolved : daemon.string();
  // Both ends close on exec and sit above 0..2, so the child's dup2 onto stdout cannot meet one
  // (with stdout closed, pipe() would hand out 1).
  int p[2];
  if (!pipe_above_stdio(p, true, true)) throw DaemonError("pipe: " + errno_text(errno));
  const pid_t pid = fork();
  if (pid < 0) {
    const int e = errno;
    ::close(p[0]);
    ::close(p[1]);
    throw DaemonError("fork: " + errno_text(e));
  }
  if (pid == 0) {
    dup2(p[1], 1);
    // the resolved path, whose key is the one recorded: a symbolic link switched meanwhile cannot
    // make another binary's id stand for this one
    execl(exe.c_str(), exe.c_str(), "--print-build-id", static_cast<char*>(nullptr));
    _exit(127);
  }
  ::close(p[1]);
  std::string out;
  char buf[256];
  for (ssize_t n; (n = read(p[0], buf, sizeof buf)) > 0 || (n < 0 && errno == EINTR);)
    if (n > 0) out.append(buf, std::size_t(n));
  ::close(p[0]);
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || !std::regex_match(out, std::regex("[0-9a-f]{64}")))
    throw DaemonError(daemon.string() + " --print-build-id failed: " + out);
  if (entry) entry->publish(before, binary_key(resolved), out);
  return out;
}

fs::path runtime_dir() {
  if (const char* d = std::getenv("PALLADION_RUNTIME_DIR"); d && *d) return d;
  return fs::path("/tmp") / ("palladion-" + std::to_string(getuid()));
}

fs::path socket_path(const std::string& build_id, const fs::path& directory) {
  try {
    return (directory.empty() ? runtime_dir() : directory) / ipc::socket_name(build_id, ipc::frame_path_from_env());
  } catch (const std::invalid_argument& e) {
    throw DaemonError(e.what());
  }
}

// ------------------------------------------------------------------ Client

Client::Client(ClientOptions options) : o_(std::move(options)) {
  if (o_.daemon.empty()) o_.daemon = default_daemon();
  o_.daemon = fs::absolute(o_.daemon);
  build_id_ = build_id_of(o_.daemon);
  // Absolute: the runtime directory is the socket's parent, and a bare name has none.
  socket_ = fs::absolute(o_.socket.empty() ? socket_path(build_id_) : o_.socket);
  if (socket_.native().size() > ipc::kMaxSocketPath)
    throw DaemonError("the socket path " + socket_.string() + " is " + std::to_string(socket_.native().size()) +
                      " bytes, over this platform's limit of " + std::to_string(ipc::kMaxSocketPath) +
                      ": set PALLADION_RUNTIME_DIR to a shorter directory");
}

Client::~Client() { close(); }

void Client::report(const std::string& line) const {
  if (o_.report) o_.report(line);
  else std::fprintf(stderr, "palladion: %s\n", line.c_str());
}

void Client::close() {
  if (fd_ >= 0) ::close(fd_);
  fd_ = -1;
  rbuf_.clear();
  rpos_ = 0;
}

fs::path Client::log_path() const { return socket_.string() + ".log"; }

std::string Client::log_tail() const {
  std::ifstream f(log_path());
  std::stringstream s;
  s << f.rdbuf();
  std::string t = s.str();
  if (t.size() > 2000) t = t.substr(t.size() - 2000);
  while (!t.empty() && (t.back() == '\n' || t.back() == ' ')) t.pop_back();
  return t;
}

std::string Client::lost_the_gpu() const {
  static constexpr std::string_view kDrawsWith = "palladiond: drawing with the package's shaders ";
  std::stringstream all(log_tail());
  std::string with, lost, stalled;
  for (std::string line; std::getline(all, line);) {
    if (line.find(": serving build ") != line.npos) with.clear(), lost.clear(), stalled.clear();
    if (line.starts_with(kDrawsWith)) with = " while it drew with the shaders " + line.substr(kDrawsWith.size());
    if (line.starts_with("[gpu] device lost: ")) lost = line;
    if (line.starts_with("[gpu][") && (line.find("] watchdog: ") != line.npos || line.find("] the machine is short of memory") != line.npos))
      stalled += (stalled.empty() ? "" : " ") + line;
  }
  if (lost.empty() && !stalled.empty()) return "; its work on the GPU stood still" + with + " (" + stalled + ")";
  return lost.empty() ? "" : "; it lost the GPU" + with + " (" + lost + ")";
}

void Client::check_runtime_dir(bool create) {
  const fs::path dir = socket_.parent_path();
  if (create) {
    std::error_code ec;
    fs::create_directories(dir.parent_path(), ec);
    if (::mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST)
      throw DaemonError("cannot create the runtime directory " + dir.string() + ": " + errno_text(errno));
  }
  struct stat st {};
  if (::stat(dir.c_str(), &st) != 0) {
    if (errno == ENOENT) return;  // nobody has started a daemon here yet
    throw DaemonError("cannot read the runtime directory " + dir.string() + ": " + errno_text(errno));
  }
  if (st.st_uid != getuid())
    throw DaemonError("the runtime directory " + dir.string() + " belongs to uid " + std::to_string(st.st_uid) +
                      ", not to this user: a daemon there is not ours to use (set PALLADION_RUNTIME_DIR)");
  if (st.st_mode & 077) {
    char mode[8];
    std::snprintf(mode, sizeof mode, "%o", unsigned(st.st_mode & 0777));
    throw DaemonError("the runtime directory " + dir.string() + " has mode " + mode +
                      "; it must be 700, since other users could reach the sockets in it (chmod 700 it, or set "
                      "PALLADION_RUNTIME_DIR)");
  }
}

// A connected socket of this user's daemon, or -1 when nobody listens. A listener that accepts
// nothing within hello_timeout (its backlog is full: on Linux a non-blocking connect then fails
// with EAGAIN and is retried; on macOS it is in progress and polled) is unresponsive, not dead.
int Client::try_connect(double timeout) {
  sockaddr_un a{};
  a.sun_family = AF_UNIX;
  std::memcpy(a.sun_path, socket_.c_str(), socket_.native().size());
  const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(timeout);
  auto left_ms = [&] {
    return int(std::max<long long>(
        0, std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now()).count()));
  };
  int fd = -1, rc = -1;
  for (;;) {
    fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) throw DaemonError("socket: " + errno_text(errno));
    fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef __APPLE__
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    rc = ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a);
    if (rc != 0 && errno == EAGAIN) {  // Linux: the backlog is full; try again until the budget ends
      ::close(fd);
      if (left_ms() == 0) throw DaemonError(unresponsive("a connection", timeout) + "; nothing was killed");
      ::usleep(20'000);
      continue;
    }
    if (rc != 0 && errno == EINPROGRESS) {
      pollfd p{fd, POLLOUT, 0};
      if (poll(&p, 1, left_ms()) <= 0) {
        ::close(fd);
        throw DaemonError(unresponsive("a connection", timeout) + "; nothing was killed");
      }
      int err = 0;
      socklen_t len = sizeof err;
      getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
      rc = err == 0 ? 0 : -1;
      errno = err;
    }
    break;
  }
  if (rc != 0) {
    const int e = errno;
    ::close(fd);
    if (e == ENOENT || e == ECONNREFUSED) return -1;
    throw DaemonError("cannot connect to " + socket_.string() + ": " + errno_text(e));
  }
  // It stays non-blocking: every read waits in poll, and on macOS a large send on a blocking
  // Unix socket sleeps in the kernel whatever MSG_DONTWAIT says, past any stall bound.
  int pid = 0;
  uid_t uid = 0;
  if (!peer(fd, pid, uid) || uid != getuid()) {
    ::close(fd);
    throw DaemonError("the daemon at " + socket_.string() + " runs as uid " + std::to_string(uid) +
                      ", not as this user");
  }
  return fd;
}

int Client::start() {
  check_runtime_dir(true);
  const std::string lock_path = socket_.string() + ".lock";
  // Inherited by the daemon as --lock-fd, so above 0..2 (spawn's redirection of them).
  const int lock = above_stdio(::open(lock_path.c_str(), O_RDWR | O_CREAT | O_APPEND, 0600), false);
  if (lock < 0) throw DaemonError("cannot open the start lock " + lock_path + ": " + errno_text(errno));
  struct Unlock {
    int fd;
    ~Unlock() { ::close(fd); }
  } unlock{lock};
  // Within start_timeout: a starter's daemon holds the lock until it listens, and one that
  // never listens must not hold every later client for ever.
  for (const auto end = after(o_.start_timeout); flock(lock, LOCK_EX | LOCK_NB) != 0;) {
    if (errno != EWOULDBLOCK && errno != EINTR)
      throw DaemonError("cannot take the start lock " + lock_path + ": " + errno_text(errno));
    if (Clock::now() > end)
      throw DaemonError("the start lock " + lock_path + " was held for the whole start timeout (" +
                        secs(o_.start_timeout) + " s): a daemon is starting and has not listened; see " +
                        log_path().string());
    ::usleep(5000);
  }
  if (const int fd = try_connect(o_.hello_timeout); fd >= 0) return fd;  // another client started it while we waited
  struct stat st {};
  const bool stale = ::lstat(socket_.c_str(), &st) == 0;
  if (stale) {
    if (!S_ISSOCK(st.st_mode))
      throw DaemonError(socket_.string() + " is not a socket; remove it or set PALLADION_RUNTIME_DIR");
    if (::unlink(socket_.c_str()) != 0 && errno != ENOENT)
      throw DaemonError("cannot remove the stale socket " + socket_.string() + ": " + errno_text(errno));
  }
  std::string limit;
  const int pid = spawn(lock, limit);
  report((stale ? "found no daemon listening at " + socket_.string() + " (removed its stale socket); " : std::string()) +
         "started palladiond pid " + std::to_string(pid) + " (build " + build_id_.substr(0, 16) + ") at " +
         socket_.string() + limit);
  return try_connect(o_.hello_timeout);
}

// Starts `palladiond --detach` holding the start lock: the daemon keeps the locked descriptor
// until its socket listens. Exit status 1 (it refused to bind, as for a runtime directory that
// is not this user's and private) is reported with the daemon's own words, not retried.
// `limit` gets the start line's tail naming the idle limit the ready line gives, with its source.
int Client::spawn(int lock_fd, std::string& limit) {
  // Every descriptor the child uses sits above 0..2, so its redirection of those cannot
  // overwrite one; only the ready pipe's write end and the lock are inherited.
  int p[2];
  if (!pipe_above_stdio(p, true, false)) throw DaemonError("pipe: " + errno_text(errno));
  const int log = above_stdio(::open(log_path().c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600), true);
  if (log < 0) {
    const int e = errno;
    ::close(p[0]);
    ::close(p[1]);
    throw DaemonError("cannot open the daemon's log " + log_path().string() + ": " + errno_text(e) +
                      "; palladiond was not started");
  }
  const std::string sock = socket_.string(), ready = std::to_string(p[1]), lockfd = std::to_string(lock_fd);
  // Built before the fork: the child only calls what is safe after it.
  std::vector<const char*> argv{o_.daemon.c_str(), "--socket", sock.c_str(), "--detach", "--ready-fd",
                                ready.c_str(), "--lock-fd", lockfd.c_str()};
  for (const std::string& x : o_.daemon_args) argv.push_back(x.c_str());
  argv.push_back(nullptr);
  const pid_t child = fork();
  if (child < 0) {
    const int e = errno;
    ::close(p[0]);
    ::close(p[1]);
    ::close(log);
    throw DaemonError("fork: " + errno_text(e));
  }
  if (child == 0) {
    setsid();
    const int null = ::open("/dev/null", O_RDONLY);
    if (null > 0) dup2(null, 0);
    dup2(log, 1);
    dup2(log, 2);
    if (null > 2) ::close(null);
    execv(o_.daemon.c_str(), const_cast<char* const*>(argv.data()));
    _exit(127);
  }
  ::close(p[1]);
  ::close(log);
  struct Close {
    int fd;
    ~Close() { ::close(fd); }
  } close_read{p[0]};
  int status = 0;
  const auto end = after(o_.start_timeout);
  for (;;) {
    const pid_t w = waitpid(child, &status, WNOHANG);
    if (w == child) break;
    if (w < 0 && errno != EINTR) throw DaemonError("waitpid: " + errno_text(errno));
    if (Clock::now() > end) throw DaemonError("palladiond did not detach within the start timeout: " + log_tail());
    usleep(2000);
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
    throw DaemonError("palladiond exited with status " +
                      std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status)) + ": " +
                      log_tail());
  std::string line;
  while (line.empty() || line.back() != '\n') {
    pollfd q{p[0], POLLIN, 0};
    const int n = poll(&q, 1, ms_until(end));
    if (n == 0) throw DaemonError("palladiond did not listen within " + secs(o_.start_timeout) + " s: " + log_tail());
    if (n < 0) {
      if (errno == EINTR) continue;
      throw DaemonError("poll: " + errno_text(errno));
    }
    char buf[64];
    const ssize_t r = read(p[0], buf, sizeof buf);
    if (r == 0) throw DaemonError("palladiond exited before it listened: " + log_tail());
    if (r < 0) {
      if (errno == EINTR) continue;
      throw DaemonError("read: " + errno_text(errno));
    }
    line.append(buf, std::size_t(r));
  }
  std::smatch m;
  if (!std::regex_match(line, m, std::regex("ready ([0-9]+)(?: idle-exit ([0-9]+) ([^ \n]+))?\n")))
    throw DaemonError("palladiond's ready line is " + line);
  if (m[2].matched) {
    const std::string seconds = m[2];
    limit = ", idle exit " + (seconds == "0" ? std::string("never") : seconds + " s") + " (" + m[3].str() + ")";
  }
  return std::stoi(m[1]);
}

std::string Client::unresponsive(const std::string& what, double seconds) const {
  return "palladiond at " + socket_.string() + " (build " + build_id_ + ") did not answer " + what + " within " +
         secs(seconds) + " s: its loop is hung, a daemon defect (see " + log_path().string() +
         "). Only an explicit stop recovers it: `palladion daemon stop`";
}

// ------------------------------------------------------------------ frames

// Bounded by stall_timeout without progress, measured from the last byte written: on macOS a
// Unix socket can poll writable while every send still says EAGAIN.
void Client::send(std::span<const std::uint8_t> bytes, double stall) {
  std::size_t off = 0;
  auto stall_end = after(stall);
  while (off < bytes.size()) {
#ifdef __APPLE__
    const ssize_t n = ::send(fd_, bytes.data() + off, bytes.size() - off, MSG_DONTWAIT);
#else
    const ssize_t n = ::send(fd_, bytes.data() + off, bytes.size() - off, MSG_DONTWAIT | MSG_NOSIGNAL);
#endif
    if (n > 0) {
      off += std::size_t(n);
      stall_end = after(stall);
      continue;
    }
    if (n < 0 && errno == EINTR) continue;
    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (Clock::now() >= stall_end) throw Stalled{};
      pollfd p{fd_, POLLOUT, 0};
      const int r = poll(&p, 1, std::max(1, ms_until(stall_end)));
      if (r > 0 && !(p.revents & (POLLERR | POLLHUP))) ::usleep(1000);  // writable in name only: don't spin
      continue;
    }
    throw Broken{};
  }
}

// With neither `end` nor `stall`, the wait for a frame's first byte is unbounded and, once a
// frame has begun, bounded by stall_timeout without progress (Y8: from the Result's first byte
// on, only the stall bound applies). With `end`, the clock is read before every read, so a
// peer that keeps the socket readable cannot hold the read past it; what is already buffered
// is taken without one.
void Client::fill(std::size_t need, std::optional<Clock::time_point> end, double stall) {
  while (buffered() < need) {
    if (end && Clock::now() >= *end) throw Timeout{};
    pollfd p{fd_, POLLIN, 0};
    const int timeout = end              ? ms_until(*end)
                        : stall > 0      ? ms_of(stall)
                        : buffered() == 0 ? -1
                                          : ms_of(o_.stall_timeout);
    const int r = poll(&p, 1, timeout);
    if (r == 0) {
      if (end) throw Timeout{};
      throw Stalled{};
    }
    if (r < 0) {
      if (errno == EINTR) continue;
      throw Broken{};
    }
    if (rpos_ > 0) {
      rbuf_.erase(rbuf_.begin(), rbuf_.begin() + std::ptrdiff_t(rpos_));
      rpos_ = 0;
    }
    std::uint8_t buf[1 << 16];
    const ssize_t n = ::recv(fd_, buf, sizeof buf, 0);
    if (n == 0) throw Lost{};
    if (n < 0) {
      if (errno == EINTR || errno == EAGAIN) continue;
      if (errno == ECONNRESET) throw Lost{};  // Linux: the peer closed with input unread
      throw Broken{};
    }
    rbuf_.insert(rbuf_.end(), buf, buf + n);
  }
}

// A whole frame's body; its header is checked (a message, or a resource of `expect_size`
// when expect_type is 2) before its body is waited for.
std::vector<std::uint8_t> Client::recv_frame(std::optional<Clock::time_point> end, int expect_type,
                                             std::uint64_t expect_size, double stall) {
  fill(ipc::kHeaderSize, end, stall);
  const std::uint8_t* h = rbuf_.data() + rpos_;
  const std::uint32_t len =
      std::uint32_t(h[0]) | std::uint32_t(h[1]) << 8 | std::uint32_t(h[2]) << 16 | std::uint32_t(h[3]) << 24;
  const int type = h[4];
  if (h[5] || h[6] || h[7]) throw DaemonError(K::Protocol, "a frame header with non-zero reserved bytes");
  if (type != expect_type) throw DaemonError(K::Protocol, "a frame of type " + std::to_string(type) + " where " +
                                                              std::to_string(expect_type) + " was expected");
  if (type == 1 && len > ipc::kMaxMessageBytes) throw DaemonError(K::Protocol, "an oversized message");
  if (type == 2 && len != expect_size) throw DaemonError(K::Protocol, "a resource of another length than announced");
  fill(ipc::kHeaderSize + len, end, stall);
  const auto from = rbuf_.begin() + std::ptrdiff_t(rpos_ + ipc::kHeaderSize);
  std::vector<std::uint8_t> body(from, from + len);
  rpos_ += ipc::kHeaderSize + len;
  if (rpos_ == rbuf_.size()) {
    rbuf_.clear();
    rpos_ = 0;
  }
  return body;
}

// ------------------------------------------------------------------ connection

int Client::handshake(int fd) {
  fd_ = fd;
  int peer_pid = 0;
  uid_t uid = 0;
  peer(fd, peer_pid, uid);
  try {
    send(hello(build_id_, "palladion pid " + std::to_string(getpid())), o_.stall_timeout);
    const std::vector<std::uint8_t> body = recv_frame(after(o_.hello_timeout), 1, 0, 0);
    std::string error;
    const wire::Message* m = ipc::verify_message(body, error);
    if (!m) throw DaemonError(K::Protocol, "the daemon's answer to Hello: " + error);
    if (const auto* r = m->body_as_Refused()) {
      const std::string reason = r->reason() ? r->reason()->str() : "";
      close();
      throw DaemonError(K::BuildMismatch, "the daemon at " + socket_.string() + " refused this client: " + reason);
    }
    const auto* w = m->body_as_Welcome();
    if (!w) throw DaemonError(K::Protocol, "the daemon answered Hello with something other than Welcome");
    if (auto fault = welcome_fault(*w, peer_pid, socket_, build_id_)) throw *fault;
    pid_ = int(w->pid());
    jobs_.clear();
    replayable_.clear();
    if (w->jobs())
      for (const auto* s : *w->jobs()) jobs_.push_back(s->str());
    if (w->replayable())
      for (const auto* s : *w->replayable()) replayable_.push_back(s->str());
    return 1;
  } catch (const Lost&) {
    close();
    return 0;
  } catch (const Broken&) {
    close();
    return 0;
  } catch (const Stalled&) {
    close();
    return -1;
  } catch (const Timeout&) {
    close();
    return -1;
  } catch (const DaemonError&) {
    close();
    throw;
  }
}

void Client::connect() {
  check_runtime_dir(false);
  for (int attempt = 0; attempt < 5; ++attempt) {
    if (fd_ >= 0) return;
    int fd = try_connect(o_.hello_timeout);
    if (fd < 0) fd = start();
    if (fd < 0) {
      usleep(50000);  // it died between listening and answering; look again
      continue;
    }
    const int h = handshake(fd);
    if (h < 0) throw DaemonError(unresponsive("Hello", o_.hello_timeout) + "; nothing was killed");
    if (h == 0) usleep(50000);
  }
  if (fd_ < 0) throw DaemonError("no daemon answered at " + socket_.string() + "; see " + log_path().string());
}

bool Client::running() {
  close();  // what this client held says nothing about now
  check_runtime_dir(false);
  const int fd = try_connect(o_.hello_timeout);
  if (fd < 0) return false;
  const int h = handshake(fd);
  if (h < 0) throw DaemonError(unresponsive("Hello", o_.hello_timeout) + "; nothing was killed");
  return h == 1;
}

// After a failed write: whether the stream drains to the daemon's end with no Started for
// `request` (the job ran nothing). Only a Queued for `request` may come before that end; each
// message may take stall_timeout. Anything else (a Started, any other message, a protocol
// error, a failure, no end in time) is false, with `why`.
bool Client::drained_without_started(std::uint64_t request, std::string& why) {
  try {
    for (;;) {
      const std::vector<std::uint8_t> body = recv_frame(after(o_.stall_timeout), 1, 0, 0);
      std::string error;
      const wire::Message* m = ipc::verify_message(body, error);
      if (!m) {
        why = "what the daemon sent breaks the protocol (" + error + ")";
        return false;
      }
      if (const auto* q = m->body_as_Queued(); q && q->request() == request) continue;
      if (const auto* s = m->body_as_Started(); s && s->request() == request) {
        why = "the job had started";
        return false;
      }
      if (const auto* e = m->body_as_ProtocolError()) {
        why = "the daemon answered with ProtocolError: " + (e->message() ? e->message()->str() : "");
        return false;
      }
      why = "the daemon sent a " + body_name(*m) + " message, which breaks the protocol there";
      return false;
    }
  } catch (const Lost&) {
    return true;
  } catch (const Timeout&) {
    why = "what the daemon sent did not end within " + secs(o_.stall_timeout) + " s";
  } catch (const Broken&) {
    why = "reading what the daemon sent failed";
  } catch (const DaemonError& e) {
    why = std::string("what the daemon sent breaks the protocol (") + e.what() + ")";
  }
  return false;
}

Reply Client::call(const std::string& job, std::span<const std::uint8_t> payload,
                   const std::vector<std::vector<std::uint8_t>>& resources) {
  int lost_queued = 0;
  std::vector<int> died_running;
  // Refused before anything is sent, or even connected: roots that are not absolute, and a
  // payload that alone is over the message limit (the exact check, with framing, follows).
  for (const auto& [name, root] : {std::pair<const char*, const fs::path&>{"project", o_.roots.project},
                                   {"cache", o_.roots.cache},
                                   {"blobs", o_.roots.blobs},
                                   {"output", o_.roots.output}})
    if (!root.empty() && !root.is_absolute())
      throw DaemonError(K::Protocol, std::string("the ") + name + " root of job " + job + " is not absolute: " +
                                         root.string() + "; nothing was sent");
  if (payload.size() > ipc::kMaxMessageBytes)
    throw DaemonError(K::Protocol, "the payload of job " + job + " is " + std::to_string(payload.size()) +
                                       " bytes, over the limit of " + std::to_string(ipc::kMaxMessageBytes) +
                                       "; nothing was sent");
  std::vector<std::uint64_t> sizes;
  for (const auto& r : resources) {
    if (r.size() > ipc::kMaxResourceBytes)
      throw DaemonError(K::Protocol, "a resource of job " + job + " is " + std::to_string(r.size()) +
                                         " bytes, over the limit of " + std::to_string(ipc::kMaxResourceBytes) +
                                         "; nothing was sent");
    sizes.push_back(r.size());
  }
  for (;;) {
    // Encoded before connecting, so a request over the limit connects to nothing and starts
    // nothing; connect() does not change the request number.
    const std::uint64_t request = request_ + 1;
    const std::vector<std::uint8_t> frame = submit(request, job, o_.roots, payload, sizes, bool(o_.note));
    if (frame.size() - ipc::kHeaderSize > ipc::kMaxMessageBytes)
      throw DaemonError(K::Protocol, "the request for job " + job + " is " + std::to_string(frame.size() - ipc::kHeaderSize) +
                                         " bytes, over the limit of " + std::to_string(ipc::kMaxMessageBytes) +
                                         "; nothing was sent");
    connect();
    request_ = request;
    bool lost = false, running = false;
    try {
      try {
        send(frame, o_.stall_timeout);
        for (const auto& r : resources) {
          const auto h = ipc::encode_header(ipc::FrameType::Resource, std::uint32_t(r.size()));
          send(h, o_.stall_timeout);
          send(r, o_.stall_timeout);
        }
      } catch (const Stalled&) {
        close();
        report("sending job " + job + " to palladiond at " + socket_.string() + " stopped making progress for " +
               secs(o_.stall_timeout) + " s; nothing was killed");
        throw DaemonError(K::OutcomeUnknown, "sending job " + job + " to palladiond at " + socket_.string() +
                                                 " (build " + build_id_ + ") stopped making progress for " +
                                                 secs(o_.stall_timeout) +
                                                 " s: the daemon is not reading. Whether the job ran is unknown; it "
                                                 "is not sent again, and nothing was killed. If the daemon is hung, "
                                                 "an explicit stop recovers it: `palladion daemon stop`");
      } catch (const Broken&) {
        std::string why;
        if (!drained_without_started(request, why)) {
          close();
          report("a write to palladiond at " + socket_.string() + " failed while job " + job + " was being sent, and " +
                 why);
          throw DaemonError(K::OutcomeUnknown, "a write to palladiond at " + socket_.string() + " failed while job " +
                                                   job + " was being sent, and " + why +
                                                   "; whether it ran is unknown, and it is not sent again");
        }
        throw Lost{};
      }
      return await(job, request);
    } catch (const Lost&) {
      lost = true;
    } catch (const LostRunning&) {
      running = true;
    } catch (const Broken&) {
      close();
      throw DaemonError(K::OutcomeUnknown, "the connection to palladiond failed while job " + job +
                                               " was in flight (not the daemon's end of stream); whether it ran is "
                                               "unknown, and it is not sent again");
    } catch (const DaemonError& e) {
      if (e.kind == K::Protocol) {
        close();
        throw DaemonError(K::OutcomeUnknown, std::string("palladiond broke the protocol while job ") + job +
                                                 " was in flight (" + e.what() +
                                                 "); whether it ran is unknown, and it is not sent again");
      }
      throw;
    }
    const int dead = pid_;
    close();
    if (job == "shutdown") {  // the daemon is down, as asked; nothing is started
      report("palladiond pid " + std::to_string(dead) + " went away while job shutdown was " +
             (running ? "running" : "queued") + ": it is down, as asked");
      return {};
    }
    if (lost && !running) {
      if (++lost_queued > 3)
        throw DaemonError("the daemon at " + socket_.string() + " went away " + std::to_string(lost_queued) +
                          " times before job " + job + " started; see " + log_path().string());
      report("palladiond pid " + std::to_string(dead) + " went away while job " + job +
             " was queued; it never started, so sending it again");
      continue;
    }
    died_running.push_back(dead);
    const std::string gone = lost_the_gpu();
    const bool replayable = std::find(replayable_.begin(), replayable_.end(), job) != replayable_.end();
    if (died_running.size() == 1 && o_.replay && replayable) {
      report("palladiond pid " + std::to_string(dead) + " went away while running job " + job +
             ", which may have executed; the job is replayable, so running it again" + gone);
      continue;
    }
    connect();  // the daemon others need; its start is reported
    const std::string why = died_running.size() > 1 ? "it was the replay of a run that palladiond pid " +
                                                          std::to_string(died_running[0]) + " went away running"
                            : !o_.replay ? "this client does not replay jobs"
                                         : "the job is not replayable";
    throw DaemonError(K::DaemonDied, "palladiond pid " + std::to_string(dead) + " went away while running job " +
                                         job + gone + "; not run again: " + why + "; see " + log_path().string());
  }
}

Reply Client::await(const std::string& job, std::uint64_t request) {
  bool started = false;
  auto call = [&](const auto& f, const auto&... x) {
    if (!f) return;
    try {
      f(x...);
    } catch (...) {
      close();  // withdraws a queued job; a started one runs on unanswered
      throw;
    }
  };
  auto tell = [&](const char* what, std::uint64_t ahead) { call(o_.progress, what, ahead); };
  try {
    for (;;) {
      std::vector<std::uint8_t> body;
      try {
        body = recv_frame(std::nullopt, 1, 0, 0);  // no deadline: unbounded until a frame begins
      } catch (const Stalled&) {
        const int pid = pid_;
        close();
        if (started) {
          report("job " + job + "'s answer from palladiond pid " + std::to_string(pid) +
                 " began and then stopped; the job is over, so nothing was killed");
          throw DaemonError(K::AnswerStalled, "job " + job + "'s answer began and then stopped making progress for " +
                                                  secs(o_.stall_timeout) + " s; nothing was killed");
        }
        throw DaemonError(K::OutcomeUnknown, "a message from palladiond pid " + std::to_string(pid) + " at " +
                                                 socket_.string() + " began and then stopped before job " + job +
                                                 " started; whether it ran is unknown, it is not sent again, and "
                                                 "nothing was killed");
      }
      std::string error;
      const wire::Message* m = ipc::verify_message(body, error);
      if (!m) throw DaemonError(K::Protocol, error);
      // Queued and Started come only before the job's Started; after it only its Notes, where asked for, and its Result.
      if (const auto* q = m->body_as_Queued(); !started && q && q->request() == request) {
        tell("queued", q->ahead());
        continue;
      }
      if (const auto* s = m->body_as_Started(); !started && s && s->request() == request) {
        started = true;
        tell("started", 0);
        continue;
      }
      if (const auto* n = m->body_as_Note(); n && started && o_.note && n->request() == request) {
        call(o_.note, n->text() ? n->text()->str() : std::string());
        continue;
      }
      if (const auto* r = m->body_as_Result(); r && r->request() == request) {
        Reply reply;
        if (r->payload()) reply.payload.assign(r->payload()->begin(), r->payload()->end());
        std::vector<std::uint64_t> sizes;
        if (r->resources())
          for (std::uint64_t s : *r->resources()) sizes.push_back(s);
        const wire::JobStatus status = r->status();
        const std::string message = r->message() ? r->message()->str() : "";
        try {
          for (std::uint64_t s : sizes) reply.resources.push_back(recv_frame(std::nullopt, 2, s, o_.stall_timeout));
        } catch (const Stalled&) {
          const int pid = pid_;
          close();
          report("job " + job + "'s answer from palladiond pid " + std::to_string(pid) +
                 " began and then stopped; the job is over, so nothing was killed");
          throw DaemonError(K::AnswerStalled, "job " + job + "'s answer began and then stopped; nothing was killed");
        }
        if (status != wire::JobStatus::Ok)
          throw DaemonError(K::JobFailed, "job " + job + ": " + status_name(status) + ": " + message);
        return reply;
      }
      if (const auto* e = m->body_as_ProtocolError())
        throw DaemonError(K::Protocol, "the daemon refused request " + std::to_string(request) + ": " +
                                           (e->message() ? e->message()->str() : ""));
      // A job that calls its client (Y8's session) is never submitted by this client, which
      // answers no calls: the connection is closed (by the caller, on this error), which ends
      // that session in the daemon. Were it ever to submit one, Y8's deadline rule applies:
      // a deadline runs only while the daemon holds the turn; this client sets none.
      if (const auto* c = m->body_as_Call(); c && c->request() == request)
        throw DaemonError(K::Protocol, "job " + job + " called its client (call " + std::to_string(c->call()) +
                                           "), and the native client answers no calls");
      throw DaemonError(K::Protocol, "an unexpected " + body_name(*m) + " message while waiting for request " +
                                         std::to_string(request) + (started ? ", after its Started" : ""));
    }
  } catch (const Lost&) {
    if (started) throw LostRunning{};
    throw;
  }
}

// ------------------------------------------------------------------ stop

void Client::stop(double wait) {
  // Before anything is sent: the budget must be a span the clock can add.
  if (!std::isfinite(wait) || wait < 0 || wait > 1e9)
    throw DaemonError("the stop's wait is " + secs(wait) +
                      " s; it must be a finite number of seconds from 0 to 1e9. Nothing was sent");
  close();
  check_runtime_dir(false);
  const auto end = after(wait);
  int fd = -1;
  try {
    fd = try_connect(wait);
  } catch (const DaemonError& e) {
    report(std::string(e.what()) + "; nothing was killed");
    throw DaemonError(std::string(e.what()) + "; nothing was killed");
  }
  if (fd < 0) {
    report("no palladiond listens at " + socket_.string() + ": nothing to stop");
    return;
  }
  fd_ = fd;
  struct Closer {
    Client* c;
    ~Closer() { c->close(); }
  } closer{this};
  int pid = 0;
  uid_t uid = 0;
  if (!peer(fd, pid, uid) || pid <= 0 || uid != getuid()) {
    report("cannot tell which process of this user listens at " + socket_.string() + "; nothing was killed");
    throw DaemonError("cannot tell which process of this user listens at " + socket_.string() + "; nothing was killed");
  }
  // Pipelined: a hung loop reads neither, and the wait below still ends.
  std::vector<std::uint8_t> both = hello(build_id_, "palladion pid " + std::to_string(getpid()) + " (stop)");
  const std::vector<std::uint8_t> s = submit(1, "shutdown", Roots{}, {}, {}, false);
  both.insert(both.end(), s.begin(), s.end());
  try {
    send(both, std::max(0.001, std::chrono::duration<double>(end - Clock::now()).count()));
  } catch (...) {
    // timed out, or the peer is gone: what it sent and its end of stream are read below
  }
  // The daemon's answers until `end`: true at its drained end of stream. A refusal, a Welcome
  // this client may not use (another build or protocol, a pid that is not the peer's), or a
  // ProtocolError raises, and nothing is killed.
  auto answers = [&](Clock::time_point until) -> bool {
    for (;;) {
      std::vector<std::uint8_t> body;
      try {
        body = recv_frame(until, 1, 0, 0);
      } catch (const Lost&) {
        return true;
      } catch (const Timeout&) {
        return false;
      } catch (const Broken&) {
        throw DaemonError("the connection to palladiond pid " + std::to_string(pid) + " at " + socket_.string() +
                          " failed while stopping it; nothing was killed");
      } catch (const DaemonError& e) {
        throw DaemonError("the connection to palladiond pid " + std::to_string(pid) + " at " + socket_.string() +
                          " failed while stopping it (" + e.what() + "); nothing was killed");
      }
      std::string error;
      const wire::Message* m = ipc::verify_message(body, error);
      if (!m)
        throw DaemonError("palladiond pid " + std::to_string(pid) + " answered the stop with " + error +
                          "; nothing was killed");
      if (const auto* r = m->body_as_Refused()) {
        const std::string b = r->build_id() ? r->build_id()->str() : "";
        report("palladiond pid " + std::to_string(pid) + " at " + socket_.string() + " is build " + b +
               " and refused this client; nothing was killed");
        throw DaemonError(K::BuildMismatch, "palladiond at " + socket_.string() + " is build " + b +
                                                ", not this client's " + build_id_ + "; it was not stopped");
      }
      if (const auto* w = m->body_as_Welcome())
        if (auto fault = welcome_fault(*w, pid, socket_, build_id_)) {
          report(std::string(fault->what()) + "; it was not stopped, and nothing was killed");
          throw DaemonError(fault->kind, std::string(fault->what()) + "; it was not stopped, and nothing was killed");
        }
      if (const auto* e = m->body_as_ProtocolError())
        throw DaemonError("palladiond pid " + std::to_string(pid) + " at " + socket_.string() + " refused the stop: " +
                          (e->message() ? e->message()->str() : "") + "; nothing was killed");
    }
  };
  if (answers(end)) {
    report("stopped palladiond pid " + std::to_string(pid) + " at " + socket_.string());
    return;
  }
  // The budget is spent with the connection open: take what is waiting without blocking, up
  // to a bound, so a peer that never stops sending cannot hold the stop.
  constexpr std::size_t kDrainCap = 64 << 10;  // a true reply to stop is under 1 KiB
  if (stop_expired_) stop_expired_();
  bool ended = false, broken = false, more = false;
  for (std::size_t taken = 0;;) {
    if (taken >= kDrainCap) {
      more = true;
      break;
    }
    std::uint8_t buf[1 << 16];
    const ssize_t n = ::recv(fd_, buf, std::min(sizeof buf, kDrainCap - taken), MSG_DONTWAIT);
    if (n > 0) {
      rbuf_.insert(rbuf_.end(), buf, buf + n);
      taken += std::size_t(n);
      continue;
    }
    if (n == 0) ended = true;
    else if (errno == EINTR) continue;
    else if (errno == ECONNRESET) ended = true;
    else if (errno != EAGAIN && errno != EWOULDBLOCK) broken = true;
    break;
  }
  // What is complete in the buffer is answered as above (a refusal raises); `until` has passed,
  // so nothing more is read.
  if (answers(Clock::now())) ended = true;
  if (more) {
    report("palladiond pid " + std::to_string(pid) + " at " + socket_.string() +
           " was still sending when the stop's budget ran out: its response is indeterminate; nothing was killed");
    throw DaemonError("palladiond at " + socket_.string() +
                      " was still sending when the stop's budget ran out; nothing was killed");
  }
  if (buffered() > 0) {
    report("palladiond pid " + std::to_string(pid) + " at " + socket_.string() + " left an incomplete reply to the stop (" +
           std::to_string(buffered()) + " bytes): its response is indeterminate; nothing was killed");
    throw DaemonError("the reply of palladiond at " + socket_.string() + " to the stop is incomplete; nothing was killed");
  }
  if (ended) {
    report("stopped palladiond pid " + std::to_string(pid) + " at " + socket_.string());
    return;
  }
  if (broken) {
    report("the connection to palladiond pid " + std::to_string(pid) + " at " + socket_.string() +
           " failed as the stop expired: its peer is no longer attested; nothing was killed");
    throw DaemonError("cannot attest the process at " + socket_.string() + " to stop it; nothing was killed");
  }
  ::kill(pid, SIGKILL);
  report("killed palladiond pid " + std::to_string(pid) + " at " + socket_.string() + ": it did not stop within " +
         secs(wait) + " s (stop)");
  try {
    for (;;) recv_frame(after(30), 1, 0, 0);  // until the connection closes
  } catch (const Timeout&) {
    throw DaemonError("palladiond pid " + std::to_string(pid) + " still holds the connection 30 s after SIGKILL");
  } catch (...) {
  }
}

}  // namespace palladion::daemon::cli
