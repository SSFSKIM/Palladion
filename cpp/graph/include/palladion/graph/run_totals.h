#pragma once
// What a client fills Count::runs from: the greatest totals of the aligned runs of an axis.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace palladion::graph {

/// Work of N counts, placed on an axis unit by unit, and per count the greatest total of any aligned run of 2, 4, 8, ...
/// times `finest` units. Pairs are added, and pairs of those: about two additions a unit and count. Only units with work
/// are placed, in the order of the axis.
template <std::size_t N>
class RunTotals {
 public:
  explicit RunTotals(std::uint32_t finest = 1) : pair_(2 * std::uint64_t(finest)) {}
  void reserve(std::size_t units) { runs_.reserve(units); }

  void add(std::uint64_t unit, const std::array<std::uint64_t, N>& work) {
    const std::uint64_t at = unit / pair_;
    if (runs_.empty() || runs_.back().at < at) runs_.push_back({at, work});
    else if (runs_.back().at == at) join(runs_.back(), work);
    else throw std::logic_error("run totals: a unit is placed before one that lies behind it");
  }

  /// Count::runs of each count. It ends where one run holds all the work, which is the count's total.
  std::array<std::vector<std::uint64_t>, N> take() {
    std::array<std::vector<std::uint64_t>, N> out;
    while (runs_.size() > 1) {
      std::array<std::uint64_t, N> most{};
      std::size_t kept = 0;
      for (const Run& r : runs_) {
        for (std::size_t k = 0; k < N; ++k) most[k] = std::max(most[k], r.work[k]);
        if (kept && runs_[kept - 1].at == r.at / 2) join(runs_[kept - 1], r.work);
        else runs_[kept++] = {r.at / 2, r.work};
      }
      runs_.resize(kept);
      for (std::size_t k = 0; k < N; ++k) out[k].push_back(most[k]);
    }
    runs_.clear();
    return out;
  }

 private:
  struct Run {
    std::uint64_t at = 0;
    std::array<std::uint64_t, N> work{};
  };
  static void join(Run& to, const std::array<std::uint64_t, N>& work) {
    for (std::size_t k = 0; k < N; ++k) to.work[k] += work[k];
  }
  std::uint64_t pair_;
  std::vector<Run> runs_;
};

}  // namespace palladion::graph
