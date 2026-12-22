// A timed row's guard: other processes' CPU seconds must stay small, or
// the run is refused. Shared by the CPU coverage timings.
#pragma once
#include <sys/resource.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace palladion::render::coverage2d::quiet {
using namespace std::chrono;
using Clock = steady_clock;

inline void require(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(what);
}

inline uint64_t elapsed(Clock::time_point start) {
  return duration_cast<nanoseconds>(Clock::now() - start).count();
}

// Host busy CPU seconds less this process (including both pools).
inline double busy() {
  const double hz = double(sysconf(_SC_CLK_TCK));
  require(hz > 0, "unknown clock rate");
#ifdef __APPLE__
  natural_t n = 0;
  processor_info_array_t info = nullptr;
  mach_msg_type_number_t count = 0;
  require(host_processor_info(mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &n, &info, &count) == KERN_SUCCESS && n,
          "host processor info");
  double ticks = 0;
  for (natural_t i = 0; i < n; ++i) {
    const auto* t = info + CPU_STATE_MAX * i;
    ticks += double(uint32_t(t[CPU_STATE_USER])) + double(uint32_t(t[CPU_STATE_SYSTEM])) +
             double(uint32_t(t[CPU_STATE_NICE]));
  }
  vm_deallocate(mach_task_self(), vm_address_t(info), vm_size_t(count * sizeof(integer_t)));
#else
  std::ifstream file("/proc/stat");
  std::string cpu;
  double user, nice, sys, idle, io, irq, soft, steal;
  require((file >> cpu >> user >> nice >> sys >> idle >> io >> irq >> soft >> steal) && cpu == "cpu", "cpu stats");
  double ticks = user + nice + sys + irq + soft + steal;
#endif
  return ticks / hz;
}

inline double own() {
  rusage u{};
  require(!getrusage(RUSAGE_SELF, &u), "getrusage");
  return double(u.ru_utime.tv_sec + u.ru_stime.tv_sec) + 1e-6 * double(u.ru_utime.tv_usec + u.ru_stime.tv_usec);
}

inline double load() {
  double one;
  require(getloadavg(&one, 1) == 1, "no load");
  return one;
}

struct Guard {
  Clock::time_point start;
  double machine, self;
  void begin() { start = Clock::now(); machine = busy(); self = own(); }
  void check() {
    const double whole = busy() - machine;
    const double foreign = whole - (own() - self);
    const double elapsed = duration<double>(Clock::now() - start).count();
    std::cerr << "seconds=" << elapsed << " foreign_cores=" << foreign/elapsed << " load=" << load() << '\n';
#ifdef __APPLE__
    constexpr double limit = 1.5;  // §16 measured macOS services at 0.5–1.2
#else
    constexpr double limit = .25;
#endif
    require(whole >= 0 && foreign <= limit * elapsed + .05, "busy host; discarding comparison");
  }
};

// Refuses a run outside tools/measure or on a busy host. Returns the load.
inline double preflight() {
  auto* lock = std::getenv("PALLADION_MEASURE_LOCK_FILE");
  require(lock && *lock, "requires tools/measure");
  for (int i = 0; i < 24 && load() > 3; ++i) std::this_thread::sleep_for(seconds(5));
  const double before = load();
  std::cerr << "preflight load=" << before << '\n';
  require(before <= 3, "busy before run");
  Guard guard;
  guard.begin();
  std::this_thread::sleep_for(seconds(1));
  guard.check();
  return before;
}
}  // namespace palladion::render::coverage2d::quiet
