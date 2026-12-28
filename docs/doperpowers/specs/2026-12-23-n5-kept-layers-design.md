# Kept layers: draw a layer once, read it while it moves

> **Parent:** the 2D function, `2026-12-22-c12-n5-2d-function-design.md` (`C12`, `N5`). Status: **built** (the advisor's go, 2026-12-23; the owner gets the clips and can overrule).

## What it is for

In a drawn film most of a frame has not changed since the last one: hills, sky, a room and the crowd only slide, grow or turn under the camera. The 2D function draws all of it again for every frame, and its reuse of tiles finds nothing, because a move of a third of a pixel changes every edge. A cinematic frame will have many more layers than today's, large, soft and textured ones. A layer whose content stands still is therefore drawn once, on a grid fixed to itself, and every frame only reads it.

It also fits `C4`'s camera, where a layer is a picture of its own whose place alone depends on the camera.

## What was measured

`1-landscape` cut into 14 layers that pan at their own rates or are zoomed into, 1080p unless said. The trial's two tools, `pld-n5-layers` (CPU, both ways, every filter) and `pld-n5-layers-gpu` (the kernel), are in the history of `c12/n5-kept-layers`, last at 7d9338e87.

**Time on an NVIDIA L4**, a whole frame:

| | 1080p | 4K |
|---|---|---|
| drawn, with #845 | 2.85 ms | 7.05 ms |
| drawn, `light-transport`'s leaner kernels | 2.64 ms | not measured |
| read from kept layers, pan | **0.52 ms** | **1.39 ms** |
| read, zoom, at the ladder's costliest | 0.56 ms | 1.45 ms |
| making all 14 on the GPU, whole layers, also what lies outside the frame | 18.5 ms | 55 ms |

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

**Turned layers** (six layers turning 20 degrees each way once a second, 1080p, 30 frames). The pixel takes every cell by the straight filter's weight along both of its own axes, over their sum, so at no turn it is the straight filter.

| | mean | off by more than 4 | by more than 12 | changing from frame to frame |
|---|---|---|---|---|
| **2 cells, a slope in each, 3 cells of border** | **0.062** | **0.36%** | **0.016%** | **0.11** |
| the same with 5 cells of border | the same to four digits | | | |
| 2.83 cells, 3 of border (or 4, or 5) | 0.037 | 0.14% | 0.003% | 0.065 |
| 2 cells, four reads straight between cells | 0.091 | 0.76% | 0.10% | 0.16 |

So a turn is read as well as a pan, and the border stays at 3 cells. The contrast between neighbours keeps 0.98 of the exact frames' (0.93 with the four reads, which is why they aren't taken).

**Making on the GPU** (`engine.layer2d`, `pld-n5-layer-make`): every cell of the 14 layers is at most 0.56 of 255 from the CPU's, 0.002 to 0.017 in the mean. Packing takes 1.5 of the 18.5 ms at 1080p. The host lays a layer out in 1 to 5 ms; those with blurred pictures take 40 to 840 ms, because the CPU still draws their cells.

| 14 layers | parts | tiles | full | held | room asked for | remade once for room |
|---|---|---|---|---|---|---|
| 1080p | 41 | 200,000 | 24% | 99 MB | 211 MB | 4 parts, all of the sky |
| 4K, before smooth tiles allowed for the overlay's halves | 63 | 778,000 | 31% | 475 MB | 844 MB | 12 parts |

This is all of each layer; a frame of the pan sees about half.

What the graph asks of a layer in every frame (whether it folds, its counts, place and room) is kept by the layer's name across frames, so a frame that only reads one lays nothing out (N3's lead, 2026-12-23). The scratch for a part's cells is 16 bytes each, so the first frame of a 4K shot needs up to about 1.6 GB for what is in view: to check on a 16 GB Mac.

**An edge at the pixel's sides instead of a slope in every cell** (2026-12-24, the read as it is now; the tables above are of the one before). The same 14 layers, 6 frames of each clip and 3 at 4K, the CPU's read (`pld-n5-layer-frames -1`); the kernel's bytes are the CPU's. Times: NVIDIA L4, the frame's one pass that lays the layers.

| | mean | off by more than 4 | by more than 12 | the most | changing from frame to frame | cells held | time |
|---|---|---|---|---|---|---|---|
| pan, 1080p, a slope in every cell | 0.065 | 0.33% | 0.01% | 28 | 0.093 | 99 MB | 0.51 ms |
| **pan, 1080p, edges at the sides** | **0.048** | **0.23%** | **0.009%** | **24** | **0.069** | **99 MB** | **0.54 ms** |
| zoom, 1080p, a slope in every cell | 0.057 | 0.21% | 0.002% | 20 | 0.093 | 168 MB | 0.71 to 0.82 ms |
| **zoom, 1080p, edges at the sides** | **0.041** | **0.18%** | **0.001%** | **24** | **0.068** | **168 MB** | **0.58 to 0.64 ms** |
| pan, 4K, 2 cells a pixel, a slope in every cell | not measured | | | | | 303 MB | 1.68 ms |
| **pan, 4K, 1.41 cells, edges at the sides** | **0.050** | **0.33%** | **0.035%** | **40** | **0.076** | **168 MB** | **1.76 to 1.80 ms** |
| zoom, 4K, from 2 cells with slopes to 1.41 with edges | | | | | | | 2.38 to 1.87–2.03 ms |
| turn, 4K, 1.41 cells, a slope in every cell | 0.083 | 0.77% | 0.075% | 44 | 0.15 | 168 MB | 2.73 to 2.78 ms (2 cells: 2.77 ms) |

The new read's times are three runs of the read as it is (2025 MHz at the least). A side's correction is a share of the two colours beside its cell and of nothing else, so it is none at both ends of the cell. Before that a line one cell wide jumped by 31 of 255 as it crossed from cell to cell. Deciding for every cell by itself instead (separable, each channel alone) comes nearer still (0.042, at most 23) and takes 2.5 times as long. At 1080p fewer cells cost too much: 1.41 a pixel has 0.69% of the pixels off by more than 4.

A kernel counts a tile's cells from its first word on. Counted from the pixel's own first cell, the lines before it had indices below zero, and an L4 did not read those cells there; lavapipe did, so only the battery on the card showed it.

## The design

**1. A kept picture is a product of the render graph** (binding). It is the output of a node whose kind is shared between frames, so the frame loop's store of products already gives what is needed: one maker, readers in later frames that wait for it, eviction, and failure that reaches its readers. Its hash is of the layer's content, the size of its cells, the part of the layer and the format's version. Nothing of the frame, the camera or the job is in it. Whether the store holds it decides only whether the work is skipped.

The blurred pictures that the CPU draws are not products: hundreds of small ones a frame, with exact sizes, lie in the resident store (N3's and N4's leads, 2026-12-23).

One node makes one part: the front passes of the 2D function draw into scratch of the node's own, and one pass more packs it. So the overlay's node knows nothing of it.

**2. The grid is the layer's own** (binding). Cells a unit are taken from a ladder of steps of √2 that starts at 2 cells a pixel for a layer at rest: the first at which a pixel is at least 2 cells wide in this frame, or 1.41 in a frame of more than 2560 x 1600 pixels, which are smaller to the eye (`fine_frame`, of the frame itself, whatever part of it asks; layers in the world, and kept pictures inside them, keep 2). The grid starts at the layer's origin. A layer is cut into parts of 2016 x 2016 cells (126 tiles; 253 is the most that the passes take at once, and a frame that zooms made twice as many cells by those, see below), each drawn alone, so that its bytes don't depend on which parts the frame sees.

