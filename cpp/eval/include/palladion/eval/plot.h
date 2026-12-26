// The plot-break helper (C1 FD11): a plotted ExprIR function is sampled on the CPU,
// and its discontinuities come from the interval evaluator, so a plot of tan x,
// 1/x or floor x is drawn as separate pieces instead of joining across a jump.
// K9's plots (and Tier 0's strip building) sample within the pieces, as sample_curve
// does for a ParametricCurve.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/scene.h"

namespace palladion::eval {

struct PlotPiece {
  double t0 = 0, t1 = 0;
};

/// The package owns the strictly increasing pairs of open-gap endpoints.
inline std::span<const double> curve_cuts(const schema::ParametricCurve& curve) {
  if (const auto* cuts = curve.cuts()) return {cuts->data(), cuts->size()};
  return {};
}

/// Visit the retained closed spans in ascending order. The query may be a trim:
/// an intersection of just one endpoint is still a point of the drawing.
inline void retained_spans(double t0, double t1, std::span<const double> cuts, auto&& visit) {
  double lo = std::min(t0, t1);
  const double hi = std::max(t0, t1);
  for (std::size_t k = 0; k + 1 < cuts.size() && cuts[k] <= hi; k += 2) {
    if (lo <= cuts[k]) visit(lo, cuts[k]);
    lo = std::max(lo, cuts[k + 1]);
  }
  if (lo <= hi) visit(lo, hi);
}

struct PlotBreaks {
  /// Ascending and disjoint: on each, every output is continuous and defined.
  std::vector<PlotPiece> pieces;
  /// The evaluation budget ran out before every flagged range was resolved. A few of those in a
  /// row are a break, wider than the resolution (`wide`); a longer row (more discontinuities than
  /// were told apart) is kept as part of a piece, which then need not be continuous or defined.
  bool truncated = false;
  std::vector<PlotPiece> wide;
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
/// of a discontinuity. The ranges are bisected level by level, so that a budget that runs out
/// does so everywhere at one width. `context` gives the time and any further
/// parameters (its params[0] is replaced by each range).
PlotBreaks plot_breaks(const Program& program, double t0, double t1, const Box& context,
                       const PlotBreakOptions& options = {});

/// A ParametricCurve's program (Param 0 = t; outputs x, y) over t from `t0` to `t1`,
/// sampled for display (FD11) at time `seconds`, with the `reads` at that instant (C3 AD6), into a polyline: MoveTo and LineTo verbs, chords
/// only, never a curve verb and never closed. A descending range runs in its own
/// direction. With `cuts` (ParametricCurve.cuts), the break search runs separately
/// on each retained span; no probe or chord crosses an open gap. A finite gap
/// endpoint excluded by the break search is drawn as an isolated point.
///
/// `tolerance` is in the curve's local units (its outputs' own space): every chord
/// is certified to stay within it of the curve between the chord's two parameters,
/// distance measured from each point of that stretch of curve to the chord (a
/// segment), by the interval evaluator's enclosures, not by samples alone.
///
/// Points are joined only where plot_breaks finds the curve continuous and defined: a
/// jump, a pole or a gap where it is undefined (tan x, 1/x, floor x, sqrt below 0)
/// is left out, within plot_breaks' default resolution of it (or as `wide` a range as its budget
/// ended at, which leaves the path incomplete where that shows), and the next piece
/// starts a new run with a MoveTo, never a chord across it; so does a point that is
/// not finite. A steep run beside a pole is kept, certified by its monotone box.
///
/// `complete` is false where a stretch of the curve is not certified within the tolerance: no
/// double left strictly between a segment's ends, the depth limit (60 bisections: deeper than a
/// pole needs), or the piece's budget of 2^17 segment visits spent (the round that passes it is
/// its last; a piece after one that stayed unresolved has less). The points are then the nearest
/// this sampling came: each such segment is drawn through one more point of the curve, off the
/// grid of the bisections, so that no oscillation whose period divides that grid's step looks
/// like a smooth line; and where a pole may lie inside it, it is not joined. Of points that go to
/// and fro within a quarter of a pixel only the outermost are kept (`thin`). `loose`
/// says how far the curve may be from them by its enclosures, how far it was seen to be, and
/// between which parameters. A piece is visited round by round, so where the sampling stops is a
/// function of the curve and the tolerance alone.
///
/// `params`, where given, is filled with each vertex's parameter, parallel to the
/// verbs (C3 V7's plot reveal, path_ops.h apply_curve_ops): monotone along the
/// vertices in the range's own direction, across its pieces too.
///
/// In `CurveForm::Cubics` a stretch may be a CubicTo in place of a chord: the cubic that has the curve's
/// own points and slopes at its two ends, which are at its parameters 0 and 1 (between them the cubic's
/// parameter is the share of the curve's). It is certified as a chord is, by the enclosure of the fourth
/// derivative, so a smooth curve takes a fiftieth of the enclosures and a tenth of the vertices; where
/// the curve has no such derivative (a corner, a pole's last steps) it is chords. One such enclosure answers for
/// up to eight cubics, and those segments have a quarter of the budget; the others have all of it, as in chords.
/// A table read along the parameter (Sampled) says where its corners are, and so do a lesser, a greater and a size of what
/// is a line of it: the curve is cut at them, and a cubic that ends at one has the slope there of its own side.
enum class CurveForm : std::uint8_t { Lines, Cubics };
EvaluatedPath sample_curve(const Program& program, double t0, double t1, double seconds,
                           std::span<const double> reads, double tolerance, std::vector<double>* params = nullptr,
                           std::span<const double> cuts = {}, CurveForm form = CurveForm::Lines);

/// Where a curve is cut, for all values of what it reads within a box: its vertices' parameters, run after run
/// in the range's direction, and how each is reached from the one before it. What the intervals say of a curve is
/// all in here, and none of it depends on one instant: a frame that has it evaluates the points and slopes at `t`,
/// each apart from the others (draw_cuts).
struct CurveCuts {
  enum class Reached : std::uint8_t { Starts, Chord, Cubic };
  std::vector<double> t;
  std::vector<Reached> reached;
  /// A cubic with a corner at an end has the slope there that the curve has just inside it, at `t`: of cubic `cubic` (by the
  /// cut it ends at), as it comes to its end or leaves its start. By cubic, a start before an end.
  struct Corner {
    std::uint32_t cubic;
    bool comes;
    double t;
  };
  std::vector<Corner> corners;
  /// Between two runs, where some value in the box may give the curve a jump or a pole.
  std::vector<std::array<double, 2>> gaps;
};
/// The cuts of sample_curve's cubics that hold for every `reads` within `around`: each chord and each cubic between
/// two of them is within the tolerance of the curve that such reads give. None where that isn't shown of the whole
/// curve (a pole that moves in the box, a curve with an unresolved stretch), or where the box makes them many more than one
/// value in it does: sample_curve at the instant is then the way.
std::optional<CurveCuts> cut_curve(const Program& program, double t0, double t1, std::span<const Interval> around,
                                   double tolerance, std::span<const double> cuts = {});
/// The curve at `reads`, within the box `at` was cut for, as sample_curve would give it cut there. None where a point of
/// it is not finite, or it goes on through one of the gaps: it is then drawn through there, as sample_curve does.
std::optional<EvaluatedPath> draw_cuts(const Program& program, double t0, double t1, const CurveCuts& at,
                                       std::span<const double> reads, std::vector<double>* params = nullptr);

}  // namespace palladion::eval
