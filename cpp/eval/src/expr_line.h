// A program on a line (cpp/eval, internal): one Program with everything but Param 0 fixed,
// written out as a straight list of the operations that depend on Param 0 and evaluated at
// many parameters a call. sample_curve (plot.cpp) asks for thousands of points and enclosures
// of one curve at one instant, and most of what they need is the same for all of them: the
// instant's time and reads, a loop's index in each iteration, the terms of a sum that are 0.
//
// Every number is the Program's own, bit for bit (an interval's zero ends may differ in sign,
// which no rule tells apart): the operations are the table's (expr_ops.h), in the Program's
// order, and what is left out is an addition of a term that is 0 over the whole range.
#pragma once
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_program.h"

namespace palladion::eval {

/// The enclosure of what Param 0 does not reach, at an instant: the number the value rules make of it,
/// where they make one. The interval rules' own (`ruled`) may be wider: at a zero, whose sign no interval
/// holds, atan2's is a whole turn, and a curve drawn from that number would be lost in it.
inline IntervalDual fixed_at(double value, const IntervalDual& ruled) {
  return std::isfinite(value) ? IntervalDual{Interval::point(value), Interval::point(0)} : ruled;
}

/// Enclosures of one value over several boxes, end by end. `mark` holds Interval's two marks of
/// the value and of the derivative.
struct EnclosureLanes {
  static constexpr std::uint8_t kValueJump = 1, kValueNan = 2, kSlopeJump = 4, kSlopeNan = 8;
  double *lo, *hi, *dlo, *dhi;
  std::uint8_t* mark;
};

/// sin (or cos) over `n` boxes whose ends are finite and unmarked, in value and derivative: the
/// table's rules, which share the sines and cosines at the ends between them and between a box
/// and the next one, where it starts where this ends. (expr_ops.cpp)
void sine_lanes(bool is_sin, const EnclosureLanes& a, const EnclosureLanes& out, std::size_t n);

class LineProgram {
 public:
  /// `program` at `seconds` and `reads`, for parameters within [lo, hi]. None where the loops
  /// written out would be longer than kMostOps.
  static std::optional<LineProgram> make(const Program& program, double seconds, std::span<const double> reads,
                                         double lo, double hi);

  /// The outputs at each t: out[k * t.size() + i] is output k at t[i].
  void points(std::span<const double> t, double* out);
  /// The outputs' enclosures over each [lo[i], hi[i]], with their derivatives', laid out as `points`'.
  void enclose(std::span<const double> lo, std::span<const double> hi, IntervalDual* out);

  std::size_t op_count() const { return ops_.size(); }

  static constexpr std::size_t kMostOps = 1u << 20;

 private:
  /// A register, or ~i for constant i.
  using Ref = std::int32_t;
  struct Op {
    ExprOp op;
    std::uint8_t count;
    std::uint32_t index;
    std::int32_t out;
    Ref in[3];
    const SampledTable* table;
  };
  struct Constant {
    double value;
    IntervalDual box;
  };
  struct Writer;

  static constexpr std::size_t kLanes = 64;

  void point_op(const Op& op, std::size_t n);
  void enclose_op(const Op& op, std::size_t n);
  void enclose_one(const Op& op, std::size_t lane);
  EnclosureLanes lanes(std::int32_t r) {
    const std::size_t at = std::size_t(r) * kLanes;
    double* d = ends_.data() + 4 * at;
    return {d, d + kLanes, d + 2 * kLanes, d + 3 * kLanes, marks_.data() + at};
  }

  std::vector<Op> ops_;
  std::vector<Constant> constants_;
  std::vector<Ref> outputs_;
  std::size_t registers_ = 1;     // register 0 is Param 0
  std::vector<double> values_;    // registers_ x kLanes
  std::vector<double> ends_;      // registers_ x 4 x kLanes
  std::vector<std::uint8_t> marks_;
};

}  // namespace palladion::eval
