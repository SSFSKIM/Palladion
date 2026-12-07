// A fixed pool of worker threads for the strip build and the CPU resolve. Results never depend
// on the thread count: work items write disjoint outputs and are assembled in index order.
#pragma once
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace palladion::render::tier0 {

class ThreadPool {
 public:
  explicit ThreadPool(int threads = 0);  // 0: the hardware's concurrency
  ~ThreadPool();
  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;

  int size() const { return int(workers_.size()) + 1; }
  // Runs f(index, thread) for index in [0, n) with dynamic scheduling; the calling thread takes
  // part as thread 0. One call at a time.
  void parallel_for(int n, const std::function<void(int, int)>& f);

 private:
  void loop(int id);
  std::vector<std::thread> workers_;
  std::mutex m_;
  std::condition_variable cv_, done_cv_;
  const std::function<void(int, int)>* job_ = nullptr;
  int n_ = 0, generation_ = 0, active_ = 0;
  std::atomic<int> next_{0};
  bool stop_ = false;
};

}  // namespace palladion::render::tier0
