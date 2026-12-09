// Equal steps (K1.i): when two zero-length absolute clips of one property at one
// solved instant are one write, so that their order there decides nothing. The one
// definition of "equal" that track resolution (tracks.cpp), captures (captures.cpp)
// and the instant evaluator (scene.cpp, SceneEvaluator::evaluate_in) share.
//
// Two clips write the same value when every value their written value is made of is
// the same, and none of it reads state:
//   - a Tween that does not start from the current value, against another such
//     Tween: equal `from`, equal `to`, and the same rate node or both linear (its end
//     value is from + (to - from) * rate(1), so all three decide it);
//   - an ExprClip against another: the same value.
// A value is the same as another when both are constants with identical bytes
// (-0 against +0, or NaNs with different payloads, differ), or both are the same
// expression nodes, none of which holds a Read leaf, directly or through what it
// reads: with a read, two applications are not one, and C3 AD7's order among steps
// at one instant decides what each reads. Every other clip (a Spring, a
// ProgressClip, a Tween from the current value: each reads the state; a WarpClip;
// a released clip, which sets nothing that holds) is equal to none.
#pragma once
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::eval {

class EqualSteps {
 public:
  explicit EqualSteps(const schema::Composition& composition) : expr_(composition.expr()) {}
  /// Whether `a` and `b`, absolute clips of one track, write the same value.
  bool operator()(const schema::Clip& a, const schema::Clip& b) const;
  /// What decides the value a clip writes, as bytes: equal keys are equal values.
  /// Nothing for a clip that is equal to none.
  std::optional<std::string> key(const schema::Clip& clip) const;

 private:
  bool value_key(schema::Value type, const void* value, std::string& out) const;
  bool read_free(std::uint32_t node) const;

  const schema::ExprGraph* expr_;
  mutable std::once_flag filled_;
  mutable std::vector<char> reads_;  // per node, transitive: whether it holds a Read leaf (filled on first use)
};

/// Per clip of `track`, the id its equal steps share: the zero-length absolute clips
/// at one instant (start[c] == end[c], in any unit) that write the same value take
/// the index of the first of them in clip order; every other clip takes -1. The
/// selection of what holds at an instant (ClipIndex, captures.h) reads it.
std::vector<std::int32_t> equal_step_ids(const EqualSteps& equal, const schema::Track& track,
                                         std::span<const std::int64_t> start, std::span<const std::int64_t> end);

}  // namespace palladion::eval
