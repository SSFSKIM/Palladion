# What passes through a pixel between shutter samples?

One private W-3d CPU comparison, f50–52, 320×180 and 1920×1080.
Change **where** to apply the existing bar correction, not its
time samples, lighting rule, material, picking or fallback. The
[driver](study.cpp) uses the original [refinement](../2026-12-20-axis-predepth/refine.cpp)
from `cb090e2b7` and [signed sweep](../2026-12-20-edge-time/README.md).
Prior counts: `6243e79d4:docs/doperpowers/ledgers/2026-12-20-refined-time.counts`.
The prior peak pair ended at f52 (649,1049). Its uncorrected f51
endpoint had no sampled cut. More precise rejection of known cuts
cannot select such a pixel.

## Discovery without subdividing the clock

1. Take the complete cut union at all eight R15 nodes, **before**
   exclusion, including internal creases. [Nominate](halo.h) the
   one-cell Chebyshev halo minus that union. Each point of each
   material edge persists throughout this orbit. Camera-space
   speed ≤3.001π/240 per exposure, depth >5.15, transverse
   coordinates <3.001 in absolute value. Thus either projected
   speed is below
   (1484/5.15)√(1+(3.001/5.15)²)·3.001π/240 <13.2 pixels.
   The nearest node is at most 1/15 away **including the tail**.
   The same point fits within .88 pixels of its sampled position.
   The old split routine refuses grid ties. This argument would
   not cover a contour born outside the sampled topology.
2. [Find events](events.h) independently of net exposure change.
   For the fixed box the only lighting boundaries are the four
   top edges, two vertical exterior edges and two bottom edges.
   The side/end seam separates identical ambient terms. A finite
   segment cuts an open square iff their projections overlap
   strictly along the raster axes and the corners straddle the
   supporting line. Thus split only at endpoint/wall and
   line/corner incidences, plus 14/15 and shutter endpoints.
   Evaluate signs on open intervals. Isolated tangencies have
   zero weight. Counting only label changes between poses misses
   the tail; counting only nonzero summed moments can lose events
   that cancel.
3. Use q=tan(δ/2) for angle δ from opening, increasing over this
   shutter. For an opening radial/tangential pair R,T, the rotated
   pair is R cos δ + T sin δ, T cos δ − R sin δ. Each homogeneous
   raster coordinate is affine in this pair, so its numerator is
   quadratic in q. The determinant at a corner also reduces to a
   quadratic after removing 1+q²: the bilinear part can contain
   only the invariant R₁T₂−T₁R₂. No camera, scene, clipping or
   shader sample at the roots or sign probes. Long double root
   sorting is a numerical witness, not a robust predicate for
   adversarial ties.
4. Keep every previous decision. Gate **new events only**. On
   their eight uncut poses centre containment gives the whole
   square's class. Add those rows before the old signed ribbon
   accumulation, including the extrapolation through close. This
   is an approximate dwell estimator, not exact area integration
   at event times. [Light accounting](keys.h) checks each paid
   top/floor key against the original centre evaluation at j4,
   with an additional paid key for a newly exposed lit region
   above 1e−9. The unlit budget and rescue values are inherited
   controls, not the proposed output. No light inferred from
   already averaged rays.

## Falsifiers

[Witness checks](witness.h), at 1920 f51. Let e=float(.02),
d=√60.25, F=540/tan(float(40π/180)/2), U=7.5F−2(y−540),
c=cos θ, s=sin θ with θ=(111.5+.75u)° and u in [0,1]. Intersect
the ray with Y=3. For g=3s+ec the +X end boundary is

    xR = 960 + U (3c−es) / (d (7.5−g))
    −dxR/du = (π/240)(U/d)(7.5g−9−e²)/(7.5−g)².

The opposite edge (replace e by −e) stays to the right of
651.39. All three squares reach Y=3 between the top and floor.
To check, use the [horizontal planes](../2026-12-20-edge-time/NEIGHBORS.md)
with unnormalised D=2F+7.5(y−540). At opening D(Y−3)>54 on
top and <−25 on floor at all corners. Its derivative has magnitude
(π/240)|DX|<7 since |DX|<500 throughout by rotation. Thus here
x<xR means floor; x>xR means end.

* **(649,1049)**: xR goes from 650.00925…650.07059 at j1 to
  648.79895…648.86053 at j2, strictly crossing the whole cell.
  All eight sampled areas are pure. Floor mass .2 by R15.
  Bound the continuous fraction by 2/15 plus the mean j1 distance
  to the cell centre divided by speeds [9.065,9.087]. Result
  [.19274,.19290]; recorded M192 .192793426.
* **(642,1053)**: xR spans 643.03637…643.09914 at j7, then
  642.43897…642.50186 at close. All eight pure floor. Mean
  over y of (643−xR at close)² divided by twice the speed
  [8.954,8.967] bounds the end fraction in [.01565,.01569].
  For each y the lower and upper linear ramps clipped at zero
  also bound the 192 midpoints. Midpoint underestimation of
  one such hinge is ≤8.967/(8·192²), from its one kink cell,
  giving [.01562,.01569] for M192.
* **(641,1053)**: same halo tile and sampled classes, always
  floor because xR>642.438. Must stay fixed. No selection by
  spatial dilation alone.
* **f52 (678,1011)**: old active site with zero R15 floor but
  .00280749 M192 floor. Preserve its paid shade and prior error
  controls. A new duration need not imply a new light, but here
  the floor light cannot be recovered from the sampled materials.

## Reading the comparison

[Scores](report.h) compare refined with expanded admission on the
**same** sites within each row, using fixed on inactive endpoints.
Jumps difference signed errors against M192, not adjacent colours.
Retain both the initial packet pairs and the larger prior refined
set, then distinguish wholly new pairs, their union and unscored
pairs. The negative gets a separate fixed-only audit if neither
neighbour requests it. It never enters scores by fiat.

The original mesh reference clips all six visible triangles at
the same 192 midpoints. A geometry-only audit after decisions
checks the **whole halo**, including exclusions, for deviations
from the opening lighting class outside the event set. No
visibility inference on refusals. This can falsify discovery, not
prove all sub-midpoint events absent. The independent projection
and direct hit checks, colour reference, scalar controls, fixed
neighbours and halo audit are verification work. Charge the
actual halo construction, eight edge tests per nominee, roots and
intervals, new guard work, eight uncut states per new admission,
extra signed updates and lights alongside prior costs. No timing
or whole-frame claim.

## Reproduce from one source pin

Only on an authorized coordinator CPU turn, fresh private scratch
as TMPDIR, from repository root. Inputs are existing sources
through their namespace closes, excluding the old mains.

```sh
set -eu
b=docs/doperpowers/ledgers/2026-12-20-boundary-light
e=docs/doperpowers/ledgers/2026-12-20-edge-time
p=docs/doperpowers/ledgers/2026-12-20-axis-predepth
a=docs/doperpowers/ledgers/2026-12-20-axis-events
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,380p' "$b/study.cpp" > "$TMPDIR/axis_base.inc"
sed -n '1,220p' "$e/joint.cpp" > "$TMPDIR/joint_base.inc"
sed -n '1,266p' "$p/refine.cpp" > "$TMPDIR/refine_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$b" -I"$e" -I"$p" -I"$TMPDIR" "$a/study.cpp" -o "$TMPDIR/events"
"$TMPDIR/events"
```
