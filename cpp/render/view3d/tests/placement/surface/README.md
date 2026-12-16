# Motion as a query against cumulative surface light

**For a translating ribbon, compile where light changes on the surface,
then integrate the shutter against that representation.** Do not select
refinements from whichever samples happened to hit this frame. The same
density table works through disocclusion. It recovers sharp glints, but
requires an invariant light field and tractable motion of the boundaries.

Private standalone CPU, [measured outputs](results.txt) at **787e65247**.
No engine, GPU, timings, model or preset change. These are continuous
red code values on synthetic planar ribbons. They are not packed frame
errors, speed ratios, or evidence of general mesh eligibility.

## Moving results

[Scenes](main.cpp) span the two previous foils in motion, slanted
cutters, a faster 0.23 px ribbon, a wide plate, a three-wave normal field,
a smooth control and a nine-wave field with two different motions. Each
has 32 frames × 20 pixel columns, including black. Full-height extrusion
through one row. Four standard positions with eight left-end times (U8)
vs a surface table with up to 2,048 segments. Errors vs independent
continuous space-time integration. First number is peak, second is RMS
of the change in **signed error** at each pixel between adjacent frames.
P32/P128 cap retained query spans after compilation, not build scratch.

| Shot | U8 | Full | P32 | P128 |
|---|---:|---:|---:|---:|
| foil | 29.20 / 3.89 | .0095 / .00138 | .0097 / .00140 | .0095 / .00138 |
| shift | 52.36 / 10.01 | .0060 / .00084 | .0060 / .00083 | .0060 / .00084 |
| shear | 78.18 / 21.91 | .0137 / .00214 | .0133 / .00213 | .0137 / .00214 |
| flick | 40.85 / 5.46 | .00074 / .00011 | .00076 / .00011 | .00074 / .00011 |
| plate | .583 / .084 | .0149 / .00064 | .0149 / .00064 | .0149 / .00064 |
| return | 95.92 / 12.64 | .0118 / .00173 | .319 / .03249 | .0113 / .00186 |
| smooth | .0836 / .017 | <.00001 / <.00001 | <.00001 / <.00001 | <.00001 / <.00001 |
| comb | 68.32 / 22.03 | .0836 / .00630 | .133 / .02136 | .0959 / .01207 |
| razor | 89.63 / 29.89 | .0913 / .00438 | **13.26 / .954** | .185 / .02935 |

The final row was added after the compression experiment. Same comb
but slower, no spatial shear and a hard moving reveal. P32's maximum
adjacent change in error rises from .14 to **14.34 codes**. Do not
size tables by the average result of a moving reveal. In flick 24 of
35 positive pixel-frames got **no** U8 sample; the brightest missing one
was 10.40. In comb 14 of 117, up to 20.10. Midpoint eight does not fix
spatial misses (shear peak 74.65, razor 86.84).

## Selector and proof obligation

[Scene inputs](scene.h) are actual tabulated normal rows, piecewise
linear **before normalization** in material coordinate u ∈ [0,1].
Positive z, n.y = 0, orthographic, light/view along z, uniform roughness,
no environment, same dielectric as [the foil](../adaptive.md). Screen
translation, shear and wall motion do not change the lighting function.
The test starts from this representation; it does **not** infer it
from a triangle soup. Varying lights, a rotating view, normal maps or
a time-dependent material would invalidate the table unless their
effects are included in the bound.

[Build](select.h) tries one linear radiance chord over the *entire*
surface. Split only if the following conservative test fails. With
p = n.x/n.z, g(p) the same GGX radiance, and p* the secant of p,

    |g(p) − chord(g)| ≤ max|g'| max|p − p*| + max|g''| Δp² / 8.

Each ratio of affine functions is monotone on its span. Scan source
knots for extrema and max secant deviation. Add each span's rational
interpolation allowance (take the largest): |Δp Δz|/(4 min z). This
covers variation between knots. For the specular term, apart from
constants, g is proportional to

    (1+p²)^(5/2) / ((α²+p²)² sqrt(1+α² p²)),    α = roughness².

