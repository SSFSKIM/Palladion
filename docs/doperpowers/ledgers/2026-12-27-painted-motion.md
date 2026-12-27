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
