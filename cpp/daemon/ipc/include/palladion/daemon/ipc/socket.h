// Unix-domain stream sockets for palladiond (owner K3).
#pragma once
#include <sys/un.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace palladion::daemon::ipc {

// The longest socket path in bytes: sockaddr_un's, less its terminating NUL (103 on
// macOS, 107 on Linux; python/palladion/client's MAX_SOCKET_PATH is the same).
inline constexpr std::size_t kMaxSocketPath = sizeof(sockaddr_un{}.sun_path) - 1;

// A listening socket bound at `path`, non-blocking and close-on-exec; -1 with `error`
// set when the path is too long, taken, or cannot be bound, or when its directory is
// not this user's own with no group or other permission (contract Y8).
int listen_unix(const std::filesystem::path& path, std::string& error);

// A blocking connection to `path`, close-on-exec; -1 with `error` set.
int connect_unix(const std::filesystem::path& path, std::string& error);

void set_nonblocking(int fd);

// Blocking I/O for simple clients (tests): the whole span or false.
bool write_all(int fd, std::span<const std::uint8_t> bytes);
// Reads exactly `bytes.size()` bytes, waiting at most `timeout` overall; false on
// end of stream, error or timeout.
bool read_exact(int fd, std::span<std::uint8_t> bytes, std::chrono::milliseconds timeout);

}  // namespace palladion::daemon::ipc
