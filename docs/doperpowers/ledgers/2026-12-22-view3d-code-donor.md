# Private discriminator: can the previous frame pay for a 3D edit?

On the reviewed #636 source bd484c570. On demand only, on this pin, by the booked operator:
`tools/gate run n4-view3d-edit-time --host l4` (it needs, and so runs, the validating
`n4-view3d-edit` first). The executable is excluded from the default build; no production
implementation or preset changes. Results of the earlier pin are at the end.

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
  private scratch, the whole-frame resolve and fold dispatches still cost. No Y10 outside the
  grants is read. The test fold is compose.slang with one pre-load guard and an exterior sentinel.
  Use only private recyclable views, no publication. LocalResolver Keep models the miss workload:
  every view key changes and no overlay is present. Not loop/store throughput.
- Identical threshold table from #625 4dc3b8d80 and the same final RGBA8 decision in all arms.
  Only the patch is read back on repair. The donor is the previous RGBA8 output itself,
  33,177,600 B at 4K plus a 112 B proof; no conversion, so a seed adds only the proof.
- **Place** writes D into that same buffer. It needs sole ownership: a sink, cache or encoder that
  still reads the frame rules it out, and the old frame is gone afterwards. **Fresh** copies the
  exterior rows from a donor somebody still holds into a new buffer. Both use the same GPU work.
- The readback is held past its hook (`Recording::holdReadback`, as the loop's bytes sinks do) and
  copied only once every segment is known to fit. In place this is a correctness rule: a rejected
  attempt would otherwise damage the only donor. All arms copy at that same point.
- Check A against clean A before use. Require every B byte, including skipped pixels, to equal
  clean B in both modes. Then, in place and with the donor corrupted inside D: poison the views'
  exterior, force pool exhaustion, require the frame unchanged after each rejected attempt, restart
  the complete shutter on reported demand and compare again. Then edit that buffer a second time
  under B's proof, moving the sphere away. Empty D needs no 3D preparation, submission or, in
  place, host copy.
- Five blocks per comparison. Average AB and BA differences in each block, then take the median
  and median absolute deviation (MAD) across blocks. Compare both outputs only after both turns.
  Restore each route's A-only capacities before every first edit, and separately report copies
  trained by one B. Fill both sinks before the first turn, the in-place one with A. Wall runs from
  validated descriptions through preparation, proof, graph, retries, completion and host copy.
  `host_copy_ns` is now every host byte moved, the patch included; the earlier pin's
  `host_merge_ns` left the patch out. GPU intervals are summed by damage (zero for empty).
  Six-use estimate = first saving + five B-trained savings − one seed, not a timed sequence.
  Drop unless it exceeds twice (first MAD + five trained MADs + seed MAD).

## Software controls (no measurement)

Run only `EditDelivery.Software` on lavapipe at 320×180 with validation, one process for each
`PALLADION_EDIT_MUTATION`. `none` must pass. The others apply only to the forced retry and must
print their marker and then fail at `first differing byte`:

- `donor` leaves the first damaged column as the corrupted donor had it: `edit witness=donor`.
- `poison` underdeclares the last grant by one column while the fold still reads that column.
  Exterior OW=32 saturates even one of eight contributions: `edit witness=poison`.
- `early` copies the output of an attempt that did not fit: `edit witness=early`. It must fail right
  after the first rejected attempt, so the line `edit poison retry attempts=` is absent.

For the first two, require a retry before the marker. Every marker is printed only if all the
other bytes match the prediction. A setup failure or a passing mutant is not evidence.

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

## Results of the earlier pin, 2026-12-22

All on 8a9ec579d, run by Palladion-advisor. That pin kept a packed RGB24 donor, expanded it into a
new buffer on every repair, and had an extra arm that skipped mesh draws outside D.

**Software** (chat d0905098:1381; release build on palladion-cpu, lavapipe with validation):
`none` passed with 3 attempts on the forced retry. `donor` and `poison` each failed as predicted
at column 224, first differing byte 93056, which is pixel (224, 72).

**L4, validated:** passed at all five sizes, including the retries and the offscreen case.

**L4, timed** (gate run `20261222-005452-edit-pairs-8a9ec57`, 5 blocks of AB/BA, A-only
capacities; the wall, GPU and host medians are the advisor's, chat ee3fc684:25):

| Damage | Today, ms | Repair, ms | Repair GPU, ms | Host copy, ms | Median saving ± MAD, ms |
|---|---|---|---|---|---|
| 0.03% | 203.5 | 36.7 | 16.6 | 15.5 | 166.4 ± 0.1 |
| 2% | 204.0 | 38.6 | 18.7 | 15.1 | 165.2 ± 0.5 |
| 25% | 206.1 | 54.0 | 36.4 | 11.4 | 151.4 ± 0.3 |
| 50% | 189.6 | 85.4 | 69.8 | 7.9 | 104.7 ± 0.5 |
| offscreen | 206.2 | 15.5 | 0 | 15.4 | 191.4 ± 0.3 |

- A seed cost 12.8–13.6 ms, so one use repaid it at every size. No break-even was found up to 50%.
- The host copy was mostly the RGB24 expansion. This pin removes that conversion.
- Skipping draws changed the saving by at most 1.6 ms, with no consistent sign, so the arm is gone. The pass
  breakdown at 09baccf3d agrees: all 7.9M triangles cost about 1.3 ms.
- That breakdown's empty frame spends 10.7 ms in the resolve and 12.8 ms in the fold, both over the
  whole screen. incremental-animation owns making the resolve honour `needed`; clip this private
  fold to D after that. #636's poison is written by that same resolve, so the control then needs
  its own pass that fills the view first, or it would pass without testing anything.

One scene, one kind of edit, one machine, and the serial tail sort in both arms.

## Condition for keeping it

#641 (parallel sorting of long transparent lists) was measured at 191 → 143 ms and 185 → 138 ms for
the 4K base frame (chat d0905098:1381). That lowers the cost a repair can avoid, and may change the
patch's cost too. Repeat the comparison with #641 in both arms, and keep the repair only if it wins
again. Do not subtract #641's saving from these figures instead.
