# A transmitting wave over the moving rim and its exposed background

One small W-3d CPU control at 320×180, f31. The [earlier refusal](../2026-12-20-rim-census/ORDER.md)
at (190,122) masks a large spatial occupancy error, not just a
timing problem. Does a full front wave make the isolated
correction transferable if the **actual ordered remainder** replaces
the floor? Test the centre and its eight neighbours, including
uncut sites. No claim for the rest of the rim or an application
to a different stack.

## What is certified and what is sampled

[Gate](gate.h) at `c07d6c079`: over each square and the entire
shutter require a single wave before any other hit and no
intervening layer on paths to the sphere. The proof uses the
outer row, monotonicity and height bounds on the actual mesh.
The negative at (190,127) must refuse and demonstrate different
wave counts on two real opening rays to the **same opaque draw**.
Apply no mixed correction to a refusal.

[Candidate](light.h) at `81b27251a`: actual scene intersections,
sorted and composited to opacity. Use the original fresh sphere
area and first moments at R15 from `396f3ce65`. For each nonempty
region evaluate its own wave and ordered remainder at its
conditional centroid. On the complement remove only draw 5,
because the centroid may be outside that region. A missing
covered normal or invalid centroid retains the original four
lanes for that pose. Neither a constant wave light nor a constant
suffix is assumed. The standard lanes keep all draws. Resolve
scene-linear RGB over the shutter before AgX. The [driver](study.cpp)
finishes both estimates before reference integration.

## Independent visibility and light integral

The [reference](reference.h) projects object box corners directly
and then original triangles, not camera-plane collection, direct
rays or contour masks. All depths must be in range. Apply the
same opaque backface convention; translucent backfaces contribute
with flipped normals. For projected barycentrics b, interpolate
1/z and normal/z affinely. Normalize the latter. The common
denominator cancels.

[Partition](partition.h) starts with the pixel square. For each
projected triangle, successively cut by the three inward walls.
The rejected pieces keep their original lists, the intersection
gains that triangle. Empty overlap does not subdivide the square.
Inside each resulting convex polygon, split again on every
crossing of two reciprocal-depth functions. Now depth order is
constant except for ties of zero area. Sort front to back (larger
draw ID first at equal depth), find the first opaque hit and
compose **back to front**. This fixture has no coincident
copies of a face from one draw on a positive area. It is not a
general solution for coincident geometry.

Each convex fragment is fanned. Integrate at three symmetric
barycentric points per fan triangle, and separately on its four
midpoint subtriangles. Use the finer rule for comparison and
report their difference as sensitivity, not an error bound.
Areas ≤1e−13 are numerical slivers; charge skipped or removed
mass and check partition conservation. Verify a synthetic depth
reversal, two correlated masks, independently projected fixed
lanes, sphere area and moments and the prior M192 area. At the
focus require two or more torus hits on the exposed complement;
report the complete observed orders and integrated fraction for
each instead of building in a fixed number of layers.

Report RMS/peak in continuous 0–255 film codes. Fixed and region
are compared on identical sites. Spatial is against the ordered
reference at the same eight R15 poses, timing compares that
reference against the same integration at 192 shutter midpoints.
Report cut union and uncut neighbours separately. A constant
prefix refers to **order** and material opacity, not to the
shaded light or to an attenuation of post-film codes. The
per-pose witness terms include transmission but not area;
per-clock reference terms include both. Charge full geometry,
collections, hit sorting, shading and retries. The partition
and fixed-lane registration audit are verification only.
No hardware timing, preset, overlay, pick or renderer change.

## Reproduction

Coordinator only, one serial Linux CPU job with private fresh
scratch as TMPDIR. Same W-3d extraction as the rim census.

```sh
set -eu
s=docs/doperpowers/ledgers/2026-12-20-sphere-transfer
r=docs/doperpowers/ledgers/2026-12-20-mixed-rim
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,126p' "$s/study.cpp" > "$TMPDIR/sphere_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$s" -I"$TMPDIR" "$r/study.cpp" -o "$TMPDIR/mixed"
"$TMPDIR/mixed"
```
