// The calibration fit's linear program, solved exactly (C12 N3): envelope_lp (calibrate.h) calls it. Its inputs are
// integers (targets in whole picoseconds, columns in whole counts); every step is integer arithmetic at a fixed width
// (exact_int.h) with no tolerance anywhere; an input beyond the admitted range is refused by name before the solve,
// and an overflow or an inexact division, which the range below rules out, is refused by name, never wrapped.
//
// The program: minimise g . c, g the relatively weighted column sums of the first `objective_rows` rows, subject to X c >= t and c >= 0.
// Only a row with a positive target constrains (X >= 0 and c >= 0 cover the rest). Its dual, maximise t . y subject to
// X^T y <= g and y >= 0, has one constraint per term, so its basis is n x n (n the term count) whatever the row count:
// the dual is what is solved, from the origin (feasible, since g >= 0), by a fraction-free (integer-preserving,
// Bareiss-style) simplex: the tableau is the integer matrix adj(B) [X^T | I | g] beside its objective row, B the
// current basis, and a pivot on entry p sets every other row to (p row - f pivot row) / d, d the previous pivot (B's
// determinant), each division exact and multiplied back. Bland's rule enters the least index with a negative reduced
// cost and, among the least ratios (compared by cross-multiplication), leaves the least basic index, so it terminates.
// The primal row is read from the final objective row: term i is the reduced cost of slack i over d, an exact ratio.
// The result is certified, not trusted: the row covers every row (X num >= t d), the dual point is feasible (X^T y <=
// g), and the two objectives are equal, each checked exactly; so the row is an optimum of the program.
//
// The width, from Hadamard's bound |det A| <= prod of A's column norms. Let V = 2^53 bound every entry and target,
// n <= 8 the terms. The row weights (calibrate.h) fit 32 bits, so even summing 2^16 rows the weighted column sums
// fit in 128 bits (below 2^101); admit only g_i < 2^96. Every constraint-row entry is an n x n minor of [X^T | I | g]:
// its columns are a row of X (norm <= sqrt(n) V <= 2^54.5), a unit vector (1), or g (norm < 2^97.5), g at most once.
// Thus |entry| <= 2^(7 x 54.5 + 97.5) = 2^479; the pivot d, a minor without g, <= 2^436. Every objective-row entry
// is an (n + 1) x (n + 1) minor of that matrix bordered by (-t, 0, 0): a row of X with its target has norm <= 3 V
// < 2^54.59, so |entry| < 2^(8 x 54.59 + 97.5) < 2^535. A slack's (a term's numerator) has no g, so is still
// below 2^437. Thus p x a - f x b is bounded by 2 x 2^479 x 2^535 = 2^1015 (objective row), or 2^959 (constraint
// rows), ratio-test products by 2^958, certificate sums by 2^536 (at most 8 products of g_i and a numerator, or of
// an entry and a basic right-hand side). Hence 1024 bits of magnitude (LpInt). After the solve, only the terms'
// numerators and d enter the fit's arithmetic (calibrate.cpp), at 1536 bits (WideInt).
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/graph/check/exact_int.h"

namespace palladion::graph::check {

/// The admitted range: at most kLpMaxTerms columns and kLpMaxRows rows, every entry and target in [0, kLpMaxValue].
/// Objective weights must fit 32 bits and each weighted column sum 96 bits, checked before the first pivot.
/// 2^53 ps is 2.5 hours; 2^53 is about 9e15 counts.
inline constexpr std::size_t kLpMaxTerms = 8;
inline constexpr std::size_t kLpMaxRows = std::size_t(1) << 16;
inline constexpr std::int64_t kLpMaxValue = std::int64_t(1) << 53;
/// The solve's resource budget, in pivots: a contract of its own, not a correctness bound. Bland's rule terminates but
/// has no polynomial bound on its pivots; walks of about 2 pivots a constraining row are known on admitted inputs, so
/// the budget is 8 pivots for each of the admitted 2^16 rows (524,288), four times that walk at the row limit. Spending
/// it is refused by its own name ("the pivot budget of N was spent before the optimum"), never as "no row found".
inline constexpr std::size_t kLpPivotBudget = 8 * kLpMaxRows;

using LpInt = exact::Int<16>;    // 1024 bits: the solve (derived above)
using WideInt = exact::Int<24>;  // 1536 bits: the fit's post-solve arithmetic (calibrate.cpp)

/// An optimum of the program: term i is num[i] / den exactly.
struct ExactRow {
  std::vector<LpInt> num;     // per column, >= 0
  LpInt den{1};               // > 0: the final basis's determinant
  LpInt objective{0};         // g . (num / den), x den: the optimum's weighted sum over the objective rows
  std::size_t pivots = 0;
};

/// "" where X (rows x columns, every row as wide as the first) and t are within the admitted range; else the first
/// reason, named: a row's width, a negative entry or target, a value above 2^53, more than 8 columns or 2^16 rows.
std::string exact_lp_admits(const std::vector<std::vector<std::int64_t>>& X, const std::vector<std::int64_t>& t);

/// Solves the program exactly into `row`: "" where it is solved, else why ("no row found: ..." where a positive target
/// meets an empty row; a range refusal; the pivot budget spent; a named overflow or inexact division, which the range
/// rules out). `pivot_budget` is kLpPivotBudget but for tests of its refusal.
std::string exact_envelope(const std::vector<std::vector<std::int64_t>>& X, const std::vector<std::int64_t>& t,
                           std::size_t objective_rows, ExactRow& row, std::size_t pivot_budget = kLpPivotBudget,
                           std::uint64_t bracket_ns = 0);

/// The rank of X's columns `cols` (a fraction-free elimination, exact), or why not in `why`, each named before an
/// entry is read: a selected column past a row's width, more than kLpMaxTerms columns or kLpMaxRows rows, an entry
/// outside 0 to 2^53 (the program's admission).
std::size_t exact_rank(const std::vector<std::vector<std::int64_t>>& X, const std::vector<std::size_t>& cols, std::string& why);

/// num / den as a double (display only), whatever the width; den > 0.
template <std::size_t L>
double ratio_to_double(const exact::Int<L>& num, const exact::Int<L>& den) {
  int en = 0, ed = 0;
  const double mn = num.to_double_scaled(en), md = den.to_double_scaled(ed);
  return md == 0 ? 0.0 : std::ldexp(mn / md, en - ed);
}

}  // namespace palladion::graph::check
