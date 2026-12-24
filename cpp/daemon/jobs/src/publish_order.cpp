#include "publish_order.h"

#include <algorithm>
#include <map>
#include <mutex>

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

}  // namespace palladion::daemon::jobs
