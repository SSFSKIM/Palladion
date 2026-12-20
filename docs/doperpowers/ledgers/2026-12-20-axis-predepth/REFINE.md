# Test rejected packets without changing light or time

**CPU controls passed.** [Matched and broadened results](REFINED-RESULT.md)
include guard work, remaining losses and unscored transitions.

[refine.cpp](refine.cpp) and [refine.h](refine.h) challenge only
the binary decision behind the [two measured switches](ADJACENT.md).
One source tree: the ten reference files at `058e4a484`, the gate,
packet selector, AgX inputs and W-3d generator are identical to
`469cdf7db`. Private CPU comparison, no preset or device.

## Three routes to the same safety decision

1. Start with the previous packet mask. Retry every refused site
   with its own scalar shutter guard. No additional grouping. Cost
   is **packet + scalarRejected**, not just the latter.
2. Alternative: **packet + maskRetry**. Index only refused sites by
   tile. One 64-bit word tracks the live cells of each aligned 8×8
   packet. Recheck finite floor support per cell. In each draw visit
   the BVH in scalar order, filtering the mask down each branch. A
   surviving bit at an ambiguous leaf retires globally, including
   from any later siblings and draws. A cell survives to output iff
   it was excluded from every competitor subtree.
3. Strong control: **scalarAll**, no initial packet work. Require
   exact set equality at every site among all three, not equal totals.
   The sum of incoming active bits over visited boxes in (2) must
   equal the number of box visits in the retry portion of (1).

At a node a plane support is a maximum over corners at both times,
with the same curvature margin for all cells. For one pixel row or
column step in the direction that relaxes the wall, every corner
support increases by its positive axial depth divided by focal
length. The maximum is monotone. Locate the first surviving row or
column in that direction by endpoint tests then binary search. Mask
all other bits. Four such cuts are equivalent to the scalar test
at that node for each bit. Thin supports, diagonal holes and
contact in an *unrequested* part of the hull do not merge cells.

Charge (2) for reindexing, masks, 64 transformed endpoint planes
per draw, binary search, the actual box and support counts, live
bits, stack depth and result insertion. The other guard bills each
transform 8 planes per visited draw. A plane pair is two maximizing
corner tests. The reported mask bytes omit map nodes, stack frames
and result-set copies. This TU uses the existing packet function
and makes a second camera pair shared by refinement and scalar
controls. Diagnostic sets and audits are not free. Counted work is
not CPU time or rendering throughput. A mask that visits fewer
boxes can still lose to simple retries.

## Score recovered exposure without hiding new losses

Reuse the joint sweep, exact budget check, rescue, paid floor/top
shades and independent clipped R15 and M192 audits. No extra times.
A single integration over the superset suffices: updates enter one
cell, never a neighbour, and the lookup only gates accumulation.
For the old packet answer on an added site take the fixed 32-lane
colour, never zero. Require the previous lit RMS, number of shade
calls and both measured peak jumps. No pass condition requires a
quality improvement.

* Here the joint record's `legacy` flag means **packet**, not the Y
  rule. `extraOnOld` in the reused cost printer therefore refers
  to packet lights. `recovered` counts newly admitted pixel-frames,
  their integrated M192 top and floor masses, reference mass absent
  from all eight clipped-area states, paid shades and budget
  refusals. `extraUpdates` subtracts the original three frame counts
  from `4bdc80606`. The geometry visits every ribbon even when no
  eligible site receives its contribution.
* `newPixels` isolates the change; `allRefinedPixels` compares both
  policies on the **same expanded** active cohort. For these paired
  rows and jumps, better/worse and largest loss compare peak errors
  to packet. In the separate inherited multi-arm summaries the
  comparison stays against `one`.
* `samePairs` holds the old scored pairs (including any new endpoint
  corrections); `samePairsChanged` isolates affected pairs.
  `addedPairs` were outside the old packet union. Do not rank the
  expanded union against the old union as if denominators matched.
  Report unscored old and additional **pairs**, and distinct
  unavailable neighbour **pixel-frames**, separately. A rejected
  neighbour has no isolated reference; no quality assigned.
  On a scored residual switch the inactive partner must now be
  undiscovered: a scalar-clear discovered cell would have been
  admitted. Report its endpoint reference masses and signed errors.

## Single coordinated CPU TU

From this private pin's root with a fresh private scratch, same
compiler controls as before. Only the two original mains are
excluded. No downloaded input or other build is needed.

```sh
set -eu
b=docs/doperpowers/ledgers/2026-12-20-boundary-light
e=docs/doperpowers/ledgers/2026-12-20-edge-time
p=docs/doperpowers/ledgers/2026-12-20-axis-predepth
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,380p' "$b/study.cpp" > "$TMPDIR/axis_base.inc"
sed -n '1,220p' "$e/joint.cpp" > "$TMPDIR/joint_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$b" -I"$e" -I"$TMPDIR" "$p/refine.cpp" -o "$TMPDIR/refine"
"$TMPDIR/refine"
```
