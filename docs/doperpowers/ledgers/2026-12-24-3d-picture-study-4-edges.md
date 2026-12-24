# Study 4 of the 3D picture: solids' edges

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (sections 6 and 9): what cleans the edges of solids best for its time and memory? The bar was half of today's error for 0.3 ms at 1080p, then, after the viewers' scores, the worst places alone for 0.15 ms.

**Take exact areas, and only where the picture around a pixel differs visibly.** The raster keeps its four places. After the light, a pixel is cleaned if it and the eight around it differ by more than 16 (OKLab times 100, where 2 is just visible). That is 1 to 7% of the pixels. Each gets the areas of the triangles that touch it, as shares of 64 places.

- **It costs 0.12 ms in `kirchhoff` and 0.28 ms in `classroom` at 1080p,** and 0.47 to 0.65 ms in the three densest frames. So the 0.15 ms are met in `kirchhoff` (0.12, 0.15 and 0.19 in three frames) and missed in `classroom`. A threshold of 32 brings `classroom` to 0.20 and gives away half of the gain. One of 8 is calmer in motion and costs 0.53 there.
- **At the edges it is about as good as sixteen places,** for 40 to 70% of their time, and with no more memory for ids and depth.
- **Eight places are no alternative.** They cost about as much (0.10 to 0.59 ms) and leave 1.3 to 3 times as much visible error at edges.
- **Areas at every edge** are nearly exact, and cost 0.28 to 1.3 ms. They are the preset's option for finished films.
- **At small picture sizes the lean form isn't enough.** At 480x270 in `hub_gear` a quarter of the treated pixels are touched by more than 16 triangles, and those the lean form leaves as they are (4.5 instead of 2.5 at edges, today 8.6). There the areas need their second kernel for crowded pixels.

## The forms side by side

NVIDIA L4, 1080p unless it says 4K, solids alone, one sharp view. Time is what the form adds to four places: ids, finding the surfaces, shading. Error is against 256 places a pixel, each shaded: RMS over the frame in steps of 255, then the OKLab distance times 100 at which the worst hundredth of the pixels with an edge begins.

| Form | Ids and depth, 1080p, 4K | `classroom` 90 | `kirchhoff` 1200 | the same at 4K | `hub_gear` 894 |
|---|---|---|---|---|---|
| Four places, today | 67, 267 MB | 0.84 ms in all; 0.86, 3.7 | 0.26 ms in all; 1.31, 8.3 | 0.96 ms in all | 1.26 ms in all; 2.02, 6.5 |
| Eight places | 134, 535 MB | +0.37 ms; 0.44, 2.0 | +0.10 ms; 0.88, 5.1 | +0.35 ms | +0.59 ms; 1.32, 4.2 |
| Sixteen places, as 2 x 2 pixels of four | 267, 1,070 MB | +0.68 ms; 0.34, 1.5 | +0.22 ms; 0.47, 3.0 | +1.75 ms | +1.00 ms; 0.75, 2.3 |
| **Areas at every edge** | as today | +0.57 ms, 16% of the pixels; 0.28, 0.6 | +0.28 ms, 15%; 0.21, 1.2 | +0.79 ms, 9% | +1.30 ms, 44%; 0.47, 1.1 |
| Areas where the picture differs by more than 8 | as today | +0.53 ms, 7.8%; 0.32, 1.0 | +0.14 ms, 2.0%; 0.42, 1.3 | +0.26 ms, 1.0% | +0.62 ms, 9.5%; 0.53, 1.4 |
| **By more than 16** | as today | **+0.28 ms, 2.5%; 0.48, 1.6** | **+0.12 ms, 1.5%; 0.45, 1.6** | **+0.22 ms, 0.7%** | **+0.47 ms, 5.9%; 0.66, 2.2** |
| By more than 32 | as today | +0.20 ms, 0.4%; 0.64, 2.6 | +0.12 ms, 1.0%; 0.55, 2.1 | +0.19 ms, 0.5% | +0.29 ms, 2.2%; 1.10, 3.9 |

