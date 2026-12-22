# N4: paired cost of display-card support

**Protocol, not a timing result.** On the same code run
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
