# Which extra information repairs an ink / surface intersection?

**Keep the joint exposed area, not just the two areas.** For two
known constant colours and a known total transmission this costs one
independent scalar. A point-only refinement flag misses exactly the
kind of narrow reveal most in need of that information. A geometry
flag can find it, but is not itself the missing measurement.

Private CPU diagnostic [88694e2db](study.h), [results](results.txt).
This follows the [curved fallback witness](../curved_fallback/README.md)
but uses *flattened* contours, projected triangles and a depth crossing.
It does not change sampling, I4, visibility, shading or any renderer.
No production workload frequency, GPU speed or physical appearance
inference.

## What is sufficient, and when

For a unit pixel let T be local Screen transmission (1 off ink,
1−opacity on ink) and B be the visible bright-surface indicator.
Use integrals m = ∫T, c = ∫B, j = ∫TB. For two constant known
radiances L and D the exposed integral is jL + (m−j)D. Divide by
m when a conditional mean is needed and m > 0. No division is needed
for a fully covered pixel. A signed correction to independent areas
is just K = j − mc. This is a **geometric** control before any view or
encoded overlay composite, not a change to the colour target.

For k arbitrary constant owner values, k−1 independent exposed masses
suffice when total m and owner identities are known. Such coefficients
are necessary to support arbitrary later assignments of owner values:
setting one value to one and the others to zero reads out that owner's
mass. This is a statement about the linear functional, not a bit
compression lower bound. If the values are already known, a renderer
could instead accumulate the answer directly. An unsampled visible
primitive also needs its identity/material; the four sampled colours
cannot be assumed to contain that value.

For screen-affine values a + bx + cy in pixel-local coordinates the
three joint moments ∫TB(1,x,y) suffice by a dot product. The adjacent
owner gets the complement given total transmitted moments. These
complement totals are *not* supplied by mean alpha alone. No claim
for perspective division, nonlinear lighting or rerunning a shader
once at the centroid.

**Two counterexamples.**

- [Computed](study.h): a centred vertical band of width 1/8 vs two
  bands of width 1/16 at the outer edges have the same area and
  centroid. Use these as alternative opaque inks over the same
  centred 1/8 bright slit. Both inks hit 8/64 S1 samples, miss all
  four 3D positions and leave all four sampled lights dark. Even the
  exact separate first moments agree. The bright mass transmitted is
  0 vs 1/8. A detector seeing only these records cannot distinguish
  the two. The complete 64-bit ink masks need not agree here.
- Analytical limit: use the two shapes themselves as *exposed*
  regions. They have identical joint zeroth and first moments, but
  the integrals of (x−1/2)² are 1/6144 vs 169/6144. First moments
  are not a sufficient statistic for a general shading function.

## Where the information comes from

[Scene](scene.h). The moving O uses two inscribed 64-segment contours,
outer radii 4.625 and 6, inner 3.75 and 5.125. Same motion as the earlier
ring. A panel every 3 px travels left at .25 px/frame. Each panel is
1.875 px wide, formed from two projected triangles. The sign of its
affine reversed-depth difference from an opaque wall is the sign of
left + gap − x. Clip by this plane **before** binning: a .625 px visible
portion or a .0625 px disocclusion. Test opaque and half-opacity ink
on the broad case. A separate hand check bisects the narrow slit with
ink; the exposed masses are 1/32 opaque and 3/64 half-opacity.
Equalities on polygon edges have zero area. The geometric model does
not prove hardware depth or sample tie behaviour.

The input forms are those of [flattened winding edges](../../../../tier0/src/coverage.h)
and projected raster triangles, not GPU fragments decoded into contours.
Generate per-row directed-edge lists. Mark bounding boxes of individual
ink edges, including horizontal ones, and bin the visible triangle
pieces by their bounds. Intersect those two flags. Constant T or
constant B implies K = 0. A bounding box hit need not imply a nonzero
K. This proof assumes the constructed disjoint panels and known wall;
arbitrary stacks need their own complete visibility partition.

