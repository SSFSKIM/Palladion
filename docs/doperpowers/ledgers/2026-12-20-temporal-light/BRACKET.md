# A finite visibility search instead of a dense duration oracle

For the three [torus edge witnesses](MIXED-RESULT.md), the
[existing counts](mixed.counts) determine a more practical
counterfactual **without needing another run**. Search from
both ends for a single transition on each ray, then retain the
existing average colour where possible. At f11, pay two new
shades to recover the missing colour. This takes the three R15
peak errors 2.95870, .86628 and 2.38655 below .019 each on the
fixed four-ray target. This is an *in-sample deduction*, not a
new measured arm, general visibility certificate or speed claim.

## What information would actually be read?

1. Start with the same R15 positions, retaining per-lane ordered
   draw/facing keys and the joint premultiplied light and weight.
   The example handles just empty versus the torus front/back pair.
   Do not skip all-empty pixels. For each lane inspect the first
   and last entries of the following **unshaded** stack grid:

       u_j = (24j + 12.5)/24576,   0 ≤ j < 1024.

   This is the upper central M24576 midpoint in each block of 24,
   not a new set of approximate ray queries. Equal endpoint keys
   predict constant ownership. If they differ, binary search the
   first index with the last key (≤10 further queries). Reject
   contradictory order on this search grid or other signatures.
   R15 supplies colour, not an order test against the grid:
   the two traces' relative orientations were not logged.
   Count the fraction with the pair, averaged over the four lanes.
   Contradiction checks cannot detect every unobserved event.
2. Where R15 saw the pair, keep its pooled unrounded conditional
   colour and apply the estimated total duration as in the
   [scalar calculation](MIXED-RESULT.md). When the estimate
   is positive but R15 never saw the pair, test both end
   midpoints of M96 (1/192 and 191/192) on the indicated lane.
   Use a single lit pair if exactly one endpoint has one; otherwise
   decline this recovery. This witness has only one such lane.
   The extra colour source is essential. M96 endpoints are a
   control whose contribution can be checked against the existing
   run, not an optimal policy for future geometry.
3. Integrate all contributions before film. Do not read dense
   durations or compare estimates to a reference to choose a
   result. The selected grid permits auditing what this algorithm
   would see from the archived *summary*, despite no saved traces.

## Recovering the queries from the receipt

Each changing lane has exactly one transition at M24576; all other
lanes are constant there. A run of n consecutive equal keys at an
end contributes round(n/24) grid entries when n mod 24 is not 12,
independent of the end. Thus the missing orientation in the
summary does not matter. These are the only changing lanes:

| width 1920 | lane | short or changing state | n of 24576 | grid count of 1024 |
|---|---:|---|---:|---:|
| f11 (800,405) | 3 | pair | 360 | 15 |
| f51 (936,405) | 0 | empty | 1244 | 52 |
| f52 (936,405) | 1 | pair | 488 | 20 |
| f52 (936,405) | 3 | pair | 11518 | 480 |

At f11, M96 reports **two shades**, one stack change and no
unsupported state. The only possible occupied stack is the pair
on lane 3. Hence exactly one M96 sample was occupied, and it had
to be the first or the last. Testing just those two and shading
only the positive one recovers all of M96's light. The estimated
pair fraction 15/4096 happens to equal the dense one, so this
answer must reproduce M96's `oracleDwellPeak=.0004017469`.
This argument does not assume M96 is a subset of M24576.

At f51 and f52 R15 already has light. At f52 its ten shades
mean five pairs. If fewer than two were at the opening, the
fraction would be at least 9/60, exceeding the dense .12213
by more than the reported mean total variation .012203.
Hence the observed fraction was 8/60. Divide estimated fraction
by observed fraction to get the factor r. Apply the same
display-linear rescaling to the signed RGB values in the receipt.
For f11 use M96 as just derived, not R15's zero denominator.

| frame | source | r | signed code error vs M24576 |
|---|---|---:|---|
| 11 | M96 endpoint | (15/1024)/(1/96) | −.00010, +.00040, +.00030 |
| 51 | R15 | 1−52/4096 | +.01859, +.01176, +.01178 |
| 52 | R15 | (500/1024)/(8/15) | +.00814, −.00118, −.00066 |

The f51→52 signed green error change would be −.01295 instead
of +1.52027. The coarser duration even beats the exact pooled
duration on some channels through cancellation; do not optimize
against that coincidence. No time grid here proves continuous
visibility between its samples.

## What this costs and where it fails

On all five sites including the two controls, at most 40 extra
endpoint lane queries, 40 more in four bisections and two for
the rescue: ≤82 extra stack queries on top of R15's 160. Add two
light evaluations to the original 170. The axis retains **all**
of its 1.17190-code error if keyed only by draw and facing; the
[normal-region correction](AXIS.md) is separate. The f17 constant
pair also stays unchanged. The ≤82 figure is not a candidate
face count. Charge each query's pose, discovery, depth sort,
layer identities, branching and retention. The first two poses
can be shared globally but binary search can require divergent
scene times. There is no evidence yet this wins against fresh
raster poses, especially if paid on every blank pixel.

**Negative control:** a lit pulse confined to (.45,.49) is
invisible at R15 and at both search endpoints. The algorithm
would return zero despite dozens of positive entries inside the
grid. Even a full set of equal stored keys does not fix that.
A usable extension needs a cheap conservative source of candidate
intervals for hidden events or a measured tolerance for misses.
Do not substitute this search for the lighting interior audit,
nor require it of a production render key.
