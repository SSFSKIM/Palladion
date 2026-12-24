// S6's estimates, learned per (plan, extent) from completions with submission timing off (the plan's S6): the interval
// from the later of the previous completion and a submission to its completion, while the queue was busy. An estimate
// of a shape never seen is T_q, so it goes only on an empty backlog (N3's estimate totals, when they land, replace it);
// a completion that exceeds the estimate by more than the stated factor replaces it (an abrupt rise costs one
// submission's error), and any other moves the estimate a quarter of the way (a fall decays it).
#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <vector>

namespace palladion::render::loop {

class Estimates {
 public:
  // A unit's shape: its plan (Plan::hash), what it makes of that plan, whichever units the instance has beside it, and its
  // raster extent (width x height). The engine's estimateKey says what the last two are.
  struct Key {
    std::uint64_t plan = 0;
    std::uint64_t makes = 0;
    std::uint64_t extent = 0;
    auto operator<=>(const Key&) const = default;
  };

  explicit Estimates(std::uint64_t tq, std::uint32_t replaceFactor = 2) : tq_(tq), factor_(replaceFactor) {}

  std::uint64_t get(const Key& k) const;  // ns; T_q for a shape never seen
  bool seen(const Key& k) const { return table_.count(k) > 0; }
  std::size_t size() const { return table_.size(); }
  // One submission's units and its completion: `submitNs` when it was made, `doneNs` its final completion. Its busy
  // interval is shared among its units in proportion to their estimates then (a pack's units, or one unit).
  void complete(const std::vector<Key>& units, std::uint64_t submitNs, std::uint64_t doneNs);
  void learn(const Key& k, std::uint64_t ns);  // one unit's measured time

 private:
  std::uint64_t tq_;
  std::uint32_t factor_;
  std::uint64_t lastDone_ = 0;  // the previous completion: the queue was busy from it, or from the submission
  std::map<Key, std::uint64_t> table_;
};

}  // namespace palladion::render::loop
