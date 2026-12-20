# Can sparse internal boundaries improve final RGB?

Proposed CPU-only paired control. Original W-3d geometry, 13
mesh draws and materials, 320×180 and 1920×1080, frames 50–52.
No overlay, cards or preset changes. The challenger sees only
eight opening-preserving R15 poses: u=2j/15 of the half-frame
exposure, weights (1,2,…,2)/15. It must discover the cells, not
consume a dense reference mask or a list of known bad pixels.

### Failure controls before ranking

* At 320 f51 (109,174), independently established [green values](../2026-12-20-temporal-light/AXIS-SQUARE.md)
  distinguish dense four-ray time (156.88013) from the full
  square (150.50–155.40). Require the actual R15 four-lane
  baseline to reproduce 157.92525, the clipped reference to
  respect the square enclosure, the opening-to-closing top
  mass to reproduce .52465432 and four-ray top to give .6.
  Merging all draw-3 hits despite distinct normals would break
  this control even if the silhouette were exactly integrated.
* Independent clipping must find no missed genuine mixed cells
  in the eligible region and agree with sparse areas at R15
  times. Keep unanimous-lane failures: they are not blank.
* A geometric bar edge is not necessarily a visible edge.
  Require an actual foreground layer over a bar hit outside
  the mask; count the rejected cases. Any admitted R15 lane
  showing other layers is a failure. No correctness inference
  about whole-shot eligibility from the selected terminal strip.
* Report quality even if the challenger loses. Compare RGB with
  common positions, states and denominators; include peak,
  temporal changes and signed error. Charge discovery, fallback,
  light work, state and independent reference separately.

## Shared private source

[Driver](study.cpp), [independent integration](reference.h) and
[geometry](axis_geometry.h). The latter is an exact copy of
`4716ac3bf:cpp/render/view3d/tests/placement/silhouette/axis_geometry.h`,
blob `f8d9bfa6f0a97ed73fe48eedcdea73636dcd0e5f`. Derivation,
cost bounds and negative at `aaca54322` in `axis-geometry.md`
beside that header. This is a standalone experiment, not code
called by the engine. Input generator blob
`55da1ea0c2c92259df459bdbf7563c612a9e3ca3`.

For the coordinator on an authorized CPU lane only, from the
exact checkout root with a fresh private external scratch:

```sh
d=docs/doperpowers/ledgers/2026-12-20-boundary-light
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic \
  -I"$TMPDIR" "$d/study.cpp" -o "$TMPDIR/study"
"$TMPDIR/study"
```

Keep assertions on and the original
[scene/lighting headers](../2026-12-17-shot-ggx/world.h) and
`cpp/render/frame/colour/{agx.ocio,agx_contrast.spi1d}`. No
arguments or archived sample answers. A PASS checks controls,
not that any method won. The separate geometric discovery
receipt for the moving sphere is not an RGB result for this bar.

## Can the isolated estimator be used?

The candidate projects the six-sided **green Y-axis box**.
Only the +Z, −X and +Y faces can be visible here. Split all
three projected quad boundaries on grid lines, including
internal normal changes. Oriented line sums with cell-wall
closure give areas; uncut poses of the same pixels need only
point classification. Any invalid area sends the pixel back to
the original four rays. No moving pixel list is read from a
reference, no raster scan of the interior in the challenger.

The following **fixed-scene guard** is intentionally conservative.
Project the four corners of each discovered pixel onto z=0 at
both ends of the shutter. Require strictly descending rays with
axial-parameter z component below −.1, every intersection at
world Y>2.30 and within radius 5.99. The intersection is a
perspective image of the square with denominator of one sign;
the floor footprint is inside the hull of the four corners.
Each corner simply rotates around Z over the shutter. Radius
and ray z stay fixed; Y stays positive over this short arc and
is concave, so its minimum is at an endpoint. This keeps the
entire footprint on the finite floor with clip-plane margin.

In this frame range eye Y>6.84. All points to the floor exceed
Y=2.30. Other than floor and the bar, only the wave sheet can
reach that high: the moving sphere has Y≤2.6 sin(150°)+.3,
the torus radius about its centre is ≤1.851, the saddle has
horizontal radius ≤1.601√2, the stationary sphere reaches
2.101, the translated band stays below .1, the bowl and panes
below 2.201, and the other axes near zero. These bounds include
float vertex slack and survive triangle interpolation. The
wave has Y≤3 and z≥.849. By Y=3 a ray continuing below that
Y is at z≤3.2(3−2.30)/(6.84−2.30)<.494. This excludes the
wave for the **whole square and shutter**, not just 32 hits.
The guard must be reconsidered for any other scene or motion.

