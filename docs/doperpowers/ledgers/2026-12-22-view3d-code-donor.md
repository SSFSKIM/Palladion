# Private discriminator: can host RGB pay for a 3D edit?

On the reviewed #636 source bd484c570. On demand only: `tools/gate run n4-view3d-edit --host l4`
on this pin, by the booked operator. No measurement here. Read validate.log before pairs.log.
The executable is excluded from the default build; no production implementation or preset changes.

## What a result means

W-3d Movers 317, 3840×2160, four samples × eight shutter poses, no screen overlay or ID root.
For each case A and B have identical poses and differ only in the opaque sphere's emission.
Use its ordinary radius, then choose two radii by **projection alone** to approach 25% and
50% damage. Print the actual rounded area separately from changed pixels. This is not uniform
cost per pixel: changing radius can change occlusion and depth complexity. Fourth case:
sphere offscreen at every pose. Validation also moves the small sphere away, exposing old-only pixels.

- Clean B: independent whole views and fold. Today: A then B with #636's swept fold and six
  restricted middle views. Repair: same A; restrict the two endpoints to damage D and middles
  to D intersected with #636's middle enclosure. Render all draws in order, original viewport,
  real four-lane tests, tails, half rounding, run and contribution order. Full clears, vertex work,
  private scratch and final fold dispatch still cost. No Y10 outside the grants is read.
  The test fold is compose.slang with one pre-load guard and an exterior sentinel. Use only
  private recyclable views, no publication. LocalResolver Keep models the miss workload:
  every view key changes and no overlay is present. Not loop/store throughput.
- Identical threshold table from #625 4dc3b8d80 and the same final RGBA8 decision in all arms.
  Only the patch is read back on repair. The sink is host RGBA8, so read packed host RGB24
  **on the CPU**, directly into a new full output with alpha 255, filling D from the patch.
  No extra upload and download. One completed trusted donor is 24,883,200 B plus proof;
  uncompressed, resident host RAM, not disk or an encoder. No linear donor or linear equality claim.
- Require every RGBA byte, including skipped pixels, to equal clean. Validate exterior poison
  in the private views, corrupt the donor inside D, prefill the host result, force pool exhaustion,
  restart the complete shutter on reported demand and check again. Empty D needs no 3D preparation
  or submission. Reject failed admission or any mismatch, never serve rejected output.
- Seven alternating pairs per size after warm-up. From validated descriptions, same warm resources
  and pipelines: wall time includes CPU preparation, proof, graph, retries, completion, readback
  and host assembly. GPU intervals alone omit CPU work. Seed charge is the larger of median RGB
  packing time and paired median incremental seed cost. Report first-edit net and six times the
  paired median saving less one seed, not a timed six-frame sequence. Drop a size unless this
  six-use estimate exceeds twice (six paired median absolute deviations plus one seed MAD).
  Report bracketing observations, not an interpolated universal threshold. If all sizes win or
  lose the crossing is not established. A one-edit shot needs the first-edit result separately.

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