[Local integration](repair.h): clip each visible piece to the pixel.
An oriented contour contributes a signed interval extending rightward
from each edge over that edge's y span. Intersect the polygon with
the two y bounds and the appropriate half-plane, add the signed area
and first moments, subtract the counter by reversing its sign. Apply
the opacity once. Edges entirely to the left still matter to winding.
No need to triangulate a combined arrangement or supersample. Requires
a binary winding field for the single ink shape; adding overlapping
translucent paints this way would be wrong.

[Control](scene.h): on every pixel, no selection, clip a pixel and a
directly generated full-height visible strip against each convex
contour, then subtract the hole. This bypasses triangle subdivision,
edge bins and signed wedges. The two paths share basic polygon clipping
and fan integration; the slit check has independently calculated area
and first moments. All selected comparisons agree to 2.8e−15 absolute
in the largest moment component, and no unselected |K| exceeded 1e−8.

## Selection and error

24×16 crop × 96 frames × eight full-frame left times = 294,912
pixel-poses per case. Point estimates use unchanged standard four
coordinates and S1. Let u be unconditional four-lane bright fraction
and q the transmission-weighted fraction with uniform zero-sum fallback.
Use the true m throughout to exclude mean-ink measurement error.
The sampled estimate of K is m(q−u). The sampled total m q thus has
two errors: m(u−c) and m(q−u)−K. A test of just the latter is **not**
a test of end-to-end backdrop reconstruction.

- **Broad opaque:** 25,708 sites with |K| > 1e−8. The point flag
  (partial 64-point ink and mixed four-point light) marked 20,896,
  missing 4,812; 3,728 relevant sites had no bright lane. The geometry
  flag marked 28,036 (9.51% of crop), missing none. Sampled K RMS
  .01998. Supplying perfect K only at fallback sites leaves .01965;
  at point-flag sites .00346; at geometry sites <1e−16.
- **Broad half-opacity:** same geometry flags and misses, *no*
  all-covered fallback. Sampled K RMS .00932 and peak .10481.
- **Thin:** 16,308 relevant sites. Point flag marked 3,760,
  missing 12,548 (**12,348 with no bright lane**). Geometry marked
  17,724 (6.01% of crop). Sampled K RMS .01080 is worse here than
  assuming zero K (.00369); mixed-only repair still misses .00320.
  Mean signed residual over the eight poses can reach .07958 in
  magnitude before repair. This is a mass diagnostic, not code values.
- **What remains:** even replacing the *entire* joint integral at
  every geometry flag, leaving m q elsewhere, only takes thin raw
  RMS .06031→.05661 and peak .42093→.18750. Broad opaque RMS
  .06465→.05878. The marginal 3D error survives where T is constant.
  Do not use a successful covariance test to justify a general renderer
  change. For these results, get the independent 3D area right first.

## Work, not timings

Per track: 98,304 input contour edges and 13,824 triangle/depth
clips (41,472 input vertices), 132,288 row references, 165,662 ink
box marks, one flag intersection per site. Broad vs thin: 215,424 vs
107,712 triangle references, peak combined row + triangle references
526 vs 446 per pose (2,104 vs 1,784 B for 32-bit IDs, not actual C++
object sizes). The implementation also keeps the contours, bins,
polygons, flags and scratch. The S1 and lane tests and the unbinned
control are comparison work, not inputs to the geometry selector.

Broad local repair: 35,440 nonempty clipped pieces, 896,744 row-edge
tests, 547,225 signed wedge attempts, 1,435,719 plane clips processing
5,727,238 input vertices. Thin: 17,724 pieces, 500,368 row tests,
302,164 wedges, 786,436 clips and 3,145,744 vertices. The all-ink-edge
control takes 1,092,522 clips for the ink **alone**. The exhaustive
convex reference takes 24.22M / 21.20M clips, not an optimized baseline.
A binary flat correction staged at 4 B per geometry flag would take
112,144 / 70,896 B cumulatively, excluding addresses and values; the
three-component joint vector would triple it. These are payload
examples, not precision or slot guarantees. Primitive discovery,
partial coverage and the cost of obtaining missing material values
cannot be replaced by the flag.

Reproduce from the checkout root on the admitted CPU lane:
`bash cpp/render/view3d/tests/placement/joint_moments/run.sh build`,
then the same with `check` and `suite` separately.
