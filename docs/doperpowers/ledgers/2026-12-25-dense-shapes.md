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

## Built, not in use

**On another card and driver the rays never end, and nobody knows why, so clusters stay out.** On an L40S with driver 620.70.06, with nothing else waiting in the card's queue, 12 runs of 12 stopped at the same place (2026-12-26): at one shutter step all five shapes are met as in structures of triangles, to the bit; at eight the first ray pass over the new structures never ends, after builds that do. On an L4 with 615.71.10 the same program passes.

- *The test that shows it:* `pld_render_rays_gpu_test --gtest_filter='*Dense*'`, with `PALLADION_MARKS=1` to name the pass. The smaller case of the GPU battery (`Clusters.*`, one structure) passes on both, so it doesn't tell.
- *Clean on the L4:* the 34,352 clusters and structures of the eight-step case, read back: none outside its memory, over another, out of line or of no size, each within its room. The validation layers are silent.
- *Not known:* whether the fault is ours or the driver's, and whether the card or the driver makes the difference, since only these two pairs were tried. The same addresses weren't read on the L40S.
- *Next:* `perf/tools/dense_rays/stall.sh` with `stall.patch` takes it apart in one run of 6 to 8 minutes, alone on that card. It ran on the L4, where every variant passes, and never got its turn on the L40S.
- *If it is ever used:* only with a driver on which that very test passes, decided at the start by the driver's version, and the refit otherwise. The branch does **not** do so yet: it takes clusters wherever the device offers them.

**Structures for rays out of clusters** (`c12/n4-clusters`, not on `main`), where the card has `VK_NV_cluster_acceleration_structure`: an L4 has. The grid is cut into tiles of 8 x 4 cells, 64 triangles each. The card fills a template of a flat tile with each tile's points as they lie, for every moment, and builds the structure over them. No corners are written out, and no flat grid is kept beside the shape.

*What it takes,* on `palladion-l4`, the 3.8 million triangles of the `sea`, two runs each of a process that had drawn for 20 s, in milliseconds:

| | before: corners, refit | clusters: tell, fill, build over |
|---|---:|---:|
| table, two moments | 8.2 to 8.6 (1.9 to 2.4, 6.3) | **2.2** (0.08, 1.6, 0.5) |
| table, no blur | 4.1 (0.9, 3.2) | **1.2** (0.07, 0.8, 0.3) |
| formula, two moments | 8.2 to 9.2 (1.9 to 2.9, 6.3) | **2.3** (0.08, 1.6, 0.6) |
| formula, no blur | 4.1 | **1.2** |
| formula with holes, two moments | 8.2 | **2.7** (0.4, 1.7, 0.5) |
| formula with holes, no blur | 4.1 | **1.5** |
| 132,000 cells, no blur | 0.26 | 0.23 |
| 66,000 cells, no blur | 0.16 | 0.19 |


*Whole frames:* table 29.0 and 29.4 to 22.9 and 23.6 with the shutter open, 12.3 to 9.5 without; the formula 36.1 and 34.4 to 28.4 and 29.1, 13.8 and 14.0 to 11.4 and 11.0. The rays of sun and sky take 0.2 to 0.4 ms more. The 64 templates take 0.11 ms, once. The clocks asked for, 2040/6251 MHz, weren't held: the card went down to 1245 under load, for both alike.

*Memory* of the frames in flight and what stays: formula 3030 MB to 2161 with two moments, 1187 to 710 without blur; table 3073 to 2204, 1230 to 754. A moment's structure is 120 MB, where it was 229 and 131 of corners, beside 229 for the flat grid.

*Holes are exact.* A tile that a hole touches gets its triangles' own corners from the card, a missing one's all at one point; a tile without any triangle is left out. How many such tiles there are is found out by the first frame, which is drawn twice then.

*Every hit is the same to the bit* as in the refit, in 200,000 rays for each of five shapes with and without the shutter, and so is each byte of the pictures of the `sea` by table, by formula and with holes.

*Which surfaces:* from 131,072 cells on, and alone under their matrix. Not one that light goes through by an image: the kernels there find the place on it by the triangle's number, and a cluster numbers its own. A still surface of that size takes the same way, since a description doesn't say whether it will change. The preset names the form where the device has it, so one host gives the same bytes; Metal and other cards refit as before.

## What comes, in this order

| | What | What it should bring for the `sea`, blurred | Waits for |
|---|---|---|---|
| 1 | **Posed points.** Whoever makes a shape writes the same thing on the card: place and normal for each moment that the frame is described at. Samples, a formula, later a skin. Nothing behind that asks who it was | nothing by itself; samples then cost a read in place of the formula's 12 table reads a point | `C5-3d-content` builds the samples' side on `c5/shapes` |
| 2 | **Structures for rays out of clusters,** for formula surfaces (built, above) and for samples, which refit from their shared points (`c5/shapes`). The samples' runs of up to 64 triangles are clusters as they are: a template a run, and a kernel that names each run's points. Each cluster has its own number of triangles in the command, so the GPU layer stays as it is | about 3 ms a moment for a formula surface of 3.8 million triangles, 1.8 for samples | the stall above |
| 3 | **Motion from the triangle's number.** The whole shape is drawn three more times today only to say how far each pixel's surface moves. The number of the triangle in each sample is there already since #1002 | most of 3.8 ms | the one view in the middle of the shutter, whose kernels it goes into |
| 4 | **One view, one moment** | half of the formula, the structures and the raster, about 7 ms | `c12/one-view` |
| 5 | **Triangles by their size on the screen.** Patches of a quadtree over the surface's u and v, corners that stand still in the world, no cracks, no popping, the same triangles for raster and rays | by scene. A sea to the horizon needs no grid chosen by its author | 1 |

After 1 to 4 the `sea` should stand near 15 ms with the shutter open: an estimate, by taking the passes above apart.

**Not planned:** faster table reads in formulas. Data by samples takes its own way (1).

## Where the stand-in is

`perf/workloads/sea/scene.py`. `FORM=table` or `formula`, `W`, `H`, `N` (frames), `FPS`; `LATE` moves the clock by a part of a frame, for the exact pictures.
