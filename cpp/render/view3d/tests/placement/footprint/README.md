# Recovering the highlight between samples

**Yes for a clipped affine footprint; not from a four-bit mask.**
Integrate the sharp part of GGX on the actual visible polygon, not on
the full primitive followed by an opacity correction. The two
[earlier foils](../adaptive.md) give **24.187 and 52.625** red codes
versus **24.191 and 52.626** by independent dense integration. Four
point samples gave 0 and 131 after rounding. Each foil used two lighting
sites and two atan2 evaluations per distinct visibility state. Constant
and smooth controls used one site and no atan2.

Private standalone CPU experiment at **bd9384cb9**, on the earlier
placement trial. No production edits, timing, graphics backend, output
packing or native extrapolation. [Estimator](estimate.h),
[reference](reference.h), [cases and checks](main.cpp),
[all 21 comparisons](compare.txt).

## What information must survive visibility?

Single pixel, orthographic, light and view straight on, near-quarter-turn
and oblique rotations in the screen plane. The strip is half a pixel
wide. Opaque black covers part of it on four of eight equal steps. Use
opacity .75 on the visible part. The two distinct states are integrated
separately, then premultiplied scene energy and weight are averaged
before the CPU OCIO AgX transform. Numbers are continuous red code units.

The controls isolate three different errors:

- **Mean** shades once at the area centroid of the *visible* piece.
  On the shifted foil it gives 120.28 despite having the right support.
- **Smear** uses the *exact* full-strip mean light even under a moving
  occluder and multiplies by the *exact* surviving area. It gives 44.99
  instead of 52.63 on the shifted foil. On blindLeft it gives 58.09
  instead of 46.00. Light blocked by the wall cannot be redistributed
  over the remaining surface.
- **MaskMass** uses exact mean light on the visible piece but only the
  number of surviving lanes for area. At 31° the covered phase with
  the wall has **zero** surviving samples yet contributes 55.94 codes
  if displayed alone. MaskMass gives 39.89 for the shutter vs 56.88.
  No change inside a nonexistent fragment invocation can recover that.

Moving the wall edge from .18 to .32 gives **identical** raw and
surviving masks (5 and 1), identical foil and identical sampled light.
The true shutter values are **30.19 and 16.64**; the clipped estimates
are 30.18 and 16.63. Even the best common prediction must be off by at
least 6.77 on one. This is a state limitation, not a GGX approximation
error. A producer would need actual edge information and a way to
discover missed pieces. Neither is assumed available in the current
list. Do not infer an area result by blurring through a depth boundary.

## Bounded work for the sharp part

A pixel clipped by two strip edges and one wall has at most seven edges.
Let n be the **unnormalized affine** normal, z its positive axial
component, q = z / |n|, α = roughness², g = (n.x, n.y, α z), Q = g·g.
For this coaxial dielectric the pre-exposed specular term is

    [E .01 α² |n|⁴ / (π sqrt(q² (1−α²) + α²))] / Q².

Only the bracket is treated as slowly varying. Evaluate diffuse at the
geometric centroid. Use the ordinary centroid result when the maximum
vertex displacement in g is ≤5% of its centroid length. Otherwise:

1. Write Q = c + (p−o)ᵀ H (p−o) by completing the square, where H
   is the Gram matrix of g's slopes. For c > 0 the divergence of
   (p−o)/Q is **2c/Q²**, also for a rank-one H.
2. For a counterclockwise edge a→b, u=g(a), v=g(b), compute
   L = atan2(|u×v|, u·v) / |u×v|, the integral of 1/Q along the
   unit-parameter segment. Use the collinear limit for a tiny angle.
   Sum cross(a−o,b−o) L / (2c) to get J, the area integral of 1/Q².
3. The same L values give F = Σ (Δy,−Δx) L, the integral of ∇(1/Q).
   The Q⁻²-weighted position is o − H⁺ F / (2J) in the directions
   that vary. Use the normal there to evaluate the bracket, times J.
   The null coordinate is irrelevant to a rank-one normal field.

There is no inner sampling loop. At most two lighting sites and one
atan2 per edge **per convex piece**; plus clipping, moment arithmetic,
slope projections, and guards. No bound on piece count for general
overlapping transparent geometry. No speed comparison to a shader.
When dropping the transverse slope changes g anywhere on the polygon
by at most .001 times its minimum axial component, use the rank-one
model anchored at the centroid. The maximum discarded affine residual
is bounded by the maximum at the vertices. This fixed the ill case
(10.50 → 1.245 vs 1.247) without chasing a distant minimizer.

## Independent results and limits

The reference clips each scanline by signed distances at its endpoints,
not polygon vertices. Midpoint rows, two-point Gauss over clipped
subintervals, 3,072 vs 1,536 nominal cells per axis. Across these shots
the largest change in final codes was under .000004. This is a resolution
check, not a proof. It uses normalized point normals and the GGX and
Smith expressions, not the edge integral. Both paths share scene
parameters and final OCIO. FP32 refers to estimator arithmetic starting
from rounded setup inputs; film accumulation and display are shared.

| Case | Dense | Four samples | Smear | FP32 clipped |
| --- | ---: | ---: | ---: | ---: |
| Original foil | 24.191 | .002 | 24.191 | 24.187 |
| Shifted, r=.065 | 52.626 | 130.767 | 44.992 | 52.625 |
| Peak outside right edge | 7.713 | .002 | 3.744 | 7.712 |
| Peak outside left edge | 3.353 | .002 | 6.714 | 3.353 |
| Rotated 31° | 56.875 | .002 | 50.705 | 56.874 |
| Rotated 73°, tilted wall | 49.431 | .002 | 51.485 | 49.431 |
| Two-axis bright spot | 71.423 | 56.993 | 67.636 | 71.421 |
| Smooth bright control | 63.104 | 53.385 | 63.105 | 63.110 |
| Distant minimum, declined | 1.247 | 18.687 | 1.314 | **10.506** |
| Nonlinear normal interior | 17.103 | .002 | 25.424 | **44.861** |

The last two are failures, not omitted tails. An ill-conditioned
two-axis fit whose minimizer is over 256 pixels away fails the guard
and returns the centroid. In the curved case the true normal has an
interior bend not visible at its endpoints. Even FP64 integrates the
wrong model; smearing is closer by accident. The other 19 cases
had absolute errors below .007 codes here. The cost bound is not an
error bound. Varying view direction, grazing incidence, multiple lights,
normal maps, non-affine shading and acquiring real occlusion polygons
are outside the demonstration.

In the output, mask lists geometric and wall-visible bits, area is
before opacity, energy includes opacity, closed is wall-state reference
and estimate, methods reports both branches, calls and atan sum the
two states. From the root on an assigned Linux CPU with OCIO installed:

```sh
for stage in build check compare; do
  bash cpp/render/view3d/tests/placement/footprint/run.sh "$stage" || exit 1
done
```