*How it was timed:* palladion-l4, 2026-12-24, under the lock and the guard, nothing else on the GPU, medians of 200 frames in one to four turns. The GPU ran at its power limit of 72 W, so the clock isn't held: medians of 1,350 to 1,550 MHz, 1,845 in one turn. `palladion-l4-spot` gives 8% less at 1,560 to 1,725 MHz. Errors of the forms with areas are those of the GPU's own pictures. The rows by contrast are corrected by the time of the raster and the search, which are the same work in each form.

More frames, in the same units, extra ms; RMS, worst hundredth at edges:

| (the last three were not timed) | Today | Eight | Sixteen | Areas at every edge | By more than 16 |
|---|---|---|---|---|---|
| `kirchhoff` 1800 | 1.46, 8.7 | 0.13; 0.94, 5.5 | 0.27; 0.56, 3.1 | 0.34; 0.21, 1.2 | 0.19; 0.45, 1.7 |
| `kirchhoff` 2515 | 1.20, 7.5 | 0.11; 0.89, 5.0 | 0.22; 0.43, 2.5 | 0.33; 0.21, 1.2 | 0.15; 0.48, 1.8 |
| `container_port` 1200 | 1.79, 7.0 | 0.55; 1.02, 4.1 | 1.08; 0.65, 2.6 | 1.15; 0.47, 1.4 | 0.62; 0.75, 2.7 |
| `forces` 180 | 2.05, 14.6 | 0.51; 1.24, 8.7 | 0.91; 0.73, 5.1 | 1.03; 0.42, 2.2 | 0.65; 0.61, 3.6 |
| `gearbox` 300, bevels | 0.82, 4.3 | 0.54, 2.9 | 0.29, 1.6 | 0.24, 0.8 | 0.46, 2.2 |
| `disc_method` 400 | 1.03, 31 | 0.60, 22 | 0.41, 15 | 0.16, 5.0 | 0.36, 7.6 |
| `saddle` 900 | 0.81, 0.8 | 0.52, 0.5 | 0.30, 0.3 | 0.19, 0.1 | 0.35, 0.7 |

**The worst pixel,** in steps of 255. Four places: 90 in `classroom`, 101 to 109 in `kirchhoff`, 160 in `forces`, 182 in `container_port`, 193 in `hub_gear`, 222 in `gearbox`. Sixteen: 33, 46 to 53, 79, 137, 165, 88. Areas at every edge: 40, 20 to 30, 52, 56, 124, 85. Above 16: 60, 33 to 44, 131, 158, 124, 85. The high ones in `forces` and `container_port` are crowded pixels, which the lean form leaves alone. Treating them too costs 0.08 ms more in `classroom`, 0.18 in `container_port` and 0.40 in `forces`, and brings `forces` from 3.6 to 2.4 at edges.

## Pictures

`~/.local/share/palladion-3d-picture/edges/` on the MacBook:

- `strips-by-contrast/`: the exact picture, today's, sixteen places, areas everywhere, areas above 8 and above 16, enlarged five times at each frame's worst places. A `.diff` beside each shows the errors alone.
- `hub_gear/`: frames 894 and 1595 at 480x270 and 1080p, every form.
- `crawl/`: an outline through 24 frames, side by side.
- `strips/`: 16 frames with every form. `gear/`: five bevels of `gearbox`.

By eye: four places show their steps on every long edge. In the areas I find none, nor in the form above 16 at normal size; enlarged, it leaves steps between tones that are close, such as the window's frame in `classroom`. `hub_gear`'s rim at 480x270, which four places break into dashes, is whole in every form with areas, and sixteen places still leave it uneven.

## What is not known

