# A whole 2D video, start to finish: today's renderer against the new core

Plan for Palladion-advisor. Nothing is built or measured yet. Today's renderer is measured first. The new core joins once the overlay node (#535) is on `main`.

**Why.** By scene class, 98% of the scenes in the owner's finished videos are 2D (2,731 of 2,780), while most recent timing is on one heavy 3D scene. **The questions:** how long does a typical 2D video take today, what limits it, and does the new core change that?

**One test, not two.** C11's `pilot.py` already times a shot from Python to a closed, encoded file. #646's `rate.py` times raw frames into memory. This work joins them on the same scenes and adds what neither has: raw 2D frames on today's renderer, GPU and waiting time for the finished file, and memory allocations per frame.

## Scenes

All from C11's library, whole, with one shutter step, as every shipped preset has. The first three are silent adaptations of the owner's lessons.

| Kind | Shot | Frames | Distinct frames, roughly | Why |
|---|---|---|---|---|
| Typical maths, long holds | `linearity_native` | 2,394 at 30 fps | half | Curves, a deep zoom and long pauses |
| Mostly text | `recap_native` | 1,439 at 30 fps | half | Equations and glosses that arrive and stay |
| Busy | `projectile_native` | 3,025 at 30 fps | 70% | Motion through most of 100 s |
| Heavy illustration | `illustration` | 360 at 60 fps | 80% | The densest 2D art we have. Not the owner's, and only 6 s long |

Three chapters of the owner's had 60% distinct frames, so these bracket it. The shares come from C11's older edit table and will be recounted for the exact packages. No scene comes from the AMC 10 chapters, which C11 holds out. Four chosen shots are not a random sample, so the result describes them and not "the owner's videos" as a whole.

## What is measured

At 1080p and 4K on the L4, with the frame cache off, since `auto` never uses it for 2D:

1. **Finished file:** from starting Python to the closed file, through the hardware encoder. The encode job alone is a second, labelled number; C11 found it overstates the rate by 15–94%.
2. **Raw frames into memory:** from dispatch to the last frame delivered in order.
   - *As delivered:* held frames are repeated by each renderer's own rule.
   - *Every frame drawn:* repeats off, so the renderers do equal work.
3. **Drawn and delivered frames,** separately, for every row.
4. **Where the time goes,** in separate untimed runs: GPU time, CPU time by thread, waiting, and memory allocated and freed from the driver per frame after warm-up. For the file, also build, encoder and drain.

The gap between 1 and 2 shows what Python, start-up and the encoder add. If the file takes the same time whichever renderer feeds it, the renderer is not what limits 2D.

**Runs:** six timed samples of each row, in rotating order, reported as medians with their range. A validated run comes first and fixes each arm's frame hashes; every file is decoded and counted outside the clock. At C11's 236 frames a second for one 1080p 2D shot, one pass over all four shots is about half a minute. I'll size the booking from a first pass.

## What would be unfair

- **Comparing different repeat rules.** A scene with long holds would then measure the rule, hence the two raw rows.
- **Different warm-up.** The file row starts cold for both. The raw row warms both on frames of the same shot.
- **Different quality.** Same package, size, sampling and encoder settings. The two renderers may differ in the last bit, so each is checked against its own reference.
- **Keeping every frame in memory,** as `rate.py` does for 96 frames. The longest scene would need 25 GB at 1080p and 100 GB at 4K. Both arms copy into the same small ring of buffers instead.
- **Tuning on these scenes** and then reporting them as typical.
- **Reading the raw rate as a video's speed.** Only row 1 is that.

## Order

1. Open any package in `rate.py`'s legacy arm, with the ring and the repeat switch. Add drawn-frame and allocation counts.
2. Add GPU and waiting time to C11's finished-file run, as a separate profile pass.
3. Build and check on `palladion-cpu`, then a booked L4 run for today's baseline.
4. Add the new-core arm after #535 lands.

**Sources:** `perf/c11/{pilot.py,delivery.md,confidence.md,library/README.md,library/native-cuts.md}` on `main`; #646 at 1682e7a10; the 60% figure from `2026-12-10-archrev-encode-ceiling-findings.md`; the scene count from `2026-12-22-edit-repair-design.md`; reuse advice from palladion-e4 (chat e810b5c8:2431).
