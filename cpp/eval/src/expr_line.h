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
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_program.h"

namespace palladion::eval {

/// Enclosures of one value over several boxes, end by end. `mark` holds Interval's two marks of
/// the value and of the derivative.
struct EnclosureLanes {
  static constexpr std::uint8_t kValueJump = 1, kValueNan = 2, kSlopeJump = 4, kSlopeNan = 8;
  double *lo, *hi, *dlo, *dhi;
  std::uint8_t* mark;
};

/// sin (or cos) over `n` boxes whose ends are finite and unmarked, in value and derivative: the
/// table's rules, which share the sines and cosines at the ends between them and between a box
/// and the next one, where it starts where this ends. `other`, where given, takes the other of the
/// two over each box: n lower ends, then at other + stride n upper ones. (expr_ops.cpp)
void sine_lanes(bool is_sin, const EnclosureLanes& a, const EnclosureLanes& out, std::size_t n, double* other = nullptr,
                std::size_t stride = 0);
/// sin (or cos) of each x with its slope, dx being x's: the table's rules. (expr_ops.cpp)
void sine_knots(bool is_sin, const double* x, const double* dx, double* v, double* d, std::size_t n);

/// An output over a box [lo, hi] of Param 0: its enclosure with its derivative's, and what bounds how
/// far it strays from a polynomial there. With h = hi - lo, `bend` is the largest |f''| / 2 times h^2 and
/// `twist` the largest |f''''| / 24 times h^4, so it lies within `bend` / 4 of the line through its ends
/// and within `twist` / 16 of the cubic that has its values and slopes at both. Infinite where f is not
/// known to have so many continuous derivatives on the closed box (a corner, an undecided branch, an
/// end touching one), or where an operation has no rule for them (expr_jets.cpp).
struct Jet {
  IntervalDual e;
  double bend, twist;
};

class LineProgram {
 public:
  /// `program` at `seconds` and `reads`, for parameters within [lo, hi]. None where the loops
  /// written out would be longer than kMostOps. With `around`, a box about each read: the enclosures and
  /// Jets are those of the program at any reads within them.
  static std::optional<LineProgram> make(const Program& program, double seconds, std::span<const double> reads,
                                         double lo, double hi, std::span<const Interval> around = {});

  /// The outputs at each t: out[k * t.size() + i] is output k at t[i].
  void points(std::span<const double> t, double* out);
  /// The outputs' enclosures over each [lo[i], hi[i]], with their derivatives', laid out as `points`'.
  void enclose(std::span<const double> lo, std::span<const double> hi, IntervalDual* out);
  /// The same enclosures as Jets.
  void jets(std::span<const double> lo, std::span<const double> hi, Jet* out);
  /// The outputs and their derivatives at each t: `points`' numbers, then the derivatives laid out alike.
  void knots(std::span<const double> t, double* out);
  /// `knots` in the arithmetic of binary32 that a kernel shares (shaders/formula): the line's constants and `t` rounded
  /// to it, laid out alike. False, and nothing written, where an operation has no such form (a Field).
  bool knots_f32(std::span<const float> t, float* out) const;

  /// The parameters inside (lo, hi) at which a table (Sampled, Field) read along the line has a knot, ascending: where the
  /// outputs may have a corner. Of a table read at anything but a + b Param 0, or with more knots there than
  /// kMostKnots, none is given; nor of one whose a or b is not the same for all reads.
  std::vector<double> knots_between(double lo, double hi) const;

  std::size_t op_count() const { return ops_.size(); }

  static constexpr std::size_t kMostOps = 1u << 20;
  static constexpr double kMostKnots = 0x1p16;

 private:
  /// A register, or ~i for constant i.
  using Ref = std::int32_t;
  struct Op {
    ExprOp op;
    std::uint8_t count;
    OpContext context;
    std::int32_t out;
    Ref in[kMostOperands];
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
  /// `op`'s second, third and fourth coefficients, once enclose_op has written its first two.
  void raise_op(const Op& op, std::size_t n);
  void knot_op(const Op& op, std::size_t n);
  EnclosureLanes lanes(std::int32_t r) {
    const std::size_t at = std::size_t(r) * kLanes;
    double* d = ends_.data() + 4 * at;
    return {d, d + kLanes, d + 2 * kLanes, d + 3 * kLanes, marks_.data() + at};
  }

  std::vector<Op> ops_;
  std::vector<Constant> constants_;
  std::vector<Ref> outputs_;
  bool around_ = false;           // the constants' boxes are of many reads
  std::size_t registers_ = 1;     // register 0 is Param 0
  std::vector<double> values_;    // registers_ x kLanes
  std::vector<double> ends_;      // registers_ x 4 x kLanes
  std::vector<std::uint8_t> marks_;
  std::vector<double> slopes_;    // registers_ x kLanes (knots)
  // jets: per register the enclosures of its Taylor coefficients of order 2, 3 and 4 over each box, their
  // lower and upper ends by order (6 x kLanes), whether a lane has none, and whether they are 0 throughout.
  std::vector<double> high_;
  std::vector<std::uint8_t> rough_, affine_;
  double* other_ = nullptr;       // where sine_lanes leaves the other function, 2 x kLanes, during jets
  bool other_made_ = false;
};

}  // namespace palladion::eval
