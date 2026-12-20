# How much light variation does one centroid miss?

**Keep one transmitted centroid on the original window.** In
`199d5fc2a:docs/doperpowers/ledgers/2026-12-20-classroom-joint/sheet.counts`
(source `a65fd71c9`), 18,883,746 quadrature samples plus 169,573
repeated anchors changed **zero of 97,200** rounded endpoint pixels.
Peak All−Fine was 1.604e−8 display codes; peak temporal discrepancy
1.491e−8. The independent Tensor−Fine endpoint gap stayed below
2e−13, and holding only specular fixed peaked at 1.819e−8. This is
a nearly face-on crop (minimum N·V 0.9875) with **no metal**. It
does not establish a general shading rule for grazing reflections.

The comparison is **All − Fine**. It asks about integrating
view-dependent light within a visible owner's aperture, *not*
whether the Screen transmission, opaque geometry, Mid8 clock,
materials, sky or colour transform are accurate. No additional
shutter poses. No contact shadows, textures or indirect light.
The same face may have disconnected visible fragments. Shade that
face, not a new visibility query at its centroid.

Private CPU probe `e805dd913` (centroid.cpp, centroid-exact.h,
centroid-exact.py) over `73b013cd6` including centroid-quadrature.h
and quality-score.h. Use the same strict arithmetic as compact.
Input: `python3 -I centroid-exact.py ./centroid COLD FRESH1 FRESH2 room.txt`,
the complete x-major window [896,1076) × [344,434). The worker
reads the scene by path; its standard input is for rational replies.
A/B/C are lift 35/105/70, each Illustration 200/201 paired by phase
with Classroom 59/60. Use base RGB only. Retain the fixture notice,
NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0),
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`, and AgX notice.

## Grazing chair: gate Q2 on light, not Screen edges

Source `7545a66ca`, receipt `bcf29f06d:docs/doperpowers/ledgers/2026-12-20-classroom-joint/glint.counts`.
The admitted fixed view has N·V ≈ .01173 at (926,421). **Strict
primary support failed on four B steps**, raw subdivision on five
(six in union). Exact replay found zero mass for the disputed IDs
45559/45561 at x=1031. Largest charged step mass 3.667e−33; the
pre-run perturbation test below gave zero post-addition code change.
This is a bounded-output result, not exact owner agreement.

All−Fine changed 26/97,200 rounded endpoint pixels (A 0+0, B 8+8,
C 5+5), none by more than one code. The peak was .13224 at
(926,412), not at the aiming pixel. FixedSpec−Fine reproduced that
peak to within 3e−9. Q2−Fine peaked at .000159 with zero rounded
changes; independent Tensor−Fine stayed below 4.68e−9. All−Fine
changed **no rounded temporal jumps** (continuous peak .04313).
The 31 changed Whole−All jumps measure transmission instead. The
camera did not move; this does not test temporal glint sampling.

**Proposed intervention, not run.** All 26 flips were on lit metal
in mixed exposures with **no visible Boundary step**. Keep All's
owners, weights, centroids and sky. Reuse its anchor evaluation;
for each directly lit metal owner, add the Q2 correction over its
positive fragments, including Constant transmission. For this
shader unlit owners have view-constant fill when facing is stable.
Check the raw plane dot over the pixel with a rounding margin
(affine extrema at corners); include uncertain facing in Q2.
This crop was entirely metal, with no sampled flips and min N·V
.01127 versus a pixel's direction spread <.00086. Restricting
the intervention to metals elsewhere is a policy, not a proof.
Do not gate on the output, mask ID, Fine or a named facet.

* Across A/B/C, All paid 178,566 anchors, 4,607 lit. Q2 adds three
  evaluations per selected **triangle**, not per owner. The receipt
  lacks the joint count. For the lit subset of the measured shapes,
  **13,809–143,211** additional evaluations vs 1,108,374 ungated:
  at most four lit anchors could lack a region; of 369,458 shaded
  triangles at least 173,959−4 belong to dark owners, plus a second
  triangle for at least 166,196 visible − 8,466 Boundary − 5,357
  mixed − 4,607 lit = 147,766 dark single-owner Constant squares.
  Charge any uncertain-facing additions separately, plus facing
  checks, retaining selected rings and partitioning selected cuts.
  This prices shading, not timing or an exact-support implementation.
* For identical stationary geometry, camera and light, cache the
  combined Constant RGB correction per xy. At most 70+87+71=228
  distinct lit sites by the two-frame union counts: ≤5,928 bytes
  for sorted uint16 crop indices and three doubles each, excluding
  keys and allocation. Never carry that correction to changed views
  or a spatially varying transmission.

## Keep transmission fixed

1. Retain visibility polygons even on nonopaque Constant steps;
   require identical ordered whole masses, centres and proof to
   normal discovery. Use the original signed integrator and shader
   for the All path. A visible Zero fails; a packed opaque step
   still participates in the overlay run.
2. For numerical integration only, subdivide each convex polygon
   by all three sides of every directed fan triangle, radial sides
   included. Accumulate its signed jump only in the intersection.
   This yields regions of constant transmission. Use binary128
   clipping on the engineering CPU. Integrate positive triangles,
   not a signed cancellation of nonlinear radiance estimates.
   Constant starts at 1, Boundary at 0. Track discarded negative
   contributions separately (absolute sum / Z must be <1e−12).
3. Compare support **before** quadrature. Every extra or missing
   owner, including sky, fails strict equality; maximum normalized L1
   mass and first-moment discrepancy per step must each be <1e−9.
   A tiny owner can still have large relative error: report that
   separately. No colour censoring or replacement on disagreement.
4. Keep the scene weight, sky contribution, owner weight wᵢ and
   centroid cᵢ supplied to All. For each non-sky owner add only
   wᵢ times the region average of Lᵢ(u) − Lᵢ(cᵢ), where u varies
   over that owner's positive triangles. This keeps a constant
   shader invariant even in finite precision. Only the *relative*
   distribution inside the owner comes from the subdivision.
   Node colours use the original radiance function, and the
   existing resolver still performs run-based AgX and encoded
   overlay compositing in the original order.

## A support failure is not a radiance tolerance

The first attempt (`73b013cd6`, receipt `fba7efefe:docs/doperpowers/ledgers/2026-12-20-classroom-joint/window.counts`)
stopped at B, (924,396), frame 200, shutter index 2: binary128
subdivision found ID 98800 with normalized weight 3.22787e−51,
absent in All. No B/C scores from that attempt. A had no metal,
no facing flips and minimum N·V 0.98755. The synthetic GGX control
had 0.008874 relative centroid error; do not attribute it to A.

**Resolved in the sheet receipt:** 351 rational replays (21/266/64
in A/B/C). Strict binary128 subdivision **failed twice** in B,
both on ID 98800: the original witness and (928,400), frame 201,
shutter index 2, weight 4.34441e−48. Both exact masses were zero.
These were spurious positive regions in the diagnostic, not owners
missing from All. Strict primary support passed all three versions.
The largest challenged radii were ≤6.952e−47 in W and ≤2.848e−43
in RGB, with zero post-addition code effect. Relative mass alerts
above 1% were on weights ≤7.299e−17; no positive-area cutoff was
needed. Keep the exact replay as a diagnostic, not a rendering cost.

The diagnostic repeats every contested ID set, owner mass ratio
off by more than 1%, or negative triangle event using the original
binary64 inputs as exact fractions. It extends the triangle walls
across the entire owner and classifies open cells by interior point.
An independent signed clip must give the exact same area and first
moments **per piece**. A negative transmission cell fails. No cutoff
on positive area. Only the final positive triangle coordinates and
weights are rounded to double for shading. The original signed All
estimator, including its normalization and face order, never changes.

Read `strictRaw` (floating subdivision vs All) and `strictPrimary`
(adjudicated support vs All) separately. A failure is counted even
if its output effect is bounded. For each ID absent in any of the
three sets, charge the largest of its three normalized masses to E.
Where All has an owner without a reference domain, its nominal
anchor stays and the entire unknown correction enters the bound.
A reference-only owner has zero weight in All and is charged too.
Matching IDs with a mass ratio alert use the exact conditional
shape but still use All's weight; no replacement of All by exact
transmission is being tested.

The certificate concerns **one aggregate disputed signal at the
last pre-run addition**, not reassociation of arbitrary intermediate
floating sums. For E < 1/4, inserting/removing this mass then
renormalizing changes normalized weights by at most 2E/(1−E)
in L1. Allow 16E for both signs, the centroid subtraction and
headroom. In this fixed shader roughness² ≥ .1, N·L times Smith
≤ 1/(2 × roughness²), GGX D ≤ 1/(π × .1²); the checked material
and source envelope gives |L| < 4096 per channel. Add both ends
of ±16E to W and ±65536E to each pre-film RGB component of **every**
arm. A changed binary64 input fails the certificate. Otherwise the
subsequent deterministic view, resolve and rounding receive the
same inputs, so the post-addition output bound is zero. This is
not a bound on the remaining quadrature error or all geometric
roundoff. The controls retain a 2⁻¹⁷¹ mass and reject a support
interval that perturbs an input.

With the separate `PLD_CHAIR_GLINT` build only, use the shared
chair-glint.h calibrated camera and its mandatory opening admission.
The signed crop records remain identical. Report transmitted face
45550 support and both (926,421) and its 3×3 neighborhood. The
`grazing` flag measures the 1e−4 clamp or a flip, **not** all
high-incidence views; the glint can lie in litMetal without it.

## Separate light curvature from integration uncertainty

Use 54 evaluations per shaded triangle, plus a repeated anchor per
non-sky owner, on top of All. The rules are a symmetric 3-node
degree-2 average (Q2), a 7-node degree-5 average (Q5), independent
4×4 product Gauss–Legendre on a square mapped onto the triangle
(Tensor), and Q5 on each of four midpoint subtriangles (Fine).
Report all three gaps to Fine. They are convergence diagnostics,
**not** an error bound. Treat a similarly large discrepancy between
rules as unresolved, particularly at the N·V clamp or normal flip.
Controls exercise a signed wedge's constant, linear and quadratic
moments, plus an independent narrow GGX peak (synthetic roughness
.04, *not* an additional measured Classroom material).

FixedSpec keeps the specular term at the All centroid and applies
only the directly evaluated diffuse correction from Fine. With
constant environment, FixedSpec − Fine isolates the effect of
missing specular variation at fixed integrated diffuse. Nonlinear
view and over operations make the displayed differences conditional,
not additive components of display light. Report face flips, small
N·V and actual lit metal support; a low residual where no glints
were sampled says nothing about a glint-rich shot.

The score and finite-difference definitions are those of
`88bd7c81d:docs/doperpowers/ledgers/2026-12-20-classroom-joint/QUALITY.md`.
Use full endpoint fields, 201−200 jumps and adjacent edit changes
B−A, C−B. Round each endpoint before differencing for byte counts.
The full All−Fine fields include +x and +y differences. Subsets
are value-only and include either end of a difference. Here
`mixed` means more than one positive transmitted owner (including
sky) on **any** visible step; do not pool it with quality.cpp's
Boundary-only mixed-whole slice. This probe does not change All.
