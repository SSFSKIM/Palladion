#include "publish_order.h"

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <map>
#include <mutex>
#include <random>

namespace palladion::daemon::jobs {

bool publish_in_order(std::uint64_t arrival, const std::filesystem::path& path, const std::function<void()>& publish) {
  constexpr std::size_t kPaths = 1024;
  static std::mutex m;
  static std::map<std::filesystem::path, std::uint64_t> last;  // by path: the arrival of the request whose file it holds
  std::lock_guard lock(m);
  std::uint64_t& at = last[path.lexically_normal()];
  if (arrival < at) return false;
  publish();
  at = arrival;
  if (last.size() > kPaths) last.erase(std::ranges::min_element(last, {}, [](const auto& e) { return e.second; }));
  return true;
}

std::filesystem::path staging_path(const std::filesystem::path& out) {
  static std::atomic<std::uint64_t> counter{0};
  static const std::uint64_t salt = [] {
    std::random_device rd;
    return (std::uint64_t{rd()} << 32) ^ rd();
  }();
  char name[96];
  std::snprintf(name, sizeof name, ".pld-stage.%d.%llu.%016llx", static_cast<int>(::getpid()),
                static_cast<unsigned long long>(counter.fetch_add(1)), static_cast<unsigned long long>(salt));
  return out.parent_path() / name;
}

}  // namespace palladion::daemon::jobs
