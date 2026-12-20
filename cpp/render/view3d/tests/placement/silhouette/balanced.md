# Spatial control with the opening and clock held fixed

**Try changing the projection phase only after the pick.** The
[clock comparison](README.md) found a .18339 silhouette error at
(190,122) f31 despite moving to R15. Even *192* poses still give .5
instead of .31661 on the four fixed lanes. This companion changes
neither the time weights nor the spatial target. It changes which
points are measured, so it is not a bit-equivalent optimization.

[Standalone source](balanced.cpp), [controls](phase_check.h), pin
76550c869. Source-only at preparation; no new renderer or preset.
Use one R15 clock across geometry and light as in
`1eb135414:docs/doperpowers/ledgers/2026-12-20-temporal-light/RESULT.md`.
The previous fixed-ray light numbers do **not** measure these
shifted positions.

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
