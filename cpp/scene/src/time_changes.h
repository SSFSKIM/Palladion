// When a value that reads the time through tables changes (the plan's D22). An author who works a shot out frame by
// frame plays each value from a table over the scene's time, and most of such a table repeats one sample: over a stretch
// of equal samples the value is that sample, bit for bit (expr_ops.h states the rule), whatever instant asks. What such
// a value is part of holds as long as all its tables do.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/eval/expr_graph.h"

namespace palladion::scene::detail {

/// Instants over which something may change: it is the same at t0 and t1, t0 < t1, where none has first <= t1 and
/// t0 < last (Varies::Change).
struct TimeChange {
  std::int64_t first, last;
};

/// The changes that an expression's own time makes, a read being a leaf (validate's has_time): of a table read at the
/// scene's time, or at a sum, difference, product or quotient of it and constants, those of its samples; of the time
/// anywhere else, every instant. The graph and its facts stay the caller's.
class TimeChanges {
 public:
  /// `frame`: a frame's length. A stretch of less than kShortest frames counts as changing.
  TimeChanges(const eval::Graph& graph, std::span<const eval::NodeFacts> facts, std::int64_t frame);
  static constexpr std::int64_t kShortest = 4;
  /// A value of more stretches than this keeps its longest ones.
  static constexpr std::size_t kMost = 256;

  /// Of all of `outputs` together: in order of time and disjoint, into `out`; false where one changes at every instant.
  bool of(std::span<const std::uint32_t> outputs, std::vector<TimeChange>& out);

  /// In order of time and disjoint.
  static void join(std::vector<TimeChange>& changes);

 private:
  struct Clock;
  void make(std::uint32_t node);  // made_[node], its operands' made before
  bool table_changes(std::uint32_t node, std::vector<TimeChange>& out) const;
  static constexpr std::int32_t kUnmade = -1, kAlways = -2;
  const eval::Graph& graph_;
  std::span<const eval::NodeFacts> facts_;
  std::int64_t shortest_;
  std::vector<std::int32_t> made_;  // per node: its place in lists_, or one of the above
  std::vector<std::vector<TimeChange>> lists_;  // the first: none
  std::vector<std::uint32_t> stack_;
};

}  // namespace palladion::scene::detail
