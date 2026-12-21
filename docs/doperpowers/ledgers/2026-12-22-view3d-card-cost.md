# N4: paired cost of display-card support

**Protocol, not a timing result.** On the same code run
`tools/gate run n4-view3d-card-cost --host l4` and separately
`--host mac`, each alone on its device. The job first validates
`ViewControl.CardCost`, including the census, then runs
`ViewCost.CardCost` without validation under `tools/measure --quiet-gpu`.
A failed validation, skip, missing interval, competing GPU client or
failed comparison invalidates the run.

## Read the rows

* **Whole submissions.** W-3d movers at 317 and 321, fixed opening
  camera, no Screen, original meshes, 3840×2160, 4 samples × 8 poses.
  Remove all labels. Either keep that no-card view, or add 2,304
  camera-facing cards, each with sixteen moving 11/32-pixel white
  squares. The latter is a stress fixture, not an estimate of how
  often real labels are that small. Only the preset selection changes
  inside a pair. Both use the whole fold, granted counts, recycled
  views and the same linear/RGBA8 and opening-ID readback sink.
  The sink is part of the GPU interval. This is neither delivery rate
  nor a measurement of the resident video path.
* **`cardFrame` / `cardPair`.** Sum the GPU intervals of every attempt;
  `replay_ns` is the portion after the first submission. No CPU gaps
  between retries. Capacity history is independent per arm and scene.
  Keep lap zero (cold histories, then the second frame) separate. Use
  laps 1–6, alternating AB/BA, and report the median and range of
  matched plane − stock deltas *by frame and scene*. Do not compare
  independent minima or mix in the validation rows without clocks.
  An effect smaller than repeat variation or also present with no
  cards is not evidence for a change of default.
* **`cardStep`.** Per pose, CPU elapsed nanoseconds inside the actual
  view upload callback only, including any repeated writes, not frame
  description, command recording or submission. Separate calls and
  bytes; the sum of bytes must equal the producer counter. Nodes,
  disagreement records and four queue demands are from the accepted
  attempts. Rejected attempts still charge GPU, CPU and retries.
* **`cardShades` / `cardExtra` (validation only).** Count post-mask
  card fragment evaluations including those that would store zero.
  A separate test identity replaces only the inverse footprint map
  by (x/8192, y/8192) at a zero anchor. All such pixels and their
  footprints lie strictly inside the same solid unit-radius path.
  Thus every surviving triangle fragment appends one node; subtract
  the same pose's no-card mesh node count. Mesh masking sees only
  opaque depth, not the additional translucent cards. Subtract the
  same baseline from the ordinary output to count nonempty stores.
  The unit is one call per surviving triangle and pixel: two
  triangles can shade the same pixel. It is not distinct coordinates,
  MSAA lanes, helper threads, or an estimate from box area.
* **`cardWarm`.** Before rendering, measure warming only the view
  pipelines. Warm the stock set first, then extend that exact set
  with the plane group. Subtract the time to share stock alone from
  extension time; the number created must equal a second set of view
  pipelines. Keep the first sample separate from the four repeats.
  Reopening from a base that already shares both groups creates none:
  compare `both_reuse_ns` with `stock_reuse_ns`. This separates
  first registration from repeated package opens, not a cold-driver
  benchmark. If the extra first warm is more than a few milliseconds,
  warm just the resolved view group and add the other lazily when
  selected, keeping the current identity keys and admission checks.

The CPU trace exercises the two classes, retry accounting and both
registries on a reduced fixture. It cannot establish shader counts,
native output or durations.
