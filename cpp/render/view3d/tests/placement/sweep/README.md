# A swept highlight on a two-dimensional surface

**A surface certificate plus a moving slope box picked out most of
the expensive work without relying on sampled glints.** The exposure
integral can follow a highlight whose direction changes within each
shutter. The method needs validated chart structure and can lose badly
on refusal. This is not a general mesh reconstruction or a speed claim.

Private CPU mechanism trial, [tested code](swept.h) **15b364d7d**,
[derivation](method.md), [raw output](results.txt). No renderer runs.
One 8×4 projected rectangle, 32×32 grid cells per pixel, unit vertex
normals. Two triangles per cell. One moving opaque wall. Orthographic,
constant light strength but changing direction, GGX/Smith/Schlick
dielectric, alpha .75 and black background. Twelve frames per shot,
forward half-frame shutter. The surface is stationary; it is the light,
the highlight and the blocker that move.

## Accuracy and stability

Peak absolute error / RMS change in signed error between adjacent
frames at the same pixel. Continuous red codes after CPU OCIO AgX,
not packed output. U8 = direct four-lane lighting at eight left times.
Selected integrates each clipped exposure piece with one metric.
Four first divides each shutter into four, then clips.

| Shot | U8 | Selected | Four |
|---|---:|---:|---:|
| crawl | 111.12 / 15.65 | .584 / .0879 | .186 / .0295 |
| wall | 135.43 / 12.76 | .595 / .0576 | .155 / .0136 |
| flash | 79.75 / 8.49 | .676 / .0788 | .131 / .0133 |
| reverse | 86.59 / 11.66 | .302 / .0510 | .250 / .0348 |
| smooth | 2.46 / .61 | .00004 / .00001 | .00004 / .00001 |
| held | 100.24 / 15.10 | .760 / .0655 | .190 / .0145 |

Held was added after the first comparison. A separate bent shot
violated the chart certificate. In **every** pixel and frame all
three strategies returned the same area and energy as fresh U8,
paying that cost on top of the failed certificate. At frame 2, (1,0),
that fallback gives **1.16 instead of 76.44**. It is coherent, not good.
In this comparison only this witness was independently converged on bent.
A [separate fallback study](fallback.md) follows two fixed pixels through
the whole shot and measures both time-first and space-time refinement. The initial
whole-shot oracle was unreliable on that surface (17 codes change
with quadrature order); no whole-shot accuracy claim for it.

[Oracle](model.h): recompute actual barycentric normals, clipped
visibility and full BRDF at each space-time quadrature point. The
spatial nodes concentrate around the ideal peak but integrate the
whole visible pixel. Compare 96 time panels × 4 Gauss nodes and
8-point spatial Gauss per subinterval against 64 time panels × 4
with fewer spatial cuts. Maximum difference across the admitted
tests .00198 codes; a convergence check, not an accuracy bound.
On the bent witness integrate along x across every source cell and
its triangle diagonal, then halve spatial subinterval size. Both
give 76.439225. Independent of the flux estimator, sharing scene
definitions, lighting law and film. Checks also compare reversal
of the entire shutter, and static integration across subdivisions.
An earlier implementation missed a triangular side when the wall
opened from zero. It now computes the affine time gradient from
the longer of the two parallel edges, and discards intervals known
closed by their midpoint instead of integrating roundoff slivers.

## What the selector does and what it costs

Given a proposed slope chart, scan all 32,768 source cells once;
bound interpolation error from the four vertices of each. Reject
the whole chart above .02 α, with α = roughness². For flash, 4 and
8 cells per pixel axis were too coarse for this certificate, 16,
32 and 64 passed. More triangles neither imply more lighting sites
nor come free: 64 per axis took 131,072 cell checks. The trial does
not discover charts or prove they persist across deformation.

At every pixel whose exposure is not fully blocked, bound the specular
radiance range across all surface positions and times. Width ≤1e−5:
use one visible space-time centroid. Width ≥4e−5: use the swept kernel.
Between them interpolate by range width, not a per-frame hit threshold.
Both integrate clipped visibility mass; diffuse uses the centroid.
Clamp specular to the interval. The interval bounds specular only,
**not** total display error. No admitted cold result missed by more
than .00154 code. The hot estimate freezes the metric and smooth
specular factors within each piece; the envelope need not be tight
there. On the moving wall the selected method never integrates
through the occluder: shutter cuts occur at pixel-edge crossings.

| Shot | Positive pixels / cold / blend | U8 hits | Selected light sites / atan2 | All atan2 |
|---|---:|---:|---:|---:|
| crawl | 328 / 139 / 57 | 9,784 | 538 / 3,960 | 6,768 |
| wall | 232 / 117 / 30 | 6,452 | 387 / 2,636 | 4,976 |
| flash | 96 / 60 / 9 | 2,712 | 162 / 940 | 2,176 |
| reverse | 224 / 42 / 28 | 6,236 | 422 / 3,784 | 4,624 |
| smooth | 312 / 312 / 0 | 9,152 | 320 / 0 | 6,368 |
| held | 312 / 254 / 17 | 9,356 | 405 / 1,436 | 6,608 |

Read sites as representative lighting evaluations including the smooth
factor, not identical instructions to U8. Each projected face has four
edges. Four-way subdivision can spend more arctangents than the
baseline has lighting hits. Discovery over the mesh is substantial
for this tiny shot; an unamortized scan is unattractive. No device
precision, SIMD, overdraw, multiple-lobe, or tessellation speed claim.

Private CPU replay only in an assigned turn:

```sh
for stage in build check compare; do
  bash cpp/render/view3d/tests/placement/sweep/run.sh "$stage" || exit 1
done
```
