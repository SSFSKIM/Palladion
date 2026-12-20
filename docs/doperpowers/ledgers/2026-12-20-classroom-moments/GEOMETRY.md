# Visible face moments, not a filtered ID

[Geometry](geometry.h) consumes only positions, indices, the retained
static BVH, camera and pixel. No material, target ID, previous frame,
forecast motion, reference partition or chosen edit affects admission.
Private analytic CPU study of NovaZeeke’s Japanese Classroom, via
Benedikt Bitterli (CC BY 3.0; retain the geometry and full notice from
`01fd2283d:perf/c11/library/classroom/`). See [the camera and model
limits](../2026-12-20-classroom/README.md).

## Area without shading all the cells

* At each nonopening pose, query the static tree for a single pixel
  cone (four supporting planes; retain a box unless one plane excludes
  it by more than 1e−9 m in unnormalized plane units). Visit both
  children on overlap. No incumbent centre depth can cull a box.
* Write the pixel ray R(u,v) as a constant plus its two slopes. For
  triangle ABC with normal N=(B−A)×(C−A), D=(A−eye)·N, reciprocal
  depth is R·N/D. Edge AB requires sign(D) R·((A−eye)×(B−A)) ≥ 0;
  cyclically repeat. Clip the unit square by these three linear
  inequalities and the reciprocal near/far bounds. Both windings,
  positive depths only. A degenerate or eye-plane triangle cannot
  supply positive area. Sky starts with the whole pixel at inverse
  depth zero.
* For **each** admitted face separately start with its aperture.
  Subtract every competitor's aperture intersected with the linear
  half-plane on which it is nearer. Carry outside fragments to the
  next competitor, discard their common inside. A competitor may
  itself be hidden; it still excludes the subject wherever it wins
  against it. A depth crossing splits the overlap, not the whole
  pixel. Identical depth forms use earlier source ID. Sorting by an
  upper inverse depth only tries to empty the fragment list early.
  This is neither the reference’s projected polygon z buffer nor
  corner-ID extrapolation.
* Sum area and first moments over all surviving pieces of each original
  face. Do not merge facets of an object, even when colours match.
  The caller uses fixed rays on empty return or when the [exposure
  budget](budget.h) cannot fit the complete list (including sky).
  There is **no** truncation. Keep the original four
  opening hits, depths, weights and lighting. No moment solve there.

A centroid of disconnected regions can be hidden. It still belongs
to the convex source projection. Shade **that source triangle** at
the centroid direction; the flat normal and source material are
already known. No ray query, hidden-surface reconstruction or extra
shade is required. The local depth test behind `Part::hidden` is an
audit only. This does not extend without analysis to shadows,
textures, transparency, or a discontinuous BRDF.

The negative is a full back plane and a nearer bar covering x from
1/4 to 3/4. Both centroids are (.5,.5). A nearest lookup there
would lose **all 1/2** back mass; face-extension integrates a back
signal x exactly (1/4). But for back signal (x−.5)² the centroid
gives zero instead of 7/96 even with perfect geometry. Curvature
alone suffices. Further controls exercise a depth exchange at .3,
a depth tie, a near cut in both windings, five visible IDs and a
moving wall whose exact area at time t is t. R15 gives 112/225
rather than the continuous 1/2 even with perfect spatial masses.

## Numerical and work limits

This estimates positive area in binary64, not conservative support
or native fill. Tested fragments of area ≤1e−14 are discarded and
their absolute areas charged; this is not an error bound. Refuse a
solve on >128 admitted triangles, >128 surviving fragments after a
subtraction, a near-coincident nonidentical depth comparison (max
absolute reciprocal difference over the square <1e−11, winning
overlap fragment >1e−12), invalid centroids or failure to conserve
(1,.5,.5) within 1e−10. No renormalization. A zero estimate cannot
establish absence. Independent projected face/area/first-moment
comparisons are verification, not inputs to retry or selection.

Charge all BVH, leaf, sorting, clipping and pair work, including
refusals and >4 cases, in addition to fallback rays. `vertexTests`
counts clipping and early-rejection form evaluations; `pieces`
counts surviving fragments visited to compute output moments,
including any partial work on an aborted pixel. `peakFacePayload`
counts face vector and aperture capacities, **not** fragment lists,
allocator overhead or total scratch. `momentCenterAudit` includes
parts in >4 cases as well, before caller fallback. The static tree
and geometry are shared. Fewer shades can still cost more: per-pixel
cone discovery, divergent polygon lists and quadratic face pairing
are material work. No device cost inference from a CPU operation count.

## Unfitted wall comparison

[Wall checks](walls.h) preserve the [previous phase and orientation
test](../2026-12-20-classroom-space/VALIDATION.md), not the net
as a candidate. The prior receipt
`defb31d83:docs/doperpowers/ledgers/2026-12-20-classroom-space/pairs.counts`
gives fixed → net RMS .092185 → .024655 across 88 static normals,
but .015148 → .028138 across 352 moving cases (351 worse). At +1
span/exposure, normal (6,5), phase .35719697 just after a step,
the signed residual rose from .003279 to .136612. Static rank
coverage did not predict moving performance.

Each `momentWall` row reports sums of phase-integrated squared error
for fixed, mixed opening-plus-moments, and all-area R15 (time alone).
Use sqrt(sum / orientation count). Replay fixed against the receipt.
Integrate across all offsets with four-point Gauss on intervals
between the previous knots plus all corners at every discrete pose.
Clip the growing half-plane for each later pose and check against
the uniform-sum CDF. The opening keeps all four sample events.
On a static wall the residual must be exactly 1/15 of fixed, so
its squared integral is 1/225. Moving cases need not improve:
spatial and time errors can cancel. The two `~` witnesses are actual
quadrature **probes**, not maxima over continuous phase. Fields are
value@normalX,normalY,phase~:signedFixed,signedMixed. `maxClipGap`
is cumulative over speeds. These two-face controls do not exercise
budget overflow, materials, light transport or geometry discovery.
