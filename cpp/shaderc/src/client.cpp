#include "palladion/shaderc/client.h"

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <system_error>
#include <vector>

#include "cache_file.h"
#include "modules.h"

extern char** environ;

namespace palladion::shaderc {
namespace {

std::string beside_this() {
  char self[4096];
#ifdef __APPLE__
  std::uint32_t n = sizeof self;
  if (::_NSGetExecutablePath(self, &n) != 0) return {};
#else
  const ssize_t n = ::readlink("/proc/self/exe", self, sizeof self - 1);
  if (n <= 0) return {};
  self[n] = 0;
#endif
  return (std::filesystem::path(self).parent_path() / "pld-shaderc").string();
}

std::string found() {
  if (const char* s = std::getenv("PALLADION_SHADERC")) return s;
  std::error_code none;
  if (const std::string p = beside_this(); !p.empty() && std::filesystem::exists(p, none)) return p;
  return PLD_SHADERC;
}

/// Which file lies there: a build puts another in its place, of another time.
std::string which(const std::string& path) {
  std::error_code no;
  const auto when = std::filesystem::last_write_time(path, no);
  if (no) return {};
  const auto bytes = std::filesystem::file_size(path, no);
  return no ? std::string() : std::to_string(static_cast<long long>(when.time_since_epoch().count())) + " " + std::to_string(bytes);
}

std::unique_ptr<wire::ReplyT> read_reply(const char* bytes, std::size_t n) {
  flatbuffers::Verifier v(reinterpret_cast<const std::uint8_t*>(bytes), n);
  if (!v.VerifyBuffer<wire::Reply>(nullptr)) return nullptr;
  return std::unique_ptr<wire::ReplyT>(flatbuffers::GetRoot<wire::Reply>(bytes)->UnPack());
}

constexpr std::string_view kAsksVersion = "version";  // no request's bytes: a flatbuffer is longer

}  // namespace

std::string_view published_module() { return modules()[0].text; }
const std::array<unsigned char, 32>& generator() { return kGenerator; }

/// One process and what waits on it. The thread that reads holds it alive until the process has gone.
struct Client::Link {
  pid_t pid = -1;
  int fd = -1;
  std::mutex m;
  std::mutex writing;
  std::condition_variable cv;
  bool ended = false;                                  // guarded by m, as all below
  std::string ready;                                   // message 0
  std::map<std::uint32_t, std::optional<std::string>> replies;  // by the id asked
  std::uint32_t next = 1;

  bool send(std::uint32_t id, std::string_view body) {
    const std::uint32_t head[2] = {std::uint32_t(body.size()), id};
    std::string all(reinterpret_cast<const char*>(head), sizeof head);
    all += body;
    const std::lock_guard lock(writing);
    for (std::size_t k = 0; k < all.size();) {
#ifdef __APPLE__
      const ssize_t n = ::send(fd, all.data() + k, all.size() - k, 0);  // SO_NOSIGPIPE
#else
      const ssize_t n = ::send(fd, all.data() + k, all.size() - k, MSG_NOSIGNAL);
#endif
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      k += std::size_t(n);
    }
    return true;
  }

  void read() {
    std::string in;
    char some[1 << 16];
    for (;;) {
      const ssize_t n = ::recv(fd, some, sizeof some, 0);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) break;
      in.append(some, std::size_t(n));
      std::size_t at = 0;
      while (in.size() - at >= 8) {
        std::uint32_t head[2];
        std::memcpy(head, in.data() + at, 8);
        if (in.size() - at - 8 < head[0]) break;
        const std::lock_guard lock(m);
        std::string body = in.substr(at + 8, head[0]);
        if (head[1] == 0) ready = std::move(body);
        else if (const auto w = replies.find(head[1]); w != replies.end()) w->second = std::move(body);
        at += 8 + head[0];
        cv.notify_all();
      }
      in.erase(0, at);
    }
    {
      const std::lock_guard lock(m);
      ended = true;
      cv.notify_all();
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  }
  ~Link() {  // once nobody can write to it any more
    if (fd >= 0) ::close(fd);
  }
};

Client::Client(std::string program) : program_(program.empty() ? found() : std::move(program)) {}

Client::~Client() {
  const std::lock_guard lock(m_);
  if (link_) ::shutdown(link_->fd, SHUT_RDWR);  // it ends, and with it the thread that reads
}

Client& Client::shared() {
  static Client* const one = new Client;  // never destroyed: a build may be running when the process ends
  return *one;
}

std::shared_ptr<Client::Link> Client::link() {
  std::unique_lock own(m_);
  if (link_) {
    const std::lock_guard lock(link_->m);
    if (!link_->ended) return link_;
  }
  int fd[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM, 0, fd)) throw std::runtime_error(std::string("the shader compiler is not reached: ") + std::strerror(errno));
  for (const int f : fd) ::fcntl(f, F_SETFD, FD_CLOEXEC);
#ifdef __APPLE__
  const int on = 1;
  ::setsockopt(fd[0], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
  posix_spawn_file_actions_t actions;
  ::posix_spawn_file_actions_init(&actions);
  ::posix_spawn_file_actions_adddup2(&actions, fd[1], 0);
  posix_spawnattr_t attributes;
  ::posix_spawnattr_init(&attributes);
  sigset_t none;
  sigemptyset(&none);  // a macro on macOS
  ::posix_spawnattr_setsigmask(&attributes, &none);  // palladiond's threads may hold signals back
  ::posix_spawnattr_setpgroup(&attributes, 0);       // a terminal's interrupt is palladiond's to answer
  ::posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETPGROUP);
  std::string socket = "0";
  char* argv[] = {program_.data(), socket.data(), nullptr};
  pid_t pid = -1;
  std::vector<char*> with;
  for (char** e = environ; *e; ++e) with.push_back(*e);
#ifdef __linux__
  // It holds the compiler and forks itself several times for each shader: in large pages, a fork copies a table a hundredth the size.
  std::string pages = "GLIBC_TUNABLES=glibc.malloc.hugetlb=1";
  if (!std::getenv("GLIBC_TUNABLES")) with.push_back(pages.data());
#endif
  with.push_back(nullptr);
  const int failed = ::posix_spawn(&pid, program_.c_str(), &actions, &attributes, argv, with.data());
  ::posix_spawnattr_destroy(&attributes);
  ::posix_spawn_file_actions_destroy(&actions);
  ::close(fd[1]);
  if (failed) {
    ::close(fd[0]);
    throw std::runtime_error("the shader compiler " + program_ + " does not start: " + std::strerror(failed));
  }
  auto l = std::make_shared<Link>();
  l->pid = pid;
  l->fd = fd[0];
  std::thread([l] { l->read(); }).detach();
  std::unique_lock lock(l->m);
  l->cv.wait_for(lock, std::chrono::minutes(2), [&] { return l->ended || !l->ready.empty(); });
  if (l->ready.empty()) {
    if (!l->ended) ::kill(pid, SIGKILL);  // it does not read its socket yet; not waited for, so the id is still its own
    ::shutdown(l->fd, SHUT_RDWR);
    throw std::runtime_error("the shader compiler " + program_ + " ended before it was ready; its reason is in the daemon's log");
  }
  if (l->ready.size() < kGenerator.size() || std::memcmp(l->ready.data(), kGenerator.data(), kGenerator.size()) != 0) {
    ::shutdown(l->fd, SHUT_RDWR);
    throw std::runtime_error("the shader compiler " + program_ + " is of another build than this daemon: build both (cmake --build)");
  }
  version_ = l->ready.substr(kGenerator.size());
  if (const std::string path = kept(kAsksVersion); !path.empty()) gpu::detail::writeCacheFile(path, {version_.begin(), version_.end()});
  link_ = l;
  return l;
}

