// Counts driver allocations by standing in front of the Vulkan loader's
// exported entry points. Both renderers call these two by name; the program's
// own definition is bound first and forwards to the loader's.
#include "resources.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <map>
#include <mutex>
#include <vector>

#ifdef __linux__
#include <dirent.h>
#include <dlfcn.h>
#include <vulkan/vulkan.h>
#endif

namespace palladion::render::source::rate {
namespace {
std::atomic<std::uint64_t> allocations, frees, bytes;
#ifdef __linux__
// Measurement only: with DRIVER_LOG=file every allocation and free, "ns bytes type" (a free's bytes negative), written as the process ends.
struct Log {
  struct Line { std::int64_t ns, bytes; std::uint32_t type; };
  std::mutex m;
  std::vector<Line> lines;
  std::map<VkDeviceMemory, Line> live;
  const char* path = std::getenv("DRIVER_LOG");
  static std::int64_t now() { return std::chrono::steady_clock::now().time_since_epoch().count(); }
  void made(VkDeviceMemory h, std::uint64_t n, std::uint32_t type) {
    if (!path) return;
    std::lock_guard l(m);
    lines.push_back({now(), std::int64_t(n), type}), live[h] = lines.back();
  }
  void freed(VkDeviceMemory h) {
    if (!path) return;
    std::lock_guard l(m);
    const auto at = live.find(h);
    if (at == live.end()) return;
    lines.push_back({now(), -at->second.bytes, at->second.type}), live.erase(at);
  }
  ~Log() {
    if (!path) return;
    std::ofstream out(path);
    for (const Line& x : lines) out << x.ns << ' ' << x.bytes << ' ' << x.type << '\n';
  }
};
Log& driver_log() { static Log log; return log; }
#endif
}

DriverMemory driver_memory() { return {allocations.load(), frees.load(), bytes.load()}; }

std::vector<Thread> threads() {
  std::vector<Thread> out;
#ifdef __linux__
  DIR* dir = ::opendir("/proc/self/task");
  if (!dir) return out;
  while (const dirent* entry = ::readdir(dir)) {
    if (entry->d_name[0] == '.') continue;
    const std::string base = std::string("/proc/self/task/") + entry->d_name;
    Thread t;
    t.id = std::stoi(entry->d_name);
    std::ifstream name(base + "/comm"), stat(base + "/schedstat");
    if (std::getline(name, t.name) && stat >> t.ran_ns >> t.queued_ns) out.push_back(t);
  }
  ::closedir(dir);
#endif
  return out;
}

std::string threads_json(const std::vector<Thread>& before, const std::vector<Thread>& after) {
  std::string out = "[";
  for (auto t : after) {
    const auto old = std::ranges::find(before, t.id, &Thread::id);
    if (old != before.end()) {
      t.ran_ns -= old->ran_ns;
      t.queued_ns -= old->queued_ns;
    }
    if (!t.ran_ns) continue;
    std::erase_if(t.name, [](char c) { return c == '"' || c == '\\' || static_cast<unsigned char>(c) < 32; });
    if (out.size() > 1) out += ',';
    out += "{\"id\":" + std::to_string(t.id) + ",\"name\":\"" + t.name + "\",\"ran_ns\":" + std::to_string(t.ran_ns) +
           ",\"queued_ns\":" + std::to_string(t.queued_ns) + "}";
  }
  return out + "]";
}

}  // namespace palladion::render::source::rate

#ifdef __linux__
namespace rate = palladion::render::source::rate;

extern "C" VKAPI_ATTR VkResult VKAPI_CALL vkAllocateMemory(VkDevice device, const VkMemoryAllocateInfo* info,
                                                           const VkAllocationCallbacks* callbacks, VkDeviceMemory* memory) {
  static const auto next = reinterpret_cast<PFN_vkAllocateMemory>(::dlsym(RTLD_NEXT, "vkAllocateMemory"));
  if (!next) return VK_ERROR_INITIALIZATION_FAILED;
  const VkResult result = next(device, info, callbacks, memory);
  if (result == VK_SUCCESS) {
    ++rate::allocations;
    rate::bytes += info->allocationSize;
    rate::driver_log().made(*memory, info->allocationSize, info->memoryTypeIndex);
  }
  return result;
}

extern "C" VKAPI_ATTR void VKAPI_CALL vkFreeMemory(VkDevice device, VkDeviceMemory memory,
                                                   const VkAllocationCallbacks* callbacks) {
  static const auto next = reinterpret_cast<PFN_vkFreeMemory>(::dlsym(RTLD_NEXT, "vkFreeMemory"));
  if (!next) return;
  if (memory != VK_NULL_HANDLE) ++rate::frees, rate::driver_log().freed(memory);
  next(device, memory, callbacks);
}
#endif
