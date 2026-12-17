# Deep paths in a moving glass sphere

Private CPU-only [numerical probe](sphere.cpp). A curved boundary breaks
the [plate graph](../2026-12-17-layer-optics/README.md). But a homogeneous
sphere has another exact symmetry: successive internal bounces rotate the
surface normal through a **fixed angle** in the plane of incidence.

Use an isolated, perfectly smooth sphere (radius .9, index 1.52 in air).
Track prescribed rays under relative motion of camera, sphere and lighting.
Distant radiance is a directional quadratic plus a bright angular cap;
another cap masks just the bright term. No nearby occlusion, absorption,
dispersion, interference or polarization history. The model averages the
two Fresnel power coefficients at each encounter. This is not the response
of a general refracting object or a change to any existing W-3d material.

## Transport

Let a be the exterior incidence cosine and s the sine. At the first hit
use complex coordinates with the outward normal along 1 and the positive
incident tangent along i. The immediate reflection travels along w=a+is.
Inside the sphere t=s/n, b=√(1−t²). The next normal is at phase
z=(1−2b²)+2ibt. Snell's law at exit gives the kth outgoing direction
w zᵏ, k≥1. The reciprocal Fresnel terms are unchanged; immediate
reflection has weight R and successive interior exits have weights
(1−R)² Rᵏ⁻¹. After k exits, **remaining weight = (1−R)Rᵏ**, not Rᵏ.
This is why the deepest rays at grazing incidence also have less
transmitted energy per bounce. No amplitude or wave interference.

- Smooth angular radiance: its harmonics through order two are closed
  sums. Multiply harmonic m by R+(1−R)² zᵐ/(1−Rzᵐ), including the
  direct term. The zero harmonic is one.
- Cap contribution: restrict the illuminated and masking cones to
  angular intervals of this one orbit. Subtract the masking cap.
  Pick a short q for which q arg(z) is close to a multiple of 2π.
  Write k=j+mq, j=1…q. The remaining phase increment ε is **not**
  discarded. Intersect each resulting arithmetic progression with all
  relevant unwrapped copies of the illuminated intervals, and sum
  each contiguous geometric-weight run with expm1. The period search
  is charged. The approximation here is the tail bound of the cap sum,
  not a snapped phase or repeated earlier colour.
- Controls: direct rotation recurrence to residual mass ≤1e−12;
  same at 1e−7 with and without the smooth closed sum; eight exits;
  independent world-space tracing at moderate incidence, re-intersecting
  each chord, reflecting with local normals and refracting with actual
  Snell directions. All use the same incident scene and AgX display.
  The fresh recurrence itself is a strong competitor, not free reference
  data for the candidate. No general device or timing implication.

## What to measure

At each of six incidence cosines, use 48 positions under baseline,
recolour and angular mask edit. The stored record consists of the
integrated sky RGB and a scalar for visible directional source mass.
Recolour a source by re-evaluating that record, independently of the
mask edit. Compare to a rebuilt record. Do not use the old scalar
across the changed emitter mask. "wrong" counts differing packed RGB
triplets versus the deep point recurrence. Errors are RMS over RGB;
adjacent is the difference of signed packed errors for each stratum
within one version. Arc operations and transcendental functions are
not priced as point queries.

A near-grazing **ray** need not control an entire pixel. The second
experiment covers a 1-D radial strip at the rim of a sphere with
512-pixel projected radius, centering 512 sites along each strip.
Orthographic rays over each strip share a direction. Average linear
radiance before the AgX/sRGB conversion and compare against a coarser
128-site reference. This tests sensitivity of the reported errors to
radial integration; it is not full pixel reconstruction, antialiasing,
camera visibility or a delivered frame.
