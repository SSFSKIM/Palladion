// The plot-break helper (C1 FD11): a plotted ExprIR function is sampled on the CPU,
// and its discontinuities come from the interval evaluator, so a plot of tan x,
// 1/x or floor x is drawn as separate pieces instead of joining across a jump.
// K9's plots (and Tier 0's strip building) sample within the pieces.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/eval/expr_program.h"

namespace palladion::eval {

struct PlotPiece {
  double t0 = 0, t1 = 0;
};

struct PlotBreaks {
  /// Ascending and disjoint: on each, every output is continuous and defined.
  std::vector<PlotPiece> pieces;
  /// The evaluation budget ran out before every flagged range was resolved; those
  /// ranges are left out of the pieces rather than drawn across.
  bool truncated = false;
};

struct PlotBreakOptions {
  /// The widest range left out around a break; 0 means (t1 - t0) * 2^-32.
  double resolution = 0;
  /// Interval evaluations allowed.
  std::uint32_t budget = 1u << 16;
};

/// Splits [t0, t1] of Param 0 into the pieces on which the program's outputs are
/// continuous and defined. A range is kept whole when the interval evaluator marks
/// no output `may_jump` or `may_be_nan` over it, dropped when an output has no
/// defined value on it, and bisected otherwise; a marked range narrower than the
/// resolution is a break and is left out, so each piece ends within the resolution
/// of a discontinuity. `context` gives the time, the runtime inputs and any further
/// parameters (its params[0] is replaced by each range).
PlotBreaks plot_breaks(const Program& program, double t0, double t1, const Box& context,
                       const PlotBreakOptions& options = {});

}  // namespace palladion::eval
