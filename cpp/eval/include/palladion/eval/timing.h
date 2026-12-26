// The timing solve (root I3; C1 FD3 step 4, FD6): a build stage that places every
// timing interval of a package on the scene's frame grid, once, so a closed package
// carries solved times and nothing downstream solves (FD3).
//
// The problem. Each interval has a start and an end; the scene start is 0. A
// Sequential group runs its children back to back from its start; a Parallel group
// starts them together. A group ends at or after each child's end: at its named
// child's end (a Sequential group's last child; a Parallel group's child with the
// latest preferred end, the first such in order), or later where a requirement
// holds it, the gap being its hold. A group without children (an absent children
// vector or an empty one, alike) ends at its start unless held later (the ranks
// below weigh totals), all its length a wait, not a hold. A child's preferred end
// is its preferred duration (a group's: its children's, summed for Sequential, the
// longest for Parallel). Every time is at or after the scene start, every interval
// ends no earlier than it starts, the root interval starts at the scene start, and
// a cue sits at the frame nearest its time.
//   - Every bound is hard and exact: a constraint t_b - t_a in [lo, hi] and an
//     interval's [min, max] hold exactly in continuous time and round inward on the
//     grid (ceil lo, floor hi frames).
//   - Minimised, in three ranks. First the total wait, in frames: a group without
//     children is a wait, which content fills and a hold does not, so it is measured
//     from the end of the content before it to its own end. The content before it is
//     the item its branch follows in the nearest Sequential ancestor in which the
//     branch has a previous sibling, taken down named children to a leaf or a group
//     without children (with no such ancestor, the wait's own start): it is the
//     named child even where a sibling of it ends later, as a follower pinned to its
//     end does, and that sibling's play counts as its group's hold. Then the total
//     hold, in frames, which counts the holds of groups with children and no others:
//     a wait's length is what the author asked for, measured once, by the first rank
//     (counting it again would pay the solve to start content late). Then the sum
//     over intervals of weight * (duration - preferred)^2, durations in whole frames
//     and `preferred` exact in frames, each weight exactly as stored: 0, or a whole
//     number of 1/65536 up to 256 (other weights are refused). So the content before
//     a wait stretches into it before anything else is weighed, even where that
//     keeps a sibling playing past its group's named child; a group before a wait
//     gains nothing by holding into it; and children stretch before a group holds,
//     whatever their weights: a group holds only when no child can stretch to meet
//     what holds it. Shorter siblings of a Parallel group's named child finish
//     early; when a requirement keeps a sibling later than the named child, the
//     group ends with that sibling and the named child, if it can stretch, stretches
//     to the group's end. These hold among the placements with the least total wait:
//     a requirement tying a wait to a named child (its end to the child's end, say)
//     can keep that child short and its group holding. The ranks weigh totals: where
//     several waits share the content before them, a wait or a hold earlier in the
//     chain can lengthen to shorten them all (the SDK pins the end of every wait it
//     writes, which keeps its own waits from doing so). A named limit: a Parallel's
//     hold is measured from its named child, so the time a sibling plays past it is
//     charged as hold, and where a nested Parallel charges one play twice, a hold in
//     one group can still be bought with half as much dead hold in another; a
//     measure of dead time that removes this is not convex.
//   - Consequence (stated behaviour): each duration is chosen on its own, so a chain
//     of beats of fractional length that nothing anchors drifts from its nominal
//     time by up to half a frame per beat (the SDK's beat(d) spans the whole frames
//     around d, and each beat takes its nearest). A cue, or a constraint pinning a
//     total, absorbs the drift; hard offsets cannot, since they round inward. In
//     exchange an edit upstream shifts later beats by whole frames and leaves their
//     lengths, and so their frame keys, unchanged.
//   - Ties: the result is the earliest optimal placement, the optimum every time of
//     which is as early as any optimum allows. It exists and is unique because the
//     optimal set of this problem is closed under taking the earlier of two optima
//     time by time (it is L-natural-convex). Where nested groups could hold
//     equally, the inner one ends as early as it can, so the outermost holds. Deciding ties one time at a time in
//     ascending NodeId order, each as early as it can be, gives exactly this result,
//     and so does any other order: the answer depends on the timing alone, never on
//     input order or ids.
// Failures: TIMING_CONFLICT names a cycle of requirements that contradict each other
// in continuous time; GRID_INFEASIBLE names a cycle that holds in continuous time but
// not on the grid, pointing at a bound that is not whole frames (a hard half-frame
// offset is the smallest case); PACKAGE_INVALID a malformed table or a value outside
// the limits below. Whether timing is refused, and with which code, does not
// depend on input order. The cycle named, its wording (labels and source lines,
// never table indices) and where it points are canonical too, except among
// requirements with identical labels, lines and bounds (two equal beats from one
// line): there the tables' order picks one of equally valid witnesses. Cues and the
// constraints between them are checked even with no interval.
// Arithmetic is exact (integers, 128-bit where needed).
//
// Limits, which keep every product within 128 bits: a finite bound, a preferred
// duration, a cue a bounded constraint reads and the solved timeline are within
// +-2^48 Flicks (about 4.6 days), the extremes of int64 being unbounded; the frame
// rate is 1 to 1000 fps, num and den at most 2^20, and its frame a whole number of
// Flicks (every standard rate's is; check_structure refuses any other package rate);
// at most 2^20 intervals.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

