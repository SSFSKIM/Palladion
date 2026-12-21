# Back row to blackboard

A ten-second perspective shot through [NovaZeeke’s Japanese Classroom](LICENSE.txt).
The camera starts behind a chair, rises above the row, moves down the aisle
and settles on the whiteboard eraser. The revision changes the eraser’s
base colour to coral. No change of geometry, path or lighting.

**At 1080p, 9,653 triangles are frontmost at pixel centres in the
opening view and just 107 at the close.** The same 79 opaque meshes
are submitted throughout. Conversely the tiny edit goes from hidden
to covering 101,100 centres, while *every* frame key changes. Neither the
submitted mesh count nor the key invalidation count describes this change
of visible work. These are CPU geometry observations, **not timings**.

## What is new

An artist-built interior rather than another orbit about a procedural
object. The layout, detailed geometry and occluders are external. We
authored the shot and revision. Count one new development origin, not a
sample of finished animations. The [cube shell](../cube_shell/scene.py)
exercises transparency and 216 copies of one mesh. This set exercises
distinct indexed meshes, not an instancing benchmark. It does not test
skinning, textures, animation of the geometry, cinematic lighting or audio.

The [adapter](convert.py) uses the [Mitsuba 3 distribution](https://benedikt-bitterli.me/resources/)
of the scene, CC BY 3.0. It preserves all 91,591 positions and 103,832
triangles in source order within each shape, including unused vertices and
degenerate faces. Bake each transform, rotate Y-up to Z-up, round to
seven decimal places. No UVs, imported normals or environment map. Use
one linear reflectance per material, including three flat substitutions
for textures. The [scene](scene.py) uses two-sided surfaces, a directional
light and environment fill. No match to the original still is implied.
The compressed data are in-tree. To reproduce them without overwriting:

```sh
python3 -I perf/c11/library/classroom/convert.py "$ARCHIVE" "$NEW_DIRECTORY"
```

Use the URL and archive digest in [the notice](LICENSE.txt). The JSON
SHA-256 after decompression is
`33c3a2f7d247c7a2417b6c2dc58faa171c57590f49bf4a4a188dedbaf19b4829`.

## How much survives a change in resolution?

[CPU record](visibility.json), Linux release, schema 33. The 300 positions
at 30 Hz include one second held at each end. Both builds have 241
one-step key runs with no key in common. The view hashes also match
across the two builds at each position with eight shutter steps.

| Position | Triangles at 180p | At 1080p | At 2160p | Eraser alone → visible, 1080p |
|---:|---:|---:|---:|---:|
| 0 | 4,026 | 9,653 | 10,815 | 714 → 0 |
| 60 | 3,835 | 8,471 | 9,359 | 754 → 13 |
| 90 | 3,287 | 7,473 | 8,256 | 950 → 744 |
| 150 | 1,555 | 2,325 | 2,483 | 2,429 → 1,957 |
| 210 | 60 | 106 | 107 | 13,957 → 11,776 |
| 240 | 81 | 100 | 101 | 48,671 → 43,738 |
| 270 | 95 | 107 | 107 | 106,296 → 101,100 |

The [probe](../../classroom_visibility.py) reads the verified packages
and the actual one-step frame snapshots. At nine selected positions it
checks that the only snapshot change is one base colour and that the
changed mesh is the eraser. Use the evaluated model and camera matrices,
clip at the near plane, then find the nearest triangle at each pixel
centre, counting a triangle once if it wins anywhere. Count eraser pixels
also without occluders. See [centre hits](../../center_hits.cpp): double
precision, closed edges, first triangle on an exact depth tie, no multisampling
or shading. This samples visibility, not all triangles that consume work.
It neither predicts GPU culling nor proves two rendered frames are identical.
At position 90 the 320×180 grid reports **all 28** eraser samples visible,
where 1920×1080 shows only **744 of 950**. These grids are not nested.

```sh
# Build release tools as in the library README. Also needs a C++20 compiler.
tools/env python3 -B -m perf.c11.classroom_visibility
tools/env python3 -B perf/c11/suite.py --edits classroom
```

## Delivery on the replacement L4, 2026-12-21

**Scaling from another 3D shot by the number of key runs did worse
than scaling by length.** Use both as baselines, not budgets. The
[receipt](delivery/receipt.json) includes all eight takes and the
separate verification probe. Same boot for validation and timing on
`palladion-l4-spot2`, pin `341968bfa`, exclusive hold, strict
collection. Each policy delivered the same file bytes as the other
for each version on all four repeats.

| 1080p HEVC | Original s | Edit s | Both s | Positions/s |
|---|---:|---:|---:|---:|
| Redraw | 1.736 | 1.269 | 3.006 | 199.62 |
| Write cache | 2.431 | 1.940 | 4.371 | 137.28 |

Mean times through file close, summing within each take before
rounding. Rate = 2,400 delivered positions per route divided by
the total time of those eight files. Each file rendered 241 frames
and held the source at 59 more positions. The decoded pictures still
changed on every hold. The eraser invalidated every key; there was
no cross-version hit. Cache writes read back 1,998,950,400 bytes
per file. The two mirrored comparisons cost an extra 1.326 and
1.403 s per original plus edit. Both forecasts picked redraw:
zero regret on this choice.

| Frozen predictor | Redraw error | Write-cache error | Mean absolute error |
|---|---:|---:|---:|
| Positions | +25.67% | +17.98% | 21.82% |
| Key runs | +50.18% | +40.99% | 45.58% |

Use full precision from the prior cube record below, not the rounded
seconds. These predictions also cross a machine replacement. They
cannot isolate a geometry effect.

The separate original took 1.717 s through file close and 8.981 s
through verification from the same start. All 16 decode windows
passed; worst plane PSNR 51.12 dB and largest absolute sample
error 30 codes across both versions ([position data](delivery/frames.json.gz)).
This tests HEVC against each version's own staged NV12, not whether
the eraser is perceptible or the renderer shaded it correctly.

## Before measuring delivery

Can the existing 3D result predict another shot at the same resolution?
Use **only** the [prior cube run](../../screen30/cube_shell.json) at
`8a9ec6b5f`, before either new cube measurement. Multiply each mean
file time by 300/180 (positions) or 241/121 (key runs). Both models
scale startup too. Neither accounts for changed visibility or differences
in work per picture. Keep this comparison separate from a same-build
comparison: the software and sitting have changed too.

| Historical forecast, seconds | Redraw original | Edit | Both | Cache original | Edit | Both |
|---|---:|---:|---:|---:|---:|---:|
| Positions | 2.239 | 1.538 | 3.777 | 2.919 | 2.237 | 5.156 |
| Key runs | 2.675 | 1.839 | 4.514 | 3.488 | 2.673 | 6.162 |

Use the ordinary paired revision pilot on `palladion-l4-spot2`, hardware
HEVC, `master-1080p`, 1920×1080, one step. Validate both packages and
decoded clips against staged NV12 before the separate quiet sitting.
Rotate and reverse the two policies, four takes each; keep verification
separate. Primary error: (forecast − observed) / observed for original
plus edit through both file closes, averaged in absolute value over the
two policies. Sum within each take before mirroring and reducing. Both
models choose redraw; report its excess seconds only if the mirrored
differences resolve the sign. One outcome cannot validate a selector.
