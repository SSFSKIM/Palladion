#include "shells.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <optional>

namespace palladion::shaderc {
namespace {

namespace fs = std::filesystem;
/// A shell nobody asked for in as long goes, as one more is written: it is of an engine that has since changed.
constexpr auto kKept = std::chrono::hours(24 * 14);

std::uint64_t hash(std::string_view s, std::uint64_t h = 0xcbf29ce484222325ull) {
  for (const char c : s) h = (h ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
  return h;
}

/// What a file holds: the size and the hash of what follows; the size of what it is known by, and that, as two texts may have one name; the
/// words. One whose writer was ended half way is none.
struct Head {
  std::uint64_t bytes, hash, known;
};
std::string packed(std::string_view known, const std::vector<std::uint32_t>& words) {
  std::string body(known);
  body.append(reinterpret_cast<const char*>(words.data()), words.size() * 4);
  const Head h{body.size(), hash(body), known.size()};
  return std::string(reinterpret_cast<const char*>(&h), sizeof h) + body;
}
std::vector<std::uint32_t> held(int fd, std::string_view known) {
  struct stat s{};
  if (::fstat(fd, &s) || std::size_t(s.st_size) < sizeof(Head) + known.size()) return {};
  std::string all(std::size_t(s.st_size), '\0');
  for (std::size_t at = 0; at < all.size();) {
    const ssize_t n = ::pread(fd, all.data() + at, all.size() - at, off_t(at));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return {};
    at += std::size_t(n);
  }
  Head h;
  std::memcpy(&h, all.data(), sizeof h);
  const std::string_view body = std::string_view(all).substr(sizeof h);
  if (h.bytes != body.size() || h.known != known.size() || body.substr(0, known.size()) != known || (body.size() - known.size()) % 4 || h.hash != hash(body)) return {};
  std::vector<std::uint32_t> words((body.size() - known.size()) / 4);
  std::memcpy(words.data(), body.data() + known.size(), words.size() * 4);
  return words;
}
bool locked(int fd, int how) {
  while (::flock(fd, how))
    if (errno != EINTR) return false;
  return true;
}

}  // namespace

std::string Shells::folder() {
  const auto set = [](const char* name) {
    const char* v = std::getenv(name);
    return v && *v ? v : nullptr;
  };
  fs::path dir;
  if (const char* cache = set("XDG_CACHE_HOME")) dir = cache;
  else if (const char* home = set("HOME")) dir = fs::path(home) / ".cache";
  else return {};
  return (dir / "palladion/shells").string();
}

std::string Shells::path_of(std::string_view known) const {
  char name[32];
  std::snprintf(name, sizeof name, "/%016llx", static_cast<unsigned long long>(hash(known)));
  return folder_ + name;
}

bool Shells::has(std::string_view text) const { return folder_.empty() || ::access(path_of(made_by_ + '\n' + std::string(text)).c_str(), F_OK) == 0; }

std::vector<std::uint32_t> Shells::get(std::string_view text, const std::function<std::vector<std::uint32_t>()>& make) const {
  std::error_code ec;
  if (!folder_.empty()) fs::create_directories(folder_, ec);
  if (folder_.empty() || ec) return make();
  const std::string known = made_by_ + '\n' + std::string(text);
  const int fd = ::open(path_of(known).c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (fd < 0) return make();
  std::vector<std::uint32_t> words;
  if (locked(fd, LOCK_SH)) words = held(fd, known);
  if (words.empty()) {
    const bool own = locked(fd, LOCK_EX);
    if (own) words = held(fd, known);  // made meanwhile
    if (words.empty()) {
      words = make();
      if (own && !words.empty()) {
        const std::string all = packed(known, words);
        std::size_t at = 0;
        if (!::ftruncate(fd, 0))
          for (ssize_t n; at < all.size() && ((n = ::pwrite(fd, all.data() + at, all.size() - at, off_t(at))) > 0 || (n < 0 && errno == EINTR));) at += n > 0 ? std::size_t(n) : 0;
        let_go_of_old();
      }
    }
  }
  ::futimens(fd, nullptr);  // when it was last asked for
  ::close(fd);              // and its lock with it
  return words;
}

void Shells::let_go_of_old() const {
  std::error_code ec;
  for (fs::directory_iterator it(folder_, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code gone;
    if (const auto used = it->last_write_time(gone); !gone && fs::file_time_type::clock::now() - used > kKept) fs::remove(it->path(), gone);
  }
}

}  // namespace palladion::shaderc
