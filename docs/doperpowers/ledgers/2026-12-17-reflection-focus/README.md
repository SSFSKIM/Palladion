# Where should a glossy highlight focus?

**FOCUS1.** One infinite opaque plane with no motion, depth edges,
transparency, sampling of pixel area, obstruction or geometry missing
from the pinhole image. Sweep focus in nine instantaneous steps.
The [probe](focus.cpp) tests information needed for a scene-linear
large-bokeh gather (Phase 1 studio visual core A3), not production code.
The [actual W3d crop control](SHOT.md) finds much smaller directional
errors when all the off-axis hits are supplied.

## Thin-lens convention

Shared with the two-plane geometric aperture study. Let u be a point
uniform on the unit disk, positive x right, physical lens position
R u in metres. With focal length f in pixels, focus distance F and
positive forward depth Z in metres, a feature moves from its pinhole
position by

    f R (1/F − 1/Z) u     pixels.

A gather reads at **minus** that offset. Here f = 1200 px, R = .025 m,
Z = 1 m, d = 1/F = 0, 1/8, …, 1 m⁻¹ (0 means focus at infinity).
In the code K is f, R is the *product* f R, and the local f is d.
At pixel p the ray sees the surface mark at pinhole coordinate
s = p + 30(1−d)u, but its **direction** is the pinhole direction
q = p − 30d u. In particular, at F = 2 the projected shifts are −15u
for the mark, +15u for the reflection. With f = 500 px, R = .004 m
as in the geometric study, those would be −u and +u. The probe also
checks rays from the lens to the focal plane in 3D.

## A pair no colour-and-depth gather can resolve

Use a black dielectric plane, constant normal facing the camera
and a directional light along the same normal. Let G(p) be the
GGX specular response at view direction normalize(−p.x,−p.y,f)
from the [double Tier-1 control](../2026-12-17-shot-ggx/film.h),
roughness .06, with light power chosen for peak 6. A red emissive
mark on the plane is painted with exactly this **spatial** profile;
the **angular** response is lit in blue. Add a constant .02 pedestal
to each channel. The second scene swaps red and blue. This is a
constructed lighting isolation, not a W3d asset.

With a pinhole, s = q = p. Both complete continuous films, including
all colours and depths, agree everywhere at every focus setting.
With the disk their red and blue channels (less the pedestal) are

    (mean G(s), mean G(q))      vs      (mean G(q), mean G(s)).

An estimator given only the shared pinhole inputs must miss at least
half the maximum **post-film** separation on one scene by the triangle
inequality. Even if told which scene, one scalar blur shared by RGB
always produces equal red and blue in scene light. Its worst channel
error is at least half the linear separation. This latter bound allows
a different, even omniscient kernel at every pixel. At d = .5 both
disk marginals coincide; this clean case alone cannot distinguish them.

## When two blurs are not enough either

Add a coating mask M(s) = [s.x ≥ −.5] on the blue response only.
No geometry or depth changes. The correct blue contribution is now
mean M(s)G(q). The other two possibilities tested at converged
quadrature are

- separate pinhole lobes, shift the reflected one as a unit:
  mean M(q)G(q);
- gather the coating and the unmasked response separately and multiply:
  mean M(s) × mean G(q).

The latter is exact at both ends of the pull (one factor constant),
but in between it loses covariance. At d = .5 the two coordinates
are on **opposite** sides of p. The wrong sign would make them the
same even though the two marginal blur radii are exactly correct.

## Measurement

[Recorded CPU output](focus.txt), code `6b4b3873a`, modes
`build focus` then `focus`. Use 33×9 point sites on x = −32:2:32,
y = −16:4:16, all nine focus settings. Integrate scene light before
AgX and sRGB. No pixel filter. Reference: map the disk to (sin θ,
t cos θ), θ ∈ [−π/2, π/2], t ∈ [−1,1], weight cos² θ/π. Split θ at
both coating boundaries and apply 96×96 Gauss–Legendre on each piece.
Refinement from 48×48 changed checked outputs by ≤2.72e−9 continuous
display codes. Both rules together used 117,158,400 profile evaluations
on the sweep. The independent centre integral (65,536 equal area rings)
differed by ≤1.41e−9 linear, and the explicit ray checks by <6e−12.
The analytic disk-segment mass is checked separately. Numerical
sensitivity checks, not guaranteed error bounds.

