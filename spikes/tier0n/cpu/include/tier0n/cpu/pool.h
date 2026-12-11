// A worker pool for per-frame phases of a few microseconds to a few milliseconds (C0+): workers spin on a
// generation counter for a while before sleeping, so a phase boundary costs about a microsecond instead of a
// condition-variable wake-up of every worker (production's ThreadPool). Results never depend on the thread
// count: work items write disjoint outputs.
#pragma once
#include <atomic>
#include <cstdint>
#include <exception>
#include <mutex>
#include <thread>
#include <type_traits>
#include <vector>

#if defined(__x86_64__)
#include <immintrin.h>
#endif

namespace tier0n::cpu {

class SpinPool {
 public:
  // threads: 0 for the hardware's concurrency; spin_us: how long an idle worker spins before it sleeps.
  explicit SpinPool(int threads = 0, int spin_us = 2000);
  ~SpinPool();
  SpinPool(const SpinPool&) = delete;
  SpinPool& operator=(const SpinPool&) = delete;

  int size() const { return int(workers_.size()) + 1; }

  // f(index, thread) for index in [0, n), dynamically handed out `grain` at a time; the caller is
  // thread 0. The first exception stops further indices and is rethrown here.
  template <class F>
  void run(int n, F&& f, int grain = 1) {
    if (n <= 0) return;
    if (workers_.empty() || n <= grain) {
      for (int i = 0; i < n; ++i) f(i, 0);
      return;
    }
    using Fn = std::remove_reference_t<F>;
    fn_ = [](void* c, int i, int t) { (*static_cast<std::remove_const_t<Fn>*>(c))(i, t); };
    ctx_ = const_cast<void*>(static_cast<const void*>(&f));
    start(n, grain);
  }

 private:
  void start(int n, int grain);
  void work(int id);
  void loop(int id);
  static inline void relax() {
#if defined(__x86_64__)
    _mm_pause();
#elif defined(__aarch64__)
    asm volatile("yield");
#endif
  }

  std::vector<std::thread> workers_;
  int spin_us_;
  void (*fn_)(void*, int, int) = nullptr;
  void* ctx_ = nullptr;
  int n_ = 0, grain_ = 1;
  alignas(64) std::atomic<uint32_t> gen_{0};
  alignas(64) std::atomic<int> next_{0};
  alignas(64) std::atomic<int> arrived_{0};
  alignas(64) std::atomic<int> sleepers_{0};
  std::atomic<bool> stop_{false};
  std::mutex err_m_;
  std::exception_ptr err_;
};

}  // namespace tier0n::cpu
