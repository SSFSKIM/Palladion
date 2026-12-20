# Does sparse coverage transfer to a moving, lit curved mesh?

**Test the left rim of the original W-3d sphere, not a circle or
a polygon with fixed corner identities.** At 320 f32, (173,138)
and (174,138) span a real change of silhouette edges. The latter
has a lit hit whose view cosine more than halves. Include a
lower-rim positive where the emission dominates a demonstrable
eight-code blue miss and a neighbouring-frame negative where a
translucent wave is genuinely in front.

Combined source 396f3ce65, private CPU witness control. Mesh-only
W-3d, no overlay, cards, render-key, device or preset changes.
The coordinator's Linux CPU run [passed all controls](RESULT.md).
[Geometry](discovery.h) imports the projection, mesh and discovery
from `91ac35e04:cpp/render/view3d/tests/placement/silhouette/{geometry.h,boundary.cpp}`
and adds first moments as derived at
`8cb6c9158:cpp/render/view3d/tests/placement/silhouette/boundary.md`.
[Radiometry](sphere_light.h) is the unchanged 3ab52cf77 header.
It uses [the original 13-draw world](../2026-12-17-shot-ggx/world.h),
[light and film](../2026-12-17-shot-ggx/film.h). No axis admission
test. The [driver](study.cpp) knows the four witness coordinates,
not a reference list of edge hits.

## What was known, what has to be tested

The earlier locked CPU comparison matched 11,984 directed edges
over 72 R15 poses; area agreed within 7.62e−14, 9,426 of 21,384
partial pixel-poses had unanimous fixed masks. Those counts
establish a **single-pose area** technique on this mesh. They say
nothing about radiance, centroid reconstruction, transparency in
front of the sphere or a correspondence between times. In
particular the angle test for this mesh is not a generic detector
for a character or deforming surface.

At each of the eight existing times u=2j/15, extract fresh directed
edges. Split into pixel pieces and accumulate area and two first
moments by wall closure. Use centre winding on uncut witness poses.
No nearest-edge matching, previous-frame history or interpolation
across a change of facing. For verification only, require the full
front-triangle mesh to have a single star contour and compare its
directed edges, reproduce archived f31 and f32 totals and check
[synthetic first moments and a real flip](controls.h). Lost and
joined counts compare directed identities at consecutive poses;
they are not counts of all continuous events.

For each admitted pixel compare:

- Original four fixed lanes at each R15 time through the full
  scene, with unrounded lane lighting.
- Per pose one actual closest sphere hit at the **covered region's
  centroid** via its object BVH. Light the floor virtually at the
  complementary centroid. Weight by computed areas and combine
  before film. Invalid centroid or missing sphere hit falls back
  to fixed for that pose. A centroid of a nonconvex region need
  not even be inside it.
- Independent front-triangle clipping, shading interpolated
  normals divided by depth then renormalized, with 16 subtriangles
  per fan triangle and three points per subtriangle. Integrate
  the whole floor independently and subtract it at the covered
  points. Compare at R15 **and** M192 to distinguish spatial and
  shutter error. Repeat the spatial arithmetic on four subtriangles
  at those same times as a sensitivity check, not an error bound.
  M192 is the same 192 ideal temporal midpoints, not continuous
  truth. No new reference poses.

Check both candidate area and first moments against the triangle
route. Camera, original geometry, material equations and film are
shared; this is not an independent engine implementation. The
candidate does not use the dense normals or reference integrals.
The current probe charges the full geometry pass once per frame,
witness queries separately and all per-witness reference work.
It does not time rendering or establish device throughput.

## Why isolation is valid here, and not at the rejected site

For the fixed fixture, every ray has a finite opaque floor. At
a fixed z, the square projects inside the convex hull of its four
corners because the perspective denominator has one sign. During
the exposure each projected corner undergoes the same rotation
about world Z through Θ=π/240. Pad each opening coordinate by
Θ times its horizontal radius plus 1e−7. A ray between two
horizontal planes is the linear interpolation of its endpoints.
The [guard](study.cpp) checks these enclosures, not four lane
samples. Here are outward bounds at f32:

