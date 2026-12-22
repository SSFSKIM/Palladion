# A whole 2D video, start to finish: today's renderer against the new core

Plan for Palladion-advisor. Today's renderer is measured at 1080p (results at the end); 4K is queued. The new core joins once the overlay node (#535) is on `main`.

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

## Today's renderer at 1080p (L4)

Orders below are linearity / recap / projectile / illustration.

- **Finished file** (12fd6efce, medians of 6): 429 / 260 / 309 / 37 frames a second, from starting Python to the closed file.
- **Raw frames** (02cc42190): 390 / 282 / 263 / 43 with held frames reused, 313 / 210 / 230 / 36 with every frame drawn. The GPU is mostly idle: one CPU thread is 94–99% busy.

**Where the job's thread spends a drawn frame** (6afa1d690, stack samples of one untimed run, ms):

| | linearity | recap | projectile | illustration |
|---|---:|---:|---:|---:|
| Whole loop | 2.61 | 4.38 | 3.62 | 30.26 |
| Coverage on the CPU | 0.77 | 1.74 | 1.56 | 9.57 |
| Evaluating the scene | 0.45 | 1.03 | 0.92 | 6.04 |
| Listing draws, flattening curves | 0.21 | 0.34 | 0.30 | 10.00 |
| Packing and uploading strips | 0.07 | 0.11 | 0.15 | 2.53 |
| Waiting for the encoder, all 16 slots full | 0.67 | 0.54 | 0.27 | 0.12 |
| The encoder sink's own work | 0.25 | 0.25 | 0.18 | 0.59 |
| Hashing, recording, the rest | 0.19 | 0.37 | 0.24 | 1.41 |

- **The wait for the encoder comes in still stretches,** up to 123 ms without a break. It is 26 / 12 / 7 / 0.4% of the loop, the most that repeat pictures could save today by removing it.
- **With coverage on the GPU and nothing else changed,** 1.17 / 2.10 / 1.80 / 20.6 ms a drawn frame stay on that thread.
- **Outside the frame loop,** the encode job spends about 0.2 s creating the device, 0.22 s opening the encoder and 0.09 s closing it. Outside the job, about 0.39 s is Python starting and importing `palladion`.
- **A bias in the sampler:** it is delayed while all threads are busy and then sees the job waiting for its last helper. Coverage's total holds, but its split into passes does not. Correcting for it predicts the thread's own CPU clock within 1.3% (5% on projectile).

## Today's renderer at 4K, and the new core (L4, natural clocks)

Orders are linearity / recap / projectile / illustration, in frames a second.

- **Raw frames into CPU memory at 4K** (e7476cf81, medians of 4): today 306 / 253 / 250 / 31.7 with held frames reused and 266 / 202 / 229 / 26.3 with every frame drawn. The new core, drawing every frame: 230 / 232 / 228 / 72.7. Copying the picture to CPU memory is 2.5 ms of its 4 ms frame, in every row.
- **Whole videos, first frame to closed file** (f10e48556, medians of 6, each renderer's own NVENC sink). The new core draws and encodes a held frame once:

| | 1080p, today | 1080p, new | 4K, today | 4K, new |
|---|---:|---:|---:|---:|
| linearity | 729 | 1,508 | 404 | 596 |
| recap | 430 | 1,294 | 297 | 617 |
| projectile | 407 | 1,128 | 278 | 496 |
| illustration | 44 | 132 | 32 | 75 |

- **Opening and closing the encoder is outside those figures:** 374 ms at 1080p and 490 to 510 at 4K for the new core, 124 and 153 today.
- **At 4K the maths videos run at the card's 72 W limit** in 97 to 100% of samples, with the core at 1,845 to 1,890 MHz of 2,040; today's in at most 1%. Pictures encoded a second hardly moved when held frames stopped being drawn and encoded (374 to 360 on linearity), so energy per picture is what counts there. The same engines encode 502 a second alone. Whether the encoder's clock falls was not recorded in these runs.
- **At 1080p** linearity encodes 911 pictures a second, close to one session's 1,004.

Files: `~/.local/share/palladion-gate/runs/`, `full-video-2160-e7476cf81` and `encoded-f10e48556`.
