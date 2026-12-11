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

## Deep zoom: anchor form (design v3, 4.3 rule 5)

Fixture `tools/gen_anchor.py` + `tier0n-anchor-check` (production's PDL reader, builder and CPU mirror; G1
computes the same function from the same device transforms): a 1000x zoom about (1000, 0) scene units at 1080p
(135,000 px a unit), a triangle and a binary64-sampled polyline sharing a straight edge that crosses the frame,
both at alpha 128/255; checked: the shared edge's device endpoints against binary64 truth, and the 50,278 pixels
within 16 px of the edge (150 px or more from its ends) whose alpha is not the draws' own (a gap or overlap).

| form | worst endpoint error | the two draws disagree by | band pixels wrong |
|---|---|---|---|
| V0a today: both draws' points float32 scene coordinates, one float32 view affine | 11.0 px | 0 | 0 (same wrong edge in both) |
| V0b today: triangle placed by its own float32 transform, polyline as V0a | 11.0 px | 5.05 px | 3,134 (up to 124 codes) |
| V1 anchor form, one anchor for the view, both regenerated about it from binary64 | under 1e-4 px | 0 | 0 |
| V2 anchor form, triangle about its own anchor, polyline about the view's | 1e-4 px | 1e-4 px | 0 observed, not guaranteed |

So: the anchor form removes the error (11 px to under 1e-4 px), and abutting stays exact only when the two draws'
shared points come out bit-identical, which one anchor for the view and regeneration from the same binary64
values give (V1); per-draw anchors leave a 1e-4 px disagreement that the earlier two-class fixture shows becomes
single-sample bleed at scale. The fixed-point edge rule (FXP) snaps device coordinates after the transform; it
must be applied to anchored device coordinates (in frame, where the grid is 1/256 px); the 11 px error arises in
an unanchored float32 transform before any snap, so no snap rule can recover it.
