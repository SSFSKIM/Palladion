# What survives a camera orbit? The integer edge crossing, not the hit.

**Keep this as an exact coverage control, not a renderer change.** At the
ordinary orbit the disc and washer needed 54% and 43% fewer evaluations of
integer scanline endpoints than a fresh incremental rasterizer. Charging
for the proof and fallback left 20% and 15% fewer *modeled edge operations*;
a fast orbit lost 4%. The two paths still emit the same number of endpoints
and process every layer at every step. No native, elapsed-time, image or
cache result follows.

## Reproduce

[Standalone C++20](scan.cpp), [two launch guards](run.sh),
[raw output](observed.txt), using [the cinematic meshes](../2026-12-16-cinematic-shutter/region/scene.h)
from the assigned 63ed31bf7 base. On an authorized Linux CPU checkout, from
the repository root, sequentially:

```sh
d=docs/doperpowers/ledgers/2026-12-16-camera-proof
bash "$d/run.sh" build
bash "$d/run.sh" check
```

Single-thread, nice 18, untimed. Keep assertions on. The first two raw lines
are guard diagnostics for compile and check respectively.

## Claim and counterexample

For each of eight views (times i/8), project **all** triangles. Compare:

- Fresh independent integer half-space tests over each instantaneous sample
  box, top-left inclusive. Degenerates have no coverage.
- Fresh digital differential analyzer (DDA): walk two active boundaries of
  each triangle by additions. Emit a half-open horizontal span per nonempty
  sample row; no point membership test inside a span.
- Walk only two *bounds* for a group of eight corresponding edges. Reuse a
  crossing if these bounds land on the same integer endpoint. Otherwise
  evaluate all eight fresh crossings. Test both always attempting this and
  first declining wide envelopes (gate).

There is **no interpolation in time**. All eight edge equations participate.
The return orbit has identical opening and last geometry and coverage yet
127,684 later samples disagree with the opening visible primitive list.
Bounding from the first and last *times* would be wrong. We bound from the
first and last *rows*, where each individual projected edge is affine.

### Why it is exact in this model

- Projected x,y snap to 1/256 pixel. Four lanes per pixel, in row order,
  at (3,1), (7,3), (1,5), (5,7) in eighths. Nonhorizontal edges are active
  on [low y, high y). Both ends of the span use ceil(edge x − lane x):
  include the left boundary and exclude the right.
- DDA x is in units of 2⁻⁴⁰ pixel. Floor both the start and the increment.
  After at most 4,320 rows the downward error is below 4,320 such units.
  An unrounded crossing not on a lane differs from the nearest integer
  boundary by at least 1/(256 × Δy) pixel, Δy in snapped units and at most
  276,480. This is over 15,500 units. Exact ties stay on the correct side
  under downward rounding and ceil. With all vertices inside 1920×1080,
  the largest stride numerator is bounded by 64 × 491,520 × 2³², within
  signed 64 bits. These bounds are specific to this study.
- Intersect the eight active row ranges. Outside that intersection, or
  for fewer than two common rows, walk fresh. At each extreme common row,
  take min and max over **all eight** DDA x values. Join the minima, rounding
  stride down, and the maxima, rounding stride up. Each affine walk lies
  between those lines throughout by linearity. Ceil is monotone. A common
  ceiling is therefore conclusive even on an edge, and each step keeps its
  own left/right role. The optional gate declines if the mean of the two
  extreme widths exceeds 3/8 pixel. This affects cost only. Changed triangle
  count declines the entire batch before grouping.
- Compare every emitted span from each arm with fresh. Independently expand
  fresh and gated spans through a common downstream routine: recompute
  reciprocal depth by current barycentrics, sort descending then by face
  ordinal, compare the full (depth, primitive) sequences including hidden
  layers, and compare nearest material-family picks at opening lane zero.
  No candidate list is seeded from visible hits. The seam control includes
  exact sample ties, a reversed triangle, a coincident layer and a degenerate.

