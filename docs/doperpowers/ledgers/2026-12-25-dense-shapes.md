# Dense shapes that change from frame to frame

Step 7a of the [3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md): water, cloth, hair, skin, a simulation, a surface of mathematics that morphs. Millions of triangles with new places in every frame. `C5-cinematic-3d` drew a storm this way on 2026-12-24 and waited 6.3 to 6.7 s for a frame with the default shutter, 0.9 s without. The aim is some 30 ms. This page says where the time goes, what has been done about it, and in which order the rest comes.

The record of such shapes is another page: [shapes by samples](../specs/2026-12-25-shapes-by-samples.md) (`C5-3d-content`).

## Where the seconds went

The storm isn't at hand on this machine, so its sea has a stand-in: waves whose places and speeds lie in a table for each frame, read by a formula surface as the storm's script does, lit by a sun and a sky with shadows. `sea` has 1500 x 1270 points (3.8 million triangles), `large sea` 2200 x 1900 (8.3 million, the size of the storm's still).

**Not on the card, for the most part.** The large sea's frame is 140 ms of GPU work with the shutter open and 22 ms without. The seconds are two other things:

1. **The processor bounded the shape by reading the whole table.** To know a surface's box, each step of the shutter asked for the least and the greatest of every table that the formula reads, by going through all of its samples: about 1 s of one core a step, eight steps a frame. Tables keep the range of each 64 samples now, of each 64 of those, and so on, and the answer is the same to the bit. This was nearly all of it.
2. **Eight shapes a frame need more memory than the card may have to give.** Each of the shutter's steps kept its points and its own structure for rays: 10.9 GB for the large sea. A process that found 8 GB free took three times as long a frame as with two shapes.

Seconds a frame, six frames in one process on a shared L4, 1080p, 8 steps, the finished bytes read back:

| | `sea` | `large sea` |
|---|---:|---:|
| as it was | 1.6 | 5 to 8; one run of six frames wasn't through after 90 s |
| the table's ranges by blocks | .16 | .44 |
| and two moments in place of eight | **.13** | **.15** |

## A frame by pass

Milliseconds of GPU time, L4, 1080p, 8 steps, the middle of three or four frames in a short process, the card shared with other work: good for proportions, not for comparing small differences.

| | `sea`, as it was | `sea`, two moments | `sea`, no blur | `large sea`, two moments |
|---|---:|---:|---:|---:|
| The formula at every point | 14.2 | 3.5 | 1.7 | 7.7 |
| Structures for rays | 33.9 | 8.5 | 4.3 | 18.6 |
| What is seen, with its raster | 4.1 | 3.6 | 1.4 | 6.6 |
| Motion, and the shutter put together | 5.2 | 4.6 | – | 8.1 |
| Light: sun, sky, fill | 8.0 | 6.8 | 3.9 | 7.6 |
| **The frame** | **66** | **27.5** | **12.0** | **49** |

A sea whose formula adds six waves, with no table, goes from 81 to 31.

## Done

- **Two moments in place of eight** (`c12/n4-dense-shapes`). Unlit frames were described at two moments already, a quarter and three quarters into the shutter. A lit one wasn't, if a surface in it changes its shape, since rays then have two shapes to meet and not eight. Now it is, from 131,072 changing points a frame on. A small surface keeps its eight, which cost it little.
  *What it costs the picture:* against 16 exact moments averaged as light, the six-wave sea is off by 2.6 codes RMS where eight steps are off by 2.5, and by 10.4 to 10.8 where they are by 10.1 to 10.2 in the worst hundredth of 24-pixel squares. Both have the same two views; the difference lies in the shadows.
- **A table's range by blocks** (the same branch).
- **The light holds still at its mean** (the same branch). The storm itself got no second look at first: its lanterns ride on the ship, so the lamps differ at each of the shutter's steps, and such a frame stayed at eight shapes. Now lamps, sky and fill of a frame with a dense changing shape are the mean of all eight steps, and only the shape is at two. `C5-cinematic-3d` compared the 48 frames of its clip as written (with the mean of the two moments, before that of all eight): RMS 2.3 to 2.7 codes against eight, about 0.1% of the pixels off by more than 24, nothing to be seen but single glints a pixel aside. Its one frame that differed in brightness, the beginning of a lightning (1.4 codes darker), is why the mean is now of all steps.
  *The storm's still,* 2250 x 1900 points: 14.3 GB and refused before, 7.1 GB and drawn now.

## What comes, in this order

| | What | What it should bring for the `sea`, blurred | Waits for |
|---|---|---|---|
| 1 | **Posed points.** Whoever makes a shape writes the same thing on the card: place and normal for each moment that the frame is described at. Samples, a formula, later a skin. Nothing behind that asks who it was | nothing by itself; samples then cost a read in place of the formula's 12 table reads a point | `C5-3d-content` builds the samples' side on `c5/shapes`; the refit from shared points is in it |
| 2 | **Structures for rays from shared points.** A formula surface may leave triangles out, so each triangle's corners are written out before the refit. Samples never do: the refit can read the points as they lie | 4.3 ms a moment become 1.4 with NVIDIA's structures made of clusters, 3.2 with the refit alone; some 630 MB become 154 ([the study](2026-12-25-3d-picture-study-dense-rays.md)) | being built on `c12/n4-clusters` |
| 3 | **Motion from the triangle's number.** The whole shape is drawn three more times today only to say how far each pixel's surface moves. The number of the triangle in each sample is there already since #1002 | most of 3.8 ms | the one view in the middle of the shutter, whose kernels it goes into |
| 4 | **One view, one moment** | half of the formula, the structures and the raster, about 7 ms | `c12/one-view` |
| 5 | **[Triangles by the picture](../specs/2026-12-25-triangles-by-the-picture.md).** First each pixel's hit is moved onto the formula, so that fewer triangles shade better than many; then the triangles themselves are chosen by the picture | the storm as a formula: 0.6 million triangles in place of 3.8, with half the flicker (tried outside the engine) | the moved hit is being built on `c12/n4-moved-hit`; the rest waits for its verdict |

After 1 to 4 the `sea` should stand near 15 ms with the shutter open: an estimate, by taking the passes above apart.

**Not planned:** faster table reads in formulas. Data by samples takes its own way (1).

## Where the stand-in is

`perf/workloads/sea/scene.py`. `FORM=table` or `formula`, `W`, `H`, `N` (frames), `FPS`; `LATE` moves the clock by a part of a frame, for the exact pictures.
