# Which moment is painted?

[Drawing from a performance, T](../specs/2026-12-27-drawing-from-performance-design.md). On a plate moving to the right, draw one white stripe two equivalent ways. Above centre, use the coordinate on the surface. Below, subtract the plate's origin from the hit position. In a sharp frame they agree. With blur the lower half holds still while the plate and the upper half move past it.

![Actual frame 12, crops at 1:1. Left nearly closed shutter, right 180 degrees.](2026-12-27-painted-motion.png)

## Isolation

Linux release `d621c934f8` plus the Python reads in `0bcaedb923`, Vulkan on an NVIDIA L4. One 0.72 × 0.05 × 0.82 m box, translating at 2 m/s in x, centred at t = 0.5 s. Static perspective camera at (0, −4, 0) looking at the origin, vertical field of view 0.35 rad, no world layers. The front face at 3.975 m moves 32 pixels per frame (960×540, 24 fps). No skin, head, normal, light or camera motion can cause a disagreement here.

An `IPaintedSurface` without lamps receives `origin` as the first three entries of the translation column of the box's world transform. In the shader:

```slang
float u = at.own.z > 0.0 ? at.own.x : at.position.x - p.origin.x;
float mark = 1.0 - smoothstep(.006, .009, abs(u));
```

Mix a dark background (.018, .045, .052) to white by `mark` in shown light. Render frames 9, 12 and 15 with no cache. Compare the horizontal brightness centroids at y = 200 and 340. In the exported RGB, take 69 pixels around the expected x at opening (384, 480 or 576), average channels, subtract the mean of the first three pixels and weight by the positive part. Rounding and grain make these approximate.

| Shutter and steps | 9, top minus bottom | 12 | 15 |
|---|---:|---:|---:|
| 1°, one step | −0.11 px | 0.05 px | 0.02 px |
| 180°, eight steps | 7.84 px | 7.87 px | 7.91 px |

For half a frame's exposure, the average displacement from opening is 8 pixels. In frame 12 the upper centroid goes from 479.59 to 487.41; the lower stays at 479.54. Its edge also stays sharp. A shift to the middle alone might line up centres but **would not give the same streak**.

## Disposition

The expression is live, not sampled at the same moments as the positions. On this branch `cpp/scene/src/worker.cpp` sets the opening; `cpp/scene/src/writer.cpp` records one set of shader values; `cpp/render/materials/src/materials.cpp` passes one block of words. The package declares frame-instant parameters. A live pose expression by itself therefore isn't a shutter-accurate material attachment. Using the receiving surface's own coordinates works for this rigid stripe, not for one drawing spanning independently deforming receivers.

Promote step-matched inputs to engineering. Keep the ability to hold a value by design. Exercise the same moving stripe, rate changes during the exposure, and independently timed views. Check the *profile* as well as position, the cost and keys, including a film that doesn't request the new behavior. No pass needs to find the attachment again in the rendered image.

## The first correction

The centre comparison above isolates timing, **not width**. A plain Box uses a unit mesh scaled by the side lengths. The reference half originally used `at.own.x` unscaled, making it narrower than the half in metres even at one step. Matching their centres after the timing fix still left a 60-level peak difference. For a profile comparison use `.72 * at.own.x` on the upper half. This explains why testing a moving origin and testing the entire streak are separate requirements.

On the L4 again, same motion and exposure, release built on `4dbc43495b` with the per-step writer and uploads of `visual/shutter-values` (before the single-view addition). Average each scan over nine adjacent rows centred on y = 200 or 340, then compare the two profiles in the same 69-pixel strip. For the centre use the positive weights above. For the peak difference compare the actual channel means, without the baseline subtraction.

| Frame | Upper centre | Lower centre | Peak difference, levels out of 255 |
|---|---:|---:|---:|
| 9 | 391.443 | 391.475 | 0.74 |
| 12 | 487.488 | 487.506 | 0.67 |
| 15 | 583.502 | 583.518 | 0.63 |

A separate regression in `cpp/render/source/tests/materials_test.cpp` compares two channels of the same pixels on a plate with a moving parent. It checks that the mark broadens and that the profiles agree. On Vulkan through the CPU driver, worst channel differences before the change were 228 levels at eight plain steps and 130 with two views requested. Both now pass the three-level tolerance. This comparison does not depend on the unit box, an encoder, or the character SDK.

**Scope.** This test follows a feature fixed in the receiver's space. Hardware that shades a single representative view at the actual middle can still only show one position of paint that slides across a stationary receiver. Two views can show two positions, not necessarily a streak. A next step is to shade a fixed hit at additional instants, not to redo visibility for every instant. The [timing rule](../specs/2026-12-24-3d-light-definition.md) separates the shader's numerical inputs from held fields, effects and a copy's per-row look.

## What happens after the hit

A still tile can have changing paint. Keeping the second view is necessary but insufficient. Two further questions have different answers: which tiles might need the other view, and which fraction of each view is visible at a given time? A pane that was clear or entirely outside the picture can still be seen later. An overlay in the first half of the shutter can cover *only* the red of a red-to-green surface. Compositing that overlay over the average of the two colours shows red through an opaque cover.