Outside the guard no isolated correction is allowed. We inspect
the complete scene stacks there for negative evidence, not their
colour. For example 320 f51 (160,124) opening lane 2 must hit
the upright axis strictly before the green top. The driver
charges these queries to `declinedAudit`. In a complete frame
the original path remains responsible for all declines; their
unchanged quality and rendering cost are **not** zero.

## Estimators, in premultiplied scene RGB before film

* `fixed`: four standard rays at each pose, intersected against
  all 13 draws via the original CPU BVH and direct triangle
  tests. Shade the actual hit. The guarded area is opaque.
* `strict`: weight each face's mean observed light at each
  pose by its area. The −X side and +Y end have the same
  ambient colour, computed once per frame. If a positive top
  or floor has no observation in that pose, revert the **whole**
  pixel to fixed. A colour stream without face ownership is
  insufficient. Require area >1e−9 for lit support throughout.
* `fill`: keep the same per-pose data; for each missing top or
  floor evaluate the known material with +Z normal at the
  pixel-centre direction in that pose, even when the centre
  actually misses it. This virtual shade is an approximation,
  not an extra scene traversal. No choice based on dense light.
* `one`: area only, independent of the four sampled colours.
  Accumulate top and floor mass. Use one virtual centre shade
  per nonempty lit region at existing pose j=4 (u=8/15) and
  the common ambient elsewhere. This challenges the need to
  keep any lane lights at all. It still needs discovery, the
  guard, and separate opening visibility if replacing a pass.
  It is not the hand-selected hit used for a single witness in
  [the earlier bound](../2026-12-20-temporal-light/CONDITIONAL.md).

These estimators share geometry. `strict` and `fill` need the 32
baseline shades and face-labelled reduction, respectively zero
or `fillExtra` more lights. `oneShades` excludes the shared dark
constant. As an add-on it costs these on top of the original
pipeline, not instead of it. The driver evaluates all arms in
one process, including audit-only readings and a second check of
the ambient material. Do not time that process as any one arm.

## Denominator and independent controls

Project the **original float triangles** with the world camera,
cull by winding, clip every front triangle separately to the
square by half-plane intersection. Audit the entire bar bounding
rectangle per R15 pose for missed mixed cells even outside the
guard. No edge-sum code, quad containment or sparse face areas
feed this calculation. Outside the guard this checks geometry
alone, not visibility. A triangle crossing an internal diagonal
alone is not a mixed cell. Ties/degeneracies in the sparse
projection throw, rather than being hidden as correct.

Inside the guard, integrate full floor light with 2×2 Gaussian
quadrature. Replace the floor on clipped triangles by adding
the face minus floor at the **same direction** using a three-point
quadratic rule per fan triangle. Use the original GGX and actual
AgX LUT in both paths. M192 uses 192 shutter midpoints with
that spatial rule. `M96` changes temporal density; `centroid192`
uses one sample per fan triangle and one for the floor. Neither
difference is a bound. `areaR15` uses high-order spatial
integration at exactly the eight candidate times. Its error
against M192 isolates the time schedule; `vsAreaR15` holds time
fixed and tests spatial reconstruction. Shared shading and film
are not an independent implementation of the renderer.

Per-frame and pooled rows cover **all discovered guarded**
pixels including any invalid-area fallbacks. Report subsets
with only internal top/side-or-end changes and no floor on any
pose, any unanimous four-lane pose despite a cut, and any
missing lit state. These overlap. Adjacent scoring uses the
union of both frames' discovered sets, requiring the guard in
both. The extra neighbours have an unchanged fixed estimator
when undiscovered and never participate in discovery. Their
baseline costs are `neighborAudit`. `jump` is RMS of the
difference of signed errors, `flash` its peak. Counts of
better/worse and worst loss compare per-pixel peak magnitudes
to fixed. RMS is over RGB components; peaks are absolute
component errors and byte metrics round to nearest, ties up.

Cost units are not interchangeable. Each discovery projects
64 vertices and splits 96 directed segments before map
reduction; the guard needs at most eight plane samples per
union pixel. `cellPayload` is just keys and eight area records
per cell, excluding map nodes, per-pose cut maps, split vectors
and allocator overhead. Also charge three quad containments
per uncut pixel-pose and all edge pieces. The harness holds
three geometry frames for adjacent diagnostics, and one extra
f51 geometry control runs before the study. Reference bills
include both spatial rules when shading, even on M96/R15.
No native rounding, overlays, GPU costs or full-shot ranking
follow from this small CPU experiment.