- **Lit frames.** All of this has the engine's plain light: no shadows, no sky. The test by contrast asks the finished light, so shadows' edges that fall on a surface's edge count too, but no lit frame went through it.
- **The viewers' score** (`C11`) of these forms. The pictures are there to be scored.
- **Blur.** The second view's time is not measured, see below.
- **Two surfaces in the same place.** In `hub_gear` 1595 two bands lie in one plane. The areas decide between them otherwise than the raster does, so a treated pixel shows another colour than its neighbour. That one spot is 61% of what sets the GPU's picture apart from the exact form in that frame (1.34 against 0.66). A build has to decide as the raster did: near a tie, by what the pixel's samples show.
- **Slivers much brighter than white.** In `gearbox`'s bevels 64 places are too coarse. From frame to frame the exact picture has 3 jumps over 60 steps there, the areas 15, today 79. True areas have 3 as well, so more places for such pixels would do it.
- Apple's GPUs, and the error at 4K.

## Where the error comes from

Truth is 256 places a pixel, each shaded as the engine does and averaged before the look (`I4`). On 18 frames:

- At least nine tenths of today's squared error is coverage: how much of the pixel each surface has. A single shade for each surface adds 0 to 0.29 steps, nothing else.
- About half of it is surfaces that the pixel's own four places miss and a neighbour's place meets. So a rule that looks only at the pixel's own samples can't find them. With such a rule and the same kernels `forces` keeps 11.4 at edges, where the rule above leaves 2.4.
- What no place in the 3 x 3 pixels around meets is 0.02 to 0.2 steps. That is the limit of every form without more samples, and it is small.

**Against `C9`'s exact renderer** the order is the same. `kirchhoff` 2515 at 1080p, RMS at edges where only solids are: my truth 0.51, today 3.04, eight 2.27, sixteen 1.11, areas 0.70. In `hub_gear` 894 at 480x270, in two boxes round the spokes and the rim where both pictures have the same light: today 21 and 64 pixels are over 16 steps off, sixteen places 6 and 29, areas 4 and 20, the truth itself 4 and 21.

**The floor's measure doesn't see edges.** The worst hundredth of a whole frame is under 2 with four places in 15 of 18 frames, since the edges that show are a small part of it. I propose the same measure over the pixels that an edge runs through, and the change between frames beside it. On black it is too strict: one place of 64 counts for 25, which is why `disc_method` looks so bad.

## In motion

25 frames of four shots as filmed. What changes from frame to frame and the exact picture doesn't: RMS, worst pixel, worst hundredth at edges.

| | Today | Eight | Sixteen | Areas at every edge | More than 8 | More than 16 |
|---|---|---|---|---|---|---|
| `kirchhoff` 1200 | 1.05, 166, 5.1 | 0.72, 114, 3.6 | 0.44, 78, 2.3 | 0.19, 39, 1.0 | 0.38, 39, 1.3 | 0.39, 59, 1.4 |
| `classroom` 90 | 1.11, 106, 4.6 | 0.61, 104, 2.7 | 0.49, 54, 2.1 | 0.13, 23, 0.6 | 0.47, 27, 1.7 | 0.67, 49, 2.5 |
| `container_port` 90 | 2.03, 176, 6.2 | 1.08, 127, 3.3 | 0.85, 95, 2.6 | 0.27, 83, 0.8 | 0.62, 83, 1.9 | 0.89, 116, 2.6 |
| `forces` 180 | 2.48, 218, 15.8 | 1.66, 218, 10.3 | 0.93, 218, 5.7 | 0.38, 218, 2.2 | 0.39, 218, 2.2 | 0.67, 218, 3.0 |

These are the forms as computed on the processor, crowded pixels included. It asks for the contrast after the look and the GPU before it, so the two pick slightly different pixels. A threshold means that a pixel can switch from one picture to the other as things move. It costs something: above 16 the edges change by up to 3.0 where above 8 they stay at 2.2 or less. Still, above 16 is as calm as sixteen places or calmer, but for `classroom`. The same frames sliding by a tenth of a pixel give the same order.

**So the threshold is the choice to make.** Taking 2 at the pixels with an edge as the floor, which is stricter than the design's: with 16 the still picture holds it in `classroom` and `kirchhoff`, the dense frames are at 2.2 to 3.6, and motion is over it outside `kirchhoff`, for 0.12 to 0.65 ms. With 8 motion is at 2.2 or less, for 0.14 to 0.95 ms (`classroom` 0.53).

## How the areas are made

