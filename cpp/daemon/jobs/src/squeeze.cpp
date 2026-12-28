#include "squeeze.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <vector>

#ifdef __linux__
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace palladion::daemon::jobs::detail {

namespace {
std::string gb(std::uint64_t bytes) {
  char s[24];
  std::snprintf(s, sizeof s, "%.1f", double(bytes) / 1e9);
  return s;
}
}  // namespace

std::optional<std::string> Squeeze::look(std::uint64_t limit, std::uint64_t bound, std::uint64_t used, Time now) {
  // A device that others use a little leaves less than the limit too. Under half of it something large is there; and it is
  // over only with some more than half, so that a figure that wavers is told once.
  if (bound >= limit / 2 + (told_ ? limit / 8 : 0)) {
    since_.reset();
    if (!told_) return {};
    told_.reset();
    return "goes on: its frames have " + gb(bound) + " GB of the GPU's memory";
  }
  // Small frames may need no more than there is. Where another of the same size has no room, more than half is in use; but
  // not at every moment, since a frame larger than the bound begins only when no other holds any.
  if (used > bound / 2) {
    full_ = now;
    if (!since_) since_ = now;
  } else if (now - full_ >= kFor) {
    since_.reset();
  }
  if (!since_ || now - *since_ < kFor || (told_ && now - *told_ < kAgain)) return {};
  const bool again = told_.has_value();
  told_ = now;
  return std::string(again ? "still " : "") + "waits for memory: other programs hold so much of the GPU's that its frames share " +
         gb(bound) + " GB, not " + gb(limit) + ", and fewer are drawn at once";
}

std::string Crowded::gave_up() const {
  if (!last_) return {};
  return "a frame needs " + gb(last_->needs) + " GB of the GPU's memory, and for " + std::to_string(last_->most.count()) + " s other programs held " +
         gb(last_->others) + " of its " + gb(last_->all) + " GB" + (who_.empty() ? "" : " (" + who_ + ")");
}

std::optional<std::string> Crowded::look(const std::optional<Wait>& wait, const std::function<std::string()>& who, Time now) {
  if (!wait) {
    if (!told_) return {};
    told_.reset();
    return "goes on: a frame has the GPU's memory it needs";
  }
  last_ = wait;
  if (told_ && now - *told_ < kAgain) return {};
  const bool again = told_.has_value();
  told_ = now;
  who_ = who();
  return std::string(again ? "still " : "") + "waits for memory: a frame needs " + gb(wait->needs) + " GB of the GPU's, and other programs hold " +
         gb(wait->others) + " of its " + gb(wait->all) + " GB" + (who_.empty() ? "" : " (" + who_ + ")") + "; it gives up " +
         std::to_string(wait->most.count()) + " s after it began to wait";
}

std::string holders([[maybe_unused]] const std::array<std::uint8_t, 16>& uuid) {
  std::string out;
#ifdef __linux__
  // NVML's, by its published names; the driver brings the library.
  struct Process {
    unsigned pid = 0;
    unsigned long long used = 0;
    unsigned instance = 0, part = 0;
  };
  void* lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
  if (!lib) return out;
  const auto f = [&]<class F>(F& to, const char* name) { return (to = reinterpret_cast<F>(dlsym(lib, name))) != nullptr; };
  int (*init)() = nullptr, (*end)() = nullptr;
  int (*device)(const char*, void**) = nullptr;
  int (*running[2])(void*, unsigned*, Process*) = {};
  if (f(init, "nvmlInit_v2") && f(end, "nvmlShutdown") && f(device, "nvmlDeviceGetHandleByUUID") &&
      f(running[0], "nvmlDeviceGetComputeRunningProcesses_v3") && f(running[1], "nvmlDeviceGetGraphicsRunningProcesses_v3") && init() == 0) {
    std::string name = "GPU-";
    for (std::size_t i = 0; i < uuid.size(); ++i) {
      char hex[4];
      std::snprintf(hex, sizeof hex, "%02x", uuid[i]);
      name += (i == 4 || i == 6 || i == 8 || i == 10 ? "-" : "") + std::string(hex);
    }
    void* gpu = nullptr;
    std::vector<Process> all;
    if (device(name.c_str(), &gpu) == 0)
      for (const auto list : running) {
        std::vector<Process> some(256);
        unsigned n = unsigned(some.size());
        if (list(gpu, &n, some.data()) != 0) continue;
        some.resize(std::min<std::size_t>(n, some.size()));
        for (const Process& p : some)  // one that draws and computes is in both
          if (p.used != ~0ull && p.pid != unsigned(getpid()) && std::ranges::none_of(all, [&](const Process& o) { return o.pid == p.pid; })) all.push_back(p);
      }
    end();
    std::ranges::sort(all, std::greater{}, &Process::used);
    for (std::size_t i = 0; i < std::min<std::size_t>(all.size(), 3); ++i) {
      std::string what = "a program";
      std::ifstream("/proc/" + std::to_string(all[i].pid) + "/comm") >> what;
      out += (out.empty() ? "" : ", ") + what + " (pid " + std::to_string(all[i].pid) + ") " + gb(all[i].used) + " GB";
    }
    if (all.size() > 3) out += " and " + std::to_string(all.size() - 3) + " more";
  }
  dlclose(lib);
#endif
  return out;
}

}  // namespace palladion::daemon::jobs::detail
