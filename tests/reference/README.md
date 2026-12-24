# tests/reference — the reference harness (C1 `K4`, `G5`)

The tools that judge the renderer, built apart from it: nothing here links `cpp/render/`,
`cpp/curve/` or the strip code, and every expectation is computed on the CPU from its
definition. Commands build into `build/<preset>/bin/`; the library is `pld_reference`
(`pld_reference_ocio` adds OpenColorIO).

| What | Where |
|---|---|
| Exact-area 2D reference (root `I4` reference strategy 1; a port of `S1`'s `exact_render`, bit-identical to it on `S1`'s fixtures) | `pld-exact`, `exact.h` |
| PDL v1 fixtures and v2 float-solid display lists | `PDL-FORMAT.md`, `pdl.h`, `fixtures/pdl.py` |
| Generators of `S1`'s `F-abut-white`, `F-abut-color`, `F-axis`, and of `F-coverage` with its text line in a GUST-licensed face | `fixtures/generate.py` |
| Comparison measures and `FD15`'s tolerances as profiles | `pld-compare`, `compare.h` |
| OpenColorIO CPU comparison on the registered patch set | `pld-ocio-check`, `ocio_check.h` |
| Closed-form fixture runner (root `I4` reference strategy 2): hand-built `FrameSnapshot`s, expectations from `FD10`'s resolve in `float64`, a registry other children add to, JSON results | `pld-closedform`, `closedform/` |
| 2D pictures nobody chose: seeded cases built from the SDK, their reduction and a fixed list | `geometry/` (`check.py`, `cases.py`) |

## The exact renderer's standard (C9)

`standard/` holds what lies round the exact renderer for whole scenes
(`docs/doperpowers/plans/2026-12-24-p1-c9-exact-renderer.md`): `set.json`, the scenes and sizes that are judged;
`frames.py`, which three frames of each, by a hash of the scene's name; `engine.py`, the packages and the engine's
pictures of them on Mesa's CPU driver; `compare.py`, the engine's picture against the exact one; `pbrt_check.py`, the
exact renderer against pbrt-v4 on a small scene.

## Generated geometry (C9 M3)

`python3 tests/reference/geometry/check.py search --seeds A-B` draws seeded cases (18 families: slivers,
cusps, huge and tiny shapes, degenerate and repeated contours, strokes at every cap and join, shapes
that share edges or overlap) and judges each against `pld-exact` by the tolerances `C9` registered; a
failure is reduced and written with a picture. `--renderer mirror`, the default, needs no GPU:
`pld-overlay-pdl` then `pld-tier0`. `--renderer gpu` goes through `palladion render`, and `--renderer loop`
through the frame loop, which Mesa's CPU driver can run too. `fixed` draws the list in `fixed.txt` (jobs
`c9-geometry` and `c9-geometry-loop`). The families `stroke` and `curve-stroke` take their reference
outline from its definition, not from the engine's stroker, which the exporter shares.

Three limits are wider than the registered rows, for errors that are no defect: the RMS of `cusp`, `huge`
and `stroke` (a few curves lie along their whole edge up to 0.05 px inside, the renderer's flattening
tolerance; a line at 45 degrees has the same estimate from 64 samples, so the same error, in every pixel),
one pixel of `fan`, and one pixel of a stroke under half a pixel wide (`FAMILY_TOLERANCES`).

## Fixtures

`python3 tests/reference/fixtures/generate.py --out DIR [NAME...]` writes `DIR/<NAME>.pdl`
(1920 x 1080 units, 4 frames; scale 1 is 1080p, scale 2 is 4K) and a descriptive `.json`.
The bytes are the same on every host: the generator uses IEEE double arithmetic only, with
`detmath`'s sine and cosine, and `test_fixtures.py` pins each file's SHA-256. Three equal the
files `S1` measured. `F-coverage` does not: `S1` set its text line in `NewCM10-Regular`, which
is GPL-licensed and whose outlines are never committed, so the same line was set once in New
Computer Modern Italic (GUST Font License) through `S1`'s builder, and its outlines are
`fixtures/f_coverage_glyphs.json`, with `GUST-FONT-LICENSE.txt` and
`F-COVERAGE-GLYPHS-NOTICE.txt` beside it. Its shapes are `S1`'s; `K5` measures it afresh
against `FD15`'s bar.

