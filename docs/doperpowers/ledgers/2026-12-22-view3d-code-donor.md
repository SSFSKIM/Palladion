# Private discriminator: can host RGB pay for a 3D edit?

On the reviewed #636 source bd484c570. On demand only: `tools/gate run n4-view3d-edit --host l4`
on this pin, by the booked operator. No measurement here. Read validate.log before pairs.log.
The executable is excluded from the default build; no production implementation or preset changes.

## What a result means

W-3d Movers 317, 3840×2160, four samples × eight shutter poses, no screen overlay or ID root.
For each case A and B have identical poses and differ only in the opaque sphere's emission.
Use its ordinary radius, 8% of that radius for a nonempty patch below 1%, then two radii
chosen by **projection alone** to approach 25% and 50% damage. Print the actual rounded area
separately from changed pixels. This is not uniform cost per pixel: changing radius can change
occlusion and depth complexity. Fifth case:
sphere offscreen at every pose. Validation also moves the small sphere away, exposing old-only pixels.

- Clean B: independent whole views and fold. Today: A then B with #636's swept fold and six
  restricted middle views. Repair: same A; restrict the two endpoints to damage D and middles
  to D intersected with #636's middle enclosure. Render all draws in order, original viewport,
  real four-lane tests, tails, half rounding, run and contribution order. Full clears, vertex work,
  private scratch and final fold dispatch still cost. No Y10 outside the grants is read.
  The test fold is compose.slang with one pre-load guard and an exterior sentinel. Use only
  private recyclable views, no publication. LocalResolver Keep models the miss workload:
  every view key changes and no overlay is present. Not loop/store throughput.
- Cull: separate repair variant for each nonempty patch. In the two test raster passes omit
  only mesh draws proven disjoint from D at **every** shutter pose; keep original indices,
  order, all cards and any unknown footprint. Include projection checks in wall time. Report
  draws and triangles over all attempts; compare per attempt to distinguish retries.
- Identical threshold table from #625 4dc3b8d80 and the same final RGBA8 decision in all arms.
  Only the patch is read back on repair. The sink is host RGBA8, so read packed host RGB24
  **on the CPU**, directly into a new full output with alpha 255, filling D from the patch.
  Copy readback rows straight into place; retries replace the whole tentative patch before
  filling the exterior on acceptance. One completed trusted donor is 24,883,200 B plus proof;
  uncompressed, resident host RAM, not disk or an encoder. No linear donor or linear equality claim.
- Check A and its packed donor against clean A before use. Require every B byte, including
  skipped pixels, to equal clean B. Validate exterior poison
  in the private views, corrupt the donor inside D, prefill the host result, force pool exhaustion,
  restart the complete shutter on reported demand and check again. Empty D needs no 3D preparation
  or submission. Reject failed admission or any mismatch, never serve rejected output.
- Five blocks per comparison. Average AB and BA differences in each block, then take the median
  and median absolute deviation (MAD) across blocks. Compare both outputs only after both turns.
  Restore each route's A-only capacities before every first edit, and separately report copies
  trained by one B. No capacity history from earlier sizes. Warm resources and pipelines;
  from validated descriptions, wall includes preparation, proof, graph, retries, completion,
  readback and host assembly. Report summed GPU intervals by damage (zero for empty).
  Seed charge is the larger of median block RGB packing time and incremental seed cost.
  Six-use estimate = first saving + five B-trained savings − one seed, not a timed sequence.
  Drop unless it exceeds twice (first MAD + five trained MADs + seed MAD).
  Report bracketing observations, not an interpolated universal threshold. If all sizes win or
  lose the crossing is not established. A one-edit shot needs the first-edit result separately.

## Software controls (no measurement)

Run only `EditDelivery.Software` on lavapipe at 320×180 with validation. The ordinary radius,
old-only removal and offscreen cases run with `PALLADION_EDIT_MUTATION=none`. In separate
processes, `donor` extends a donor row into the first damaged column; `poison` underdeclares
the last grant by one column while the fold still consumes that column. The latter reads
exterior OW=32, sufficient to saturate even one of eight contributions. Both mutations apply
only to the forced retry control. Require a retry, then `edit witness=donor` or
`edit witness=poison` (whole output checked against the predicted single-column error),
then failure at `first differing byte`. A setup failure or a passing mutant is not evidence.

## Locality argument and limits

`shaders/tier1/tier1_geometry.slang:62–104` evaluates emission, an environment constant and directional
BRDF terms from this fragment's attributes. No cast shadow, scene reflection, ambient occlusion,
indirect transport or exposure feedback. The glossy term does not trace the scene. Occlusion, cards,
sample coverage, colour-sensitive translucent ties and the fold depend on other draws **at that pixel**.
Hence the old and new mesh projections at every sampled pose suffice here, even on disocclusion.
Use prepared MVP and resident mesh bounds with `regions::project`'s outward raster padding,
round to whole 8×8 groups. A hidden but projected object does not certify empty damage.
No dither or other neighbourhood operation follows this fold in the selected output.

Within this single fixed epoch, preset, sample schedule and terminal, compare validated view and ordered
scene hashes after normalizing only that draw's emission and model. Retain its geometry hash for the
offscreen shortcut. Unknown bounds, changed view, lighting, other geometry/material, cards or order
mean whole output. Never generalize to unbounded deformation, shadows/reflections, post-filters,
changed output settings or ID requests without a new proof. The fixture preselects each private
rectangle by inputs and checks that choice again inside the timer; it is not a dynamic cache.
For NV12 a future consumer would expand to whole 2×2 chroma blocks, repeat odd edges and honor the
destination's packing and sum order. No NV12, compression, or GPU-surface result is inferred here.

## Software results, 2026-12-22

Source pin 8a9ec579d, run by Palladion-advisor (chat d0905098:1381): release build on palladion-cpu,
lavapipe with validation. This entry is documentation only; 8a9ec579d remains the pin to run.

| Mutation | Exit | Retry attempts | Observed |
|---|---|---|---|
| none | 0 | 3 | `EditDelivery.Software` OK; 371 changed pixels when visible, 0 offscreen |
| donor | 1 | 3 | `edit witness=donor column=224`, first differing byte 93056 |
| poison | 1 | 3 | `edit witness=poison column=224`, first differing byte 93056 |

Byte 93056 is pixel (224, 72) at 320 pixels per row, in the column each witness names. So both
faults were caught by the byte comparison, after a real retry. This settles correctness at
320×180 on lavapipe only: the 25% and 50% sizes, 4K, the L4 and all timing are still unmeasured.

## Condition for keeping it

A win on 8a9ec579d is not enough. #641 (parallel sorting of long transparent lists) was reported
in the same message at 191 → 143 ms and 185 → 138 ms for the 4K base frame. That lowers the cost
a repair can avoid, and may change the patch's cost too. If the repair wins on this pin, repeat the
comparison with #641 in both arms, and keep the repair only if it wins again. Do not subtract
#641's saving from this pin's figures instead.
