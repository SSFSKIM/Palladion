// The ExprIR operation table (C1 FD4, contract Y7): for every ExprOp, its value
// rule, forward-mode derivative rule, interval rule and first-order f32 error-bound
// rule, and an interval derivative rule (the derivative's enclosure over a box, which
// certifies a plot's chords). The CPU evaluators (expr_program.h) run these rules and nothing else; the
// Python tracer is checked against the table (`pld-ir ops`, cpp/eval/tests/py).
//
// Rows are in op-id order and every ExprOp has one: `op_table()[id].op == id`.
// K8's lowering table keys on the same ids, and its joined test enumerates this
// table. Adding an op means appending it to the schema's ExprOp, adding its row
// here (the table test fails until every rule exists) and its row in K8's table.
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::eval {

using schema::ExprOp;
using schema::ExprType;

/// Derivatives are taken with respect to domain parameters Param 0..kTangents-1
/// (a curve's t; a surface's u and v; a third for implicit forms later).
inline constexpr int kTangents = 3;
/// Operands an operation has at the most, but for a loop: a Field's place along three axes and its moment.
inline constexpr int kMostOperands = 4;

/// A value and its tangent (forward mode). Rules keep a zero tangent zero, so a
/// subexpression that does not depend on a parameter contributes nothing, even
/// where its derivative factor is infinite (sqrt at 0, a pole of tan).
struct Dual {
  double v = 0;
  std::array<double, kTangents> d{};
};

/// A bound on the error of an f32 evaluation of a value and of its tangent: the
/// registered first-order model of S5 (u = 2^-24 per rounding; sin and cos carry
/// 2^-21 * max(1, |x|/pi) absolute, the loosest GPU fast path; exp (2 + 1.2|x|) ulp;
/// log 2^-21 absolute + 3 ulp; division and sqrt 3 ulp), extended to every op.
///
/// The operands' propagated errors are also what finds a threshold or pole within
/// reach of the f32 evaluation. A threshold (floor, ceil, mod, a comparison, abs's sign,
/// min's and max's choice, a select's branch, atan2's cut) widens the bound by the
/// jump the other side gives. A pole or a domain edge (division by a denominator
/// that may reach zero, log, sqrt, pow, asin, acos and tan at theirs, atan2 at the
/// origin) has no finite bound: `unbounded` is set, every bound is +inf, and the f32
/// evaluation cannot stand in for the CPU's at this point (FD11).
struct Err {
  double v = 0;
  std::array<double, kTangents> d{};
  bool unbounded = false;
};

/// An enclosure of every value the f64 evaluator produces over a box of inputs.
/// `lo`..`hi` holds the non-NaN values; an empty interval (`empty()`) has none.
/// The marks are conservative: `may_jump` says the function may be discontinuous
/// over the box (floor, ceil, mod, tan, division, atan2's cut, pow's pole and undecided
/// comparisons set it; plot breaking and lint's swept bounds read it), and
/// `may_be_nan` that some point of the box may evaluate to NaN. A Bool is 0 or 1.
struct Interval {
  double lo = 0, hi = 0;
  bool may_jump = false;
  bool may_be_nan = false;

  static Interval point(double v);
  static Interval of(double lo, double hi) { return {lo, hi, false, false}; }
  static Interval nan() { return {kNaN, kNaN, false, true}; }
  bool empty() const { return !(lo <= hi); }
  bool is_point() const { return lo == hi; }
  bool contains(double v) const;  // a NaN `v` needs may_be_nan

  static constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
};

/// An enclosure of a value over a box (`v`, the interval rule's) and of its
/// derivative with respect to Param 0 there (`d`, forward mode over intervals).
/// `d` holds the derivative at each point of the box where the value is
/// differentiable, and both one-sided derivatives at a corner (abs, min, max), so
/// where `v` marks no jump and no NaN the value is Lipschitz over the box and moves
/// by (b - a) times some member of `d` between any two of its points a < b. A `d`
/// that is empty or may be NaN bounds nothing.
struct IntervalDual {
  Interval v;
  Interval d;
};

/// A SampledFunction resource as the Sampled op reads it (C3 B2): `count()` >= 2 uniform
/// samples of `dims` components over [domain_min, domain_max] (finite, min < max), both
/// ends included, sample-major, every sample finite (resources.h checks the bytes).
struct SampledTable {
  double domain_min = 0, domain_max = 1;
  std::uint32_t dims = 1;
  std::vector<double> values;
  bool corners = false;  // a surface over it is lit as folded at its samples, not as smooth: K8's tangent
  /// The least and the greatest of each component in every whole block of kBlock samples, then in every kBlock of those, and so on:
  /// what a box that spans millions of samples reads in place of them. Empty: they are all read. sampled_table fills it.
  static constexpr std::uint32_t kBlock = 64;
  std::vector<double> ranges{};
  void find_ranges();

  /// The value rule at 0 .. n-1, n <= count(). Shared by every loop reading the same
  /// component of this immutable table. Only compiling a loop takes the lock.
  std::shared_ptr<const std::vector<double>> at_integers(std::uint32_t component, std::uint32_t n) const;
  struct IntegerColumns {
    std::mutex mutex;
    std::map<std::uint32_t, std::shared_ptr<const std::vector<double>>> by_component;
    IntegerColumns() = default;
    // A copy is a new table, whose owner can edit it before binding it.
    IntegerColumns(const IntegerColumns&) {}
    IntegerColumns& operator=(const IntegerColumns&) { by_component.clear(); return *this; }
  };
  mutable IntegerColumns integers{};
  std::uint32_t count() const { return dims ? static_cast<std::uint32_t>(values.size() / dims) : 0; }
};

struct FieldReading;  // fields.h
struct ScaleReading;  // scales.h

/// What a rule reads of its node besides its operands.
struct OpContext {
  double constant = 0;  // Const's value
  std::uint32_t index = 0;
  /// Decision ops: the side to take, or -1 for the natural one (see Decision).
  int side = -1;
  /// Sampled: its table (bound by the program from the graph's tables).
  const SampledTable* table = nullptr;
  /// Field: the column of its grid, likewise.
  const FieldReading* field = nullptr;
  /// ScaleColor: the scale and the component of its colour.
  const ScaleReading* scale = nullptr;
};

/// A decision op's natural side at a point, and how near the point is to the
/// threshold where the side flips (relative: S5's margin). Sides: Abs 1 negates
/// (natural where the sign bit is set);
/// Floor 1 = nearbyint(x), 0 = nearbyint(x) - 1; Ceil 0 = nearbyint(x),
/// 1 = nearbyint(x) + 1; Min and Max 1 = the first operand; Lt, Le, Eq 1 = true;
/// Mod 1 = the value nearer zero, past the nearest multiple of the divisor, 0 = the
/// value a period from it.
///
/// Sampled (C3 B2) is component `index` of its table at its argument x:
/// NaN at a NaN or infinite x; the first sample at x <= domain_min and the last at
/// x >= domain_max (held outside the domain, exact at both ends); otherwise, with
/// s = (x - min) / (max - min) * (n - 1), i = min(floor(s), n - 2) and f = s - i, the
/// value v[i] + f * (v[i+1] - v[i]) clamped between v[i] and v[i+1], computed in that
/// order (Python's constant evaluator runs the same operations). It returns a sample
/// exactly only at the domain's two ends: at an interior sample's own argument the
/// rounded s may fall just below it, giving the left segment at f just under 1. The
/// table's width and its neighbouring samples' differences are finite (resources.h), so
/// s and the difference are finite, and the clamp keeps the value finite. Its derivative is the slope of segment i, (v[i+1] - v[i]) * (n - 1) /
/// (max - min), and 0 outside [min, max): right-continuous, except that a knot whose
/// rounded s falls just below it takes the segment to its left (s is rounded, and i
/// follows it, so the value and the derivative agree). Its interval is the hull of its
/// values at the box's ends and every sample whose knot is inside it, NaN possible where
/// an end is infinite (NaN only for a box of one infinity); its interval derivative also holds both sides of a knot at either end of
/// the box (a corner, wherever the rounded s puts it); its f32 bound is of K8's
/// form: this line, and as its tangent the samples' slopes mixed, unless the table has corners (lowering.cpp's row).
///
/// Field (package.fbs SampledField) is a component of a column of its grid at a place and a moment: fields.h GridField's
/// value, which is one polynomial in each cell of the grid between two samples of time (but where a flow is followed out of
/// the cell). Its derivative is that cell's, of a place on a border the cell's after it; its interval the hull of the samples
/// that the box touches, of a larger box of blocks of them; its interval derivative the hull of their differences, both sides
/// of a border at either end of the box. No kernel reads one yet, so it has no f32 bound.
///
/// ScaleColor (package.fbs ColorScale) is a component of the colour at how far a lies from b to c: scales.h ColourScale's.
/// Its interval is [0, 1] wherever an operand is not one number, which jumps and may be none, and nothing bounds its
/// derivative over a box. A kernel reads no scale: what one runs has it written out (scales.h without_scales).
///
/// Random (expr.fbs) is one hash of three whole numbers and the seed: 0 to 1 over any box that is not one point, and still
/// (no derivative) between its jumps. In f32 an operand above 2^24 names another whole number, whose value has nothing to
/// do with this one: exact while no operand can come to the nearest half, of no finite use past it.
///
/// Mod's CPU value is fmod(a, b), exact where a and b share a sign; where fmod is nonzero
/// with b's opposite sign, fmod + b, rounded once (so it can equal b: -1e-20 mod 1 is 1);
/// a zero result takes b's sign; NaN for b = 0 or an infinite a (expr_ops.cpp). K8's
/// f32 forms are not exact: they compute b's multiple from floor(a / b), within
/// ea + k eb + u (2|a| + (3k + 1)|b|) (k a bound on the quotient), one period more near a
/// multiple, and with no finite bound past a quotient of 2^22 (the row's f32 rule).
struct Decision {
  int side = 0;
  double margin = 0;
};

using ValueRule = double (*)(const double* x, const OpContext& n);
using DerivativeRule = Dual (*)(const Dual* x, const OpContext& n);
using IntervalRule = Interval (*)(const Interval* x, const OpContext& n);
/// `x` and `e`: the operands' values (with tangents) and error bounds; `r` the result.
using BoundRule = Err (*)(const Dual* x, const Err* e, const Dual& r, const OpContext& n);
using DecideRule = Decision (*)(const double* x);
/// `x`: the operands' enclosures with their derivatives'; `r` the result's enclosure.
using IntervalDerivativeRule = Interval (*)(const IntervalDual* x, const Interval& r, const OpContext& n);

/// How a row's operands are typed.
enum class Operand : std::uint8_t { F64, Bool, Any, Tuple };

enum OpFlag : std::uint32_t {
  kLeaf = 1u << 0,        // no operands: the evaluator binds its value (Const, Time, Param, ...)
  kDecision = 1u << 1,    // piecewise: has a DecideRule, may be forced to a side
  kMayJump = 1u << 2,     // its interval rule can set may_jump (a discontinuity of its own)
  kLoop = 1u << 3,        // part of the loop construct (LoopIndex, LoopState, Loop, LoopResult)
  kVariadic = 1u << 4,    // operands in ExprNode.args (Loop)
  kResource = 1u << 5,    // reads a resource the graph binds (Sampled)
  kOfRow = 1u << 6,       // Column, a leaf that may have an operand all the same, the row that it asks for
  kOfKernel = 1u << 9,    // kFetch and kHeld
  kOfGrid = 1u << 7,      // Field, whose operands are in ExprNode.args, one more than its grid has axes
  kOptional = 1u << 8,    // Random, whose operands past its arity may be absent, the last first; they are F64 and then 0
};

/// Two operations past the schema's, which no package states and a surface's kernel alone has, where its formula reads a field
/// (field_kernel.h). No processor works out the first. Fetch: component `index` % 4 of texture `index` / 4 of those the
/// surface reads, at the texel of whole numbers a, b; not a number for a place, the first one's. It has no slope. Held: a,
/// without its slope.
inline constexpr ExprOp kFetch = ExprOp(int(ExprOp::MAX) + 1), kHeld = ExprOp(int(ExprOp::MAX) + 2);

struct OpRow {
  ExprOp op;
  std::string_view name;   // the schema's enum name
  std::uint8_t arity;      // operands in a, b, c (0 for leaves and Loop)
  std::array<Operand, 3> operands;
  /// The result type; Any means "the type of the operands typed Any" (Select),
  /// the state's type (LoopState, LoopResult) or the constant's (Const).
  Operand result;
  std::uint32_t flags;
  ValueRule value;
  DerivativeRule derivative;
  IntervalRule interval;
  BoundRule f32_bound;
  DecideRule decide;  // decision ops only
  IntervalDerivativeRule interval_derivative;
};

/// Every op, in id order.
std::span<const OpRow> op_table();
/// The row of a valid op id, or null.
const OpRow* find_op(std::uint32_t id);
inline const OpRow& op_row(ExprOp op) { return op_table()[static_cast<std::size_t>(op)]; }

}  // namespace palladion::eval
