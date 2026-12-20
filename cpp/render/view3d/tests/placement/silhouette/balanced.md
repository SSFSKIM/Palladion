# Spatial control with the opening and clock held fixed

**Reject both shifted orders on moving silhouettes.** Keep the
fixed four positions with R15 for the joint comparison. The
[clock comparison](README.md) found a .18339 silhouette error at
(190,122) f31 despite moving to R15. Even *192* poses still give .5
instead of .31661 on the four fixed lanes. This companion changes
neither the time weights nor the spatial target. It changes which
points are measured, so it is not a bit-equivalent optimization.

[Standalone source](balanced.cpp), [controls](phase_check.h), pin
76550c869. The coordinator ran this pin on the same serial CPU
setup as the baseline. [Reported output](balanced.txt) includes
the R15 clock line, both control passes and all nine frame reports
(not the other clocks' check lines). No new renderer or preset.
Use one R15 clock across geometry and light as in
`1eb135414:docs/doperpowers/ledgers/2026-12-20-temporal-light/RESULT.md`.
The previous fixed-ray light numbers do **not** measure these
shifted positions.

## What changed on the moving mesh

The counts and **all nine fixed R15** total, spatial and time RMS
and peaks (including locations), and all six jump rows agree with
the [previous run](results.txt) at printed precision. For each
trace, pool squared RMS by `boundary` count, or by `pair` count for
jumps, before taking the root. Units are fractions of coverage.
The last column compares individual absolute total errors to fixed.
The first fixed total is .01494149068 from the printed rows; rounding
directly to six decimals avoids the earlier table's last-place .014942.

| Trace | Order | Spatial RMS | Total RMS | Jump RMS | Better / worse |
|---|---|---:|---:|---:|---:|
| 1920 f16–18 | fixed | .013618 | .014941 | .015013 | — |
| | balanced | .015871 | .016846 | .016897 | 802 / 1431 |
| | reverse | .015558 | .016656 | .016651 | 771 / 1426 |
| 320 f30–32 | fixed | .027354 | .027338 | .028201 | — |
| | balanced | .026733 | .026678 | .027760 | 80 / 141 |
| | reverse | .028053 | .028087 | .029455 | 82 / 138 |
| 320 f50–52 | fixed | .026867 | .026866 | .028298 | — |
| | balanced | .028114 | .028134 | .029550 | 68 / 118 |
| | reverse | .027488 | .027511 | .028571 | 55 / 101 |

Balanced reduces total and spatial RMS on **3/9** frames and jump
RMS on **1/6** transitions. Reverse does so on **2/9** and **0/6**.
The sole trace-level balanced gain reverses with the same seven
offsets in the opposite order. Both increase total RMS at 1080 by
over 11%. M96 versus M192 RMS is below .000016 in each pooled trace;
even twice that sensitivity is smaller than any pooled total change.
This is a reference check, not a bound against continuous time.

- On the original f17 peak (830,812), both shifts take .5 to .6
  against .630110. At (932,728) all three retain 1/15. But at
  (866,651) f16 the fixed .533333 against .533261 becomes .6
  with balanced. R15 area is .533294: **two net additional
  nonopening lane hits** cost a full 1/15 in absolute error.
  At (844,815) f18 both orders give .383333 instead of .35 against
  .278417, raising the frame peak from .077688 to .104916.
- At (190,122) f31 the .183388 error drops to .116721 only with
  balanced; reverse still returns .5. The apparent f30–32 win
  hides a larger flash at **(192,123) f31→32**. Fixed and balanced
  both end at .5 against .672040. Their jump magnitudes there
  are .200915 and .267581. Because the f31 absolute peaks were
  only .183388 and .116721, the jumps must both be negative:
  the prior signed errors were **+.028875 and +.095541**. The
  shift made f31 worse by 1/15 and did nothing to f32, increasing
  the largest jump by a third despite reducing pooled jump RMS.
- At 320 f50–52 both shifts reduce the worst total from .176963
  to .143630 and worst jump from .212204 to .178871, yet **both
  raise jump RMS on each transition**. Lowering the largest few
  errors is not the same as smoothing the moving edge.

## What precision would suffice instead?

**Aim for local area within .005 at each R15 pose**, including
quantization. This is a sufficient condition on this isolated
silhouette, not another measured arm. The already computed R15
area leaves only the reported `time` error. For example, round
exact box coverage at each pose to the nearest multiple of 1/255:
the error is ≤1/510 and positive normalized shutter weights cannot
amplify it. Even a further .003 geometric error fits. Require the
approximation to preserve empty/full answers off the scored support.
For exact area then rounding this follows directly: on inactive
pixels R15 area is within 2e−10 of an endpoint and every pose has
weight ≥1/15. The property does not follow for an arbitrary biased
approximation.

For frame i with nᵢ boundary sites, let rᵢ and pᵢ be the time RMS
and maximum plus .005 each. These bound total RMS and peak. On two
successive frames i,j only h=nᵢ+nⱼ−pair sites are active in both
(47 and 45 at 1080). With inactive residuals set to zero, expanding
the squared jump gives the bound

    sum jump² ≤ nᵢ rᵢ² + nⱼ rⱼ² + 2 h pᵢ pⱼ.

Restoring inactive residuals costs at most 2e−10 in jump RMS.
Pool as above; peak jump is at most pᵢ+pⱼ. Rounded up:

| Trace | Total RMS ≤ | Jump RMS ≤ | Peak jump ≤ |
|---|---:|---:|---:|
| 1920 f16–18 | .011765 | .012141 | .053557 |
| 320 f30–32 | .006239 | .007366 | .016450 |
| 320 f50–52 | .005971 | .007478 | .014351 |

These bounds beat fixed R15 even frame by frame and transition by
transition. The remaining cost question is how to find and integrate
boundary pixels, **including ones with all four lanes equal**, without
full replay. The [contour integral](geometry.h) is an oracle for
that question here, not a cheap device implementation. One scalar
does not retain the joint depth, lighting, transparency and overlay
distribution; do not replace a mixed pixel with this coverage.

## A construction rather than a search

Keep pose 0 exactly unshifted. For j=1…7 let a=j−4 and b,c be
the balanced residues in [−3,3] of 2a+1 and 2b+1 modulo seven.
Add (9/256)(b,c) to all four standard positions, identically
every frame and pixel. No lane leaves its pixel (closest distance
to an edge 5/256). The diagnostic translates the projected contour
by the negative offset. Equivalent direct rays use the positive
offset. The [phase checks](phase_check.h) compare both descriptions.

    a  −3  −2  −1   0   1   2   3
    b   2  −3  −1   1   3  −2   0
    c  −2   2  −1   3   0  −3   1

Each column of offsets over time is a permutation of the seven
ranks. Their sums vanish; a·b, a·c and b·c all vanish. Since all
nonopening poses have the same weight, the offsets add no centroid
shift, xy covariance or space/time covariance. This does **not**
solve motion aliasing or make a nonlinear filter exact. Reversing
the seven offsets while holding the time sequence fixed is a control
with identical moments and marginals but different alignment to
the moving contour. No per-shot choice between the orders.

For a stationary vertical or horizontal half-plane, worst error
falls from 1/8 to **1/40**. Consider the first quarter-pixel.
The seven x positions are .125 + 9i/256 for i=−3,…,3. The centre
has mass 3/60 (opening plus one later sample); all others 2/60.
The max absolute difference between a position and its left or
right cumulative mass is 1.5/60 at the centre. The remaining
quarters repeat it. This is optimal on each axis for this fixed
budget and unchanged opening: immediately before the first opening
position at .125 = 7.5/60 the mass is an even number of sixtieths;
the opening adds at least one. The two sides cannot both be within
less than 1.5/60. This statement is about step discrepancy, not
general oblique edges, topology or perceptual quality.

**Real positive control.** The [vertical axis](../outlines/backing.md)
covers up to local x between .87898 and .88326 across the entire
320-scale pixel (160,75) at f17. The old four points all see it.
With these shifts only the rightmost lane can escape, and does
so exactly at the three positive x ranks: coverage becomes
1−3×(2/15)/4 = .9. The error is at most .02102, formerly at
least .11674. This calculation is for the bar silhouette, not
the sphere or a colour inferred from it.

**Negative.** The stationary line x < .5+.3(y−.5) bisects a pixel.
The ordinary four give .5 exactly. The shifts change the number
inside from two to one at two poses and to three at three poses:
the signed ranks b−.3c are 2.6,−3.6,−.7,.1,3,−1.1,−.3.
The answer is 8/15, worse by 1/30. The screen can be filled with
repetitions of the same local pattern. Moment constraints alone
do not eliminate coherent errors.

## Comparison contract

Compile **balanced.cpp instead of main.cpp** using the same include
extraction and flags as [the baseline](README.md), a different
binary name and the same arguments: `check`, then `1920 16 3`,
`320 30 3`, `320 50 3`. Only in a separately authorized CPU turn.
This test does not rewrite any input or old arm. Two dense diagnostic
grids need 2×1920×1080×6 doubles = 199,065,600 B plus mesh and
short-lived contour data. The projected boundary is shared in
the comparator, not assumed available to a renderer.

- Baseline R15, balanced, reversed: same unshifted opening locations
  and the same other seven scene times with four lanes at each.
  Preserve the original opening ID query. All three share one
  **unshifted** R15 area and one original M192 area target. M96
  measures sensitivity. Stock U8 is unchanged in the first study.
- Score total RMS, peak and adjacent signed-error jumps on the new
  common cohort: union of reference partials and any disagreement
  among the three arms, R15 area or M96 vs M192. Spatial residual
  means estimate minus R15 area; time means R15 area minus M192.
  `loss` is the positive part of the increase in absolute error vs
  fixed R15. Print baseline and regression sites, including all
  three focal failures, and enforce that their fixed R15 and
  M192 answers reproduce the original. Cohort membership can
  differ from the prior study; compare arms within this run.
- Require a reduction in spatial and total RMS and check signed
  jumps and peaks separately. A gain on one alignment that reverses
  on the other is a fragile result. Do not trade a temporal flash
  for an unnoticed improvement in the average. No permission to
  choose a different phase per frame from dense results.
- Equal sample count is not equal device work. Each shift changes
  projection, even on otherwise static content; conservatively
  charge culling, binning, coverage, shading and loss of static
  reuse. A real mixed image would need matched overlay point
  positions and joint compositing. This test includes neither.
  A successful result would motivate a full image comparison,
  not a change to the current key.
