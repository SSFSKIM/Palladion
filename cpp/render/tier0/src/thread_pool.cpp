#include "palladion/render/tier0/thread_pool.h"

// Spike B's stage clocks (header-only; this library does not link the RHI).
#include "../../../rhi/include/palladion/rhi/spike_ko.h"

namespace palladion::render::tier0 {

ThreadPool::ThreadPool(int threads) {
  int n = threads > 0 ? threads : int(std::thread::hardware_concurrency());
  try {
    for (int i = 1; i < n; ++i) workers_.emplace_back([this, i] { loop(i); });
  } catch (...) {
    stop_workers();
    throw;
  }
}

ThreadPool::~ThreadPool() { stop_workers(); }

void ThreadPool::stop_workers() {
  {
    std::lock_guard<std::mutex> l(m_);
    stop_ = true;
    ++generation_;
  }
  cv_.notify_all();
  for (auto& t : workers_) t.join();
  workers_.clear();
}

// Takes indices until none is left; the first exception stops the handing out of more.
void ThreadPool::run_items(int id) {
  for (int i; (i = next_.fetch_add(1)) < n_;) {
    try {
      (*job_)(i, id);
    } catch (...) {
      std::lock_guard<std::mutex> l(m_);
      if (!error_) error_ = std::current_exception();
      next_ = n_;
    }
  }
}

void ThreadPool::loop(int id) {
  int seen = 0;
  for (;;) {
    // Spike B: a worker's CPU from before its wait (blocked time costs none) to its check-out; its
    // wall time from its wake.
    const bool timed = spike::stages_on();
    const std::uint64_t c0 = timed ? spike::thread_cpu_ns() : 0;
    {
      std::unique_lock<std::mutex> l(m_);
      cv_.wait(l, [&] { return generation_ != seen; });
      seen = generation_;
      if (stop_) return;
    }
    const std::uint64_t w0 = timed ? spike::wall_ns() : 0;
    run_items(id);
    if (timed) spike::stages().add(spike::kPool, spike::thread_cpu_ns() - c0, spike::wall_ns() - w0);
    std::lock_guard<std::mutex> l(m_);
    if (--active_ == 0) done_cv_.notify_all();
  }
}

void ThreadPool::parallel_for(int n, const std::function<void(int, int)>& f) {
  if (workers_.empty() || n <= 1) {
    for (int i = 0; i < n; ++i) f(i, 0);
    return;
  }
  // Every worker takes part in every generation and checks out before this returns, so `f`
  // outlives every call of it.
  {
    std::lock_guard<std::mutex> l(m_);
    job_ = &f;
    n_ = n;
    next_ = 0;
    active_ = int(workers_.size());
    error_ = nullptr;
    ++generation_;
  }
  cv_.notify_all();
  run_items(0);
  std::exception_ptr e;
  {
    std::unique_lock<std::mutex> l(m_);
    done_cv_.wait(l, [&] { return active_ == 0; });
    e = error_;
    error_ = nullptr;
  }
  if (e) std::rethrow_exception(e);
}

}  // namespace palladion::render::tier0
