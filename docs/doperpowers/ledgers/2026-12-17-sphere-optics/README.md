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

## Results for individual rays, f15f25ca7

[Measurements](orders.txt). From checkout root on a coordinated eng3 CPU turn,
`bash docs/doperpowers/ledgers/2026-12-17-sphere-optics/run.sh JOB`. Jobs
`build`, `leak` (deliberately ignore the mask; expected exit 1), `run`, `rim`.

**Reject a short fixed path limit, but keep the cheap direct recurrence
as the baseline.** The strongest misses were not on the ray with
the largest number of exits. The grouped sum matched all 864 packed
values of the tight rotation control (max linear difference <2.2e−13).
The independent world path checked the first four cosines, maximum linear
RMS difference 2.5e−11; no world verification on the deepest two.
Storing 48 records (1,536 B) at a cosine let all recolours match fresh
linear bits. The angular mask must be reapplied: ignoring its movement
missed by 112.49 codes at cosine .054, even though only three of 48
positions there changed packed value. Reusing identical records for
unaffected frames has not been priced. No render key generation.

| Cosine | Tight exit count | Eight exits, packed peak | 1e−7 peak | Period trials / starts / powers, 144 rays |
|---|---:|---:|---:|---:|
| .62 | 11 | 0 | 0 | 1,419 / 387 / 14 |
| .19 | 27 | 5.32 | 0 | 3,483 / 516 / 26 |
| .054 | 87 | 73.04 | .58 | 11,223 / 516 / 100 |
| .012 | 362 | 86.10 | 0 | 33,024 / 1,419 / 386 |
| .002 | 2,005 | 33.79 | 0 | 33,024 / 1,419 / 2,134 |
| .00025 | 14,589 | 3.37 | 0 | 33,024 / 9,030 / 4,898 |

On a **one-pixel radial strip**, eight exits still missed by 65.39 packed
codes (RMS 17.15), not a single-ray anomaly. The 1e−7 recurrence matched
packed on all three strip widths and is the practical challenger. At
one pixel the grouped arm takes 2.71M period trials plus 189k starts
vs 3.52M tight reference directions. These are not equivalent operations.
The tiny-cosine case alone does not justify the search. 128 vs 512
midpoints differed by 1.83 codes at peak here, **6.58** across the
eight-pixel strip. Resolve the spatial quadrature before concluding
that tiny differences between path limits matter.

## Integrate the exit's radial support instead

[Radial study](radial.h), [measurements](radial.txt), 5ce43e4a4 jobs
`build`, `fold` (expected exit 1), `radial`. In the plane of incidence
use the basis pointing outwards across the image and along the camera ray.
For a strip of normalized radius width w, let c be the exterior incidence
cosine and s=√(1−c²) the radial coordinate. Integrate with weight c/(sw).
The kth exit's angle measured from the outward image axis is

    ψₖ(c) = π/2 − 2 asin c + 2 k acos(s/n).

**There can be two images of one light edge.** For k≥2 split at the
stationary point √((n²−1)/(k²−1)) if inside. Intersect each monotone
image with the visible angular intervals. Invert the surviving endpoints,
then integrate the smooth weight in c with four-point Gaussian quadrature
and panels limiting the range of the Fresnel exponent. For order 17 a
test arc strictly above the minimum but below both endpoints had mass
.0000294828 vs .0000294842 from 262,144 independent midpoints. Without
the split the interval disappeared.

### How much energy can late orders carry?

Here c≤.177 and n=1.52. With h=√(n²−1+c²), the larger Fresnel power
coefficient is ((h−c)/(h+c))² ≤ exp(−4c/n). Also 1−R ≤ Cc, with
C=2(1+n²)/√(n²−1), by expanding both terms. For the cap only, integrate
(1−R)Rᴷ over the radial strip and bound 1/s by 1/(1−w). Extending
the exponential integral to infinity gives a per-channel radiance bound

    2500 × 2C (n / (4K))³ / (w(1−w)).

Separately clip each deep order to the range in which the bound on
Rᵏ⁻¹ exceeds 1e−15, adding ≤2500 K × 1e−15. These bounds omit
quadrature and floating-point error. The smooth sky uses the infinite
harmonic sum under radial quadrature. Select K by a .00025 linear
cap-tail bound; this is a probe budget, not a display criterion.