Differentiate its log; bound the first derivative by summing absolute
terms and the second using |a−p²|/(a+p²)² ≤ 1/(a+p²). Then use
g'' = g ((log g)'² + (log g)''). The diffuse term is bounded separately.
The code uses interval extrema, not samples, including a possible
p=0 between vertices. Accept if the error fits 1e−6 + .005 times a
lower bound on radiance. These are engineering choices, not product bars.
After integration the allowance is absolute tolerance × visible area
plus relative tolerance × true energy. Real-arithmetic argument only;
tests use double, not interval rounding or a device guarantee.

At the first limit (segment count or depth 24) discard the entire
attempt and retry with both tolerances ×8. A second refusal switches
the **whole surface for the whole sequence** to fresh U8, not just
this frame or a failed suffix. The 256-span construction control does
this on return, comb and razor: coherent, but all the original misses
return. On comb the larger budget costs 4,002 lighting calls across
two attempts for 1,953 final knots. The admitted retry matches a fresh
relaxed build in every knot and moment. A hard preparation-memory cap
is **not** interchangeable with a query-memory cap.

## Exact integration of the approximation

[Query](query.h) maps x = base + width u + shear y + speed t. An
opaque black edge leaves x ≥ cut + tilt y + travel t. t spans the
half-frame forward shutter. Intersect the swept bounds with the pixel;
for each row y and time t the visible u interval is a maximum of three
affine lower bounds and a minimum of two upper ones. Clip the unit
(y,t) square into at most six convex cells, each with a fixed active
pair. No average prior to the moving occlusion test.

Store the first three cumulative moments (integrals of L, uL, u²L).
The visible integral at each (y,t) is the difference of integrated
light at the endpoints. On each fan triangle the area fraction above
a level of an affine endpoint is piecewise quadratic. For sorted
vertex levels a,b,c this fraction is one below a, then
1−(u−a)²/((b−a)(c−a)), then (c−u)²/((c−a)(c−b)), then zero.
Integrating those ramps needs only prefix moments. Nearly coincident
levels use local exact cubic Simpson integration instead of unstable
moment differences. That path may visit the entire bounded table.
The OCIO view sees total energy divided by visible area; alpha .75
times area scales the display-linear result over black before encoding.

[Reference](reference.h) instead fixes u, solves all upper/lower
**time** limits along y, splits at every pairwise line intersection and
integrates the feasible time lengths directly. It evaluates normalized
point normals, GGX and Smith from the source mesh at 32,768 uniform
outer midpoints (131,072 on comb and razor), without candidate bounds
or the light table. Quarter density changes any result by at most
.00065 code; an earlier 8,192 vs 32,768 check moved razor by .022.
Resolution checks are not mathematical proofs. No clipping path, prefix
or adaptive selector is shared. The same geometry, film and light law
are intentional.

## Storage and costs

[Reduction](reduce.h) replaces groups with nonnegative linear densities
with exactly the same mass. Match the first moment when positivity
permits. Split the group with largest cumulative mass error near its
extremum. The prefix difference is piecewise quadratic: endpoints and
derivative zeros suffice. If its absolute maximum is D, **every**
interval loses at most 2D, including endpoints never seen in training.
Averaging over y,t gives an extra energy allowance 2 width D, checked
against the unreduced result. It is not an AgX code bound. The same
proof does not cover arbitrarily many disjoint occluder gaps for free.

- Five doubles per knot here: u, endpoint radiance and three moments.
  At 128 segments, ≤5,160 B retained, plus metadata. A linear query
  segment can jump in radiance but the prefix stays continuous. Full
  construction reserves 2,049 knots (81,960 B) plus the input, stack
  and compression heap. Uniform 256 input spans. P128 compression of
  comb rescans 37,501 source table spans; not free.
- Resubdividing the shifted strip from one to 4,096 source spans still
  takes 228 lighting calls and produces 228 knots, but discovery visits
  grow **453 → 27,552**. Smooth needs two calls but still visits all
  256 spans. No free mesh coherence assumed.
- Shift, 37 candidate pixels across 32 frames: 44 live cells, 88 fan
  triangles, 94 interior prefix reads, 738 binary comparisons vs 316
  U8 lighting calls. Shear: 92 candidates, 175 cells, 381 triangles,
  1,051 reads and 8,408 comparisons vs 1,178 U8 calls. Flick spends 230
  build lighting calls against just 41 U8 hits. Every point baseline
  tests all 640×32 positions; the **same swept cull** would reduce
  those tests to 32 per candidate without affecting the lighting count.
  This is a quality result, not a universal work win.
- For razor P32, the energy allowance from packing alone is .03901;
  observed .01265. P128: .000972 vs .000205. For hard reveals favour
  the integrated bound over a small-table choice fitted to easy motion.

[Motion](motion.h) and [packing](measure.h) report RMS / peak /
adjacent RMS / adjacent peak, with adjacent differences at fixed screen
pixels. Loads count interior searches, not bytes of memory traffic.
Private CPU replay from checkout root, only during the assigned lane turn:

```sh
for stage in build check motion pack; do
  bash cpp/render/view3d/tests/placement/surface/run.sh "$stage" || exit 1
done
```
