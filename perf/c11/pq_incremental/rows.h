// Private survey seam, same StripBuffer output and per-test thread pool.
#pragma once
#include "plan.h"

namespace palladion::pq {
struct Rows {
  size_t grid{}, strips{}, sweeps{}, total_sweeps{}, emitted{}, temp{};
};
class LocalRows {
 public:
  explicit LocalRows(ThreadPool&);
  ~LocalRows();
  LocalRows(const LocalRows&) = delete;
  LocalRows& operator=(const LocalRows&) = delete;
  StripBuffer assemble(const Plan& plan, Rows& stats);
  size_t workspace() const;

 private:
  struct Impl;
  Impl* impl;
};
}  // namespace palladion::pq
