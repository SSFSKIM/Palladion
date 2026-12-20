# Does the transmitting-rim correction travel beyond one patch?

One population, W-3d mesh at 320×180 f31 and f32. Compare on
**all 360 adjacent pairs**, including those previously refused.
The [patch](../2026-12-20-mixed-rim/RESULT.md) showed only a
uniform wave and two visible orders at its centre. It cannot say
whether splitting the wave matters or a centroid represents a
changing background. This study keeps the clocks, world, film and
positive quadratures fixed. No other frame, rollout or timing.

## Population and arms

The [driver](study.cpp) selects both R15 cut sets from fresh mesh
contours before running any dense geometry. Their 377 pixel-frames
are the **only** candidates. The original [census](../2026-12-20-rim-census/README.md)
supplies the scoring denominator, not a mask for correction:
391 rim sites including 14 missed cuts, plus 329 outside-rim
neighbours. It also checks the previous frame counts. Label old
eligibility by the unchanged through-floor cone test. The earlier
226 clear cuts and 151 declines (115 wave stops, 36 torus stops)
must remain separate. These stops are in draw order, not layers.

* Fixed: four actual scene rays per pose.
* Prior: correct only old clear cuts, otherwise fixed. On clear
  cuts the virtual background is the floor. This reconstruction
  uses the new ray route, not a work-count estimate of the old one.
* Uniform: correct on dry or fully wet pixel-poses only, fixed on
  spatially partial ones. Changes between entirely dry and entirely
  wet instants are not spatial splits.
* Split: additionally use joint moments where a pose is partial.
  All policies retain fixed on misses and adjacent-only sites.
  A failed attempt falls back on that pose, not the whole frame.

[Prefix certificate](PREFIX.md) and [clip](gate.h) from `ccbf203c4`.
The actual Y=3 mesh row gives positive convex strips in local
pixel coordinates. For sphere S, wet set M and J=S∩M compute area
and raw x,y moments. [Intersect](moments.h) partial strips with
the fan of directed edges about the projected sphere centre.
The full-cycle audit establishes a single star contour at each
pose; no convex hull approximation or edge correspondence.
Disjoint, coincident and crossing masks check the intersection.

[Shading](light.h) from `8e64c465c`. A wet ray sees one wave
before the sphere or background. In partials, for opacity α the
weights and moments are αM for the wave, S−αJ for the sphere,
and unit square − αM − (S−αJ) for the ordered background. Sample
each nonempty term at its own centroid. Remove the wave from
the transmitted rays and the sphere from the virtual background.
Uniform poses keep the earlier two conditional full-stack rays.
The complement can contain several depths, draw IDs or different
orientations. No centroid is guaranteed to stand for them.

## What would falsify the transfer

[Ordered verification](ordered.h) uses the projected-triangle
reference from `0ee3dc48f` with optional wave presence. The
[partition](fast_partition.h) skips disjoint cells and triangles
behind an already covering opaque face only when the corresponding
affine sign holds over the entire polygon. Otherwise retain the
same occupancy splits, reciprocal-depth order splits, original
front/back shading and two quadratures (three and twelve points
per fan triangle). Compare independent fixed lanes, sphere, wet
and joint area/first moments before interpreting colours. All
360 pairs get a reference, not just accepted or profitable sites.
Report sensitivity; it is not a continuous-error bound.

A benefit on old clear or constant-suffix sites alone would not
establish transfer. Check RMS, peaks and largest losses on the
prior refusals, especially genuinely mixed backgrounds. The
uniform-only control isolates the value of partial splitting.
A zero partial count would not support paying for it. Failure
to reduce spatial error or creating larger flashes despite
accurate moments would implicate radiometry or the suffix, not
necessarily wave detection. The unsampled arrival at f32 (202,136)
remains outside the correction.

## Reading and pooling slices

Each completed slice prints per-group statistics. For each
`sum/peak@f:x,y`, add the **raw sum of squared components**,
divide by three times the summed n and take the square root.
Take the maximum peak or loss with its location; sum counts.
Missing groups have n=0. No averaging of slice RMS. `fixed`,
`prior`, `uniform`, `split` are continuous film errors vs M192;
the same names with 8 compare to the clipped R15 integral.
`clock` is clipped R15 minus M192. `wave`, `ball`, `back` are
the split **scene-linear** errors by transmitted term vs clipped
R15; `fixedBack` is the corresponding fixed baseline. They
are not post-film errors. Pair scores difference signed errors,
later minus earlier. Byte counts only apply to pixels. Better
and worse compare split vs fixed, splitWon/Lost vs uniform,
by peak error with tolerance 1e−6.

* Pixel groups: rim = cuts + miss; cuts = clear + new; new =
  waveStop + torusStop. Neighbour is outside the current rim.
  Wet/dry/toggle/partial partition the cuts, using 1e−10
  at the wet endpoints. JointCuts requires simultaneous partial
  sphere and wet areas at some sampled pose. Other subsets overlap.
* Signed suffixes list ordered draw IDs through first opaque on
  non-sphere regions, omitting the wave; negative means back face.
  Count distinct paths of area >1e−9 per pose. Varying means
  more than one path over either clock; multi means simultaneous
  paths on one pose. OrderOrSideOnly detects distinct paths with
  the same unsigned multiset. Probe counts classify paid
  complement rays against R15 areas; otherMass is the weighted
  exposed area **not** following the sampled sequence. No oracle
  information is used for selection. Peak details e0/e2/e3/e4
  are fixed, uniform, split and clipped R15 minus M192.
* OldPairs and lostPairs partition all pairs by prior eligibility
  of both ends (215 / 145). NewPairs requires at least one newly
  corrected site; fixedPairs has neither end active. ChangePairs
  compares the dominant exposed path when present at both ends
  on M192. Other pair groups overlap.
* Add the per-slice light, gate and intersection bills. Discovery,
  full census and their controls repeat identically for slicing:
  charge discovery **once** per frame, not per slice. Fixed-only
  rows are outside candidate totals. Shared collection, sorting,
  retries and other geometry work matter; no native speed claim.

## Serial reproduction

Integrated source pin, coordinator's private scratch as TMPDIR,
from repository root. The first two includes are prior sources
through their namespace and header boundaries. Keep the include
path for rim-census **before** sphere-transfer; the new driver
uses its own adjacent headers. One executable, no timed loop.

```sh
set -eu
s=docs/doperpowers/ledgers/2026-12-20-sphere-transfer
r=docs/doperpowers/ledgers/2026-12-20-rim-census
t=docs/doperpowers/ledgers/2026-12-20-rim-transfer
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,126p' "$s/study.cpp" > "$TMPDIR/sphere_base.inc"
sed -n '1,20p' "$r/study.cpp" > "$TMPDIR/rim_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$r" -I"$s" -I"$TMPDIR" "$t/study.cpp" -o "$TMPDIR/transfer"
"$TMPDIR/transfer" 0 30
```

Arguments are zero-based START and COUNT in lexicographic (x,y)
order. The example is only [0,30). Continue on disjoint slices
under the coordinator guard up to 360. Each invocation verifies
both endpoints with pose-local scratch. Count only complete PASS
ranges, and name the ranges if incomplete.
