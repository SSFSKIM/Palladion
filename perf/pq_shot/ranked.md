# Does ranking by signed distance repair a mask?

Test the 2D lane's proposed alternative in the same numerical domain as
[the coverage census](impact.md). Where a single snapped segment crosses
the interior of a pixel, replace the mask with the nearest n samples on
the filled side, n = nearest integer to 64 × analytic area. This is a
change in **sample identity**, even if nearby population differences are
small. Examine the three obligations separately:

* How far does the population still deviate from area? Except for refusals,
  at most half a sample in coverage or 255/128 ≈ 1.99 codes.
* Do the four point labels still equal their geometric point tests?
  Compare unconstrained ranking with pinning those bits and choosing
  only among the remaining 60.
* For an abutting pair, do the two 64-bit words remain a **partition**
  (no holes, no double claims)? Matching total population isn't sufficient.

## Symmetry conditions

The same snapped line must use the **same total ordering** on both sides.
Use the precompiled [direction order](directions.h) of the earlier actor
study, taking a prefix in the canonical direction and a suffix on the
other side. For ties this reverses the secondary comparison too. With a
half-sample tie, rounding both populations up assigns 65 samples. Use
ties-to-even and derive the other population by complementation, or
guarantee the two areas sum to precisely one before rounding. An arbitrary
pair of numerically computed areas need not meet that condition.

For the pinned form, reserve the four point results first, then take
n minus the reserved positive count from the unlabelled order. If a
requested population cannot support those labelled bits, keep the raw
mask; likewise when an empty or full mask doesn't identify orientation
and would have to change. Complementary endpoints, exact complement
areas, symmetric refusals and the same eligibility on both sides imply
complementary corrected masks. The proof makes **no claim** about a
shared boundary represented by different segments, masks modified on
one side only, a third shape, or the topology at an intersection.

## Controls

The synthetic sweep uses all ordered pairs x0, x1 in 1…1022 on y=0 and
1024 in pixel units of 1/1024. The seam cuts a unit pixel into exact
trapezoids, so the area is known with no numerical integration. The
matched control tests both orientations, the actual pattern and strict
point ties. The split counterexample uses pairs with even endpoint sum:
split at the exact midpoint on only one drawing. Both shapes have the
**identical geometric boundary**, but the single-segment criterion
refuses the split side. Odd sums use the same construction with midpoint
rounded up by half a grid unit. A separate near-seam test moves one
copy of the entire line by one grid unit to the right. Report holes and
overlaps independently, alongside the raw point masks.