The [materials regressions](../../../cpp/render/source/tests/materials_test.cpp) in the 53rd candidate exercise that chain, including visibility of a line and a card through a changing sheet. Before the last correction the covered sample gave red and green both at 137 instead of 0 and 188, the entering pane was absent, and the two samples behind glass reached 225 instead of 188. On `cef5c5aa0c` the three targeted materials cases and 56 shutter cases passed on the L40S. The CPU scene, package source and shutter suites passed 147 active cases. These results are for Vulkan, not a Metal measurement.

A second check on the L4 used 48 frames of motion with fixed shader numbers. Every raw frame digest was unchanged from the baseline through the first tile correction. In `open_sea` frame 72, the single-step pictures before and after the core change were identical. At eight steps the moving foam, previously sharp on a blurred wave, streaked with it. Inspection at 39 and 103 showed the same direction, less strongly. This checks the appearance at those instants, not the continuity of the foam across a change of texture index.

## Cost of the per-instant values

To isolate the effect on the existing moving meshes, compare the same release sources (`4f64e711f5`) with and without the timing change adapted from `6a25f86fc7`, before the later two-view changes. For each pair the packages differ only in schema number and package hash. On a shared L4, six alternating AB/BA pairs, eight plain steps at 180 degrees, an identical frame to warm each measurement, union of GPU timestamp intervals from `pld-frame-stages`. Both builds warm pipelines on demand as in production; warming every unused pipeline up front exhausted the first slot before a measurement. No outlier was removed.

| Motion | Before, median ms | After, median ms | Median paired difference ms | Median absolute deviation of differences ms |
|---|---:|---:|---:|---:|
| Posed close-up, 1280 × 720 | 27.385 | 27.265 | −0.070 | 9.760 |
| Four moving plates with animated origins, direction, gloss and width, 960 × 540 | 7.112 | 7.088 | −0.018 | 2.387 |

Three pairs for each scene were within 1.1%; the other three fluctuated on the same side across both scenes. The two scenes do not show a consistent regression. The spread rules out claiming either a speedup or equivalence. The constant-input control's 48 frames retained all their raw digests and both versions took a median 1.427 s from the warm command line on a separate, exclusive L4 run. These are not timings of the later tile changes.

## 55th: share visibility across shading instants

For N1 and incremental animation. At `71d101d522`, measure the case where only the paint moves: a still camera, a relief of 980,000 triangles and 60 rocks of 20,480 each, one shadowed sun and a five-octave noise material covering most of the picture. One version holds its number at opening, the other follows the shutter. GPU timestamps, exclusive NVIDIA L4, `PALLADION_GPU_SHARE_MEMORY=0`, 180°. Whole-frame medians after warmup in alternating order (five rounds of twelve frames at 1080p with sun; three rounds with additional light or at 4K). On-demand pipelines; finish registered once.

| GPU ms | One | Eight plain | Film |
|---|---:|---:|---:|
| 1080p held | 8.88 | 9.04 | 9.01 |
| 1080p changing | 8.91 | 48.50 | 15.01 |
| 4K changing | 23.2 | 136.3 | 43.0 |
| 1080p changing with light from all round | 22.6 | 96.6 | 35.3 |

In the separate per-dispatch run, 1080p changing with sun, surfaces took 2.61 → 21.33 ms and shadows 1.59 → 13.45 ms from one to eight. Materials and lighting took 2.11 → 9.57. **About 30 ms of the 48.50 is repeated surface and shadow work** in this scene. This is an opportunity, not a measured saving. Share the visibility and shadow results when their inputs agree; keep all shaded instants. A number changing transparency, displaced light placement or what is reflected may invalidate more than colour. Compare pass costs and retained memory again after the change, including a still control and an actual moving occluder.

Do not take the old picture as truth: at this pin eight columns that flash white one at a time showed only the first in the plain exposure, on the card and in software Vulkan. The extra surface, shadow and shading passes ran; the composite did not average them. The composite time is therefore an underestimate. The film's two views saw two flashes. Verify all eight equal contributions on the corrected plain path before using it as a control.

**Measured follow-up.** After fixing the plain composite, N1 repeated the comparison on an L4 at `c8d4f9b430`, sharing still geometry but keeping the shading instants. Plain eight at 1080p in sun: **47.4 → 16.8 ms**; with light from all round 95.2 → 57.2; 4K in sun 135 → 58.6. The six checked pictures, including the one-flash columns, were byte-identical before and after sharing. Held 8.8 → 8.5 and film 14.4 → 14.5 show no corresponding gain. A fully stationary shot with moving paint was absent from the 59 films and examples N1 inspected. The broader opportunity is to share visibility over the parts of a frame where it actually holds, with a moving subject elsewhere.

## Numbers of a copy

The clock belongs to the shader's receiver, not necessarily to the thing placing the copies. The trial and the render need the same components, including every number of an array. On `c98e51e219` a missing row can take a copy out for part of the shutter. A middle instant cannot stand for the rest if the required rows differ. The reader checks the rows where absence is possible, not every number of every copy in the common case.

There is a second consequence beyond the visible stroke. Keep the places fixed and let a shader read a second table with a missing row. The light kept for a stretch of frames used to treat the copy as still even after it had gone. The [regression](../../../cpp/scene/tests/copies_test.cpp) failed before `6d0a20219a`: the changing presence now ends a stretch, while a change in the numbers alone needn't. This check concerns **row presence**. An otherwise present formula can evaluate to a nonfinite value at one instant on the device. A host check of table membership alone cannot prove such a formula stayed finite between two views.