1. *Which pixels.* The shading pass keeps the least and the most colour of each tile of 8 x 8. A thread a tile compares nine of those, and only tiles that differ look at their pixels.
2. *Which triangles.* Those that the tile's samples and a ring of pixels around it name, with the two before and after each in the index and the three that share a side with it. In tiles that see 24 or more, three such steps.
3. *Areas.* Each side of a triangle is a half plane, its 64-bit mask read from a table of 512 directions and 128 distances, with the same 64 places as the 2D curves. Where two overlap, the nearer one wins by a third half plane. Triangles of the same draw, direction and plane are one surface.
4. *Light.* Each surface is shaded at the middle of its own places, however small its share.

**The side neighbours are needed.** Named by samples alone, meshes show cracks: an RMS of 0.69 in `classroom`, 0.78 in `container_port`, and 2.2 in `disc_method`, twice today's. With the neighbours by index alone, dark specks are left in dense meshes. Clusters give the neighbours for 3 bytes a triangle.

**Working memory** is 72 bytes for each triangle that is named, inside the frame only: 1 MB in `kirchhoff`, 5 in `classroom`, 34 in `container_port` above 16; 65 MB there for all edges.

**Where the time goes.** The first version of the areas cost 1.3 ms, and one pass took 0.8 of it. It wasn't arithmetic. Each pixel went through its tile's triangles one after another and waited for memory at every one, its lists lay in memory because a running number picked the entry, and the whole pass waited for its longest pixel. Looking at 128 triangles at once, keeping lists in registers and giving crowded pixels a kernel of their own brought all of it to 0.57.

The 0.28 ms of `classroom` above 16 are: 0.07 for the test, 0.09 to name the triangles and make their sides, 0.07 for the areas, 0.03 to shade again. **Most of it doesn't depend on the number of pixels.** With a fifth of the pixels it is still 0.20, most likely because each pass waits for its slowest tile. So the way to 0.15 is to let these passes run beside others, or to limit the triangles that a tile may name. I tried neither.

## What it means for the rest

- **Overlay and cards (`I4`).** The overlay's coverage is kept against the solids by place. If a solid's edge becomes exact and the label only knows the four places, the pixels where both have an edge get twice as bad as today (0.6 to 8.9 steps against 0.8 to 8.1). With the label's own mask at the same 64 places they fall to 0.1 to 0.9 (`disc_method` 2.3 to 3.5). So the 2D function has to hand over its mask, 8 bytes, at those pixels. A card is one more mask with one more half plane for its depth.
- **Blur.** In tiles where everything moves as one, the edge is cleaned once and then moved. Where two views are needed, 0.2 to 25% of the tiles, each view's edges are cleaned in that view. Eight or sixteen places would double or quadruple that view's ids and depth as well.
- **One view (study 9).** The areas above 16 are the cheap form it asks for. Its rays, twelve more at each edge pixel, add 0.38 ms in `kirchhoff` 1800, 0.40 in 2515 and 0.59 in `classroom` 90 by its own figures (`palladion-l4-spot`, 2,040 MHz), against 0.19, 0.15 and 0.28 here. They also can't find what the four places miss.
- **Apple.** At 32 bytes a sample, eight samples of 16 x 16 pixels don't fit its 32 KB of tile memory. Areas need 4 bytes a sample, and the samples of the tile itself name enough triangles (error 0.11 to 0.62 on 16 frames).
- **Where nothing helps:** things that no place of the tile meets, and triangles smaller than a pixel, for which coarser meshes are the cure.

## To repeat it

`spikes/3d-edges/` on the branch `scratch/3d-edges`: `edges.cpp` is the study on the processor, `gpu/` the timed passes. The forms above are `4`, `8`, `16`, `4+join:6-24` and `4+few:8`, `16`, `32`; `4+seen:C` also treats crowded pixels. `gpu/rows.sh` runs the timed rows, `gpu/sum.py` sums them up, `errors.sh` and `motion.sh` the errors, and `results/` has the figures behind the tables. The frames' solids are on palladion-eng1 under `~/3d-edges/solids`, kept for study 9.