This is a finite primary-visibility model, not hardware clipping, native
depth/colour packing, shader-dependent same-key selection, entity mapping,
shading, resolve, or a proof over a continuous shutter. Out-of-domain input
is not accepted; there is no clipping implementation.

## Observations

Disc: freeze local frame 49 of the disc adaptation, make material 2 opaque
for disocclusions and turn its normally fixed camera. Washer: freeze 150,
or continue the authored sweep at 150 (live) and 327 (blade removal). All
washer layers translucent. Orbit rate .05 rad/s at 30 fps except slow (1/8),
fast (16×) and return (parabola with .05/30 rad amplitude over the eight
samples). Full 1920×1080 except washer-270 at 480×270.

All arms matched across 468,633,600 sample positions, 125,367,999 raw hits
and 14,644,800 opening picks. Up to six visible layers. On ordinary disc,
1,064 occurrences of a previously covered but opaque-hidden face became
visible. Holding opening primitive lists would change 98,153 visible lists;
even among identical lists 6,736,368 nonempty samples changed front depth.
Picking at the last step instead would change 872 opening picks (612 for
ordinary washer). These negative controls ignore many additional differences
such as shading.

Work by case. Box tests count candidate **points** for brute force. DDA and
gate count **edge crossings**, not points; gate includes both envelope
evaluations per attempted row plus every fresh fallback. Individual = fresh
crossings still required in gate. Last columns: percent saved vs DDA under
the explicit cost model below; negative means worse.

| case | box tests | DDA | gate | individual | ungated % | gated % | + writes/hits % |
|---|---:|---:|---:|---:|---:|---:|---:|
| disc-slow | 65,958,687 | 2,737,026 | 752,196 | 68,554 | 48.1 | 48.1 | 6.2 |
| disc | 65,967,149 | 2,736,936 | 1,256,622 | 627,336 | 18.1 | 20.3 | 2.6 |
| disc-fast | 66,210,582 | 2,735,628 | 2,688,104 | 2,667,204 | −112.2 | −4.4 | −0.6 |
| disc-return | 65,972,338 | 2,736,920 | 1,339,880 | 735,392 | 13.9 | 17.6 | 2.3 |
| washer | 59,805,725 | 2,488,928 | 1,418,176 | 952,192 | 7.3 | 14.9 | 1.9 |
| washer-270 | 3,738,201 | 622,236 | 196,186 | 41,020 | 24.7 | 24.8 | 8.1 |
| washer-live | 59,870,253 | 2,489,868 | 2,133,262 | 1,973,244 | −74.0 | 1.4 | 0.2 |
| washer-drop | 71,808,861 | 2,725,100 | 2,725,100 | 2,725,100 | 0 | 0 | 0 |

One ordinary DDA increment and crossing costs one unit. Both pay 8 per
nonempty edge setup (two variable divides). Grouping costs 8 per edge group
for intersecting ranges. Charge another 40 per envelope including declined
ones (16 indexed extrema at two units each, plus two divides at four each).
Each tried row costs 3 (two bounds and compare); an ambiguous row adds 16
(eight indexed fresh crossings at two each). All other individual crossings
cost one. Thus gated crossings = singles + 8 × ambiguous + 2 × tried, and
the raw charged8 row adds the setup and higher fallback charges. The final
column adds one per output endpoint and one per raw hit to **both** costs.
Projection, sorting, lighting and storage management are not priced. This is
sensitivity arithmetic, not measured instruction costs. Doubling the group,
envelope and comparison charges leaves 4.3% and 1.6% on ordinary disc and
washer, and loses 6.0% on the live washer. The verifier stores expanded spans;
the grouped crossing scratch alone can hold eight triangles' row tapes vs one.

**Next independent question:** can a consumer work on *compressed runs of
identical coverage* without first writing eight endpoint streams and expanding
every hit? Compare a fused span consumer against a similarly fused fresh DDA,
including data movement and varying depths, sorting and opening picks. If
expansion remains compulsory, deprioritize this approach: the endpoint win
alone has little leverage on total visibility work.
