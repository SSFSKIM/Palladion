#include "palladion/daemon/core/build_id.h"

#include <blake3.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace palladion::daemon {
namespace {

BuildId hash_fd(int fd, const std::string& what) {
  blake3_hasher hasher;
  blake3_hasher_init(&hasher);
  std::vector<std::uint8_t> buf(1 << 20);
  for (;;) {
    const ssize_t n = ::read(fd, buf.data(), buf.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) {
      const int e = errno;
      ::close(fd);
      throw std::runtime_error("reading " + what + ": " + std::strerror(e));
    }
    if (n == 0) break;
    blake3_hasher_update(&hasher, buf.data(), static_cast<std::size_t>(n));
  }
  ::close(fd);
  BuildId id;
  blake3_hasher_finalize(&hasher, id.data(), id.size());
  return id;
}

BuildId hash_path(const std::string& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) throw std::runtime_error("opening " + path + ": " + std::strerror(errno));
  return hash_fd(fd, path);
}

}  // namespace

BuildId build_id_of_file(const std::filesystem::path& path) { return hash_path(path.native()); }

BuildId build_id_of_self() {
#if defined(__linux__)
  return hash_path("/proc/self/exe");
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) throw std::runtime_error("_NSGetExecutablePath failed");
  path.resize(std::strlen(path.c_str()));
  return hash_path(path);
#else
#error "palladiond builds on Linux and macOS only (root I6)"
#endif
}

std::string to_hex(std::span<const std::uint8_t> bytes) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string s;
  s.reserve(bytes.size() * 2);
  for (std::uint8_t b : bytes) {
    s.push_back(kDigits[b >> 4]);
    s.push_back(kDigits[b & 15]);
  }
  return s;
}

}  // namespace palladion::daemon
