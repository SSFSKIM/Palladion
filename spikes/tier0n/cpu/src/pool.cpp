#include "tier0n/cpu/pool.h"

#include <chrono>

namespace tier0n::cpu {

SpinPool::SpinPool(int threads, int spin_us) : spin_us_(spin_us) {
  int n = threads > 0 ? threads : int(std::thread::hardware_concurrency());
  for (int i = 1; i < n; ++i) workers_.emplace_back([this, i] { loop(i); });
}

SpinPool::~SpinPool() {
  stop_.store(true);
  gen_.fetch_add(1, std::memory_order_release);
  gen_.notify_all();
  for (auto& t : workers_) t.join();
}

void SpinPool::work(int id) {
  for (;;) {
    int b = next_.fetch_add(grain_, std::memory_order_relaxed);
    if (b >= n_) break;
    int e = b + grain_ < n_ ? b + grain_ : n_;
    try {
      for (int i = b; i < e; ++i) fn_(ctx_, i, id);
    } catch (...) {
      std::lock_guard<std::mutex> l(err_m_);
      if (!err_) err_ = std::current_exception();
      next_.store(n_);
    }
  }
}

void SpinPool::start(int n, int grain) {
  n_ = n;
  grain_ = grain;
  next_.store(0, std::memory_order_relaxed);
  arrived_.store(0, std::memory_order_relaxed);
  gen_.fetch_add(1);  // seq_cst with the sleepers' count (a store-load pair on each side)
  if (sleepers_.load() > 0) gen_.notify_all();
  work(0);
  const int want = int(workers_.size());
  // spin briefly, then yield: on a machine with more runnable threads than cores a worker may be waiting
  // for this core
  for (int spins = 0; arrived_.load(std::memory_order_acquire) != want; ++spins) {
    if (spins < 4096) relax();
    else std::this_thread::yield();
  }
  if (err_) {
    std::exception_ptr e = err_;
    err_ = nullptr;
    std::rethrow_exception(e);
  }
}

void SpinPool::loop(int id) {
  uint32_t seen = gen_.load(std::memory_order_acquire);
  for (;;) {
    auto t0 = std::chrono::steady_clock::now();
    int spins = 0;
    uint32_t g;
    while ((g = gen_.load(std::memory_order_acquire)) == seen) {
      if (spins < 2048) relax();
      else std::this_thread::yield();
      if ((++spins & 255) == 0) {
        if (std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(spin_us_)) {
          sleepers_.fetch_add(1);
          if (gen_.load() == seen) gen_.wait(seen);
          sleepers_.fetch_sub(1);
          t0 = std::chrono::steady_clock::now();
          spins = 0;
        }
      }
    }
    seen = g;
    if (stop_.load()) return;
    work(id);
    arrived_.fetch_add(1, std::memory_order_acq_rel);
  }
}

}  // namespace tier0n::cpu
