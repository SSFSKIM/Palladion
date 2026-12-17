# Does Tier 1 need another origin inside the shutter?

Private diagnostic **ORIGIN1** at `8478b0308`. [Source](origin.h);
use this directory's runner modes `build origin` then `origin`.
This is *not* [PAIR's](PAIR.md) absolute-world diagnostic with a
different label. Neither study is a native rendering measurement.

## Reference frame

The evaluator already subtracts the opening camera position from
every world translation in double before snapshot narrowing. See
`cpp/eval/src/frame_snapshot.cpp` at this pin: lines 327–330,
361–370, 844 and 905–914. The camera view is the inverse **after**
rebasing. W3d constructs its snapshot separately, making the same
choice: `perf/tools/w3d/src/w3d.cpp` lines 361–364, 395, 424.
`cpp/render/tier1/src/tier1.cpp` lines 1214–1221 recover the current
camera from that step's narrowed view; it need not be zero after
the opening. `shaders/tier1/tier1_geometry.slang` transforms the
vertex to world, interpolates world and subtracts it from that camera
for perspective shading. Absolute placement and shutter displacement
are therefore **different** precision problems.

Use the same 13 W3d mesh draws and eight left-endpoint poses over
half a frame at 60 fps. Sample entire rows 3,11,... relative to f51
320×180 and the 192×144 crop at (768,336) of f17 1920×1080. No cards
or overlays. Report both the shot sun alone (`sun*`) and [MANY's](MANY.md)
eight-light diagnostic, with the same stored normals, GGX kernel,
ordered float32 sum, half packing per fragment, four lane folds per
pose, shutter resolve and diagnostic AgX. No material or sampling edits.

The experiment isolates **view direction**, not changes to visibility.
Use double geometric centre rays and triangle planes to derive
perspective weights. Keep coverage, depth, ordering, weights and
normal interpolation identical across arms. Even a pixel-rate
extrapolation uses the signed direction; `unsafe` counts pixels where
a centre depth is nonpositive, `inside` counts hits where all centre
weights are nonnegative. Check double weighted vertex positions
against the centre-ray point, reporting the worst component error
divided by max(1, largest absolute point component).

For each frame choice, narrow the W3d model after translating it,
narrow W3d's look-at view, use the pinned Tier-1 inverse in double,
then store its camera position as float32. Transform local float32
vertices by float32 multiply/add without contraction. Interpolate
them with the fixed double weights, round the varying once, subtract
in float32, normalize in double and store the float32 view. This is
one controlled arithmetic model, **not** a model of hardware varying
precision, changed MVP, clip, raster or contracted shader arithmetic.
Fixing the true weights can expose extrapolation errors that a joint
change of projection and varying might alter in either direction.

- `ray64` is the geometric signed unit ray reference, not a
  double-lighting renderer. `ray32` narrows only that ray.
  `openingPoint` rounds the exact relative centre point and eye
  before subtraction, without rounded model, view or vertex products.
- `absolute`, `opening`, `step` use a fixed world zero, the actual
  opening-eye policy and a hypothetical eye origin at each pose.
  Require opening and step to agree at pose zero.
- `farAbsolute` and `farOpening` translate the whole world including
  the camera by (1024,−1024,1024) metres. `moving8` and `moving1024`
  translate everything together along x from zero to 8 or 1024 metres
  by the last pose while retaining the opening origin. `movingStep`
  uses the latter displacement with per-step rebasing. These are
  numerical stress controls, **not** new authored camera moves. All
  have the same ideal image.
- `rmsUr` and `peakUr` are unit-vector chord errors × 10⁶ (approximately
  microradians for small errors). `groups` sums distinct stored view
  triples per pixel-pose; `HF` counts half-vector/Fresnel pairs if
  shared exactly within each such group, one per front-facing lamp.
  Error counts default to differences from ray64. `vsOpen*` measures
  changes relative to the current policy, not improvements. Only model
  matrix records are counted for the storage comparison; a draw whose
  eight float matrices are bit-identical needs just one record.

## Results

[Output](origin.txt). **Keep the opening origin on this evidence.**
The camera travels 8.59 cm between the opening and last sampled pose.
The current relative camera position at that pose is within 5 nm of
the double value on both tracks. Per-step zeroing changes some half
fragments but **no final RGB8 pixel** relative to opening on either
ordinary track, for the shot sun or the eight lamps.

| sample | basis | direction RMS (µrad) | sun half mismatches | eight-light half mismatches | H,F pairs |
|---|---|---:|---:|---:|---:|
| f51, 229,615 hits | absolute | .0390 | 13 | 27 | 604,018 |
| | opening | .0524 | 12 | 18 | 667,979 |
| | step | .0524 | 11 | 22 | 654,760 |
| f17, 174,665 hits | absolute | .0277 | 5 | 16 | 453,327 |
| | opening | .0321 | 3 | 16 | 485,174 |
| | step | .0304 | 1 | 20 | 479,125 |

The improvement from opening to step is inconsistent even as a
numerical metric. On f17, peak unrounded display error against ray64
falls from .00181 to .000405 code with the sun, **rises** from .000707
to .00138 with eight lights. There are 16 intermediate eight-light
changes between these two policies. Opening vs step direction peaks
are both 2.33 µrad, much higher than .135 and .110 on the subset with
centre inside the triangle. On f51 opening, all 18 mismatches are on
extrapolated hits. The double position cross-check stayed within
1.2e−8 relative to the stated scale. Avoid attributing the whole
error to the final camera subtraction: `openingPoint` alone peaks at
.108 µrad on f17. Rounding a model plus transformed vertices is a
different error source. No arm here controls actual hardware weights.

Absolute arithmetic can win near the origin, but **placement** exposes
its weakness. At f17 farAbsolute has 3,868 eight-light mismatches and
four final pixel changes; farOpening reproduces the ordinary opening
half4s exactly on both captures. This is the protection the existing
implementation already provides. **Travel** of 8 m still changes no
final bytes versus opening. At an extreme common displacement of
1,024 m during one shutter, f17 moving1024 has 1,417 eight-light
mismatches and two final pixel changes, vs 20 and zero with movingStep.
The peak is still only .00464 code for moving1024; byte differences
near rounding thresholds do not show visible degradation by themselves.
Neither stress is a proposed threshold.

The sharing gain is also small: at f17, step avoids 6,049 of 485,174
H,F pairs, and f51 avoids 13,219 of 667,979. In return step expands
41 stored mesh model matrices to 104 by losing held transforms, an
extra 4,032 raw bytes per snapshot in this example. That does not
measure total package traffic or native performance. A signed camera
ray would share far more (172,512 pairs at f17) but changes 19 packed
fragments vs opening and is a **separate shading identity**. No
rebase, projection, shader, render key or default change follows.
