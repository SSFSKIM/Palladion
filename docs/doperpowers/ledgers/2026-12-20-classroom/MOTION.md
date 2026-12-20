# Does the classroom edit appear when it should?

Private analytic CPU witness, [motion.h](motion.h) at `df787702d`.
Geometry: [NovaZeeke, Japanese Classroom](http://www.blendswap.com/blends/view/75940),
Mitsuba version by [Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/).
Use the in-tree conversion, substitutions and **entire** notice at
`01fd2283d:perf/c11/library/classroom/{geometry.json.gz,LICENSE.txt}`.
No asset, camera or C11 change. This study uses the analytic camera
and double geometry, not native snapshots, device coverage rules
or an independently authored second shot. Preserve the colour
notice with the AgX data as well.

## Three things that can change

1. The **original picture** moves. A foreground chair may move
   across many pixels even if the eraser is still invisible.
2. The **revised picture** also moves. It can be close to or far
   from the reference for exactly the same non-eraser reasons.
3. The **visible edit** is revised minus original **after** each
   exposure is resolved and displayed. A bright eraser material
   changing behind an opaque chair must have zero effect on the
   image. Sample identities and package keys are not a substitute.
   For example a nonzero geometric exposure can be too small to
   change a rounded component; conversely a fraction of an eraser
   can cross a code boundary before a fixed ray sees it.

Compare all three on the same square. A jump is the later signed
error minus the earlier signed error at the **same** raster
coordinate. The edit jump subtracts two such picture jumps. A
large true moving contrast is not aliasing: only the discrepancy
with the independent integral is the reported error. Codes are
continuous 0–255 sRGB unless explicitly rounded. These are
display discrepancies, not a perceptual threshold.

## Clock and reference

Use a full frame of exposure at 30 Hz, as in
`01fd2283d:cpp/eval/src/scene.cpp` step_times. At f+j/8, j=0…7,
take four fixed rays per square. The opening also supplies the
one-step comparison. Weight all eight poses equally. Fixed rays
use the joint nearest-hit query; no dense sample selects a ray or
changes a candidate list.

Independently scan all triangles at each of those poses and
f+(j+.5)/192, j=0…191. Reject outside the requested slice's
homogeneous rectangle and depth bounds; clip surviving triangles
to both depth planes before dividing, retaining both windings.
A convex polygon carries an affine reciprocal-depth function.
Start from the whole square with sky depth zero. Each new polygon
can replace an old piece only inside its footprint and on the
nearer side of the difference of their depth planes. Intersect
with those half-planes, keeping each rejected part with its
previous owner. Exact equal depths keep the earlier face.
Reversals inside the pixel therefore matter. The synthetic
control requires a .3/.7 split despite both surfaces spanning
the square, and a moving wall with .4375 U8 mean vs .5 dense.

Integrate each visible fan triangle with a symmetric three-point
rule on four children. Keep a three-point parent comparison at
the same 192 times. Skip numerical slivers, report area removed
and check total mass. Positions on the projected triangles also
give independent four-ray IDs; compare them to the eight BVH
poses, and require agreement on eraser membership. Any sampled
eraser hit or positive area above 1e−9 must belong to both
the conservative footprint and the surviving candidate set.
This checks the evaluated slices, not unseen times or unqueried
squares outside the enclosing union. Geometry, camera model,
material equations and film are shared. The quadrature and
interleaved-time differences are sensitivities, not error bounds.

## Reading a pair slice

- `motion GROUP RULE n=…` reports base, coral and effect as raw
  component SSE / maximum absolute component at x,y / count over
  one **rounded** level. Round each displayed endpoint before
  subtracting, including for edit differences. Coverage reports
  scalar SSE / peak. For like groups on disjoint slice ranges,
  sum SSE and n before sqrt(SSE/(3n)) (coverage: divide by n),
  sum counts and take maxima with locations. Left/right are
  separate pixel sets, jump is all pairs. Visible pools both
  endpoints with nonempty M192 target exposure. TargetJump
  includes any eraser seen by opening, U8 rays, U8 area or M192
  area on either end. Emergence is M192 empty → nonempty.
  A missing optional group means no such sites in this slice.
- Open and U8 are fixed-lane errors vs M192 area. Space8 is U8
  rays minus U8 area. Time8 is U8 area minus M192 area. They
  add as signed vectors, not as independent squared errors.
  Dense4 gives the remaining error at unchanged spatial offsets
  with 192 times. Compare it with Time8 to distinguish increasing
  shutter density from integrating spatial edges. Sensitivity:
  parent vs child rule at M192, and the two interleaved 96-node
  halves of the same midpoint grid, **not** an extra clock.
- `motionSupport`: site count / summed visible fraction /
  rounded edit changes. MissedBy8 and extra8 are geometric.
  LostEdit8 and falseEdit8 compare displayed edit presence.
  LateMass counts samples whose **first reference detection**
  was after the last U8 node. This is not a continuous entry time.
  Witness RGB lists show both endpoints, signed rounded edit
  and first/last positive reference midpoints (−1 for none).
- The candidate charges opening once plus seven additional
  four-lane poses. U8 verification combines those two groups;
  the light work line for U8 charges only the extra seven.
  Reference screening visits 41,532,800 input faces per pair
  slice (400 poses × 103,832 faces), before crop and binning.
  Each slice repeats this work. Keep one pose in memory. No
  timing or GPU inference.
