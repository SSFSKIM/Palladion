# One kernel for the triangle, the author's material and its light: tried, not built (2026-12-26)

**The question.** `engine.materials` runs an author's code at each point and writes a record of 16 bytes; the resolve of `engine.lit3d.materials` reads it and lights the surface. Would one kernel that does both, with nothing written between, save 0.3 ms or more of a 1080p frame? That was the bar for building it.

**The answer: no.** On all four films that wear authors' materials the fused kernel is slower, by 0.20 to 0.30 ms at 1080p, and by 0.74 to 0.81 ms at 4K on the three measured there in full. Even a bound that also passes finished tiles by, and never stores them, gains 0.09 to 0.23 ms.

## What was tried

From `c12/n6-found-once` 3d5cc6b3c6; the trial is `PLD_FUSED` on `c12/n4-fused-kernel`, not for landing. `shaders/view3d/fused.slang` lights the record where the author's code has just made it, by the same functions as `lit.slang`, and hands on light alone.

- *fused*: that kernel, for any lamps. The resolve finds light in the record and lights nothing itself.
- *for suns*: the same, compiled for suns and the sky alone. `container_port` has rectangles, so it has none.
- *tiles passed by*: besides, the author's kernel marks a tile that one material fills, and the resolve leaves it after one word. **A bound:** it doesn't store those pixels, so its picture is wrong, and a product would pay for that.

## Times

ms a frame, `materials` + `resolve` + `resolve left` over all views, mean of two turns in turned order; blur on; palladion-l4 alone, clocks natural. Each is beside the separate kernels of its own round.

| 1080p | separate → fused | separate → for suns | separate → tiles passed by (bound) |
|---|---|---|---|
| down_landscape (280 frames) | 1.39 → 1.65 | 1.39 → 1.57 | 1.39 → 1.16 |
| after_rain (208) | 1.78 → 2.08 | 1.79 → 2.03 | 1.82 → 1.64 |
| saddle (256) | 2.49 → 2.78 | 2.53 → 2.77 | 2.51 → 2.42 |
| container_port (288) | 1.77 → 1.97 | – | not run |

| 4K | separate → for suns |
|---|---|
| down_landscape (144 frames) | 5.23 → 5.97 |
| after_rain (104) | 6.44 → 7.22 |
| saddle (128) | 10.01 → 10.81 |

- 1080p: one-minute load 1.0 to 7.0, 1790 to 1990 MHz, 48 to 68 W. 4K: load 1.0 to 4.0, 1490 to 1745 MHz, 61 to 72 W.
- `container_port` at 4K ran only with a resolve that neither lights nor stores finished pixels: 7.01 → 7.06, no gain even so.
- The tile bound was not run at 4K. By the ratio of the two sizes (3.6 to 4) it would be 0.4 to 0.9 ms of 27 to 42, an estimate, before the storing is paid for.
- Not in the tables: the trial's `find materials` takes 0.06 to 0.12 ms more, since it borrows the pass of painted surfaces. A product would not.

**Pictures** (L4, NV12 at 1080p): 33 frames of the four films fused, and 24 of three films for suns, differ from the separate kernels' in 0 to 4 of 3,110,400 bytes, each by one code.

## Registers, and why it doesn't gain

What the driver (615.71.10) says; nothing is on a stack:

| | registers | shared memory |
|---|---|---|
| authors' kernels, separate | 38 to 80 | 0 |
| fused | 72 to 96 | 5 to 10 KB |
| for suns | 56 to 72 | 0 to 7 KB |
| the resolve for materials (`around`) | 96, one 128 | 2 to 9 KB |

The authors' kernels declare no shared memory. That the driver keeps there what has no room in registers is a likely reading, not a proven one.

- **The record was not what cost.** In `down_landscape` a resolve that lights nothing still takes 0.52 of 0.81 ms: it reads each pixel's surface, sorts it and stores it. So lighting is 0.29 ms there, and in the author's kernel the same lighting costs 0.52. It runs with the author's values held, in up to twice the registers.
- **The fixed part stays.** Fusing moves the light and leaves the resolve's other work. Only passing whole tiles by touches that, and that is all of the bound's gain.

## Beside it: a leaner resolve with separate kernels

- *Lighting from the record alone* (no look, no images): 0.00 to 0.05 ms, within the noise, and the trial drew wrong pictures of `after_rain` (up to 177 codes off): it reads a record for surfaces that wear no shader, too. Nothing to land.
- *The same compiled for suns and the sky:* 0.09 to 0.11 ms less at 1080p on the three films (1.39 → 1.30, 1.82 → 1.72, 2.51 → 2.41). It has the same fault, its pictures were not compared, and suns alone were not timed apart. So this is a lead: `view.cpp` says that suns save nothing with a package's materials, and that is worth asking again, as a variant of its own (`lit_materials_suns`, in `bind.py`, `CMakeLists.txt`, `images_step.cpp` and `view.cpp`).

## Where the time of material and light goes at 4K

ms a frame, separate kernels, all views:

| | find | materials | resolve | resolve left | all passes | largest other pass |
|---|---|---|---|---|---|---|
| down_landscape | 0.85 | 1.95 | 3.19 | 0.09 | 26.7 | shadows, first rays 3.7 |
| after_rain | 0.78 | 2.37 | 3.26 | 0.81 | 41.7 | shadows, first rays 4.8 |
| container_port | 0.81 | 2.59 | 3.91 | 0.51 | 43.4 | shadows, first rays 6.0 |
| saddle | 0.62 | 6.98 | 2.96 | 0.07 | 31.3 | shadows, first rays 2.4 |

With a resolve that neither lights nor stores finished pixels, 1.4 to 1.7 ms of it are left at 4K: about half of the resolve is not light.

**Next, if this is taken up again:** the resolve's fixed half, with the kernels kept apart. `find materials` already knows the tiles that one material fills; a resolve dispatched over those alone needs no sorting of pixels, no look and no images. Not measured. In `saddle` the author's code itself is the largest pass, and no arrangement of kernels round it helps that. In the other three the first shadow rays cost more than either.
