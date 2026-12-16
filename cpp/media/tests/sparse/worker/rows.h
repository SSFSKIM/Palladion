// Private survey seam, same StripBuffer output and per-test thread pool.
#pragma once
#include "plan.h"

namespace palladion::direct_rows {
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
  StripBuffer assemble(const DisplayList& list, const std::vector<unsigned>& dirty, Rows& stats,
                       const std::vector<uint64_t>* columns=nullptr);
  size_t workspace() const;

 private:
  struct Impl;
  Impl* impl;
};
}  // namespace palladion::direct_rows
