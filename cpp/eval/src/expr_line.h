// A program on a line (cpp/eval, internal): one Program with everything but Param 0 fixed,
// written out as a straight list of the operations that depend on Param 0 and evaluated at
// many parameters a call. sample_curve (plot.cpp) asks for thousands of points and enclosures
// of one curve at one instant, and most of what they need is the same for all of them: the
// instant's time and reads, a loop's index in each iteration, the terms of a sum that are 0,
// and a sum of tables read at one place, which is one table (line_table.h).
//
// Every number is the Program's own, bit for bit (an interval's zero ends may differ in sign,
// which no rule tells apart), but for three things: a sine or a cosine is within an ulp of the
// library's (line_lanes.h), a sum that holds tables read at one place adds them up first, and an
// enclosure of what only the instant decides is the number itself. The operations are the table's
// (expr_ops.h), in the Program's order, or lane kernels of the same rules.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "formula_program.h"
#include "line_lanes.h"
#include "line_table.h"
#include "palladion/eval/expr_program.h"

namespace palladion::eval {

/// The marks of a lane's enclosure: Interval's two, of the value and of the derivative.
struct LaneMarks {
  static constexpr std::uint8_t kValueJump = 1, kValueNan = 2, kSlopeJump = 4, kSlopeNan = 8;
};

/// What the enclosures say of one output over the box [lo, hi]: its value and derivative, and how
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
  /// to it, laid out alike. False, and nothing written, where an operation has no such form (f32_has_step; a Field).
  /// It does not tell the two sides of a table's sample apart at a CurveCuts::Corner's own `t`, 2^-32 of a cubic inside it: the
  /// slope there is asked for 2^-12 of the cubic inside.
  bool knots_f32(std::span<const float> t, float* out) const;

  /// The parameters inside (lo, hi) where the outputs may have a corner that is known beforehand, ascending: a sample of a
  /// table (or where a Field's cells meet) read at a + b Param 0, and where of two such values the lesser or the greater turns from one to the other, or
  /// one's size does. None of a table with more samples there than kMostKnots; nor where a or b is not the same for all reads.
  std::vector<double> corners_between(double lo, double hi) const;

  std::size_t op_count() const { return ops_.size(); }
  /// Tables read at a parameter.
  std::size_t table_reads() const;

  static constexpr std::size_t kMostOps = 1u << 20;
  static constexpr double kMostKnots = 0x1p16;

 private:
  /// A register, or ~i for constant i.
  using Ref = std::int32_t;
  static constexpr std::int32_t kNoTable = -1;
  struct Op {
    ExprOp op;
    std::uint8_t count;
    bool places = false;  // of the reads at one place, the first: it finds the place
    std::int32_t out;
    Ref in[kMostOperands];
    std::int32_t table = kNoTable;  // Sampled: in tables_
    std::int32_t place = 0;         // and where its place is kept
    OpContext context{};
  };
  struct Constant {
    double value;
    IntervalDual box;
  };
  struct Writer;

  static constexpr std::size_t kLanes = line::kLanes;
  static constexpr std::size_t kStride = line::kRows * kLanes;

  template <bool kSlopes>
  void point_op(const Op& op, std::size_t n);
  template <bool kSlopes>
  void at_points(std::span<const double> t, double* out);
  /// `op`'s first two coefficients, or all with `top` 4.
  void enclose_op(const Op& op, int top, std::size_t n);
  void enclose_one(const Op& op, std::size_t lane);
  /// Its second, third and fourth coefficients by the rules, once the first two stand.
  void raise_op(const Op& op, std::size_t n);
  void run(std::span<const double> lo, std::span<const double> hi, std::size_t from, std::size_t n, int top, const double* step);

  double* rows(std::int32_t r) { return rows_.get() + std::size_t(r) * kStride; }
  std::uint8_t* marks(std::int32_t r) { return marks_.data() + std::size_t(r) * kLanes; }
  /// One lane of an operand as the rules take it.
  IntervalDual lane(Ref r, std::size_t i);
  void set_lane(std::int32_t r, std::size_t i, const IntervalDual& v);
  line::Operand operand(std::int32_t r) { return {rows(r), top_[std::size_t(r)]}; }

  std::vector<Op> ops_;
  std::vector<Constant> constants_;
  std::vector<LineTable> tables_;
  std::vector<std::shared_ptr<const SampledTable>> readings_;  // non-straight tables, read in place by their op
  std::vector<Ref> outputs_;
  bool around_ = false;           // the constants' boxes are of many reads
  std::size_t registers_ = 1;     // register 0 is Param 0
  std::size_t places_ = 0;
  // What a batch is worked out in, a register's rows one after the other (line_lanes.h).
  Rows values_;                   // points: registers_ x 2 x kLanes
  Rows rows_;                     // boxes: registers_ x kStride
  std::vector<std::uint8_t> marks_;  // registers_ x kLanes
  std::vector<char> tame_;        // whether all of a register's lanes are finite and unmarked
  std::vector<int> top_;          // how far its coefficients go: 1 or 4
  std::vector<line::Places> point_places_;
  std::vector<line::BoxPlaces> box_places_;
};

}  // namespace palladion::eval