| Radial width | K | Late bound | Linear RMS, refine quadrature | Linear RMS, double K | Peak code error of first 64 cap exits |
|---|---:|---:|---:|---:|---:|
| .25 px | 2368 | .000245 | 2.58e−6 | 4.60e−8 | 5.32 |
| 1 px | 1504 | .000239 | 6.60e−7 | 4.50e−8 | 1.83 |
| 8 px | 768 | .000228 | 8.25e−8 | 4.63e−8 | 0 |

Increase both cap and sky quadrature by four at fixed K; then double
K at that higher quadrature. Both changes left all measured packed
values unchanged. Independent 4,096-midpoint sums at 1e−10 path
tolerance matched all packed values at .25 and 1 pixel; they differed
at two positions (peak .816) at eight pixels. The one-pixel track costs
251,244 phase boundary evaluations, 156,256 bisection steps, 31,808
Fresnel weight evaluations and 384 sky evaluations for 48 frames.
Independent 512 and 4,096 midpoints required 2.89M and 23.28M
direction evaluations. Expensive transcendental evaluations preclude
a speed claim. Reuse potential: all of the radial phase function,
including the fold, is independent of moving environment and view
for this sphere and footprint. Only the angular intervals move.

## Can the camera and lighting change without re-solving the sphere?

**Yes for a fixed radial footprint in this model.** A [compiled angular
energy table](transfer.h) can serve the whole motion track. It depends
on the sphere's index, normalized radial footprint, model and numerical
recipe, not camera orientation or mask motion. The radial basis is
reoriented at lookup. Do not reuse when the projected size changes the
normalized footprint. The table has not been tested for finite-distance
backgrounds, non-spherical glass or pixel shapes in two dimensions.

At each order, split at the fold and adaptively approximate its cumulative
mass as a function of angle, splitting in **incidence cosine**, not angle.
Test whether the partial masses through the midpoint and two quarter
knots agree with a straight cumulative segment. Bound the width in
Fresnel-exponent space as for radial quadrature. Segment contributions
are angular densities with two signed slope events, wrapped at 2π.
Sort and sweep the events into one piecewise-linear cumulative function.
Accumulate the sweep in long double on this CPU; store knots as doubles.
A visible arc now costs the difference of two endpoint lookups. The
quadratic sky takes two stored complex harmonics rotated into the
current orbit frame. Tolerances guide splitting, **not** a bound on
total approximation error. It is a different numerical estimator.

[Table results](transfer.txt), 4abfb3ab9 jobs `build`, `table`. Compare
to the higher-order radial integral at 2K, not the direct 512-midpoint
approximation. Beyond the 48-position test, sweep one endpoint of a
narrow arc over the stationary point of order 22 at one pixel and
order 9 at eight pixels. 101 positions, spacing independent of knots.
The uniform control linearly resamples the compiled cumulative function
at equal angular intervals with the **same knot count**, not the same
bytes; a uniform grid stores ordinates only. This isolates interpolation
damage **after** compilation. It is not an independent optimal uniform
construction or a measurement of its cold cost.

| Width / tolerance | Knots | Logical bytes | Motion: differing packed triplets, adaptive / uniform | Fold: peak codes, adaptive / uniform |
|---|---:|---:|---:|---:|
| 1 px / 1e−6 | 63,064 | 1,009,064 | 0 / 1 | 0 / 1.29 |
| 1 px / 1e−8 | 182,572 | 2,921,192 | 0 / 0 | 0 / 1.15 |
| 8 px / 1e−6 | 33,859 | 541,784 | 0 / 0 | .577 / 5.80 |
| 8 px / 1e−8 | 105,214 | 1,683,464 | 0 / 0 | 0 / 5.80 |

At 1 px / 1e−6, 84 endpoint lookups over 48 positions used 1,343 binary
search comparisons plus interpolation, cap construction and sky evaluation.
Capture cost 152,183 phase evaluations, 1,064,888 weight evaluations and
2,548,534 sort comparisons. The temporary event vector alone occupied
2,097,152 bytes of capacity; the final logical size excludes spare storage.
The cold work does not suggest compiling a table for a single short track.
For repeated lookups the real question is how many rays share the exact
footprint. The correct geometry contract matters more than the apparent
savings: a table that blurs through a fold gives the wrong image even if
it worked under the first camera.