void Client::keep_in(std::string folder) {
  std::ifstream f(program_, std::ios::binary);
  const std::vector<char> bytes{std::istreambuf_iterator<char>(f), {}};
  program_was_ = which(program_);
  if (bytes.empty() || program_was_.empty()) return;  // whoever asks hears of it
  program_is_ = gpu::detail::digestOf(bytes);
  folder_ = std::move(folder);
}

std::string Client::kept(std::string_view request) const {
  if (folder_.empty() || which(program_) != program_was_) return {};
  const std::span code(reinterpret_cast<const std::uint8_t*>(request.data()), request.size());
  // By the compiler, and by what this process takes for its generator: link() checks that the two are of one build, and a kept answer passes it by.
  return folder_ + "/" + gpu::detail::cacheNameOf(code, std::string(program_is_.begin(), program_is_.end()) + std::string(kGenerator.begin(), kGenerator.end())) + ".answer";
}

std::unique_ptr<wire::ReplyT> Client::ask(const wire::RequestT& request) {
  flatbuffers::FlatBufferBuilder b;
  b.Finish(wire::Request::Pack(b, &request));
  const std::string_view body(reinterpret_cast<const char*>(b.GetBufferPointer()), b.GetSize());
  const std::string path = kept(body);
  if (path.empty()) return asked(body);
  if (const std::vector<char> had = gpu::detail::readCacheFile(path); !had.empty())
    if (auto r = read_reply(had.data(), had.size())) {
      std::error_code no;  // so that what is used stays longest
      std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now(), no);
      return r;
    }
  auto r = asked(body);
  if (r->ended == wire::Ended::Well && kept(body) == path) {
    flatbuffers::FlatBufferBuilder out;
    out.Finish(wire::Reply::Pack(out, r.get()));
    const char* const at = reinterpret_cast<const char*>(out.GetBufferPointer());
    gpu::detail::writeCacheFile(path, std::vector<char>(at, at + out.GetSize()));
  }
  return r;
}

std::unique_ptr<wire::ReplyT> Client::asked(std::string_view body) {
  // Twice: the first may have met a compiler that was just ending for want of work.
  for (int tries = 0; tries < 2; ++tries) {
    const auto l = link();
    std::uint32_t id;
    {
      const std::lock_guard lock(l->m);
      id = l->next++;
      l->replies.emplace(id, std::nullopt);
    }
    const bool sent = l->send(id, body);
    std::unique_lock lock(l->m);
    if (!sent) l->ended = true;  // the next try is another process's
    if (sent) l->cv.wait(lock, [&] { return l->ended || l->replies[id]; });
    const std::optional<std::string> reply = std::move(l->replies[id]);
    l->replies.erase(id);
    if (!reply) continue;
    auto r = read_reply(reply->data(), reply->size());
    if (!r) throw std::runtime_error("the shader compiler's answer is no Reply");
    return r;
  }
  throw std::runtime_error("the shader compiler " + program_ + " ended twice before it answered; its reason is in the daemon's log");
}

std::string Client::version() {
  {
    const std::lock_guard lock(m_);
    if (!version_.empty()) return version_;
  }
  if (const std::string path = kept(kAsksVersion); !path.empty())
    if (const std::vector<char> had = gpu::detail::readCacheFile(path); !had.empty()) {
      const std::lock_guard lock(m_);
      return version_ = std::string(had.begin(), had.end());
    }
  link();
  const std::lock_guard lock(m_);
  return version_;
}

int Client::process() const {
  const std::lock_guard lock(m_);
  if (!link_) return -1;
  const std::lock_guard inner(link_->m);
  return link_->ended ? -1 : int(link_->pid);
}

}  // namespace palladion::shaderc
