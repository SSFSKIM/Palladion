// The record side's reading of the core's Tally (core.h): the counters, each job's counts. The step's translation unit
// (src/core.cpp) does not include this header, so a decision of the core that reads a count does not compile.
#pragma once

#include <cstdint>
#include <vector>

#include "palladion/render/loop/core.h"

namespace palladion::render::loop {

class TallyView {
 public:
  explicit TallyView(const Tally& t) : t_(t) {}
  const CoreCounters& counters() const { return t_.c_; }
  // The bookkeeping that feeds the counters, as digest words (a model world that asserts a count reached on one path
  // digests it: WorldConfig::digestTally).
  void words(std::vector<std::uint64_t>& w) const {
    for (const auto& [a, c] : t_.cover_)
      w.insert(w.end(), {std::uint64_t(a) ^ 0x7a11000000000000ull,
                         std::uint64_t(c.counted) | std::uint64_t(c.waiting) << 1 | std::uint64_t(c.asked) << 2 |
                             std::uint64_t(c.reasked) << 3,
                         c.latch, c.needSeen, c.askNeed});
    for (AttemptId a : t_.parked_) w.push_back(std::uint64_t(a) ^ 0x7a12000000000000ull);
  }
  JobCounts job(JobId j) const {
    const auto it = t_.jobs_.find(j);
    return it == t_.jobs_.end() ? JobCounts{} : it->second;
  }

 private:
  const Tally& t_;
};

inline const CoreCounters& counters(const Core& c) { return TallyView(c.tally()).counters(); }
inline JobCounts jobCounts(const Core& c, JobId j) { return TallyView(c.tally()).job(j); }

}  // namespace palladion::render::loop
