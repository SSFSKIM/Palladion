# W-3d temporal lighting at equal shaded-ray count

**Try the opening-preserving 2j/15 clock first; compare cubic
reweighting on the same observations, not at twice the cost.**
The analytic controls below isolate a real lighting bias, its
sign and a competing coverage loss. They do **not** establish
which rule wins on the changing glossy meshes. [Source](shutter.cpp)
and [interior audit](swept.h) at private `3d86c0f45`.
The first compile of `093297263` reported `unit undeclared`
at swept.h:42. The corrected pin uses the original generator's
`normalize`; this document's bounds are independent of execution.
No preset or renderer change.

## Common clock, different measurement

Shutter coordinate 0≤u<1, time (frame+.5u)/60 seconds. A shutter
spans 5,880,000 Flicks. Same clocks as cinematic-rendering
`3ad07d043:cpp/render/view3d/tests/placement/silhouette/clock.h`.
Use mathematical midpoint times without integer flooring in the
dense controls (some M192 times are at half a Flick).

| rule | times, j=0…7 | weights | worst error for a unit step |
|---|---|---|---:|
| U8 | j/8 | uniform | .125 |
| U8C | j/8 | (49,196,226,188,131,104,156,336)/1386 | .125 |
| R15 | 2j/15 | (1,2,2,2,2,2,2,2)/15 | .066667 |
| R15C | 2j/15 | (24269,61513,63203,61231,57921,55597,56583,63203)/443520 | .078615 |
| Mid8 | (2j+1)/16 | uniform | .0625 plus separate opening geometry |

Cubic means exact for polynomials of degree ≤3 in **scene-light
time**, not GGX or post-film codes. For each clock project its
base weights onto the four moment constraints in Euclidean norm.
At x=2j−7 the orthogonal columns are 1, x, x²−21, x³−37x.
Add each moment deficit times its column divided by its squared
length. For U8 the target x is uniform on [−7,9]; for R15 it is
uniform on [−7,8]. All weights remain positive. The TU includes
integer moment assertions and a negative for each base rule.

The unit-step supremum is the maximum distance between the time
and the cumulative mass on either side of each observation. A
reveal at u=.874 has true weight .126. U8 gives .125, U8C gives
.242424. At .933, true .067, R15 gives .133333 and R15C gives
.142503. Thus neither polynomial correction dominates even on a
single crossing. R15 is the minimax step choice with an opening
pose: the first weight can be at most the error, each other one
at most twice it, and they sum to one. A narrow pulse entirely
between times can still be missed. Do not choose a clock from
an oracle classification or confuse four stored half records
with eight fresh observations.

## Actual interior controls without a render

Use the continuous ownership proof at `f09ba1eac` and the
[fixed-ray lighting reduction](../2026-12-17-shot-ggx/HALVES.md).
Two of the source's fixed 320×180 centre rays are guaranteed to
see the W-3d floor for the full exposure, even though f17 changes
tessellation cells. Both have w=V·H≥.715. No silhouettes, cards
or overlays. The comparison is against **192 shutter midpoints**
at the very same ray. Numbers are analytic bounds on unrounded
pre-exposed scene red ×10⁶, not CPU probe output.

| pixel | U8−M192 | specular part | remaining part | R15−M192 |
|---|---:|---:|---:|---:|
| f17 (0,176) | −3.826 ±.291 | −4.099 ±.307 | +.272 ±.019 | −.1361 ±.0173 |
| f115 (301,173) | +3.563 ±.291 | +3.844 ±.307 | −.280 ±.019 | +.1267 ±.0173 |

The absolute Mid8 difference is below .0061 in these units; both
cubic rules are below .0012. This very smooth low-amplitude control
is useful for sign, normalization and unit mistakes, **not** evidence
of a visible floor defect. For these near-neutral values the
[film bound](../2026-12-17-shot-ggx/WINGS.md) puts even the U8 error
below .0025 continuous display code. Rounding near a boundary is
a separate matter. No half intermediates are used in this comparison.

### Calculation

Use X, z, l, w, c, P, D, U=PD, F, h, q and b as in those two notes.
At the midpoint angle, with primes per radian, w′=(V·L)′/(4w),
U_w=−4b h² U/(wq). Direct substitution gives:

| f | z | V·L | w | red spec slope 3(F_w U+F U_w)w′ | red other slope −3c F_w w′ |
|---|---:|---:|---:|---:|---:|
| 17 | .480245 | .104408 | .743104 | .00500985 | −.00033275 |
| 115 | .486368 | .042246 | .721888 | −.00469798 | .00034285 |

Let Θ=π/240 be the camera travel in one shutter. The θ-only
curvature argument in HALVES gives M=.054 for total light,
.057 for specular alone (replace .165 by .214 in the F₂ term)
and .0033 for other (3c F₂). U8 has mean time 7/16.
Integrating its distance from each left endpoint gives error
−X′(mid) Θ/16 with remainder ≤M Θ²/32, since every derivative
is within M Θ/2 of the midpoint derivative. Midpoint count N
has error ≤M Θ²/(24N²). Add this at N=192 to each bound.
R15 is left constant on [0,1/15] and midpoint over the remaining
seven bins of width 2/15. Its leading error is −X′(mid) Θ/450,
remainder ≤M Θ² (1/900 + (1/15)³/6 + 7(2/15)³/24).

