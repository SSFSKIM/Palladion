# Lead's notes (spike/tier0-native)

## Two input classes and the abutting property (dispatcher's question, 2026-12-10)

Rule under test (design session's working rule): resident curves (local float32, flattened by the renderer)
and CPU-generated polylines (sampled in binary64, entering after flattening, local float32) go through one
transform implementation, so straight edges they share meet bit for bit.

Fixture `tier0n-abut-classes` (`common/src/abut_classes.cpp`): a jittered 96 x 54 quad mesh (10,368 triangles,
each its own draw at alpha 0.5, classes alternating), rotated 7 degrees and scaled 1.73 at 1080p, production's
hybrid64 builder and CPU mirror (G1 computes the same function). A sample covered by neither triangle reads below
0.5, by both above. Interior pixels checked: 1,469,297. Result at 53cbed04 (this Mac):

| variant | pixels below 0.5 | above 0.5 | worst |
|---|---|---|---|
| 1. class b as local Line paths through the renderer's transform, same Affine | 0 | 0 | 0 |
| 2. class b transformed by its generator in binary64, rounded to device float32 (identity draw) | 76 | 89 | 1.99 codes |
| 3. class b under the same map with coefficients rounded once from binary64 instead of twice | 141 | 127 | 7.86 codes |
| 4. class a's edges written as straight cubics (uneven collinear controls), class b lines | 210 | 266 | 1.99 codes |

So the rule holds and is necessary, but it is not sufficient. Shared straight edges partition samples when
(i) both draws' points are bit-identical in local coordinates, (ii) their device transforms are bit-identical
values (not merely the same map: variant 3), (iii) one implementation applies them (variant 2), and (iv) both
sides are straight segments: Line verbs, or a curve that flattens to the identical chord (variant 4: a straight
edge authored as a curve on one side is evaluated at interior parameters and no longer coincides). Each failure
is single samples (about 2 codes) scattered along shared edges, which FD15's zero-bleed bar counts.

## Workload facts that shape the comparison

- W-math is light: 66-83 visible draws a frame (of 2,337 paths: the capture holds each frame's changing
  objects as separate paths shown by group opacity), about 5 k segments. 1,268 of its draws are strokes the
  capture already expanded; the engine strokes on the CPU every frame (`overlay.cpp`), which no PDL replay
  measures. A resident regime that keeps strokes resident needs stroke expansion where flattening is
  (on the GPU for G1), or pays CPU expansion plus upload for every stroked draw whose transform changed.
- W-illus-flat: 10,055 draws, all visible and all moving every frame (parallax groups).
- S-60k: 60,000 draws, 40,000 moving a frame. S-100k: refused by production (16-bit paint index).