**Even with exact surface depth**, the matched uncoated pair forces
a miss of at least **37.88 continuous codes** on one scene somewhere
within the sampled sweep. The scalar-kernel lower bound on the mixed
scene alone is **2.77 linear**. At surface focus, on axis, the mark
is still 6 but the reflection falls to .45962. Their roles reverse
at infinity focus. The size of the loss matters: repeat just this
axis comparison at roughness .35, rescaling incident light to keep
peak 6; the reflected average is 5.9400. Half the on-axis display gap
is then .111 instead of 34.39 codes. This is a sharp-highlight
stress case, not evidence of this size of error on W3d materials.

On the masked sweep at F = 2 alone, even converged separate-lobe
blurring misses by up to **74.20** codes; the product of converged
means misses by **45.65**. The exact centre happens to be symmetric;
the failures are off-axis. A denser control line (all integer x from
−32 to 32, y = 0) gives separate-lobe peaks 75.04 codes here and
10.40 with f = 500 px, R = .004 m and the same angular profile.
At both scales, zero-aperture light, surface mark at Z = F and angular
term at infinity focus agree with the appropriate pinhole values to
<5e−14 linear on that line.

## Equal texture-query comparison

Use 64 bilinear queries per site and setting, float lattice inputs
and double arithmetic. Points on a golden-angle spiral, radius
√((j+.5)/n) on the unit disk, no image feedback. One blur gets n = 64;
two fields get n = 32 at s and 32 at q, using the same pupil point
for each pair. Keep the signed offsets, even though an ideal disk
blur alone is invariant to the sign.

- Surface and far apply one blur to the whole pinhole signal. The
  clairvoyant comparator chooses the lowest display squared error
  per output among **nine** single radii 0:3.75:30. It gets the truth,
  is not limited to physically plausible depths for that pixel and
  is not an optimum over continuous radii. It can reuse the same nine
  integrations over all nine settings on this frozen pinhole field;
  it still needs nine choices scored per output.
- Split gathers the mark and the already masked lamp at their two
  coordinates. Product uses the unmasked lamp times average coating.
  **Joint** multiplies the coating and lamp at each pupil point
  before averaging. Fresh uses the same 32 pairs but evaluates both
  profiles and the hard mask analytically rather than interpolating.
  Converged split and product use reference quadrature, not this budget.
- Report RMS and maximum continuous 0–255 channel error, RMS error
  of differences between consecutive focus settings, and count of
  sites × settings with any rounded channel wrong by >1 out of 2,673.

| coating | method | RMS | peak | difference RMS | >1 |
|---|---|---:|---:|---:|---:|
| uniform | surface | 23.88 | 88.58 | 9.37 | 2431 |
| uniform | far | 24.06 | 87.73 | 9.45 | 2432 |
| uniform | best of nine | 16.86 | 53.70 | 7.68 | 2417 |
| uniform | split = joint | 2.32 | 19.96 | 1.17 | 1380 |
| uniform | fresh | 2.34 | 20.12 | 1.19 | 1392 |
| edge | surface | 21.61 | 102.63 | 10.35 | 1995 |
| edge | far | 32.55 | 109.98 | 13.97 | 2544 |
| edge | best of nine | 12.89 | 61.63 | 8.09 | 1979 |
| edge | converged split | 21.33 | 180.64 | 10.94 | 1627 |
| edge | split | 21.57 | 179.52 | 12.06 | 2169 |
| edge | converged product | 5.87 | 55.77 | 3.49 | 759 |
| edge | product | 6.53 | 60.47 | 3.95 | 1614 |
| edge | joint | 2.18 | 19.96 | 1.29 | 1332 |
| edge | fresh | 2.24 | 20.12 | 1.44 | 1353 |

### What that costs and what it buys

171,072 texture queries per finite gather over the sweep. The single
137² lattice shared by the experiments holds G, M and MG, 225,228
bytes after 18,769 profile evaluations and mask tests. Here the print
and unmasked lamp can reuse one G by construction. Single and split
need only G and MG, joint and product only G and M (150,152 bytes
each if stored as two floats). Joint adds a multiply per pair; fresh
instead uses 171,072 profile evaluations and 85,536 coating tests,
no lattice. No texture compression, native cache, timing or visibility
work inferred from tap counts. Geometry and lobe identity are given;
no method discovers them. A real coating needs the underlying lobe
where the pinhole value vanishes: **585** outputs with centre outside
the coating receive some reflected light. A change to light direction
can invalidate the angular table but not the print. The compact shared
G and this one-plane construction do not generalize for free.

**Keep a directional-light focus witness separate from a geometric
reveal test.** For a uniform plane, even exact primary depth is the
wrong blur depth for this reflection. A split into surface and angular
fields resolves the clean case by construction. At a coating edge
the two fields need the same lens point, not independent blurs.
The 32-pair reconstruction still has a 20-code peak, comparable to
fresh sampling: no evidence for adopting a preset, relaxing a render
key or claiming a speedup.
