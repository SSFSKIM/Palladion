#include "palladion/render/tier0/thread_pool.h"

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
  }
  cv_.notify_all();
  for (auto& t : workers_) t.join();
  workers_.clear();
}

// Takes indices until none is left; the first exception stops the handing out of more.
void ThreadPool::run_items(const std::function<void(int, int)>& f, int id) {
  for (int i; (i = next_.fetch_add(1)) < n_;) {
    try {
      f(i, id);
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
    const std::function<void(int, int)>* job;
    {
      std::unique_lock<std::mutex> l(m_);
      cv_.wait(l, [&] { return stop_ || (job_ && generation_ != seen); });
      if (stop_) return;
      seen = generation_;
      job = job_;  // the caller clears its own while joined workers finish
      ++active_;
    }
    run_items(*job, id);
    std::lock_guard<std::mutex> l(m_);
    if (--active_ == 0) done_cv_.notify_all();
  }
}

void ThreadPool::parallel_for(int n, const std::function<void(int, int)>& f) {
  if (workers_.empty() || n <= 1) {
    for (int i = 0; i < n; ++i) f(i, 0);
    return;
  }
  // A worker joins under the lock while the job is open. It closes once every index is handed
  // out, and this returns when those that joined are done, so `f` outlives every call of it and
  // a small job never waits for a sleeper that had nothing to do.
  {
    std::lock_guard<std::mutex> l(m_);
    job_ = &f;
    n_ = n;
    next_ = 0;
    error_ = nullptr;
    ++generation_;
  }
  if (n - 1 < int(workers_.size())) for (int i = 1; i < n; ++i) cv_.notify_one();
  else cv_.notify_all();
  run_items(f, 0);
  std::exception_ptr e;
  {
    std::unique_lock<std::mutex> l(m_);
    job_ = nullptr;
    done_cv_.wait(l, [&] { return active_ == 0; });
    e = error_;
    error_ = nullptr;
  }
  if (e) std::rethrow_exception(e);
}

}  // namespace palladion::render::tier0
