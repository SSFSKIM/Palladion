// Unix-domain stream sockets for palladiond (owner K3).
#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace palladion::daemon::ipc {

// sockaddr_un's path limit, less the terminating NUL (macOS has the smaller one).
inline constexpr std::size_t kMaxSocketPath = 103;

// A listening socket bound at `path`, non-blocking and close-on-exec; -1 with `error`
// set when the path is too long, taken, or cannot be bound.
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
