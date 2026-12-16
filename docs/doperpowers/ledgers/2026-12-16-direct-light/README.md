# Which soft shadows merit a line search?

[Follow-up: select whole strip families and test temporal error](selective.md).

**Advance the sparse case. Reject an arbitrary traversal prefix as a universal shortcut.**
This is a CPU experiment with prescribed primary points, GGX, a square emitter
and opaque blockers. See [pilot](pilot.cpp) for the measure and [the original
observations](samples.txt) for reference convergence, including the loss on
an unobstructed sharp lobe. RGB errors are scene-linear. The estimator uses
16 light samples in all paired comparisons; this fixes neither work nor time.

For the full line estimator, draw eight stratified coordinates across the
emitter. Find every occluded interval on each line, then draw two samples
from what remains, weighted by the remaining probability. On thin wires
RMS fell from .06121 to .00605; looking through a slot it fell from .05057
to .00055. On the 816-triangle washer, 16 points, 16 paired samples and
64 points tested on average 72, 669 and 288 triangles respectively. The
64 points were also more accurate. Simply reducing subdivisions can make
the spatial index worse ([mesh comparison](compact.txt)).

## Bound the analytic work, not the answer

The [follow-up](bounded.txt) limits each analytic search to K triangle tests
and 2K boxes. This bounds live blocker intervals, **not** traversal of the
remaining geometry. Depth-first leaves form contiguous ranges. Every pruned
subtree before the stopping point missed the entire line. Clip and sample
the surviving portion of this prefix, then ask an ordinary any-hit query
against the unvisited suffix. The prefix depends on the line coordinate
and geometry, not on the second coordinate being drawn. Its visible mass
corrects the conditional density just as before; the residual visibility
is one more factor in the integrand. Skipping that factor leaks light.

At K=24 washer sorting fell from 3,125 to 397 comparisons at p99 and mean
triangle tests from 669 to 203. RMS rose from .00838 to .01291 (16 points:
.01790). On cross wires it rose from .01240 to .07485, with more triangle
tests than the original point baseline. K=8 nearly forfeits the benefit
on that case. Both caps keep the contact and narrow-slot results, but
both lose to point16 on the aligned grid. Do not promote a threshold on
these examples. A better candidate would select *which* blockers to
integrate, preserving a cheap residual query, and compare against a
well-accelerated point baseline at the same cost.

Run the four commands listed in bounded.txt. The unbounded version failed
the one-interval limit on the layered control. The bounded implementation
preserved half-plane visibility, rejected light behind a full blocker,
and matched 276,480 independent point classifications in the prefix/suffix
test (76,088 were blocked only by the suffix). The original 153,600
line/point controls also passed. These are finite checks, not a proof
about general meshes, render time or temporal quality.
