# How much of a changing W-3d sphere rim can we actually correct?

One serial 320×180 CPU witness, f30–32. The earlier
[three positives](../2026-12-20-sphere-transfer/RESULT.md) were
deliberately chosen to establish a transfer, not to estimate its
reach. The earlier whole-rim study measured **coverage**, not
visibility through the scene or colour. Here three questions have
different denominators: how much of the mesh boundary gets found,
how much can be isolated and how well the same pixels and adjacent
pairs reproduce independently integrated light.

## Freeze selection before using the reference

* The [driver](study.cpp) imports the mesh, camera, film and
  [centroid estimator](../2026-12-20-sphere-transfer/sphere_light.h)
  from `396f3ce65`. At each original R15 pose u=2j/15 use fresh
  [directed cuts and first moments](../2026-12-20-sphere-transfer/discovery.h).
  Take every touched square, even if all four lanes agree. Uncut
  poses on that union use current winding. No correspondence across
  poses, swept interpolation, new sample clock or changes to picks.
* The [guard](gate.h) must exclude every other draw even behind
  the sphere, with finite floor support over the pixel and shutter.
  It reuses the [per-draw chord bounds](../2026-12-20-axis-predepth/sweep.h),
  not the axis selector. Strict separation by a fixed convex
  combination of two pixel walls is also sufficient: each is
  nonnegative inside, and the common pad bounds the combination.
  Inconclusive triangles decline. For diagnostics only, inspect the
  actual stacks, projected overlaps and interior rays after the
  decision. A foreign first hit is evidence of interference; a
  projection alone is not. The opening wave before the sphere at
  f31 (190,122) must still be refused.
* [Population](population.h): independently visit the original
  full mesh every pose, verify its single star contour and integrate
  row spans and lane windings throughout the projected box.
  [Raster](raster.h) imports `3ad07d043:cpp/render/view3d/tests/placement/silhouette/geometry.h`
  lines 118–200. Include every fractional M192 exposure, every
  disagreement of R15 area or either four-point rule with M192
  area (1e−10 tolerance), and all R15 cut sites. M192 means the
  same 192 ideal temporal midpoints, not continuous truth. No claim
  on events invisible to both rules. The prior 596-site census
  also included other clocks. [Controls](checks.h) reproduce its
  squared errors for the retained rules without assuming the same
  site count. The per-pose cut, unanimous, edge and piece counts
  come from the earlier boundary experiment.
* For analysis only, tag cut cells on edges lost or joined between
  consecutive R15 nodes of a shutter, at the endpoint where the
  edge exists. These tags test transfer under actual changes of
  facing, including the f32 j2→3 flip. They never transfer an ID,
  normal or light to another time. This is contour membership
  turnover, not a change in connectivity of the object or proof
  for arbitrary curves, splits or mergers.

## Matched comparisons

Apply the same guard separately to undiscovered rim sites and
adjacent-only sites. Neither can gain a correction. On clear sites
only, [light](light.h) compares the actual four fixed lanes with
the conditional centroid estimate at the same eight times. One
closest sphere normal and the complementary floor per nonempty
region; invalid lookups revert to fixed at that pose. Reference
work bins original front triangles for just the requested sites,
one pose at a time, preserving face order. Check both area and
first moments, old positive controls where admitted, and sensitivity
to spatial quadrature at both clocks. No full-image lighting.

[Scores](score.h) use continuous film codes, RMS over all signed
components and peak absolute component, printed RMS/peak@frame:x,y.
Spatial residual = fixed or candidate minus clipped R15. Timing
residual = clipped R15 minus clipped M192. Their signed sum is
the total, not the sum of RMS magnitudes. Pixel byte misses are
strictly above one nearest-integer level. Better/worse compares
per-site peaks to 1e−6. Occupancy errors on blocked sites are
**geometry only**, not predictions of their visible contribution.

Each pair population is the union of both whole rims at the same
raster coordinates. Require clear support on both ends; count
unscored pairs by which side failed. Jumps are the later signed
error minus the earlier signed error. Two, one and zero active
ends are disjoint; turnover is an overlapping diagnostic subset.
Pooled transitions use toFrame=0. Separate the never-discovered
rim from the fixed-only neighbours outside the current rim. Do not
compare a filtered RGB score to an all-rim geometry denominator.

The runtime candidate would owe discovery, winding, gate traversal,
centroid BVH and light work and any fallback. Guard audits, extra
neighbours, diagnostic tags, full contour traversal, both quadratures
and matched baseline are comparison work. No timings or native
performance inference. One world, three small frame maps and
per-pose scratch; no dense pose archive.

## Reproduction from the integrated pin

On the coordinator's designated serial CPU job only, fresh private
scratch as TMPDIR, from the repository root:

```sh
set -eu
s=docs/doperpowers/ledgers/2026-12-20-sphere-transfer
r=docs/doperpowers/ledgers/2026-12-20-rim-census
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,126p' "$s/study.cpp" > "$TMPDIR/sphere_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$s" -I"$TMPDIR" "$r/study.cpp" -o "$TMPDIR/rim"
"$TMPDIR/rim"
```