| Pixel | min Y at z=0 | max X at 0… .04 | min Y at 1.05 | max abs X at .84…1.05 |
|---|---:|---:|---:|---:|
| 173,138 | .9410 | −.2231 | 3.0431 | .1713 |
| 174,138 | .9444 | −.2512 | 3.0455 | .1521 |
| 181,148 | 1.5509 | −.3225 | 3.4530 | .1036 |

- z=0 corners are within radius 5.99. Y−1.75z exceeds .89 at
  both eye and floor, hence on the entire segment. This excludes
  the other static sphere (support ≤1.2−1.75×1.4+.901 hypot(1,1.75)),
  the saddle (≤1.601√2−1.75×.959), band (Y<.051, z>1.24),
  panes (Y≤2.201, z≥.799), red and upright axes. For the bowl
  maximize y−1.75(.3+.2y²), below .20. The green bar is excluded
  separately by X<−.021 through its full z range.
- The spinning torus has a major circle of radius 1.4 in the
  plane normal to n=rotate((.3,.2,1),3πt) Z, plus tube radius
  .45 about centre (0,0,1.3). For f32, n.z>.920, n.y<.391 by
  Rodrigues' formula over 288°…292.5°. Thus its support is at most
  −1.75×1.3 + 1.4 sqrt(1+1.75²−(1.75×.920−.391)²) +
  .45 hypot(1,1.75) <.880. For f31 use .902 and .429 over
  279°…283.5°, giving <.951; require >.96 there. Linear support
  bounds on vertices survive interpolation, with float rounding
  well inside the slack.
- The wave has z≥.849 and Y≤3. Higher than 1.05 the ray is
  already past Y=3 towards the eye. Between .84 and 1.05 it
  has |X|<.20. Even including one grid spacing 6/512 in X,
  the wave vertices there have z≥1.2−.35 sin(1.5×.212)>1.09.
  Thus it cannot occupy this segment. These support inequalities
  are for the actual generator, not arbitrary animation.
- Negative: (190,122) f31 fails the guard. Even at the opening
  lane 2, intersecting horizontal world-Y sections shows a real
  blocker. At Y=3 the ray is above z=1.30 and the wave below
  1.24. At Y=2.75 the ray is below 1.23 and the wave above 1.25
  (X between −.25 and −.22; include one grid spacing for the
  interpolating vertices). This crossing precedes the ball whose
  highest point is below 1.169. The probe requires a nearer draw-6
  hit on an actual lane and never outputs the isolated estimate
  as a valid colour here. Even correct isolated area .31619825
  versus four-point .5 is not a final RGB error measure.

## A contour switch and a changing normal

At generator quad (i=94,j=21), the two true projected triangle
determinants are about −.0001793 and −.0001810 at shutter index
2 and +.0004737 and +.0004775 at index 3. The two neighbouring
azimuth quads keep their opposite facing classifications. The
left meridian leaves the contour and the right meridian joins.
The vertex at (94,21) moves from (173.2474,138.2577) at opening
to (174.6201,138.6298) at 14/15. The event is verified on
narrowed triangles, not just an ideal quad-plane sign.

Lane 1 of (174,138) stays inside the sphere at the two endpoints.
Let V be the unit direction from hit to eye and B the vector from
sphere centre to the closest point on the line. For inner and
outer radii .29966 and .300001 from the previous mesh certificate,
the front point has offset B+V sqrt(r²−|B|²) for some r in that
interval. |B|=.265296 then .293219. Interpolated normals equal
normalized radial offsets to within 1e−6: before narrowing, corner
normals equal offsets divided by .3, and both are interpolated at
the same barycentrics. Hence N·V changes from .4649–.4670 to
.2061–.2116, N·L from .2952–.2954 to .3170–.3177. This is a
genuine lit curved surface. It is also emissive, so a large angular
change need not cause a large display error.

See [the lower-rim bound](RIM.md) for a complementary case with a
large, predictable colour discrepancy caused by coverage alone.

## Coordinated reproduction

From the pinned root, private scratch as in the previous studies:

```sh
set -eu
s=docs/doperpowers/ledgers/2026-12-20-sphere-transfer
w=perf/tools/w3d/src/w3d.cpp
test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$TMPDIR" "$s/study.cpp" -o "$TMPDIR/sphere"
"$TMPDIR/sphere"
```