For the PDL comparisons, use the [4×4 proxy](impact.md#size-of-a-per-pixel-change-inside-a-44-mask-tile).
Inside a multi-draw tile select pixels with exactly one drawing and
**one segment** entering the open interior. This is narrower than
eligibility for the monotone analytic shortcut. Compare actual
population and packed colour on those pixels; hidden pixels count in
the raw coverage distribution, not as a visible change. On the larger
pan test (post-cut), compare three policies: raw population in both
classes; the ordinary simple path plus corrected single-segment masks
on the complex path; corrected population in both classes (raw masks
for non-single cases). No claim about per-sample correctness on multi-
drawing intersections from a one-drawing test.

## Partition test

With exact complementary areas and a shared tie order the two words
partition all 1,044,484 cases, both plain and pinned. Independent half-up
rounding requests a 65th sample in 32,640 cases. Ranking without pinning
changes at least one required point bit in 35,163 cases. The pinned
fallback matters: worst Q16 error is 832 rather than 512 (raw 2,816).
These numbers are from a constructed family, not prevalence estimates.

| Representation | Pairs | With holes | With overlap | Max missing | Max duplicate |
|---|---:|---:|---:|---:|---:|
| Exact shared line, pinned | 1,044,484 | 0 | 0 | 0 | 0 |
| Same line, right ranked and left split | 522,242 | 156,440 | 138,001 | 3 | 3 |
| Same line, left ranked and right split | 522,242 | 138,001 | 156,440 | 3 | 3 |
| One-unit gap, raw | 1,044,484 | 64,087 | 0 | 4 | 0 |
| One-unit gap, plain ranked | 1,044,484 | 65,300 | 0 | 1 | 0 |
| One-unit gap, pinned ranked | 1,044,484 | 68,496 | 3,196 | 2 | 2 |
| Rounded midpoint, raw | 522,242 | 8,593 | 0 | 2 | 0 |
| Rounded midpoint, pinned vs split | 522,242 | 141,284 | 153,237 | 3 | 3 |

The one-unit gap has true uncovered area 1/1024; it should never cause
a **duplicate** claim. Even pinned masks that match both populations
need not be nested as the line moves. At a fixed target count, gaining a
labelled sample has to displace an unlabelled one.

**No ordering can solve this in general.** Take x0=341, x1=682
and shift the line one unit right. The left area times 64 changes
from 1023/32 to 1025/32: both round to 32, neither is a tie. At
label 8, (384,128), the boundary moves 383.625 → 384.625. At label
56, (640,896), it moves 639.375 → 640.375. Both labels must leave
the right-hand word. Its count must remain 32, so at least two other
bits must enter. Against the exact complement of the unshifted word
this forces at least two holes **and** two duplicates. The test attains
both bounds. Relax the count, separate labels from integration, or
abandon nesting; changing the tie rule cannot help.

For the exact split, x0=28, x1=788
gives three missing lanes without any physical gap: nearly 12 codes for
two opaque white shapes over black before storage. Merging collinear
pieces would address that example, not the rounded midpoint or the
general nesting problem.

## Isolated lines and movement

Private [ranked.h](ranked.h) at `69a2c1bf6`, GCC 11.4 on Linux,
[runner](probe.sh) at `24a90a1e3`, argument `ranked`. Same fixtures,
colour domain and caveats as [impact](impact.md). [Raw results](ranked.txt);
the remaining output is in [impact.txt](impact.txt). Use this run,
not `cc0710bdd`, for all RGB comparisons: that first trial compared
unmatched paint suffixes. The corrected run checks identical analytic
and byte controls after recomputation, and all four results when the
mask is unchanged. Each complex result is checked by 64-lane replay.

| 4×4 proxy | Lines | Hidden | Plain label changes | Pinned changes | Refused | RGB changed by pin-adjusted ranking |
|---|---:|---:|---:|---:|---:|---:|
| Math 51 | 319 | 74 | 4 | 25 | 0 | 18 |
| Flat 0 | 75,233 | 47,904 | 2,567 | 31,351 | 303 | 7,408 |
| Flat 30 | 74,909 | 48,568 | 2,278 | 30,382 | 340 | 7,114 |
| Flat 51 | 74,940 | 48,572 | 2,493 | 30,181 | 305 | 6,984 |

All PDL refusals here were empty or full point fields without a side
witness. Carrying fill orientation could eliminate this reason for
refusal. This experiment did not test whether all those cases then
admit the label constraint. Report the actual fallback, not an ideal
nearest-count result.

| 4×4 proxy | Coverage peak raw → pinned | RGB vs analytic: >1 raw → pinned | RGB peak raw → pinned |
|---|---:|---:|---:|
| Math 51 | 6 → 2 | 92 → 85 | 5 → 2 |
| Flat 0 | 11 → 3 | 1,439 → 82 | 7 → 2 |
| Flat 30 | 11 → 4 | 1,277 → 47 | 8 → 2 |
| Flat 51 | 11 → 4 | 1,338 → 41 | 7 → 2 |

F51 residual coverage histogram (0, 1, 2–4, 5–8, 9–16, ≥17) =
20,635 / 36,955 / 17,350 / 0 / 0 / 0. Final RGB vs Q16 area =
67,539 / 7,360 / 41 / 0 / 0 / 0; vs byte area =
67,510 / 7,349 / 81 / 0 / 0 / 0. Hidden lines count for coverage
but have zero final impact. The full F51 trial (including lines outside
this table) used 1,256,710 direction comparisons and 251,170 extra
prefix probes to skip reserved labels. This charges neither a
production builder nor GPU time; a builder could hoist direction
lookup per segment.

| +1 x post-cut | Original changed / peak | Rank complex only / peak | Same pinned policy both | Same raw policy both |
|---|---:|---:|---:|---:|
| Straight witness | 1 / 11 | 1 / 1 | 0 | 0 |
| Arc witness | 1 / 50 | 1 / 50 | 0 | 0 |
| Math 51 | 0 / 0 | 0 / 0 | 0 | 0 |
| Flat 0 | 151 / 4 | 112 / 2 | 0 | 0 |
| Flat 30 | 167 / 5 | 133 / 3 | 0 | 0 |
| Flat 51 | 92 / 4 | 68 / 3 | 0 | 0 |

Using the same policy in both classes leaves a possible arithmetic
difference: for example one code at one F51 pixel for +(7,9) with
pinned ranking. The same-policy arms use population even on arcs,
so zero pan error does **not** mean zero area error.

**Do not rank independently as a general builder fix.** On a certified
lone edge the population target itself suffices; sorting is unnecessary
to match this RGB result. On interacting edges, improving individual
populations does not compensate for a broken partition. The stronger
alternative is to keep point tests for point consumers and compile
the measure of joint memberships separately for integrated colour.