For the cubic bound, extend θ to a complex disk of radius .5
around the exposure midpoint. The sinusoidal dot p=V·L changes
by at most .508(exp(.5)−1), so w² changes by <.165 about a
real value ≥.715². The positive square-root branch continues,
|w−w_mid|<.127, |1−w|<.412. As h=(z+l)/(2w), |h²|<1.48
using h_mid²≤1. Hence |q|>.49, |U|<.381, |F|<.052, and
the nonconstant red expression 3 F(U−c) has magnitude <.070.
There is no clamp on the extended formula: on the real shutter
the guards are inactive. Cauchy's coefficient bound makes the
degree-three tail ≤.070 (2|Δθ|)⁴/(1−Θ). Integrating against both
positive measures adds their fourth central moments in shutter
units: 1/80 continuous and ≤1/48 discrete by exact variance 1/12
and |u−.5|≤.5. This gives <1.2e−9 including M192's error.

## Nonfloor discriminator

All 13 original mesh draws, built once from the actual W-3d
constructors with float vertices, normals and materials. Original
motions, perspective, exposure, one lamp and environment. The
double [geometry library](../2026-12-17-shot-ggx/world.h) and
[lighting and AgX](../2026-12-17-shot-ggx/film.h) supply definitions
only. No archived output, arm or changed lamp is an input. Test
centre rays separately from the mean of four standard rays, always
shading the actual hit. The latter uses lane-rate lighting, not
pixel-centre extrapolation. Each arm and its oracle hold spatial
locations fixed, isolating time. This is not a hardware raster test.

Twelve designated tracks (floor, wave, torus, mixed and edge
controls) and 192 held tracks from a 6×4 screen grid on frames
9,43,72,103 at both resolutions. Five consecutive frames per fixed
screen coordinate without reselection, 1,020 pixel-frames. Do not
pool the hard cases with the grid or call the grid a frame census.
The programme computes the 96- and 192-midpoint integrals by
Möller–Trumbore and the sparse arms by projected edge planes.
Candidate collection, scene and lighting are shared. M96−M192
is a sensitivity check, not an error bar.

* Require the same ordered draw/facing stack at the centre and
  all lanes, on all clocks through first opaque hit, and sampled
  normal chord <.6 from opening. A changing triangle is allowed.
  Group mixed, empty, geometrically unverified, floor-only and
  admitted nonfloor separately. The opening stack alone cannot
  establish this condition.
* Additionally [sweep](swept.h) the ray in the local coordinates
  of each draw over each M192 cell. With half-bin duration Δ in
  shutter units, eye translation speed ≤.099, extra sphere speed
  ≤.073, camera angular speed ≤.0131 and object rate ω, bound
  local origin motion by Δ(.099+extra+ω|origin|) and direction
  chord by Δ(.0131+ω), plus numerical padding. At distance ≤20
  sum the first radius and twenty times the second. Even the
  floor corners lie within 20; near-plane uncertainties decline.
* Intersect that tube with the mesh BVH. A possibly hit triangle
  must cover the midpoint projected origin or have a projected
  edge within the tube. Require stable facing and every reachable
  edge to have its reversed index mate. Thus an ordinary crossing
  transfers to a continuous co-oriented neighbour, not out of the
  sheet. Overlapping projected depth ranges must group into one
  draw/facing with one midpoint hit per group through the first
  opaque hit. Disjoint groups cannot swap. This deliberately
  declines seams, folds, ties and many false alarms. It assumes
  regular oriented neighbourhoods and nondegenerate rays; double
  predicates are not a watertight certificate at exact vertices.
  No claim about untested positions between spatial rays.
* The sweep is an **evaluation cost**, not a decision oracle.
  A distinct R15-screened arm picks R15C only from its own 32
  ordered lane stacks and normals; otherwise R15. Count unverified
  selections and score them too. A practical gate would need a
  retained signed draw and normal per opening layer, comparison
  for every subsequent hit and two accumulations or deferred
  reduction. This is not free metadata in the resolved colour.
* At admitted sites compare total, or substitute **only** specular
  or only remaining light in the dense scene integral before AgX.
  The errors need not add. Report RGB RMS, peak, rounded error
  >1, worse than U8 by >.25, scene peak and successive signed
  error deltas at fixed coordinates in the same class. Adjacent
  counts exclude transitions between classes. For a changing stack
  do not relabel a visibility change as a lighting error.
* On each admitted site require identical actual shade counts
  across schedules: eight per centre layer or 32 per lane-stack
  layer. U8C and R15C need only different weights. Mid8 also
  pays opening geometry (the driver charges a whole extra unlit
  query for pick visibility, not a renderer ID implementation).
  All arms pay actual intersections; count unique lane faces as
  a separate pixel-rate proxy. Include all rejects, the two dense
  queries, tube checks and mesh storage in the diagnostic bill.
  Geometry cost, sorting, spill, pass setup, changed time inputs
  and final output mean equal shades does not imply equal time.

### Reproduction for a separately authorized CPU comparison

Use the private source pin above. The generator blob is
`55da1ea0c2c92259df459bdbf7563c612a9e3ca3`; compared with
`eb0e9bf07` only the unrelated typesetter entry point differs.
From checkout root with an empty private external scratch directory:

```sh
d=docs/doperpowers/ledgers/2026-12-20-temporal-light
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic \
  -I"$TMPDIR" "$d/shutter.cpp" -o "$TMPDIR/shutter"
"$TMPDIR/shutter"
```

Keep assertions enabled. Success checks controls and populations,
not an automatic endorsement of a changed shutter. A pass with
few glossy rays, near-tied convergence or poor mixed-site tails
cannot support a universal choice. The next discriminator is the
held nonfloor error and signed-delta distribution against R15 and
Mid8, before paying for an adaptive selector.