struct SolvedTiming {
  /// Parallel to Timing.intervals: [start, end) in frames.
  std::vector<schema::SolvedInterval> intervals;
  /// The root interval's end, in frames; 0 for a scene without intervals.
  std::int64_t duration = 0;
};

std::optional<SolvedTiming> solve_timing(const schema::ScenePackage& package, ir::Diagnostics& diagnostics);

/// What an author plays one after another, in a built package's solved frames: the items of its sequence, those of a Sequential
/// group inside it in the group's place. A Parallel group is one, since its children end at different frames and lengthening one
/// moves none of the others. In order, without those of no length; a cue or a constraint may leave a gap between two. None where
/// the package has no timing. An edit of one moves the others as wholes.
std::vector<schema::SolvedInterval> timeline_items(const schema::ScenePackage& package);

/// The integer problem the solve reduces a package's timing to, for the solver's
/// own tests (optimality against exhaustive search).
namespace timing {

using Int128 = __int128;

/// A hard requirement x[b] - x[a] <= c, frames.
struct Bound {
  std::uint32_t a = 0, b = 0;
  std::int64_t c = 0;
};

/// weight * (x[end] - x[start] - target / scale)^2, the cost of one interval's
/// duration; target / scale is the preferred duration in frames.
struct Term {
  std::uint32_t start = 0, end = 0;
  std::int64_t weight = 0;
  Int128 target = 0;
};

/// x[end] - x[start] frames, linear: a wait (ranked first) or a group's hold
/// (ranked after the waits and before every Term). The bounds must keep it bounded
/// below.
struct Hold {
  std::uint32_t start = 0, end = 0;
};

struct Problem {
  std::uint32_t variables = 1;  // variable 0 is fixed at 0
  std::vector<Bound> bounds;
  std::vector<Term> terms;
  std::vector<Hold> waits;
  std::vector<Hold> holds;
  std::int64_t scale = 1;
};

/// A cost in three ranks, compared lexicographically: the total wait, the total
/// hold, then the terms.
struct Cost {
  Int128 wait = 0, hold = 0, stretch = 0;
  friend bool operator==(const Cost&, const Cost&) = default;
  friend bool operator<(const Cost& a, const Cost& b) {
    if (a.wait != b.wait) return a.wait < b.wait;
    return a.hold != b.hold ? a.hold < b.hold : a.stretch < b.stretch;
  }
};

/// The cost of `x`: its total wait and hold, and scale^2 times its terms' cost (exact for the
/// small instances tests enumerate).
Cost objective(const Problem& problem, std::span<const std::int64_t> x);
bool feasible(const Problem& problem, std::span<const std::int64_t> x);

/// The earliest optimum, from a feasible point with x[0] = 0.
std::vector<std::int64_t> optimize(const Problem& problem, std::vector<std::int64_t> x);

/// The earliest feasible point (x[0] = 0, every variable reachable from 0), or
/// nothing when the bounds contradict each other.
std::optional<std::vector<std::int64_t>> earliest(const Problem& problem);

}  // namespace timing

}  // namespace palladion::eval
