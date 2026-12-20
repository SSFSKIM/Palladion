# How much light variation does one centroid miss?

The comparison is **All − Fine**. It asks about integrating
view-dependent light within a visible owner's aperture, *not*
whether the Screen transmission, opaque geometry, Mid8 clock,
materials, sky or colour transform are accurate. No additional
shutter poses. No contact shadows, textures or indirect light.
The same face may have disconnected visible fragments. Shade that
face, not a new visibility query at its centroid.

Private CPU probe `2bce83ac4` (centroid.cpp, centroid-quadrature.h)
on `43fa21563` with quality-score.h from `a5b066b82`. Use the same
strict arithmetic as compact. Input: `centroid COLD FRESH1 FRESH2
< room.txt`, the complete x-major window [896,1076) × [344,434).
A/B/C are lift 35/105/70, each Illustration 200/201 paired by phase
with Classroom 59/60. Use base RGB only. Retain the fixture notice,
NovaZeeke's Japanese Classroom via Benedikt Bitterli (CC BY 3.0),
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`, and AgX notice.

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
3. Compare the support **before** light evaluation. Fail on an
   extra or missing owner, including sky; maximum normalized L1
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
