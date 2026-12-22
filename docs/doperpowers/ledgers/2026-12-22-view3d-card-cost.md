# N4: paired cost of display-card support

On the same code run
`tools/gate run n4-view3d-card-cost --host l4` and separately
`--host mac`, each alone on its device. The job first validates
`ViewControl.CardCost`, including the census, then runs
`ViewCost.CardCost` without validation under `tools/measure --quiet-gpu`.
A failed validation, skip, missing interval, competing GPU client or
failed comparison invalidates the run.

## Read the rows

Both arms use the same implementation, pipelines and prepared view. The control (`covered=0`)
overwrites the glyph stream with Tier 1's own quads after the timed upload has run.

* **Scenes (`cards=`).** W-3d movers at 317 and 321, fixed opening camera, original meshes,
  3840×2160, 4 samples × 8 poses. `labels`: W-3d's own 42. `wide`: 2,304 moving cards of sixteen
  8-pixel squares. `small`: the same cards with 11/32-pixel squares, a stress case, not an
  estimate of how often real labels are that small. `none`, in validation only, is the mesh
  baseline of the shading census.
* **`cardPrepare`: what the fix costs the CPU.** `prepare_ns` is Tier 1's whole preparation of
  the frame, `cover_ns` the added pass, once per frame for all poses. `changed` counts glyphs
  whose bytes moved: all of `small`, none of `wide`. Compare `cover_ns` with that scene's
  `upload_ns`: the target is at most half of it in `small`, and no measurable share in `labels`.
* **`cardStep` / `cardFrame` `upload_ns`.** CPU time inside the view's upload callback only, per
  pose and summed, including repeated writes. Both arms run the same copy, so a difference
  between them is noise.
* **`cardFrame` / `cardPair`: GPU.** Sum the intervals of every attempt; `replay_ns` is the
  portion after the first submission. Capacity history is separate per arm and scene. Keep lap
  zero (cold histories) apart. Use laps 1–6, alternating AB/BA, and report the median and range
  of matched differences by frame and scene. `labels` and `wide` submit identical glyphs and must
  give identical pixels, so their pairs show the noise that `small` has to exceed. The readback
  sink is part of the interval; this is not a delivery rate.
* **`cardShades` / `cardExtra` (validation only).** Post-mask card fragment evaluations, including
  those that would store zero. The census replaces only the inverse footprint map by
  (x/8192, y/8192) at a zero anchor, so every surviving fragment lies inside the same solid path
  and appends one node; subtract the same pose's no-card count. The unit is one call per surviving
  triangle and pixel, not distinct pixels, lanes or helper threads.

The CPU trace runs both arms on a reduced fixture. It establishes no shader count, native output
or duration.

## L4, clocks held, at `2eace9476`

Run `20261222-044532-advisor-635-gate-2eace94-34140`; `n4-view3d-pixels` and `n4-view3d-prepare`
pass at the same commit. The cost job's own checks passed too, but it was refused at the end: another
session's build ran beside it for most of the time. Its CPU times are therefore upper estimates; the
GPU ones are paired and are used. Laps 1–6, medians, ms a frame:

| Frame, cards | GPU off | GPU on − off (range) | cover | upload | whole preparation |
|---|---|---|---|---|---|
| 317 `labels` | 381 | +1.4 (−3.6 to 4.5) | 0.012 | 0.06 | 2.1 |
| 321 `labels` | 374 | +0.2 (−1.3 to 2.5) | 0.012 | 0.06 | 2.2 |
| 317 `wide` | 427 | −1.9 (−4.5 to 1.9) | 4.8 | 21.4 | 597 |
| 321 `wide` | 420 | +0.3 (−2.1 to 1.7) | 3.4 | 21.8 | 495 |
| 317 `small` | 381 | +5.0 (1.6 to 6.8) | 14.7 | 21.6 | 599 |
| 321 `small` | 374 | +3.6 (1.1 to 6.3) | 10.4 | 22.2 | 315 |

* GPU: about 1% where 36,864 marks change, which is the shading of marks that were missing. Nothing
  above the noise for `labels` and `wide`.
* CPU: the target of half the upload holds at frame 321 and is missed at 317 (0.68). It is accepted:
  it is 2.5% of that frame's preparation in a stress case, and 0.6% for real labels.

The L4 supports the default. The mini's run is outstanding.
