#include "palladion/daemon/core/build_id.h"

#include <blake3.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

#if defined(__APPLE__)
#include <libproc.h>
#include <mach-o/dyld.h>
#endif

namespace palladion::daemon {
namespace {

std::runtime_error io_error(const std::string& what) {
  return std::runtime_error(what + ": " + std::strerror(errno));
}

BuildId hash_fd(int fd, const std::string& what) {
  blake3_hasher hasher;
  blake3_hasher_init(&hasher);
  std::vector<std::uint8_t> buf(1 << 20);
  for (;;) {
    const ssize_t n = ::read(fd, buf.data(), buf.size());
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) throw io_error("reading " + what);
    if (n == 0) break;
    blake3_hasher_update(&hasher, buf.data(), static_cast<std::size_t>(n));
  }
  BuildId id;
  blake3_hasher_finalize(&hasher, id.data(), id.size());
  return id;
}

struct Fd {
  int fd;
  ~Fd() { ::close(fd); }
};

}  // namespace

BuildId build_id_of_file(const std::filesystem::path& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) throw io_error("opening " + path.native());
  const Fd guard{fd};
  return hash_fd(fd, path.native());
}

BuildId build_id_of_self() {
#if defined(__linux__)
  const std::string path = "/proc/self/exe";
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) throw std::runtime_error("_NSGetExecutablePath failed");
  path.resize(std::strlen(path.c_str()));
#else
#error "palladiond builds on Linux and macOS only (root I6)"
#endif
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) throw io_error("opening " + path);
  const Fd guard{fd};
#if defined(__APPLE__)
  struct stat st{};
  if (::fstat(fd, &st) != 0) throw io_error("fstat " + path);
  // The vnode this function's own code is mapped from is the running image.
  proc_regionwithpathinfo region{};
  const auto text = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&build_id_of_self));
  if (::proc_pidinfo(::getpid(), PROC_PIDREGIONPATHINFO, text, &region, sizeof region) != sizeof region) {
    throw io_error("proc_pidinfo(PROC_PIDREGIONPATHINFO)");
  }
  const vinfo_stat& mapped = region.prp_vip.vip_vi.vi_stat;
  if (static_cast<std::uint64_t>(mapped.vst_dev) != static_cast<std::uint64_t>(st.st_dev) ||
      static_cast<std::uint64_t>(mapped.vst_ino) != static_cast<std::uint64_t>(st.st_ino)) {
    throw std::runtime_error(path + " is no longer the file this process runs (it was replaced after the process "
                                    "started); refusing to name the running code by its bytes");
  }
#endif
  return hash_fd(fd, path);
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
