# Do changed keys mean changed pictures?

Count adjacent changes of `pld-ir keys --steps 1` where **every float
byte** in the CPU color buffer is identical before and after. This is
not a test of whether the renderer can decide that before doing the
work. A reused picture does not necessarily preserve picking, shutter
integration, arbitrary backdrops or the GPU result.

Use the [library setup](library/README.md). The additional CPU-only
target is opt-in. Each name runs its entire original timeline, with
the stage and private daemon of the shot library. The probe streams
results, retaining only the previous picture for comparison. Omit
names for all shots; reference rendering of dense illustrations can
be very slow. Keep full-length runs even when most frames are refused.

```sh
tools/env cmake --build --preset release --target pld-picture-pairs
tools/env python3 -B -m perf.c11.picture_pairs exact linearity camera_pixels
tools/env python3 -B -m perf.c11.picture_pairs overlay linearity camera_pixels
```

Both modes use 1920×1080 and one shutter step. **exact** is the
independent 2D area reference over the PDL background, with the same
stroke and flattening defaults as `pld-overlay-pdl` and `pld-exact`.
PDL v1 cannot carry fractional color codes. **overlay** is the
renderer’s CPU Hybrid64 transparent overlay, including its alpha,
without compositing a background. It can accept fractional colors.
Compare within one mode only. Both refuse Tier 1 draws and cards.
A refused position makes both neighboring comparisons unavailable.
A same-key pair that renders differently aborts the probe.

## Initial subset

[Partial rows](picture-pairs-partial.jsonl) on arm64 at the SDK of
`82ab68e85`. The run stopped for host load. Absent shots are unknown,
not zero. The first run is not a representative draw. The denominators
below count **observed key changes**, not all frames. `equal_runs`
lists inclusive zero-based destination positions, so [622,667] means
positions 621 through 667 are identical while every frame key changes.
`rows_sha256` hashes the tool's ordered position, frame key and result
stream. Key digests need not survive a new engine build.

| Shot | Exact equal / observed | Overlay equal / observed |
|---|---:|---:|
| linearity | 93 / 1,167 | 93 / 1,265 |
| camera_pixels | 0 / 150 | 0 / 150 |
| circle_area | 0 / 90 | 0 / 90 |
| area_scale | — | 0 / 351 |
| illustration | — | 0 / 285 |
| physics | — | 0 / 1,102 |
| tetrahedron | — | 0 / 818 |
| vertex_form | — | 0 / 486 |

The two modes agree on all ten runs in linearity. 98 more key changes
touch a color refusal in exact mode. The two sustained runs (579–617
and 622–667) account for 85 of 93 matches. Both occur during the
zoomed tangent reveal. The other eight matches are isolated. This
supports investigating the visibility of **parts of paths**, not
expecting comparable whole-picture reuse on other timelines. A full
camera move, local change or fade that alters even one float fails
this equality test, even if most tiles can be reused.