**3. Tiles of 16 x 16 cells, by kind** (provisional). A word a tile: empty; one value; smooth, held at 9 points with a parabola through them along each axis; or a value a cell, 8 bits a channel between the tile's least and most (since 2026-12-27 most cells as a place between two of their block, below), with 3 more cells on each side. What a tile is said to be holds for those 3 cells too. So a pixel reads the one tile its middle lies in, and an empty, plain or opaque tile is settled by its word.

**4. The read.** The cells by the shares of them that the pixel covers, up to 4 x 4, summed in whole numbers; and at each of the pixel's four sides, what the side cuts off its cell other than by the share. For that the cells are summed across the pixel to a line of eight, and five of the line say what the cell at the side holds: an edge between the two colours beside it, which lies where the cell's mean says, a slope, or some of each. All four channels have one edge, and a cell of a third colour has none. So an edge that lies along the cells is read as exactly as it was drawn, wherever it lies in its cell. In a smooth tile, the value at the pixel's middle. A turned layer: every cell by the same weight along both of the pixel's own axes, over their sum (measured above).

**5. In the frame the kept layers lie about what is drawn anew.** A step's other draws are cut into runs, each of the draws with no layer between them, and each run is drawn as a step of its own, over nothing. Then a pixel is laid from the front: the layers, and each run's one colour in its place among them, up to the first that is opaque. That is the same sum as drawing one over another, because a normal blend and `plus` take one factor of all that lies below. (One difference is meant: light that a `plus` adds past white is cut off when the pixel is done, not before a half transparent draw above it takes its part.) A draw that multiplies or screens what is below it is laid too, where the step lies on a colour ("Shades" below); one that blends by any other mode is one run with all that is below it, and the layers there are among its paints. `C4`'s blend of layers as light takes the same read and mixes otherwise.

