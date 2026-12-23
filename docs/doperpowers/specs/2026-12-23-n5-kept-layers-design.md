# Kept layers: draw a layer once, read it while it moves

> **Parent:** the 2D function, `2026-12-22-c12-n5-2d-function-design.md` (`C12`, `N5`). Status: **proposed**. The reading is measured on a GPU; the making, the plan's rule and the owner's look at the clip are open.

## What it is for

In a drawn film most of a frame has not changed since the last one: hills, sky, a room and the crowd only slide, grow or turn under the camera. The 2D function draws all of it again for every frame, and its reuse of tiles finds nothing, because a move of a third of a pixel changes every edge. A cinematic frame will have many more layers than today's, large, soft and textured ones. A layer whose content stands still is therefore drawn once, on a grid fixed to itself, and every frame only reads it.

It also fits `C4`'s camera, where a layer is a picture of its own whose place alone depends on the camera.

## What was measured

`1-landscape` cut into 14 layers that pan at their own rates or are zoomed into, 1080p unless said. Tools: `pld-n5-layers` (CPU, both ways, every filter), `pld-n5-layers-gpu` (the kernel), on `c12/n5-kept-layers`.

**Time on an NVIDIA L4**, a whole frame:

| | 1080p | 4K |
|---|---|---|
| drawn, with #845 | 2.85 ms | 7.05 ms |
| drawn, `light-transport`'s leaner kernels | 2.64 ms | not measured |
| read from kept layers, pan | **0.52 ms** | **1.39 ms** |
| read, zoom, at the ladder's costliest | 0.56 ms | 1.45 ms |
| making all 14, each layer drawn alone at twice the size with today's passes | 14.1 ms | not measured |

The host's work for the drawing, 170 to 250 ms for this frame where nothing of it is kept, falls away for a kept layer too.

**Distance from the exact frames**, of 255, over 120 frames:

| | mean | pixels off by more than 4 | by more than 12 | error that changes from frame to frame |
|---|---|---|---|---|
| pan, 1 cell a pixel, straight between cells | 0.66 | 4.9% | 1.49% | 0.91 |
| pan, 1.5 cells, a slope in each | 0.18 | 1.21% | 0.11% | 0.27 |
| **pan, 2 cells, a slope in each** | **0.073** | **0.34%** | **0.012%** | **0.12** |
| **zoom, 2 to 2.83 cells, a slope in each** | **0.062** | **0.20%** | **0.004%** | **0.11** |

Contrast between neighbouring pixels stays within 2.6% of the exact frames' throughout both clips. Where the zoom goes from one size of cells to the next it moves by 4% once (0.975 to 1.014 of the exact); in the frames before and after, enlarged, no step can be seen. The kernel's pixels are at most 0.14 of 255 from the CPU's.

**Memory** for all 14 layers in view: 148 MB at 16 bits a channel, 77 MB at 8 bits between the least and the most in each tile; at 4K 348 and 187 MB. The 8 bits cost nothing in time and 0.027 of 255 in the mean.

## The design

**1. A kept picture is a product of the render graph** (binding). It is the output of a node whose kind is shared between frames, so the frame loop's store of products already gives what is needed: one maker, readers in later frames that wait for it, eviction, and failure that reaches its readers. Its hash is of the layer's content, the size of its cells, the part of the layer and the format's version. Nothing of the frame, the camera or the job is in it. Whether the store holds it decides only whether the work is skipped.

The same holds for the blurred pictures and images that `light-transport` now uploads for each frame: a second kind of node, whose one implementation uploads and whose other draws. So there is one store with two ways to fill it, and it is the one we have.

**2. The grid is the layer's own** (binding). Cells a unit are taken from a ladder of steps of √2: the first at which a pixel is at least 2 cells wide in this frame. The grid starts at the layer's origin. A layer is cut into parts of 4096 x 4096 cells, each drawn alone, so that its bytes don't depend on which parts the frame sees.

**3. Tiles of 16 x 16 cells, by kind** (provisional). A word a tile: empty; one value; smooth, held at 9 points; or full, 8 bits a channel between the tile's least and most, with 3 more cells on each side. What a tile is said to be holds for those 3 cells too. So a pixel reads the one tile its middle lies in, and an empty, plain or opaque tile is settled by its word.

**4. The read.** The mean over the pixel, with a slope in every cell that keeps its mean: 5 x 5 cells in a pan, up to 6 x 6 in a zoom. In a smooth tile, the value at the pixel's middle. A turned layer needs a filter that isn't along the axes: open.

**5. In the frame a kept layer is one draw in paint order**, painted by its picture. A tile whose draws are all kept layers is read front to back and stops at the first opaque one, by the kernel that was timed; in any other tile it is one more paint. `C4`'s blend of layers as light takes the same read and mixes otherwise.

**6. When a layer is kept follows from the package and the frame, never from the job** (binding). It is kept if all of this holds:
- its content is the same for at least 8 frames in a row around this one (provisional: the making above is paid back after about 7 reads, and less once it is leaner). So a drawing on twos is drawn, one held for half a second is kept;
- it moves by sliding and scaling (and turning, once it is read well);
- nothing in it is fixed to the screen, and no line keeps its width while the zoom changes;
- its draws lie more than two deep on average: one or two plain draws are cheaper painted.

A frame drawn alone, in a shard or in a preview takes the same path to the same bytes, and pays for the making.

**7. Edges between layers.** Shapes that share an edge inside one layer are as exact as today. A layer over 3D stays drawn in the first version. Two layers that share an edge are a case for the clip.

**8. Motion blur** is one more read for each step of the shutter, about 0.5 ms at 1080p, where drawing costs the whole frame again.

## Open, and what settles it

| | |
|---|---|
| Does a kept layer look right in motion? | the owner, on the clip |
| A product's size is known only once it has been made | with `palladion-e4`: a first estimate and the loop's retry, or a pool |
| Who says for how many frames a content holds | the evaluator knows when a value next changes; to agree with `C4` and `incremental-animation` |
| 9 cells of a spline at 1.5 cells a pixel, on a picture sharpened once (`cinematic-2d`'s test) | the same table; it would nearly halve memory and reads |
| Reading turned layers | the table, with a turning camera |
| Many layers made in one run of the passes | worth doing if first frames prove slow: the whole frame at that size takes 7 ms in one run, 14 in fourteen |

## Order of building

1. The node that makes a picture on the GPU, compared cell by cell with the CPU's.
2. The kept layer as a draw, and the kernel for tiles that hold nothing else.
3. The rule in the plan, with `C4`'s layers.
