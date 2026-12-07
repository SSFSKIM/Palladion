#include "palladion/daemon/ipc/socket.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace palladion::daemon::ipc {
namespace {

bool make_address(const std::filesystem::path& path, sockaddr_un& addr, std::string& error) {
  const std::string& s = path.native();
  if (s.empty() || s.size() > kMaxSocketPath) {
    error = "socket path of " + std::to_string(s.size()) + " bytes (the limit is " +
            std::to_string(kMaxSocketPath) + "): " + s;
    return false;
  }
  std::memset(&addr, 0, sizeof addr);
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, s.data(), s.size());
  return true;
}

int stream_socket(std::string& error) {
  const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
  if (fd < 0) {
    error = std::string("socket: ") + std::strerror(errno);
    return -1;
  }
  ::fcntl(fd, F_SETFD, FD_CLOEXEC);
  return fd;
}

}  // namespace

void set_nonblocking(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK); }

int listen_unix(const std::filesystem::path& path, std::string& error) {
  sockaddr_un addr;
  if (!make_address(path, addr, error)) return -1;
  // Anyone who can connect can run jobs with this user's files: the directory must be
  // this user's own and closed to everyone else (contract Y8), whoever started us.
  const std::filesystem::path dir = path.parent_path().empty() ? "." : path.parent_path();
  struct stat st{};
  if (::stat(dir.c_str(), &st) != 0) {
    error = "stat " + dir.native() + ": " + std::strerror(errno);
    return -1;
  }
  if (st.st_uid != ::getuid() || (st.st_mode & 077) != 0) {
    char mode[8];
    std::snprintf(mode, sizeof mode, "%o", static_cast<unsigned>(st.st_mode & 0777));
    error = "the socket's directory " + dir.native() + " belongs to uid " + std::to_string(st.st_uid) +
            " with mode " + mode + "; it must be this user's (uid " + std::to_string(::getuid()) +
            ") with mode 700, since anyone who can reach the socket can run jobs as this user";
    return -1;
  }
  const int fd = stream_socket(error);
  if (fd < 0) return -1;
  if (::bind(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0 || ::listen(fd, 64) != 0) {
    error = "bind " + path.native() + ": " + std::strerror(errno);
    ::close(fd);
    return -1;
  }
  set_nonblocking(fd);
  return fd;
}

int connect_unix(const std::filesystem::path& path, std::string& error) {
  sockaddr_un addr;
  if (!make_address(path, addr, error)) return -1;
  const int fd = stream_socket(error);
  if (fd < 0) return -1;
  if (::connect(fd, reinterpret_cast<const sockaddr*>(&addr), sizeof addr) != 0) {
    error = "connect " + path.native() + ": " + std::strerror(errno);
    ::close(fd);
    return -1;
  }
  return fd;
}

bool write_all(int fd, std::span<const std::uint8_t> bytes) {
  while (!bytes.empty()) {
    const ssize_t n = ::write(fd, bytes.data(), bytes.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    bytes = bytes.subspan(static_cast<std::size_t>(n));
  }
  return true;
}

bool read_exact(int fd, std::span<std::uint8_t> bytes, std::chrono::milliseconds timeout) {
  const auto end = std::chrono::steady_clock::now() + timeout;
  while (!bytes.empty()) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - std::chrono::steady_clock::now());
    if (left.count() <= 0) return false;
    pollfd p{fd, POLLIN, 0};
    const int r = ::poll(&p, 1, static_cast<int>(left.count()));
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) return false;
    const ssize_t n = ::read(fd, bytes.data(), bytes.size());
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (n <= 0) return false;
    bytes = bytes.subspan(static_cast<std::size_t>(n));
  }
  return true;
}

}  // namespace palladion::daemon::ipc
