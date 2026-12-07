#include "palladion/daemon/core/build_id.h"

#include <blake3.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <thread>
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

std::uint64_t ns(const struct timespec& t) {
  return static_cast<std::uint64_t>(t.tv_sec) * 1000000000u + static_cast<std::uint64_t>(t.tv_nsec);
}

#if defined(__APPLE__)
std::uint64_t mtime_ns(const struct stat& st) { return ns(st.st_mtimespec); }
std::uint64_t ctime_ns(const struct stat& st) { return ns(st.st_ctimespec); }
#else
std::uint64_t mtime_ns(const struct stat& st) { return ns(st.st_mtim); }
std::uint64_t ctime_ns(const struct stat& st) { return ns(st.st_ctim); }
#endif

// Longer than the tick of any clock a file system stamps changes with (the kernels'
// coarse clocks tick every 1-10 ms; ext4, XFS, btrfs and APFS keep nanoseconds).
constexpr std::chrono::milliseconds kTimestampTick{50};

}  // namespace

BuildId build_id_of_file(const std::filesystem::path& path) {
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) throw io_error("opening " + path.native());
  const Fd guard{fd};
  return hash_fd(fd, path.native());
}

SelfImage self_image() {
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
  struct stat st{};
  if (::fstat(fd, &st) != 0) throw io_error("fstat " + path);
#if defined(__APPLE__)
  // The vnode this function's own code is mapped from is the running image.
  proc_regionwithpathinfo region{};
  const auto text = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&self_image));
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
  SelfImage image;
  image.id = hash_fd(fd, path);
  image.size = static_cast<std::uint64_t>(st.st_size);
  image.mtime_ns = mtime_ns(st);
  image.ctime_ns = ctime_ns(st);
  image.dev = static_cast<std::uint64_t>(st.st_dev);
  image.inode = static_cast<std::uint64_t>(st.st_ino);
  return image;
}

void write_build_id_sidecar(const std::filesystem::path& path) {
  // Read until a read that began a tick after the recorded ctime finds the file as the
  // previous read did: a change after it then gets a later ctime.
  SelfImage image = self_image();
  for (;;) {
    const auto now = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    const auto tick = static_cast<std::uint64_t>(std::chrono::nanoseconds(kTimestampTick).count());
    if (now < image.ctime_ns + tick) std::this_thread::sleep_for(std::chrono::nanoseconds(image.ctime_ns + tick - now));
    const SelfImage again = self_image();
    if (again.same_file_state(image) && again.id == image.id) break;
    image = again;
  }
  const std::filesystem::path tmp = path.native() + "." + std::to_string(::getpid()) + ".tmp";
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << to_hex(image.id) << ' ' << image.size << ' ' << image.mtime_ns << ' ' << image.ctime_ns << ' '
        << image.dev << ' ' << image.inode << '\n';
    out.close();
    if (!out) throw std::runtime_error("cannot write " + tmp.native());
  }
  std::filesystem::rename(tmp, path);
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