**6. When a layer is kept follows from the package and the frame, never from the job** (binding; built, `cpp/scene/src/layers.{h,cpp}`). A frame drawn alone, in a shard or in a preview takes the same path to the same bytes, and pays for the making.
- **Its space** is the lowest node above a draw that moves. The draw, and every node between the two, must hold still in that space for more than 12 frames in a row about this one (`StillFinder`, `C12-cards`' analysis of when a content changes). So a drawing on twos is drawn, and one held for half a second is kept. (Provisional: the making above is paid back after 8 reads at 1080p and 10 at 4K.) What the package holds farther than 12 frames from a frame changes nothing in it.
- **A layer** is a run of neighbouring draws, in paint order, with one space. A draw that changes, or belongs to another space, parts the run. A group (a clip, a mask, a fade as one) goes in whole where all of it holds still. It may be the node that moves: an imported drawing's page goes with its cut and its mask, while these hold still. (Until 2026-12-24 such a page was drawn anew, and so was every group with a blurred picture in it: a pan over 14 imported layers kept none of its 1,001 draws. It keeps 869.)
- **What fades a group that is its own space is no part of its picture** (since 2026-12-26). It is the opacity of the one draw, so a layer that fades, by itself or by what is above it, is one picture all the while, whether it moves or not. A node's fade therefore belongs to the group that it fades as one (`NodePrep::fades`) and not to each draw below it (`StillFinder::find_link`). Draws that lie over one another in a plain group still fade each by itself, so they stay drawn.
- **Any other group is looked into.** What holds still among what it holds is kept in it, and its pictures are draws of that group (`LayerRule::find_among`). So a shot of several planes, each with its own speed, keeps them while an iris opens on it or while it goes over into the next. That is so where the group only cuts, masks and fades, at most two deep (`LayerRule::laid`): the pass that lays layers lays such a group too ("The draw in a frame"). In a group that blends otherwise, or holds what does, all is drawn. Layers binned with a run took longer than drawing: the first form of this, without that pass, made a cross-fade of two shots of 8 planes 1.97 s for 1.17.
- **Drawn as before:** what is fixed to the frame or to a scene at rest; what lies off the plane of a space that leans out of the frame's; a stroke whose width doesn't grow with its space (the 2D camera's strokes do, a scaled group's don't); a curve sampled by its size or cut to the view, a grid that follows the view, and a draw past the deep zoom's switch; one that blends with what is below its layer otherwise than normally, unless it multiplies or screens and is a layer of its own; a map that shears, or turns and squashes at once; every frame with 3D in it.
- **Worth it:** the draws' boxes, as shares of the frame, together cover it at least twice, and 1,000 path verbs count as one more cover. Whether the box lies in the frame doesn't count, so a layer isn't dropped as it slides out.
- **Deep layers** are cut into pictures of at most 48 covers each, because the front passes keep a bounded list a tile.
- **Where it is asked for:** `Worker::describe(…, layers)`. The frame loop asks where its preset has a group for `engine.layer2d` (the 2D function `coverage2d` on Vulkan). The description then holds the kept picture, so the frame's key differs from that of a frame drawn without layers. Ids of single draws are not in a kept picture: a source that gives ids asks for none.
- `pld-scene layers <package>` prints what a package's frames keep, and what choosing costs.

**7. Edges between layers.** Shapes that share an edge inside one layer are as exact as today. A layer over 3D stays drawn in the first version. Two layers that share an edge are a case for the clip.

**8. Motion blur** is one more read for each step of the shutter, about 0.5 ms at 1080p, where drawing costs the whole frame again. A pan or a zoom is a straight move within the shutter, so one filter stretched along it may do for all of them (the advisor's): to try once the plain read is in.

**9. In the scene a kept layer is a picture without a blur** (proposed). `scene::SoftPicture` already names a content in its own space, whatever its place, and a draw painted by one (`GeometryRef::Kind::Whole`) already lies in paint order with an opacity and a blend. With `sigma` 0 it is a layer; the same content with a `sigma` is that layer out of focus. So `C4`'s layers, and a camera over a still drawing, need no new kind of draw.

## The draw in a frame, as built

- **Scene.** `scene::PictureUse::kept`: above zero, the draw's picture is kept, and this is the size it rests at. It is in the step's hash. A picture without a blur and without it is drawn on the frame's own pixels: the exact form of the same draw, and what a renderer that keeps none does with both.
- **Who reads what.** `frame_layers` (`layer_view.h`), a function of the package, the frame and its size alone, says for each kept draw whether it can be read from its layer, at how many cells a unit, and which parts the frame sees. A draw that is sheared, turned and squashed at once, or over 3D is drawn on the frame's own pixels.
- **Cells along x and along y are counted apart**, each by the ladder, so a layer that is squashed or stretched has the same 2 to 2.83 cells a pixel both ways. A turned layer has the same number along both.
- **Nodes.** `engine.layer2d` (the content's hash, the two numbers of cells, the part) makes a part. `engine.overlay2d` has a list port `layers`, in `frame_layers`' order; the caller of `build_today` fills it. The front member and the records member read them the same way.
- **A part that the front passes refuse** (they take about 64 draws that cover all of a part, and 512 that share a tile) is drawn and packed once by the CPU and uploaded, by a member of its own: the same words, a slower first frame. Later: a part this deep in smaller pieces on the GPU.
- **Paint.** `PAINT_LAYER`, one draw a layer. Its place lies among the paint table's words: what the cell's coordinates gain by a pixel along x and y, where pixel 0 lies, and the parts in view, each with its first tile, its size and its place in the port.
- **Addresses.** The products' addresses exist only while a pass is recorded, and are too many to push. The pass that composites writes them into its own table (N3's `PassTemplate::table`).
- **A step cut into runs** (`cut_step`, `LayerStack`, `coverage2d_stack.slang`). Each run is an `engine.overlay2d` node of its own, and the step's node reads their overlays and the layers' parts, in two list ports, and is one pass, a group a tile. No layer is binned: the group finds from the layers' own tile words which of them show in its 16 x 16 pixels, up to the first that is opaque in all of it (or a run that is, by its tile's record), and its pixels go through those alone. A tile that ends up opaque is stored so, at half the bytes. The figures of a film frame so keep the kernels of steps of solid draws. A run's colour is rounded to halves before it is laid, a quarter of a 10-bit step at most; the CPU does the same (`lay`).
- **Groups in the pass** (since 2026-12-26). A step's pieces are its runs and where groups start and end. Entered from the front, a group is a picture of its own; its clip's shape and what its mask holds are two more runs, which say how much of it is let through, a pixel; and where it starts, that much of it goes on what is over it. A tile that a clip leaves empty passes over the group, and one whose group is solid all over ends there. Of two edges that meet in a pixel, of a clip, a mask and what they let through, each counts by itself, as between a layer and what lies on it.
- **A run that holds still costs nothing in later frames:** its node has the same hash there, so its overlay is found in the store. A run has the camera's header only where one of its draws is in the camera's view, so a caption stays itself while the camera moves.
- **At most eight runs** (`kMostRuns`); past that the lowest are one, their layers among its paints.
- **Ids:** a step that is cut has none. The source reads no kept layer in a job that asks for them.
- **The CPU** packs its own cells into the same words, so frames of both are compared word for word (`layers_test.cpp`, `pld-n5-compose`). `pld-n5-layer-frames` runs whole frames with their products kept as a render keeps them.

### Shades: what multiplies or screens lies on kept layers (2026-12-27)

A film's shadows multiply and its shafts of light screen what they fall on, so one such draw over a frame of painted layers put all of them back among a run's paints.

- **What such a draw does.** Where all below it is opaque, as on a frame's colour, a pixel becomes a factor of what was there, by channel, plus a light. That holds for `multiply`, `screen`, `exclusion`, `hard-light`, `atop` and the normal blend, for a clip or a fade about them, and so for any number of them one on another.
- **How the two are found.** They are what the run shows on black, which is the light, and on white, which is light and factor together. So a shade is a run drawn as any other, on another colour, and no kernel but the last pass knows of it. A run that multiplies alone has no light and is drawn on white alone; one that screens alone leaves white white and is drawn on black alone. Anything more mixed is one run drawn on both, so that edges which lie on one another in it are resolved together. A `plus` that comes after a shade is a run of its own, for its light may pass white.
- **On light past white** a shade would take its factor of more than white, and `exclusion` leave less than none. So where something below adds light (a `plus`, a brightness above 1, a kept content with either), or the shade itself does, it is one run with all that is below it, whose layers are among its draws: cut off at white first, and as slow as before.
- **In the pass** what is left of the light from below is counted by channel (`stackShades`, forms of their own).
- **A layer may be a shade itself.** One draw, or a group, that multiplies or screens in the frame's own space is a kept layer whose draw has the mode (`Found::blend`). The picture holds it as if it blended normally.
- **A shape that moves by itself** is a layer in its own space where its paint is a costly one: a soft edge, a blurred picture, a form under lights (`LayerTimes::own`). Before, only what lay in a group that moved was kept, and an author who slid a cloud paid for its edge in every frame.

What it takes: `painted` under two shadows that multiply and three shafts that screen, 360 frames with `pld-source-2d … hardware` on an L4 (2026-12-27, two runs within 2% of one another, clock not held):

| | no layers kept | kept, before | kept, now |
|---|---|---|---|
| 1080p | 1.21 s | 2.52 | 1.25 |
| 4K | 4.01 s | 8.10 | 3.88 |
| 4K, the shadows and shafts in layers of their own | 4.05 s | 8.17 | 3.91 |

So keeping no longer doubles such a film. In these runs the three shafts were still drawn, .7 ms a frame; since 2026-12-28 they are kept as well, which halves the overlay again ("What is worth keeping").

## Whole frames, measured (2026-12-24, NVIDIA L4, `pld-n5-layer-frames`)

The 14 layers as one step. A frame drawn alone has the same bytes, and a frame whose parts are all stored makes and lays out none.

| ms | 1080p | 4K |
|---|---|---|
| the trial's kernel, which only reads (a pan) | 0.52 | 1.39 |
| a pan | 0.48 | 1.54 |
| a pan in which the picture's figures are drawn anew, between ten layers and three; their coverage by the CPU | 0.72 | 2.07 |
| the same, their coverage by the GPU | 1.09 | 2.89 |
| a pan before, the layers binned as other draws are | 1.64 | 4.04 |

With clocks that fell below their hold at times, a zoom took 0.46 to 0.70 and turning 0.92 at 1080p.

## A real shot, measured (2026-12-24, NVIDIA L4, the frame loop, 1080p)

`orbits`, 600 frames in which a planet of 174 draws zooms 1 : 28, turns and slides under a story: `[stars] 16 twinkling lights [planet, three pictures] [clouds] 28 draws`. It is the hard case, as its layers are made again at each of about ten steps of the ladder.

| GPU, ms | drawn | parts of 253 tiles | parts of 126 |
|---|---|---|---|
| the overlay in a frame, median | 1.48 | 0.77 | 0.74 |
| a whole frame, median | 2.11 | 1.41 | 1.36 |
| a whole frame, mean, the making in it | 2.25 | 2.44 | 1.71 |
| making, over all 600 | 0 | 416 | 206 |
| the longest frame | 7 | 146 | 43 |
| memory taken from the driver over the run, GB (at 126 tiles none of it given back) | 0.28 | 6.2 | 3.8 |

At 4K with parts of 126: the overlay 2.1 at the median, a frame 4.6, 5.7 in the mean. The machine was shared, so single frames can be longer than they need. Pixels against the frames drawn anew, over 300 frames: 0.08 % differ by 5 codes of 255 or more, the most by 30.

## Memory (2026-12-24)

Read from the profiles of the same run, at parts of 126:

| | 1080p | 4K |
|---|---|---|
| kept in the store at the most, all ten sizes of the zoom together | 1.3 GB | 2.6 GB |
| taken by frames at the most, for the scratch of what they make (0.14 and 0.47 GB without layers) | **3.0 GB** | **8.9 GB** |
| parts that the first frame makes | 41 | 114 |
| laying them out on the host | 16 ms | 40 ms |
| from the frame before to that frame, delivered | 122 ms | 255 ms |

So the store was never the problem: it has a limit, an eighth of the device, gives the oldest up first, and gives nothing up that a frame in work wants. The scratch was. Each part was a producer unit of its own, and units share none; most of the frame's 100 ms outside the layout went to the driver, for allocating it. Two things cure that, and one bounds the rest:
- **A frame's own unit writes all the parts it makes** (`graph::Form::together`, which the frame loop heeds in a master too, where other products keep units of their own because other frames wait for them). Then the parts are made one after another in one pack of scratch: 0.27 GB in place of 3.4 for the first four frames at 1080p (lavapipe, which counts as the L4 does), in one unit in place of 42.
- **Scratch in powers of two,** since the graph shares only slots that are equal in bytes. All sizes together then take at most twice the largest.
- **A frame reads at most 1.5 GB of layers** (`read_layers`), counted by what their parts are taken to need: a tile with an edge in or beside it is full, one of gradients alone is smooth. That leaves half of a 24 GB card's store to the frames beside it. The most that they could take, every tile full, stays below 2.8 GB of the store's 3, so a frame is never refused for want of room. Where the layers would take more, each that does so alone and then the lowest are drawn in the frame, so that they are one run below the others and nearly the same ones from frame to frame. It is a function of the package, the frame and its size. (On 2026-12-26 the limit counted the most that the parts could take, see "What parts hold at 4K".)
- **A layer over the limit is drawn from its own draws:** the frame is described again without it (`scene::Worker::describe`, `drawn`). A layer that the scene split because it lies deep goes as a whole. Until 2026-12-26 its kept picture stayed in the frame, and the processor made pixels of it every time: `painted` at 4K under a limit of 384 MB took 280 s for 3.7.
- **A part has half as much room again as it is taken to need** (`LayerStore::room`). One that takes more is made again, and with it all that its unit makes; the other parts and sizes of its content then have as much for their size, so a zoom pays for that once a layer and not at every size. Until 2026-12-26 parts began with exactly what smooth tiles need: 48 to 64 units were made again in a push into twenty layers. The cure of that day, room for the most that they can take, held four times what was in them.

**After that** (7fc1214cd, the L4 under its lock, 600 frames of `orbits`, two runs each):

| | 1080p, drawn | layers | 4K, drawn | layers |
|---|---|---|---|---|
| the video | 3.07 s | 3.05 s | 5.0 s | 6.1 s |
| a frame on the GPU, median | 2.13 ms | 1.40 ms | 7.66 ms | 4.67 ms |
| the GPU in all, the making in it | 1.23 s | 1.02 s | 4.43 s | 3.49 s |
| taken by frames at the most | 0.14 GB | 0.68 GB | 0.47 GB | 6.2 to 8.4 GB |
| units in a frame at the most | 1 | 1 | 1 | 71 to 97 |
| the first frame with layers, after the one before | 5 ms | 98 ms | 8 ms | 271 to 447 ms |

At 1080p the memory is cured. At 4K it was not then ("Many layers, and 4K" has what it is now): a frame's unit may write products only where all that the frame reads is finished, and there the first frame with new parts reads one of the frame before it. The frame loop's lead makes the parts that a described frame is the first to need ahead of it, several from one unit with one pack of scratch (a row of the loop's plan, 2026-12-24); that takes the place of hosting in a master. A lone picture keeps hosting.

Of the 98 ms at 1080p most were the processor's: laying out (that host needs about 2 ms a part) and the driver, which gives memory to an engine that has none yet. The parts are laid out on up to 8 threads since (6fdbef275: 114 parts of a 4K frame in 4.5 ms and not 28, on palladion-cpu).

## One picture alone: `engine.parts2d` (2026-12-24)

An author's preview has 0.1 s. A scene that is being edited finds few of its parts made, and a picture alone reads 32 to 41 parts of `orbits` at 1080p, of whose tiles only 37 to 55% lie in the frame. Making them whole, each by a node of its own, cost more than the rest of the picture.

- **What it does:** a picture that is asked for alone makes what it reads of its kept layers itself: of each part only the window of tiles that some pixel reads, a tile more on each side, and many parts in one run of the front passes. The bytes that reach the picture are the shared part's, so **a preview is the film's frame to the last bit**, and nobody chooses between them.
- **What it leaves:** its products are the frame's own and are not kept, so a second picture of the same frame makes them again. A picture among several (`FrameMaker::make`'s `alone` is false) reads shared parts as before.
- **Bounds:** a node takes parts of up to 65,536 tiles of pixels (256 MB of scratch), lists of up to 128 MB a buffer, and 16,384 blurred pictures. Where all its products together would pass the layers' 1.5 GB, or a part is one that the front passes refuse, the frame reads shared parts.
- **Shown** by `CoverageCompose.AFrameAloneIsTheSamePicture` on an L4: 211 frames, 663 parts by 49 nodes, no word differs.

`orbits` where every part is new, an L4 with the machine to itself, engine warm, from the described frame to the finished one:

| | own parts | shared parts | drawn without layers |
|---|---|---|---|
| 1080p | 19 to 24 ms | 38 to 42 ms | 7 to 10 ms |
| 4K | 52 to 80 ms | 68 to 230 ms | 14 to 29 ms |
| an engine's first picture, 4K | 125 ms | 205 ms | 25 ms |

About 15 ms of the 1080p picture are the GPU's. **Later:** leave out what an opaque draw hides; and scratch that several nodes take in turn (690 to 830 MB a picture at 1080p).

## Which preset keeps layers (2026-12-24)

The preset decides, and nothing of the job.

| preset | layers | why |
|---|---|---|
| `master-1080p` | on | a video is up to 2.5 times as fast. One that keeps nothing is as fast as before, or 1 to 2% slower after one that did. The daemon holds 2 to 6 GiB more until it rests; a still of it goes through `engine.parts2d` and has the film's bytes |
| `master-4k` | on | the same: `painted` 2.5 s for 3.9, a pan over 24 painted layers 9.5 for 17.7, a push into 20 9.2 for 11.7 ("Many layers, and 4K"). The daemon holds up to 3 GiB more |
| `preview` | off | a picture drawn without layers takes 7 to 10 ms for 19 to 24, an engine's first at 4K 25 for 125, and it is the exact drawing. Its difference from the film, 5 codes in 0.08% of the pixels, is none that an author sees |

**The rows that decide** (2026-12-25, f7e8816d68): delivered files at 1080p on an L4, five runs each, 13 threads and a window of 16 as the daemon has them, layers off to on. Seconds are the median and the range. `pan` is fourteen drawn layers with three walking figures between them, `painted` twelve layers of washes and forms with soft edges and grain.

| film | keeps | seconds, off | seconds, on | most memory, GiB | processor, s |
|---|---|---|---|---|---|
| `pan` | nothing | 1.309 (1.302 to 1.315) | 1.312 (1.307 to 1.323) | 2.2 to 2.2 | 5.8 to 6.0 |
| `orbits` | 3 layers | 1.062 (1.054 to 1.067) | 1.013 (0.984 to 1.016) | 2.3 to 5.5 | 2.9 to 3.5 |
| `illustration` | nothing | 0.372 (0.368 to 0.375) | 0.379 (0.371 to 0.388) | 1.5 to 1.4 | 2.2 to 2.7 |
| `raindrop` | nothing | 0.850 (0.848 to 0.856) | 0.856 (0.831 to 0.869) | 1.3 to 1.3 | 8.1 to 8.5 |
| `painted` | all 12 layers | 1.522 (1.507 to 1.538) | 1.113 (1.098 to 1.217) | 1.8 to 3.2 | 18.6 to 3.7 |

The clocks were held for `raindrop` alone; elsewhere they fell to 1485 to 2025 MHz at times, in runs that took turns. By the rule before this one, which counted area, `pan` took 1.9 s for 1.27 and 11 GiB, and `illustration` 0.46 for 0.37.

**So the switch stayed off** at that point, for two reasons, both gone since:
- **Layers of forms under a light stalled a film's start** by 5 s. Each part wrote the pictures of heights that its forms are made from into memory of its own, 13 to 35 MB a part and up to 0.17 s on one thread. The parts now read their pictures from the device's resident memory, as frames do: written once, for all the parts and the frames that may make them (`LayerResidents`, `resident_pictures.h`). A part that is made again long after, because it was evicted, still brings its own.
- **Choosing layers took 0.8 ms of the processor's time a frame** in `illustration`, which keeps nothing. A frame that asks of the same draws as the last one now finds its runs in a memo (`LayerRule::holds`), what a run is worth is known before its pictures are made, and when its nodes move is found on a thread beside the first frame.

### Again, after both (2026-12-26)

1080p files as above, nine runs each, with the store's changes of `c4/world-store` merged in (a part's own room for words), schema 67. Median and range in seconds; `illustration` is 360 frames, the others 600.

| film | kept | layers off | on | memory, GiB | processor, s |
|---|---|---|---|---|---|
| `painted` | all 12 layers | 1.521 (1.495 to 1.538) | 1.004 (0.956 to 1.037) | 1.8 to 4.9 | 18.5 to 3.2 |
| `orbits` | 3 layers | 1.086 (1.078 to 1.090) | 1.022 (1.000 to 1.041) | 2.3 to 6.1 | 2.8 to 3.3 |
| `pan` | nothing | 1.230 (1.224 to 1.242) | 1.231 (1.224 to 1.238) | the same | 4.9 to 4.9 |
| `raindrop` | nothing | 0.846 (0.834 to 0.876) | 0.845 (0.827 to 0.854) | the same | 8.3 to 8.6 |
| `illustration` | nothing | 0.282 (0.274 to 0.289) | 0.289 (0.278 to 0.292) | the same | 2.5 to 2.6 |

The graphics clock fell below its hold in part of the runs, which took turns. The film of forms under a light, with its layers kept by force, takes 0.72 to 0.90 s in ten runs, where one before had taken 6.4 and one, without the present memo, 3.7.

- **The memory** is the store's: it keeps parts until its share, an eighth of the device, is full, and then drops the oldest. It is not what a frame needs.

### Through the daemon (2026-12-26)

`palladion master --preset master-1080p` with nothing taken from the cache, two daemons of one source with the layers off and on, started three times each in turns on an L4. Median seconds; 18 runs of each for `orbits`, 15 for the others.

| film | kept | off | on |
|---|---|---|---|
| `painted` | all 12 layers | 1.612 | 0.636 |
| `orbits`, all 3238 frames | 3 layers | 4.873 | 3.717 |
| `raindrop`, all 1800 frames | nothing | 2.671 | 2.691 |
| `pan` | nothing | 1.273 | 1.272 |
| `illustration` | nothing | 0.256 | 0.260 |
| the last three in a daemon that has just made `painted` | nothing | 2.650, 1.242, 0.253 | 2.685, 1.259, 0.258 |

- **A film that keeps nothing** is as fast in a new daemon: its means differ by less than their errors. After a film that kept layers it takes 1 to 2% longer, 5 to 35 ms, which is more than the scatter (2.4 to 4.4 standard errors). Why isn't known.
- **What made it so:** every frame had asked again of each moving node whether it still moved, looked at each draw twice, and copied its description before it found that none of it is kept, up to 0.4 ms of a processor a frame. `orbits` was measured before that change, the others after it. Now a node that moves is known to until its change ends (`Held::moves_to`), a still node's draws are asked once for each worker, and a frame says that it keeps nothing (`FrameDescription::keeps_none`).
- **Memory** that the daemon still holds when a film is done: 8.4 GiB for 6.2 after `painted` and those that keep nothing, 12.7 to 13.3 for 6.4 to 6.9 after `orbits`. The store's share of it is an eighth of the device, 3 GiB.
- The clocks fell below their hold in part of the runs. Of `orbits` and `raindrop` the encoder writes another file in each run, with the layers off too, so files don't show whether two pictures are the same there.

### Many layers, and 4K (2026-12-26)

The daemon again, after the limit counts what parts can take and parts have that room from the start (above, "Memory"); at 4K with a trial that has `c12/image-pieces`. Two daemons with the layers off and on, started twice each in turns, every film made twice in the same daemon after the others. Mean seconds of the four. Three films are new: `pan24` pans over 24 painted layers of ten forms, and `push8` and `push20` push the camera into 8 and 20 such layers, each growing at its own rate.

| film | 1080p, off | on | 4K, off | on |
|---|---|---|---|---|
| `pan24` | 5.78 | 2.62 | 16.6 | 8.3 |
| `push20` | 4.03 | 3.99 | 11.0 | 8.5 |
| `push8` | 1.17 | 0.99 | 3.45 | 2.59 |
| `painted` | 1.56 | 1.16 | 3.67 | 2.74 |
| `orbits` | 4.88 | 4.64 | 12.7 | 11.5 |
| `raindrop`, `pan`, `illustration`: keep nothing | 2.50, 1.42, 0.307 | 2.58, 1.43, 0.315 | | |
| `hub_gear` last: lit 3D, keeps nothing | | | 71.4 | 71.9 |

- **Alone in a daemon** at 1080p `painted` takes 0.94 s the first time and 0.58 to 0.78 after that, for 1.49 to 1.59; `orbits` 3.5 to 4.4 for 4.6 to 4.9. In the table their parts share the store with the other films'.
- **What it cured:** as measured before the two changes, `push20` took 5.7 to 7.9 s at 1080p for 3.9, and 24 to 26 s at 4K for 10.4. A limit of 2 GB counted the new way still took 6.9 s at 1080p.
- **The daemon holds** at most 15.8 to 16.6 GiB for 12.8 to 14.1 without layers, and gives it up to a film that asks: `hub_gear` at 4K gave the same file each time, right after the others.
- The graphics clock was not held.

**Again on the 52nd's branch** (the same day, fd92f1ebb6), with what it has of `c4/world-store`, `c4/kept-soft` and `c12/n4-rule`; made the same way:

| film | 1080p, off | on | 4K, off | on |
|---|---|---|---|---|
| `pan24` | 6.4 to 9.1 | 3.3 to 3.6 | 17.7 | 9.5 |
| `push20` | 4.3 to 6.9 | 4.4 to 4.9 | 11.7 | 9.2 |
| `push8` | 1.35 | 1.09 | 3.45 | 2.67 |
| `painted` | 1.72 | 1.09 | 3.88 | 2.53 |
| `orbits` | 4.89 | 4.23 | 12.6 | 11.6 |
| `raindrop`, `illustration`: keep nothing | 2.88, 0.352 | 2.96, 0.360 | –, 0.775 | –, 0.778 |
| `hub_gear` last: lit 3D, keeps nothing | | | 85.7 | 86.0 |

No film was refused, and each gave one file in all its runs with the same setting. The daemon held at most 15.8 GiB for 13.4. The clock fell to 885 MHz of 2040 for most of it, so these seconds compare with each other and not with the table above. So `master-4k` keeps layers.

**Two 4K films at once on one L4** (2026-12-26, the same code, seconds until both are done, layers off and on):

| | one daemon, off | on | two daemons, off | on |
|---|---|---|---|---|
| `pan24` with `push20` | 27.1 | 17.7 | 25.2 | 15.2 |
| `painted` with `orbits` | 16.8 | 14.2 | 17.0 | 13.8 |
| `push20` with `hub_gear` | 99.0 | 96.6 | 92.1 | 94.3 |

None was refused, and each gave the same file in any company. They took at most 22.2 GB of the card.

### How far such frames are from those drawn without layers (2026-12-27)

`pld-n5-layer-holds FILM WIDTH HEIGHT FIRST,END,STEP pixels`, on the processor, six frames in a row (three at 4K), of 255:

| frames | mean | off by more than 4 | the most | changing from frame to frame |
|---|---|---|---|---|
| `fade8`, before the cross-fade | 0.061 | 0.15% | 22 | 0.051 |
| `fade8`, in it | 0.057 | 0.10% | 19 | 0.047 |
| `iris8`, the iris open halfway | 0.062 | 0.31% | 40 | 0.042 |
| `painted` | 0.17 | 0.40% | 36 | 0.096 |
| `orbits`, frame 500 and 2,600 | 0.010, 0.015 | 0.02%, 0.08% | 15, 31 | 0.005, 0.009 |
| `fade8` in the cross-fade, 4K | 0.033 | 0.01% | 13 | 0.032 |

### What parts hold at 4K (2026-12-27)

Of all parts that the first frame reads, MB (`LayerCells::words` on the processor, against the counts of the host):

| film | layers | taken to need | the most they can take | hold |
|---|---|---|---|---|
| `iris8`, two shots of 8 planes | 16 | 524 | 1,718 | 333 |
| `fade12`, its first shot | 12 | 497 | 1,337 | 324 |
| `painted` | 12 | 480 | 1,410 | 424 |
| `pan24`, of whose 24 layers one is over the limit and drawn | 23 | 1,478 | 2,905 | 1,306 |
| `orbits`, at 1080p | 4 | 230 | 230 | 98 |

A painted plane is mostly tiles of one value: three in four in the back planes, one in three in the front ones. The count is too high where an edge makes the eight tiles around it full too, and too low where a gradient bends more than a smooth tile can follow. By layer the parts hold 0.2 to 1.24 of it, and by film less than it each time. So the limit counts it. Counted by the most, two shots of 8 planes were past it while they held a third of a gigabyte: some planes were drawn, in a run of their own, for longer than reading them takes.

### Cells between two of their block's (2026-12-27)

A tile with a value a cell took 488 words, and a plane of texture at 4K 127 to 250 MB, so a frame could read 6 to 12 of them. Now such a tile (`LAYER_PAIRS`) holds its cells in 36 blocks of 4 x 4. A block is four words: two of its own cells, and for each cell a place between them in fifteenths. The two are the ends of the line along which the block's cells differ most, in the tile's own 8-bit steps, so an author's plain colours stay themselves. Of the blocks with a cell more than three 255ths off, the fourteen worst keep all of their cells, 16 words each. So a tile takes 148 to 372 words whatever is in it, and the most that a frame's layers can take is near enough to what they are taken to need that the store's share hardly ever decides. The host takes a tile with an edge to need 200 words and at the most 372, one of gradients alone 20 and 148.

What the parts hold, MB, by `pld-n5-layer-holds` on the first frame (six sizes of the push for `push20`):

| film | taken to need | hold | held before |
|---|---|---|---|
| `pan24` 4K, all 24 layers | 705 | 472 | 1,403 |
| `painted` 4K | 221 | 152 | 424 |
| `fade12` 4K, its first shot | 227 | 119 | 320 |
| `iris8` 4K, two shots | 247 | 129 | 333 |
| `orbits` 1080p | 107 | 26 | |
| `push20` 1080p | 1,206 | 816 | |

What it changes in the picture, of 255 against frames drawn without layers, before and now:

| frames, 1080p | mean | off by more than 4 | the most |
|---|---|---|---|
| `fade8`, the first four | 0.080, 0.082 | 0.38%, 0.39% | 39, 39 |
| `fade8`, in the cross-fade | 0.054, 0.055 | 0.11%, 0.11% | 19, 19 |
| `push20`, frame 102 | 0.090, 0.092 | 0.06%, 0.06% | 32, 32 |

What it takes, on an L4 (2026-12-27, `pld-source-2d … hardware`, 360 frames, seconds, the mean of three runs within 2% of one another; the clock was asked to hold, and fell in part of them), before and now:

| film | the film | the overlay on the GPU, a frame | making the parts on the GPU, all |
|---|---|---|---|
| `pan24` 4K | 5.42, 3.63 | 7.5 ms, 2.1 ms (more of it kept) | 0.28, 0.34 |
| `fade8` 4K | 2.75, 2.74 | 2.6, 3.5 | 0.09, 0.09 |
| `painted` 4K | 2.75, 2.76 | 1.5, 2.2 | 0.14, 0.15 |
| `painted` 1080p | 0.83, 0.84 | 0.43, 0.63 | 0.08, 0.09 |

So a read cell costs about half as much again, which no film shows while the encoder or the processor is what it waits for, and a pan over 24 layers takes a third less. The reader has no branch: which of the 16 raw cells or the two ends it takes is chosen by masks. With a branch `fade8` took 4.4 ms for 3.5. Not done yet: a pixel's window lies in one to nine blocks, and their heads are loaded once for each of its cells.

- **By how much a cell may be off** was chosen on 5,000 tiles of `painted` and `pan24`. At three 255ths one block in twenty keeps its cells. A limit that grows with the block's contrast would leave one in a hundred, 154 words a tile for 180, and pixels up to 9 of 255 off at hard edges.
- **The places are in 64ths** (`273 k + 32 >> 6`), even to a hundredth. In 16ths one of the fifteen steps is twice as long, and a fifth more blocks keep their cells.
- **Cards** (`engine.cards2d`) are drawn for one frame and keep `LAYER_FULL`: nothing is saved by packing them.
- Not taken: BC7 images, read by the texture unit, are as large, and would need images beside the store's buffers. Tiles without borders would save a third more, for a second look-up at a tile's edge.

## What is worth keeping (2026-12-25)

A layer pays where drawing it takes more than reading it, and that depends on its paints, not on how many shapes it has. 216 forms in twelve layers that pan, each time with another paint, 1080p on an L4, layers off and on:

| paint | drawn: the overlay on the GPU | a frame delivered | processor, all threads | kept: a frame delivered |
|---|---|---|---|---|
| plain fills | 0.45 ms | 1.75 ms | 3.3 ms | 1.83 ms |
| gradients | 0.53 | 1.79 | 4.0 | 2.37 |
| shadows | 1.58 | 2.27 | 9.7 | 1.81 |
| blurs | 1.98 | 2.64 | 5.8 | 2.20 |
| forms under a light | 1.95 | 3.28 | 14.3 | 2.21; its first frames took 6 s then |
| soft edges | 3.11 | 3.86 | 25.0 | 2.46 |
| glows | 3.73 | 4.72 | 15.6 | 1.87 |
| soft edges with grain | 5.01 | 6.00 | 24.9 | 2.70 |

The clocks fell below their hold in part of these runs, and a kept film's rate has its making in it where frames were drawn again. So the rule (`cost_of`, `LayerPictures::worth` in `cpp/scene/src/layers.cpp`) counts a layer in readings: one reading of a layer that covers the frame takes 0.057 ms. A pixel of a plain fill is 0.6 of one, of a blur 0.9, of a form under a light 4, of a soft edge's band 7, with grain 11; an outline's points and a soft edge's lists count besides, as the processor's threads make them. Before, every draw counted by its area alone, so layers of plain fills were kept at a loss.

**Which are kept follows from all of them** (`LayerRule::choose`, since 2026-12-26). Until then each was kept from five readings on by itself, and a light plane among kept ones was drawn in a run of its own. That run's passes took more than reading it: 1080p, the overlay and its runs on the GPU, a frame, on an L4 (2026-12-26, `pld-source-2d … passes`):

| two shots of 8 painted planes each | drawn | 12 of 16 planes kept, two runs | all 16 kept |
|---|---|---|---|
| one fades into the other | 2.2 ms | 2.6 ms | 0.7 ms |
| an iris opens on the second | 1.6 ms | 2.4 ms | 0.5 ms |

So the rule finds the choice that takes the frame least. A layer that is kept counts three readings for each picture it is cut into, their reading and a share of their making. What is drawn counts what it takes, and each stretch of draws between two that are kept three readings besides, as do a group's clip and mask; and laying any layers at all takes three more. A layer alone among draws is so kept from nine readings on, and a light one where no draw is left beside it. A frame whose kept layers come to less than nine in all keeps none. With two readings for a layer and none for the laying, `pan` kept three layers worth 7 in all and took 1.35 s for 1.24, and `illustration` three worth 12 and took 0.40 for 0.30.

**What a run takes by itself, and what a small layer takes** (2026-12-28). Shapes of one kind drawn in a run over `painted`'s twelve kept layers, one and six of them, each .14 to .2 of the frame in its box and seen through; the overlay on the GPU beyond `painted`'s own .20 ms, 1080p on an L40S with little beside it, least of three runs:

| over the kept layers | plain | gradient | soft edge | with grain | shadow | glow | form under a light |
|---|---|---|---|---|---|---|---|
| one | .15 ms | .18 | .25 | .26 | .23 | .25 | .26 |
| six | .17 | .24 | .47 | .50 | .38 | .53 | .63 |

So a run takes .14 to .2 ms before it has drawn anything to speak of, and a shape in it .005 to .07. An L4 takes 2.3 times as long, which makes the run six to nine readings and not three. Reading a layer as small as these takes .012 ms, about half of one that covers the frame. The rule now counts six readings for a run (`run_costs`), and for a layer one for each picture it is cut into and two times the share of the frame that it covers. So a few small soft shapes over kept layers are kept, too. Of nine films only the one with the shafts keeps other layers for it: two shadows that multiply and three shafts that screen, over `painted`, the overlay on the GPU a frame and 360 frames (an L4 with nothing beside it, three runs within 2%):

| | no layers kept | kept, the shafts drawn | all kept |
|---|---|---|---|
| 1080p | 2.66 ms, 1.27 s | 1.70 ms, 1.08 s | 1.15 ms, .93 s |
| 4K | 8.09 ms, 4.20 s | 5.76 ms, 3.63 s | 3.95 ms, 2.94 s |

With two times the share for each picture of a layer, `orbits` drew its main layer, of three pictures, from frame 2,444 on, and took .09 ms a frame longer there.

Through the daemon on an L4 (2026-12-26, 38c6014bd6, seconds, the shorter of two runs; "before" keeps layers as #1101 does):

| film | 1080p, no layers | before | now | 4K, no layers | before | now |
|---|---|---|---|---|---|---|
| `fade8`, two shots of 8 painted planes, one fades into the other | 1.51 | 1.59 | 1.03 | 3.19 | 3.12 | 3.10 |
| `fade12`, of 12 planes each | 2.53 | 2.52 | 1.68 | | | |
| `iris8`, an iris opens on the second | 1.43 | 1.50 | 0.87 | 2.96 | 2.92 | 2.34 |
| `painted`, a pan over 12 painted layers | 2.43 | 1.37 | 1.36 | 5.02 | 1.94 | 2.58 |
| `push8` | 1.72 | 1.57 | 1.33 | | | |
| `orbits` | 5.21 | 4.92 | 5.22 | | | |
| `raindrop` | 4.19 | 3.94 | 3.95 | | | |
| `pan`, `illustration`: keep nothing | 1.34, 0.49 | 1.34, 0.45 | 1.30, 0.42 | 3.12 | 3.16 | 3.27 |

The clock was not held for all of it. `painted` at 4K gives the same file before and now, so its 1.94 and 2.58 are the spread of one thing. At 4K a cross-fade gains little yet: the most that 16 planes can take is above the limit ("Memory"), so some are drawn, in a run of their own. `orbits` lost what it gained: from frame 2,500 on its main layer, three pictures deep and worth 16, is drawn, for a layer in several pictures must be worth six for each. Both are cured:

**After the limit counts what parts are taken to need, and each picture of a layer counts three readings** (2026-12-27, bfebe9ddc4 and shares of room of 1.25 to "the most"; the same daemons on an L4, clock not held, mean seconds of two runs; "before" is ed48d49e69):

| film | no layers | before | room 1.25 of the need | 1.5 | 2 | the most |
|---|---|---|---|---|---|---|
| `fade8` 4K | 3.77 | 3.53 | 2.21 | 2.18 | 2.20 | 2.22 |
| `fade12` 4K | 4.47 | 3.85 | 2.80 | 2.86 | 2.60 | 2.95 |
| `iris8` 4K | 2.30 | 2.76 | 1.24 | 1.30 | 1.54 | 1.86 |
| `painted` 4K | 4.20 | 2.48 | 2.68 | 2.46 | 2.67 | 2.74 |
| `pan24` 4K | 17.6 | 9.76 | 8.15 | 7.82 | 7.83 | 7.95 |
| `push8` 4K | 3.83 | 2.72 | 2.80 | 3.06 | 2.88 | 2.90 |
| `push20` 4K | 11.6 | 9.29 | 10.7 | 10.3 | 9.9 | 12.5 |
| `push20` 1080p | 6.3 (8.2, 4.4) | 4.77 | 4.83 | 4.07 | 3.90 | 3.89 |
| `orbits` 1080p | 4.90 | 4.52 | 4.48 | 4.42 | 4.43 | 4.41 |
| `fade8`, `painted`, `push8` 1080p | 1.34, 1.83, 1.35 | 1.00, 1.19, 1.13 | 0.89, 1.21, 1.20 | 0.91, 1.20, 1.20 | 0.91, 1.19, 1.18 | 0.92, 1.17, 1.16 |

Half as much room again is taken: a push into 20 layers makes few parts twice, and an iris at 4K holds no more than it did. A push into 20 layers at 4K is about a second slower than before, as its parts still overflow there, and a tenth faster than drawn. Where `pld-source-2d` renders the same 360 frames alone, `fade8`, `fade12`, `iris8` and `pan24` at 4K take 2.76, 3.09, 2.96 and 5.53 s for 3.65, 3.91, 3.43 and 5.75 before, and 4.25, 3.96, 2.90 and 10.0 without layers.

## Layers that change: `engine.layers2d` (2026-12-24)

A layer in the world (`2026-12-24-c4-world-layers-engine-design.md`) that changes in this frame can't be kept, yet the lens and the world's pass need it as a picture of its own. One node draws them all:

- **What it is given** (`DrawnLayers`, on the frame's `FrameData`): for each picture a step, a width and height in cells, and how many cells a unit is. `layer_picture` makes one of a content in its own space and a map to cells. `LayerCells::box` says what a content reaches, for the caller to trim by.
- **What it gives:** for each picture the bytes that `engine.overlay2d` gives that step alone at that size, in half floats. The product has `motion.overlay.v2`'s two components with one picture's tiles behind another's. A reader takes picture `i` by its first tile F alone: `overlayRecord(pixels + 256 F, tiles + F, xy, width of the picture)`.
- **Why one node:** each front pass dispatches once for every picture, so the waits between the passes, which are most of a small picture's cost, are paid once.
- **Kept pictures inside a changing layer** are read from their parts, which are the node's inputs, once each however many pictures read them.
- **Members:** the front passes for solid pictures, the same for pictures with groups or paints (one such sends all through it), and the CPU's records where the front passes refuse a picture or the device has none (Metal). No picture is ever left out: what none can draw refuses the frame by name.
- **Shown** by `CoverageCompose.TheLayersPicturesAreTheCpus`: 202 pictures of the test scenes, seven to a node, 655 kept parts, on an NVIDIA L4: no word differs from the CPU's, by the front passes and by the records.

**What it costs** on an L4 at held clocks, GPU time, layers of an illustrated scene (gradients, blurs, groups), 2026-12-24:

| | in one node | a node each |
|---|---|---|
| 1 of 640 x 1080 | 0.25 ms | 0.24 ms |
| 8 of 640 x 1080 | 1.12 ms | 2.42 ms |
| 25 of 640 x 1080 | 1.98 ms | 8.65 ms |
| 1 of 1920 x 1080 | 0.49 ms | 0.49 ms |
| 8 of 1920 x 1080 | 1.25 ms | 2.55 ms |

Of the 25, coverage and the levels of groups take 0.7 ms each. The host lists them in 0.1 ms.

### Colours above white

The lens and the world's pass add light, so a small lamp must reach them as bright as it is, and a glow added to a lit wall must not stop at white. A flat overlay still does, to the byte.

- **A second unit, not a second arithmetic.** The kernels hold colours as whole numbers up to 2^24, one being white. Where a colour of a picture may pass white (`scene::may_pass_white`: something is added, or a brightness is above 1), all of the node's pictures hold their colours in units of 64 times white, and their alphas as before. Normal, Plus, Atop, Darken, Lighten, coverage, fades and the means over a pixel are the same sums in any unit, so they are the same code. The colours are multiplied back where a pixel is written.
- **What it costs in exactness:** 2^-18 of white, which a half float cannot hold above 1/128. **The most it holds** is 64 in encoded values, about 20,000 times white.
- **What knows the unit:** Screen, Multiply, Overlay, SoftLight and all from ColorDodge on but Difference, under names of their own (`BLEND_ABOVE`), and a mask by luminance, which lets through all at most. Above white a formula takes what of each colour lies up to white, and the rest is added (the camera page's "Blend modes above white").
- **A draw's `brightness`** is `encode(b)` on its encoded premultiplied colour, from 0 to 1 in every overlay. It lies in the colour of a solid and in the tint of a picture, an image, a field and a form; a gradient has a word for it behind its place, which only the kernel for rare paints reads.
- **Not yet:** sums inside a blurred picture stop at white before they are blurred. Its cells are whole numbers of 16 bits, in light, and light 64 times white would leave them too few steps for the darks; they need half floats. The same holds for kept parts, so a content that may pass white isn't kept.

Not there yet: which entity each cell shows (a second product, wanted by picks), its use in a frame (`C4`), and pixel memory by what is stored: it is 16 bytes a cell of the picture's whole size, 33 MB for a full frame at 1080p, so a caller should trim.

## Open, and what settles it

| | |
|---|---|
| Does a kept layer look right in motion? | the advisor saw no difference in enlarged frames; the owner can overrule on the clips |
| The host's count of the tiles that need room is 1.7 times what they take (1.0 to 4.0 by layer) | what makes it large: edges under opaque draws, and blurs that turn out smooth. The pack's own count comes back with the frame, so a layer that is made again after an eviction can ask for just that |
| A zoom makes the layers again at each step of √2: `orbits` zooms 1 : 28 in 600 frames, about ten times | smaller parts, so that only what a frame sees is made; and leaving out what an opaque draw hides |
| Scratch and time of the frames that make layers in a 4K video | the loop's row on work ahead of a frame. No film measured is slower for it since 2026-12-26, so 4K keeps layers without it |
| A picture alone counts the parts that it sees by the window it makes of them, a film by the whole parts (`read_alone`). Under draws that the counts look at for what hides them, its count is the smaller one, so near the limit it may keep a layer that the film draws | the presets of previews keep no layers. Before one does, both take the whole parts' counts |
| What one picture alone pays | measured above: too much, so `preview` keeps no layers |
| Many layers made in one run of the passes | the picture alone: the whole frame at that size takes 7 ms in one run, 14 in fourteen |
| A straight edge that lies level or upright breathed by 0.07 to 0.09 of a pixel's cover as a slow pan carried it across the cells (`C4`, `pld-world2d edge 270 TILT DIR`) | by the CPU's test it is now within 2.5 of 255 wherever it lies, corners included (`Layers.AnEdgeAlongTheCellsIsExactWhereverItLies`); one that leans still moves by what its cells hold |
| Shades inside a group that is laid, or over nothing | what is below may let light through, so what a draw makes of it depends on how much is there: those layers are binned, as before |
| A shade over added light, as a shadow that falls on a lamp's glow | the pass would have to keep a sum for each shade and cut it at white; until then those layers are binned |
| A plain shape that moves by itself over kept layers is drawn, and its run takes a third of the overlay (.15 of .35 ms, L40S 1080p) | only costly paints are looked for in a space of their own (`LayerTimes::own`); every shape there would be more runs to choose among, and more pictures |
| When a zoom makes a film's layers again, no frame ends for 20 to 54 ms: 14 times in `orbits`, a third of a second of its four (L40S). Its products are 250 pieces of new memory, where the film without layers has 64 in all | memory for layers taken in few large pieces, or ahead of the frame that needs it |
| A run that both multiplies and screens is drawn twice | the front passes could give both pictures from one binning and one coverage |
| **Figures that move between painted planes: a run for each of them.** Seven planes that pan are kept with one figure among them; with three or six the rule keeps none, as each run takes six readings by itself. So the usual drawn shot, characters between parallax planes, gains nothing yet | the next step, "All runs in one round" below |

## The next step: all runs in one round of the passes (not begun, 2026-12-28)

What a run takes is mostly waits between its front passes, which `engine.layers2d` pays once for any number of pictures: 8 of 1920 x 1080 take 1.25 ms in one node and 2.55 in eight (L4). The runs of a cut step are such pictures.

- **One node for the runs that change in a frame**, drawn by the member that draws `engine.layers2d`'s pictures. Today that finds its pictures as the frame's only list (`parts::drawn_layers`); it would find them by the node's hash, so that a frame can have both. The stack reads each run at its place in the one product.
- **Each run only where it reaches**, as a window of the frame's tiles (`TileWindow`, `C_WINDOW`), so the bytes are those of the whole frame's run. Outside of it the stack takes nothing, or white for a shade drawn over white. A figure on a tenth of the frame then takes a tenth of the tiles, which is most of what a run takes at 4K.
- **A run that holds still stays a node of its own**, or it would be drawn again in every frame. The bytes are the same either way, so what an earlier frame drew may decide it, as it does for blurred pictures (`PictureHistory`).
- **Then the rule** counts six readings for the first run and far less for the next ones, to be measured, and `kMostRuns` (eight) can rise.
- **After it** the eight steps of an open shutter, which are eight nodes today.

The sample: figures of six shapes, limbs swinging, one between each two of seven planes. It is `actors_scene.py` in `docs/doperpowers/ledgers/2026-12-22-n5/samples/`, where the other samples of this page are too.

## Order of building

1. The node that makes a picture on the GPU, compared cell by cell with the CPU's. (Built.)
2. The kept layer as a draw, and the pass that lays them about the other draws. (Built.)
3. The rule that chooses them. (Built.)
4. For `C4`'s layers in the world (`2026-12-24-c4-world-layers-engine-design.md`): a form of the cells in the layer's name, *kept* as above or *exact* (half floats, one cell a pixel, for a layer that changes in this frame), and tiles of half floats where a value is brighter than white; then several contents in one run of the passes.
