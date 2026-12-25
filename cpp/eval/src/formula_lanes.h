// The lane kernels of a FormulaProgram (formula_program.h), internal to cpp/eval: one operation of the
// table (expr_ops.h) over the W lanes of a row, W doubles, each lane an instant of its own.
//
// Every lane holds the value rule's number, bit for bit, whatever the other lanes hold and however many
// there are: + - * / sqrt floor ceil and the comparisons are IEEE operations, one rounding each in a
// vector as alone (nothing here is contracted or reordered: -ffp-contract=off), and an operation the
// math library defines (sin, exp, pow ...) is the table's own function called once a lane. Which of the
// builds of these kernels runs (the CPU's widest) changes no bit either. (A NaN keeps that it is a NaN;
// its payload is not kept, as no compiler keeps it.)
#pragma once
#include <cstddef>
#include <cstdint>

#include "palladion/eval/expr_ops.h"

namespace palladion::eval::lanes {

/// What a run of operations does: an operation and where its operands are (R a row, C a constant).
enum class Kernel : std::uint8_t {
  AddRR, AddRC, SubRR, SubRC, SubCR, MulRR, MulRC, DivRR, DivRC, DivCR,
  Neg, Sqrt, Abs, Floor, Ceil, Min, Max, Lt, Le, Eq, Not, And, Or, Select,
  Call1,    // a one-operand rule of the table, called a lane
  Splat,    // a constant written to a row
  General,  // any other rule of the table, called a lane
  Several,  // the same, of three operands and more
  Count,
};

/// One operation: rows, or indices of constants, by its kernel. A General's `c` is its index in `general`
/// where it has up to two operands; one of more has its index in `a` and its rows there (GeneralOp::in).
struct Op {
  std::uint32_t out, a, b, c;
};

struct GeneralOp {
  ValueRule rule;
  OpContext context;
  std::uint32_t in[kMostOperands] = {};  // Several: the operands' rows
  std::uint32_t count = 0;
};

/// Operations of one kernel in a row of a program, each reading rows written before the run or in it
/// before itself.
struct Run {
  Kernel kernel;
  std::uint32_t begin, count;
  ValueRule rule;  // Call1
};

/// A path's points leaving a program: `rows[k]` holds coordinate k of every lane. Written to
/// `points[lane][k]`, and the box of each lane's points (x and y; path_bounds' rule: a point with a
/// coordinate that is not finite is left out) to `box`: 4 rows, min x, min y, max x, max y.
struct PointsOut {
  const std::uint32_t* rows;
  std::size_t count;
  double* const* points;
  double* box;
};

struct Kernels {
  void (*run)(const Run* runs, std::size_t count, const Op* ops, const double* constants, const GeneralOp* general,
              double* rows);
  void (*points)(const double* rows, const PointsOut& out);
};

inline constexpr int kLanes = 8;

/// The kernels for one lane, or for kLanes, in the widest build this CPU runs. `name` (tests) picks a
/// build: "base", "avx2", "avx512"; null where the CPU or the platform has it not.
const Kernels& kernels(bool wide);
const Kernels* kernels_named(bool wide, const char* name);

}  // namespace palladion::eval::lanes
