// When a value that reads the time itself changes (the plan's D22). Authors play a shot from tables over the scene's
// time, or write each move as a clamped ramp of it and each appearance as a comparison with it, and most of the time such
// a value stands still: over equal samples of a table, before a ramp and after it, on either side of a comparison. There
// it is one number, bit for bit, whatever instant asks. What is made of several of them holds where all of them do.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_graph.h"

namespace palladion::scene::detail {

/// Instants over which something may change: it is the same at t0 and t1, t0 < t1, where none has first <= t1 and
/// t0 < last (Varies::Change). The first may begin, and the last end, with time itself (the least and largest int64).
struct TimeChange {
  std::int64_t first, last;
};
/// The stretch of time [from, to) around [t0, t1] in which none of `changes`, disjoint and in order, lies; false where one
/// does between the two.
bool holds_over(std::span<const TimeChange> changes, std::int64_t t0, std::int64_t t1, std::int64_t& from, std::int64_t& to);

/// The changes that an expression's own time makes, a read being a leaf (validate's has_time). The graph and its facts
/// stay the caller's.
class TimeChanges {
 public:
  /// `frame`: a frame's length. A stretch of less than kShortest frames counts as changing.
  TimeChanges(const eval::Graph& graph, std::span<const eval::NodeFacts> facts, std::int64_t frame);
  static constexpr std::int64_t kShortest = 4;
  /// A value that holds over more stretches than this keeps the longest ones.
  static constexpr std::size_t kMost = 256;

  /// Of all of `outputs` together: in order of time and disjoint, into `out`; false where one changes at every instant.
  bool of(std::span<const std::uint32_t> outputs, std::vector<TimeChange>& out);

  /// In order of time and disjoint.
  static void join(std::vector<TimeChange>& changes);

 private:
  /// The value is the same at every instant from `from` to `to`, both in it.
  struct Hold {
    std::int64_t from, to;
  };
  using Holds = std::vector<Hold>;  // in order of time, no two with an instant in common
  struct Clock;

  void make(std::uint32_t node);  // made_[node], its operands' made before
  Holds table_holds(const eval::ExprNode& n) const;
  Holds side_holds(const eval::ExprNode& n) const;
  Holds choice_holds(const eval::ExprNode& n) const;
  std::optional<bool> truth(std::uint32_t node, std::int64_t t, int depth = 0) const;
  const Holds& holds(std::uint32_t node) const { return lists_[std::size_t(made_[node])]; }
  static Holds meet(const Holds& a, const Holds& b);  // where both hold
  static Holds join(Holds a, const Holds& b);         // where either says the same value holds
  void trim(Holds& holds) const;

  static constexpr std::int32_t kUnmade = -1, kStill = 0, kNever = 1;
  const eval::Graph& graph_;
  std::span<const eval::NodeFacts> facts_;
  std::int64_t shortest_;
  std::vector<std::int32_t> made_;  // per node: its place in lists_
  std::vector<Holds> lists_;        // the first two: at all times, and never
  std::vector<std::uint32_t> stack_;
};

}  // namespace palladion::scene::detail