`pld-exact DIR/F-abut-white.pdl --out REF --frames 0-3 --scales 1,2 --coverage` writes, per
frame and scale, `REF_f<frame>_s<scale>.f32` (premultiplied RGBA float32 in sRGB-encoded
values), `.png`, `.json`, and with `--coverage` the exact per-pixel coverage `.cov.f32`
and the owning draw `.owner.u32`. A 4K frame of these fixtures takes about 0.15 s.

## Closed-form fixtures

`closedform/include/palladion/reference/closedform.h` is the contract: the conventions every
expectation assumes (tone maps by view-transform name, exposure, how unlit and display-referred
Tier-1 draws composite, ties at equal depth, the orthographic mapping), how a child registers a
fixture, how a renderer attaches, and the result's fields. A renderer's own test links
`pld_closedform` with the fixture libraries it runs (this harness's are `pld_closedform_s3`)
and calls `run()`; out of process, `pld-closedform export DIR` writes each
fixture's snapshot, preset and resources and `pld-closedform check RENDERED_DIR` judges the
frames a renderer wrote there. The first entries, `S3`'s `f12`, `tm-mean` and both swap pairs
(with display-referred variants of the swap pairs), are in `closedform/fixtures/s3.cpp`; `C9`'s
(`A3`'s 2D edges against bright 3D edges, a white furnace, a lit sphere) in `closedform/fixtures/c9.cpp`, and `C4`'s (opaque
colours on cards in the world, exact) in `closedform/fixtures/c4.cpp`. Two programs run them all:
`pld-loop-closedform` on the frame loop (jobs `loop-closedform` and `loop-closedform-xbackend`, with each view
transform of the build beside them), and `pld-frame-closedform` on the present renderer (`reference`, `frame-xbackend`).

## Measures and profiles

`pld-compare image REF CAND` quantises float inputs to codes as
`floor(clamp(v, 0, 1) * 255 + 0.5)` and reports PSNR over every compared channel (RGBA
when both sides have alpha, as `S1` measured; an absent PSNR means identical), the largest
code difference and where, pixels beyond 0, 1, 3 and 8 codes, and CIEDE2000. `--interior
COV` adds conflation bleed (`S1` section 3), `--entity A B` the entity-buffer difference.
`coverage`, `entity`, `yuv` (decode-and-compare over the encoder's planes) and `identical`
are the other modes, and `dir` compares every file two directories share (an `xbackend`
member's comparison is `pld-compare dir mac/ l4/ --profile within-1`). Exit status: 0
passed, 1 a check failed, 2 the inputs could not be compared.

| `FD15` row | Profile |
|---|---|
| Metal against Vulkan, 2D-only and closed-form; variants of one pass; Tier-0 GPU resolve against its mirror (colour); closed-form fixtures; composite recomputed in `float64` | `within-1` |
| Metal against Vulkan, frames with Tier-1 content | `xbackend-3d` (with `--entity` for the entity rule) |
| `F-abut-white` | `f-abut-white` (with `--interior REF.cov.f32`) |
| `F-abut-color`, `F-axis`, the fixture's 2D layer | `psnr-48` |
| `F-coverage` | `pld-compare coverage ... --profile f-coverage` |
| Decode-and-compare: hand-off sequence / scenes / lossless path | `yuv --profile decode` / `decode-scene` / `lossless` |
| Same-host bit identity (raw frames) | `identical` |

## Colour

`pld-ocio-check patches --out P.f32` writes the registered set `palladion.ocio-patches/1`
(1436 scene-linear patches with Rec.709 primaries, 64 x 23, padded with black: a grey ramp
over 24 stops, primary and secondary ramps, a hue sweep, the ColorChecker at three
exposures, and values below zero, outside the gamut and far above white). The renderer's
view transform turns it into 8-bit codes; `pld-ocio-check compare --config C --input-space S
--display D --view V --candidate OUT.png` checks them against OpenColorIO's CPU processor
(lossless optimisation, float32) within one code. The set never changes under its name.
