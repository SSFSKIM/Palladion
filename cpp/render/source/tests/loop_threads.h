// The loop's threads by name, and their CPU clocks. Linux only: elsewhere no thread is reported.
#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef __linux__
#include <pthread.h>
#include <time.h>
#endif

#include "resources.h"

namespace palladion::render::source::rate {

// A thread starts with its maker's name: call this around the device's making and its own threads are told apart.
inline void name_this_thread([[maybe_unused]] const char* name) noexcept {
#ifdef __linux__
  ::pthread_setname_np(::pthread_self(), name);
#endif
}

// The engine makes its scheduler first, then its pool, then what helps them: since #643 a reaper
// of ended jobs, and under a load ceiling a sampler. Each job adds a stream thread, which names itself at its first
// delivery. Nothing else here runs on them, except where a program samples the clocks.
class LoopThreads {
 public:
  LoopThreads() : before_(threads()) {}
  void engine_made(std::uint32_t pool) {
    if (before_.empty()) return;
    std::vector<int> made;
    for (const auto& t : threads())
      if (std::ranges::find(before_, t.id, &Thread::id) == before_.end()) made.push_back(t.id);
    if (made.size() < 1 + pool || made.size() > 3 + pool)
      throw std::runtime_error("the engine made " + std::to_string(made.size()) + " threads, not a scheduler and " +
                               std::to_string(pool) + " workers");
    std::ranges::sort(made);  // ids rise, short of the kernel's counter wrapping
    scheduler_ = made[0], pool_.assign(made.begin() + 1, made.begin() + 1 + pool);
    call(scheduler_, "scheduler");
    for (std::size_t i = 1 + pool; i < made.size(); ++i) call(made[i], "loop helper");
    for (std::uint32_t i = 0; i < pool; ++i) call(pool_[i], "pool " + std::to_string(i + 1));
  }

  // The clocks so far, taken on the stream's thread (a profile, at every delivery), without its `copy` into the
  // program's memory.
  void reserve(std::uint32_t count) {
    for (auto& [name, at] : at_) at.reserve(count);
  }
  void sample([[maybe_unused]] std::uint64_t copy) noexcept {
#ifdef __linux__
    if (before_.empty()) return;
    at_["scheduler"].push_back(clock(of(scheduler_)));
    std::uint64_t pool = 0;
    for (int id : pool_) pool += clock(of(id));
    at_["pool"].push_back(pool);
    at_["stream"].push_back(clock(CLOCK_THREAD_CPUTIME_ID) - copy);
#endif
  }
  std::string json() const {
    std::string out = ",\"cpu_at_delivery_ns\":{";
    for (const auto& [name, at] : at_) {
      if (out.back() != '{') out += ',';
      out += "\"" + name + "\":[";
      for (std::size_t i = 0; i < at.size(); ++i) out += (i ? "," : "") + std::to_string(at[i]);
      out += ']';
    }
    return out + "}";
  }

 private:
  static void call(int id, const std::string& name) {
    std::ofstream("/proc/self/task/" + std::to_string(id) + "/comm") << name;
  }
#ifdef __linux__
  static clockid_t of(int id) noexcept { return clockid_t((~unsigned(id) << 3) | 6); }  // the kernel's, for one thread
  static std::uint64_t clock(clockid_t id) noexcept {
    timespec t{};
    ::clock_gettime(id, &t);
    return std::uint64_t(t.tv_sec) * 1'000'000'000 + std::uint64_t(t.tv_nsec);
  }
#endif

  std::vector<Thread> before_;
  int scheduler_ = 0;
  std::vector<int> pool_;
  std::map<std::string, std::vector<std::uint64_t>> at_{{"scheduler", {}}, {"pool", {}}, {"stream", {}}};
};

// What a measured stream used beside its clocks: driver allocations and every thread's CPU.
class Used {
 public:
  void start() { threads_ = threads(), memory_ = driver_memory(); }
  void stop() {
    ended_ = threads();
    const auto now = driver_memory();
    memory_ = {now.allocations - memory_.allocations, now.frees - memory_.frees, now.bytes - memory_.bytes};
  }
  std::string json() const {
    return ",\"driver_allocations\":" + std::to_string(memory_.allocations) + ",\"driver_frees\":" +
           std::to_string(memory_.frees) + ",\"driver_bytes\":" + std::to_string(memory_.bytes) +
           ",\"threads\":" + threads_json(threads_, ended_);
  }

 private:
  std::vector<Thread> threads_, ended_;
  DriverMemory memory_;
};

// After a warm-up: the program's own definitions of the driver's calls must be the ones in use.
inline void require_counting() {
#ifndef __APPLE__
  if (!driver_memory().allocations) throw std::runtime_error("driver allocations are not being counted");
#endif
}

}  // namespace palladion::render::source::rate
