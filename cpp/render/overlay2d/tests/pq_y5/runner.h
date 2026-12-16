#pragma once
#include <memory>
#include "plan.h"
#include "palladion/gpu/gpu.h"

namespace palladion::pq {
struct Capture {
  std::vector<uint32_t> y5;
  bool published = false, read_base = false;
  size_t dense_work = 0, strip_work = 0, gathers = 0;
};

// One device and one immutable base at a time. A separate resolver
// forces the dense oracle to be produced, never read from this pin.
class Runner {
 public:
  explicit Runner(gpu::Device&);
  ~Runner();
  void evict();
  // Non-null base publishes a new pin. Null uses the last supplied source.
  Capture run(const StripBuffer* base, const StripBuffer* patch, const Rank* rank,
              bool fresh_oracle = false, bool interrupt = false);
 private:
  struct State;
  std::unique_ptr<State> state;
};
} // namespace palladion::pq
