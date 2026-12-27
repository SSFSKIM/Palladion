# The 3D picture, study 18: what a frame costs beside its light

Trial on the 52nd's landing head, 85cd397a3b, not a patch for landing.
**Do not subtract the savings promised in [study 16](2026-12-26-3d-picture-study-16-lit-films.md) again.**
The landing already finds material points inside the author's kernel, runs separate kernels for edges and whole pixels, sorts the shutter's tiles, and can write the codes from that fold.

## Result at 1080p

**Keep the demand for a surface from occurring twice. Don't put the tile shortcut or the shutter's answer array into the engine.** On one L4 the eight films average 30.84 ms per frame on the card, before encoding. Lighting dispatches take 19.41, other dispatches and draws 10.54. The first surface, author and shading alone take 3.29 (1.00 + .59 + 1.70). Even deleting every other pass beside light wouldn't put that under 2.5. This is a cost of this representation, not a hardware lower bound. The trial's first view is **3.33**, and the whole goes up to **31.06**. At 1.55 GHz the control first view projects to 3.86 and the non-light passes to 12.35. No threefold saving on the plain path: these are costs on connected views, not timings of isolated flat tiles.

| GPU ms, equal weights | down | lens | before | rain | saddle | hub | room | port | mean |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Frames | 80 | 56 | 72 | 56 | 72 | 80 | 72 | 80 | 71 |
| Measured MHz, pass run | 1963 | 1946 | 1516 | 1672 | 1930 | 1835 | 1859 | 1838 | 1820 |
| Pass sum | 14.72 | 14.90 | 34.79 | 51.11 | 21.75 | 57.75 | 22.21 | 22.36 | 29.95 |
| Mirrors | 2.11 | 4.56 | 8.36 | 29.23 | 3.18 | 28.07 | 0 | 7.07 | 10.32 |
| Lamps | 2.18 | 2.00 | 10.97 | 3.98 | 1.17 | 9.57 | 13.15 | 3.98 | 5.87 |
| All light including sky | 6.14 | 7.98 | 23.98 | 40.24 | 6.50 | 42.43 | 13.15 | 14.83 | 19.41 |
| Rest | 8.58 | 6.92 | 10.81 | 10.87 | 15.25 | 15.32 | 9.07 | 7.53 | 10.54 |
| Of rest: first view through shading | 3.52 | 2.03 | 3.38 | 3.45 | 4.50 | 2.90 | 3.43 | 3.11 | 3.29 |
| Of rest: +3 surface and material | 2.26 | .50 | 1.50 | 1.70 | 3.02 | .80 | 0 | 1.31 | 1.39 |
| Whole stamped | 15.55 | 15.77 | 35.85 | 52.36 | 22.70 | 58.63 | 23.09 | 23.11 | 30.88 |
| Whole without interior stamps | 15.42 | 15.74 | 34.99 | 52.41 | 22.28 | 60.25 | 22.83 | 22.78 | 30.84 |
| Trial without interior stamps | 15.45 | 15.97 | 35.25 | 52.55 | 22.54 | 61.01 | 22.69 | 22.99 | 31.06 |
| Production loop wall, starts included | 27.67 | 28.69 | 116.15 | 75.68 | 37.41 | 81.34 | 28.83 | 40.36 | – |

The mean difference with and without stamps was .04 ms but on the hub it was −1.62. Don't read hundredths as confidence. Fills, copies and other work outside the timed passes account for .93 ms between their sum and the outer stamps. The control charged no retries on these counted frames. The clock was higher than a sustained film's, and short starts matter enormously: in particular the loop's 116 ms in `before_play` is not an estimate of the cost of rendering a continuous shot.

**Why so much more than study 16?** The hub without mirrors would be 30.56 ms by subtraction; the 51st had 31.8 at film clocks. The comparison explains the scale, not a clock-matched difference. The reading room has no mirror work. At 1550 MHz its 23.09 projects to 27.69 and its lamps to 15.54, against study 16's 23.7 and 13.7. Thus roughly half the excess at this clock is already in direct light. The two tables don't establish that a particular kernel caused a 23% wall-time change: the sampling, clocks, and how many starts and key views a frame pays for differ.

**The expensive mirrors are two different cases.** In the hub / rain, the grafted record spends 2.64 / 1.47 ms on its first rays and 6.40 / .11 on its own extra rays. The second shutter view spends 2.84 / 1.28 and 7.86 / .13 respectively. The final sky mirror spends 2.16 / 9.89 on its own rays, .11 / 6.71 joining, 1.39 / 1.97 finding places, 1.80 / 2.87 filtering and 1.70 / 3.08 spreading. Rain's final pass calls for about 3.89 million list entries per frame. Dropping the first view's duplicate draw saves neither the record nor the second shutter view's rays.

### Who asks for a mirror ray

The [counter probe](../../../perf/tools/litframe/probe.py) instruments a private copy of the **control** before building the timer. [Run](../../../perf/tools/litframe/stats.sh) with `hub_gear:1999 after_rain:1899`. [Read](../../../perf/tools/litframe/stats.py) with `--table` and the two directories containing `ref.log`. These are **counts**, not times. The counters themselves cost work. Skip the first four frames and discard failed attempts; round the mean per frame to the nearest unit. Each column follows the **starting** surface's GGX α down the whole chain, not the roughness of the next object it meets. Today's `polished` fades out by α = .25 to .30, depending on reflectance.

- **First surfaces asking** counts pixels with positive mirror weight on the first surface, summed over that frame's sky mirror views, including margins. A screen pixel can count more than once. This is not the count of places on the coarser grid.
- **Rays started** counts valid directions sent, including list entries, across the grafted record, other shutter view and sky mirror. A retrace of the same ray from the pixel centre isn't a second direction. The grid can answer several pixels with one direction; conversely a surface can send several.
- **Shaded** counts places actually shaded at that step. **Lamp samples** counts calls to `lampOpen` at these hits, not intersections or lamps whose shares were read from the view. **Rays onward** counts the next mirror queries, including forks and queries made only to decide how much sky is open at the last step; it excludes matte rays. A ray can miss or stop before its hit needs shading.

**No ray starts at α ≥ .25 in either stretch.** A cutoff there would not save any of this work. The hub sends 95% of its initial rays from α < .1, and roughly half its shaded hits are after the first. In the rain, 88% of initial rays start at α < .1, but only .13% of shaded hits are after the first. There the first request matters far more than the allowed chain length. In particular the final sky mirror itself starts 4.20 million of the rain's 4.65 million rays per frame in this stretch. These counts are from consecutive frames, not the whole-film sample above.

| hub_gear 2003–2035 | α < .1 | .1 ≤ α < .25 | .25 ≤ α < .5 | α ≥ .5 |
|---|---:|---:|---:|---:|
| First surfaces asking | 1,393,985 | 125,141 | 0 | 0 |
| Rays started | 1,463,606 | 82,265 | 0 | 0 |
| 1: shaded | 1,289,014 | 66,232 | 0 | 0 |
| 1: lamp samples | 1,008,099 | 48,725 | 0 | 0 |
| 1: rays onward | 881,958 | 50,989 | 0 | 0 |
| 2: shaded | 560,768 | 27,243 | 0 | 0 |
| 2: lamp samples | 427,312 | 20,832 | 0 | 0 |
| 2: rays onward | 429,947 | 20,761 | 0 | 0 |
| 3: shaded | 304,071 | 5,774 | 0 | 0 |
| 3: lamp samples | 232,320 | 4,509 | 0 | 0 |
| 3: rays onward | 248,509 | 5,057 | 0 | 0 |
| 4: shaded | 178,038 | 2,263 | 0 | 0 |
| 4: lamp samples | 136,615 | 1,767 | 0 | 0 |
| 4: rays onward | 147,113 | 2,038 | 0 | 0 |
| 5: shaded | 107,803 | 385 | 0 | 0 |
| 5: lamp samples | 79,518 | 291 | 0 | 0 |
| 5: rays onward | 91,988 | 361 | 0 | 0 |
| 6: shaded | 66,601 | 28 | 0 | 0 |
| 6: lamp samples | 46,620 | 21 | 0 | 0 |
| 6: rays onward | 58,607 | 27 | 0 | 0 |
| 7: shaded | 37,170 | 3 | 0 | 0 |
| 7: lamp samples | 25,801 | 2 | 0 | 0 |
| 7: rays onward | 32,919 | 3 | 0 | 0 |
| 8: shaded | 20,608 | 1 | 0 | 0 |
| 8: lamp samples | 14,607 | 0 | 0 | 0 |
| 8: rays onward | 18,233 | 1 | 0 | 0 |

| after_rain 1903–1935 | α < .1 | .1 ≤ α < .25 | .25 ≤ α < .5 | α ≥ .5 |
|---|---:|---:|---:|---:|
| First surfaces asking | 1,052,661 | 1,568,675 | 0 | 0 |
| Rays started | 4,111,614 | 537,989 | 0 | 0 |
| 1: shaded | 3,394,414 | 254,155 | 0 | 0 |
| 1: lamp samples | 541,313 | 123,972 | 0 | 0 |
| 1: rays onward | 376,489 | 29,498 | 0 | 0 |
| 2: shaded | 4,420 | 486 | 0 | 0 |
| 2: lamp samples | 1,519 | 177 | 0 | 0 |
| 2: rays onward | 500 | 97 | 0 | 0 |
| 3: shaded | 3 | 3 | 0 | 0 |
| 3: lamp samples | 2 | 2 | 0 | 0 |
| 3: rays onward | 1 | 1 | 0 | 0 |
| 4: shaded | 0 | 0 | 0 | 0 |
| 4: lamp samples | 0 | 0 | 0 | 0 |
| 4: rays onward | 0 | 0 | 0 | 0 |
| 5: shaded | 0 | 0 | 0 | 0 |
| 5: lamp samples | 0 | 0 | 0 | 0 |
| 5: rays onward | 0 | 0 | 0 | 0 |
| 6: shaded | 0 | 0 | 0 | 0 |
| 6: lamp samples | 0 | 0 | 0 | 0 |
| 6: rays onward | 0 | 0 | 0 | 0 |
| 7: shaded | 0 | 0 | 0 | 0 |
| 7: lamp samples | 0 | 0 | 0 | 0 |
| 7: rays onward | 0 | 0 | 0 | 0 |
| 8: shaded | 0 | 0 | 0 | 0 |
| 8: lamp samples | 0 | 0 | 0 | 0 |
| 8: rays onward | 0 | 0 | 0 | 0 |

### Image checks

**Pictures and cold compilation.** Each of the eight trial/control comparisons covers 48 frames (99,532,800 pixels). First frames in table order: 900, 800, 1120, 1900, 1700, 2000, 1450, 2708. Five exact. Before: 4 pixels differ, worst 3 codes. Rain: 3,175, worst 101, RMS .166, worst block swing .230. Hub: 245, worst 83, RMS .014, swing .031. These aren't proof of exactness. The slowest individual pipeline creation clocked from the empty trial driver cache was 13.67 s, shutter's csOverGlass. This covers the requested kernels, not every combination in the registry or Metal.

The advisor inspected all eight frames of the thumbnail reel with centre crops from the eight films. No missing tile, seam, wrong depth or jump showed. The hub's spokes look dotted at thumbnail size, a known limit of the four samples. The GIF is dithered to 256 colours, so it can't show differences of a few codes. It shows the trial without a control beside it: this checks that the picture is whole, not that the two pictures agree. The pixel comparison above is the test of the difference.

### What keeping the view bought

Independent pairs on the unmodified renderer. Each cell is whole GPU ms without interior stamps off → on; in parentheses, reduction of non-light pass time. Clocks moved too. The pass costs are a better guide to what disappeared.

| film | 1080p | 4K | peak live payload MB at 1080p / 4K |
|---|---|---|---|
| down | 15.06 → 12.80 (2.33) | 43.54 → 34.58 (7.38) | 422 / 1688 |
| hub | 64.44 → 61.39 (1.07) | 138.31 → 137.89 (.40) | 209 / 209 |
| port | 24.17 → 22.31 (1.56) | 66.46 → 58.86 (6.50) | 379 / 1517 |
| hub sharp | 28.14 → 26.46 (.96) | 61.66 → 58.43 (1.81) | 182 + 265 raster / 547 + 796 raster |

At 1080p each read 55 earlier views over five starts of 12 and held up to four. At 4K the hub only read eight and held one; the sharp hub read 39 and held three. Payload counts the actual components and edge capacity, not allocator padding. The other three rows held no extra raster in the timed sample. At 4K the rain exceeded the 12.08 GB frame limit in both arms of the tile trial (12.36 and 13.98 GB), lens exceeded it in the trial (12.90 GB), and the reading-room control stopped on a device watchdog. No eight-film 4K claim.

**A same-host fault before any hold.** [Hold comparison](../../../perf/tools/litframe/hold-proof.sh), 36 frames per clip. Down and port were exact. For hub, cut and rain respectively 202, 856, 2336 pixels changed of 74,649,600. The identical stock binary in two processes with **nothing switched on** also differed on those same ranges by 174, 880, 2241 pixels, maximum 152, 192 and 102 codes. The cut clip starts at frame 0, images compared 1–36. A difference this sparse is easy to miss; it blocks any claim of same-host bit identity, including for the held view.

## What is paid for twice

Follow one opaque pixel in an author's material, far from an edge, in a moving view.
Count the logical image bytes at each step, not transactions at memory. A hit in cache, compressed depth, a clear or a second fragment can all make these very different.

| first view | reads | writes | why another pass comes here |
|---|---:|---:|---|
| Raster | – | 32 | four ids, four depths |
| From the triangle to a surface | 16 | 16 | depth, normals, triangle, cover |
| Which material | 16 | tile | the surface gives the draw and the draw the code |
| The author's answer | 16 | 16 | the surface again, then the triangle for the point |
| Which motion | 16 | 12 | the surface again, for the draw and depth |
| Shading | 32 | 20 | the same surface, the material beside it; scene and shown light, edge address |

192 bytes, before any light inputs, tables, vertex data, motion search, glass, shutter reads, effects or output. Of these, removing a per-pixel question (such as which material) saves a walk through several tables as well. Repacking a texture alone doesn't. All four reads of the surface have a use: the triangle alone says neither the point on it nor which draw wears which look.

**Motion.** On a tile with parts moving apart, the first search (`csSearch`) finds the visible place at each instant to open tiles behind it. It leaves **one bit per tile**, no place. The picture asks again (`csGeneral` or `csGlass`), and at pixels with too much contrast for one read, `csPlaces` can ask at four places. The latter are not always the same question. A transparent layer can have another motion; a changing overlay can call for different instants. The first search and the ordinary pixel share a question when their instants and starts match. A record of an answer needs at least its source view, place and whether the search missed; the general path may need the speed and depth too. Merely storing the label of a thing that crosses the tile doesn't say if this ray sees it.

**Effects.** Where an author samples neighbouring pixels the display-linear picture has to exist before that code. Eight bytes to write, eight for each later pixel read, before a filter's other taps. The effect goes before what is fixed to the frame, which is why an overlay cannot simply be burned in first. A point effect can instead be part of output. See [the contracts, section 2](../specs/2026-12-24-c12-3d-picture-design.md).

## The test

I used the actual graph instead of a replay of texture dumps. This way the rays answer at the same places, and no input outlives its allocation. I changed neither the light nor the shutter's error rules.

- Build `pld-lit-film` at a32b7dca71 for the trial. For the control use that timer with `shaders/` and `cpp/render/view3d/` at 85cd397a3b. [Packages](../../../perf/tools/litframe/packages.sh) builds schema 80 from the eight unchanged scripts in `unseen/2` and `unseen/1-again`. Do **not** use the baked first set: for example, in this `hub_gear` both the key and the top lamp cast shadows. The separate hold test is 8de0c346f6 with the control renderer. [Cut](../../../perf/tools/litframe/cut.sh) adds a ninth package for that test alone: the camera of the lit hub jumps ahead 33 s between frames 11 and 12; the mechanism plays straight through.
- [Pair](../../../perf/tools/litframe/pair.sh) runs them as `control`, `sample` and `hold` beside `pk80/FILM.pldn`. The preset is master-1080p with output size set explicitly, eight shutter steps over 180 degrees, two views when requested, NV12, with the generated shaders and effects. The sharp check sets one step. Heat from the first submitted frame for 15 s or up to the warm frame cap. Each run of 12 starts at frame 60 or a multiple of 360 later (720 at 4K and for holding); count the last eight. First sum the dispatches and draws, then repeat the identical frames with only outer submission times. [Rows](../../../perf/tools/litframe/rows.py) groups the passes (`--detail` prints each); `@3` denotes grafted work for a future frame. Whole includes fills, copies and gaps within submissions; the pass sum doesn't. Both exclude failed attempts, CPU and intervals between submissions. The optional `--mhz 1550` scales each frame's time by its sampled clock over 1550: a projection, not a measurement. Memory traffic will not scale like this.
- `PLD_LOOP` instead uses the production engine and resident store, with four frames in flight and the encoder surface returned immediately. No pass stamps. Two rounds, fresh render epochs; use wall time of the second, including all twelve frames per run. This pays for more cold starts of the neighbours and for retries; it's a calibration, not a continuous film encode or a measurement of the daemon process.
- Light inputs: `down_landscape`: sun, moon, sky; `lens_aperture`: four rectangles (one casts), fill; `before_play`: changing set of rectangles and fill; `after_rain` and `saddle`: sun and sky; `hub_gear`: seven rectangles and fill; `reading_room`: desk lamps, bounce rectangle, moon and constant environment; `container_port`: sun and sky, three crane lamps. These are the authors' inputs, not a three-light override. Mirror rays get their own row.
- [Pictures](../../../perf/tools/litframe/pictures.sh) draws 48 consecutive frames again for RGBA readback. [Comparison](../../../perf/tools/litframe/compare.py) reports RGB errors in codes of 255 and the largest swing of the difference: standard deviation over each run of .4 s of mean luma error in a square of 1/45 picture height. Seams are the two columns or rows straddling a hardware workgroup boundary. This compares to the engine, not the exact renderer: it can reject a change but cannot acquit an inherited error.
- `PLD_COUNTS=1` prints one row per surfaces product: empty tiles, one triangle, several in one chunk but none sharing a pixel, one chunk and some sharing a pixel, mixed, then **pixels** with more than one triangle. Chunks name copies too. A patch here is defined by the work it admits, not by a plane fit. An 8 × 8 workgroup is the unit of scheduling, not a size used to judge a picture.

### What changed in the trial

**Tell the next reader what the raster already proved.** In the same group that builds the first surface, reduce the smallest and largest id among all the samples. If the two end in one chunk and every sample is covered, every point uses that chunk's material, and its motion is given by one draw even where triangles cross. If no pixel has two triangles, issue one whole run of that material without reading a single surface from the tile. The motion kernel can take the draw from this same word and still read each depth. Empty tiles need neither a material nor a list. No proof means no change to the route. There is no .05 test of colour, normals, depth or shine here.

For the trial the word occupies the unused extra-surface pointer of the upper left pixel. If that pixel has a second surface its address supersedes the word; those addresses are below bit 30. An engine implementation should give the word a proper home by the tile's light decision, not another image. No second copy of a point, no author code inside lighting: the material extends the pixel's surface by a 16-byte field at the same index, an extra field only where there is a second surface. The shading kernel takes those fields once. They remain separate resources: the depth and normals exist before the authored result, and the lamps and motion needn't wait for it. I also split out a variant for authored surfaces under suns only, and sent colour-by-value through the slow path so a plain resolve carries no code for finding triangle corners.

**Hand on the search result, not only where to open.** `PLD_ANSWERS` passes each centre hit that can be shared from `csSearch` to `csGeneral`. Unchanged search. Each answer holds two float coordinates, half motion in each direction and a source view. Where it asks to see under the surface the consumer finishes that request after the hidden layer exists. A view with glass, a different overlay schedule, the four offset sample queries, or more than four instants in a half-shutter still uses the existing path. So this is the price of passing the *same* result forward, not of dropping the hard cases. An intentionally uncompressed bound: 16 bytes an instant each way, storage reserved for eight per pixel of the view (1,062 MB at 4K before the margin), but neither cleared nor touched across the frame. Only mixed-motion tiles write. When a camera sees a thin fence moving as one, this doesn't fix the visibility of the bars: that is the separate trial of drawing multiple instants.

**Hardware.** [Turing](https://docs.nvidia.com/cuda/turing-tuning-guide/index.html) warns against assuming implicit visibility within a warp; [Ampere](https://docs.nvidia.com/cuda/ampere-tuning-guide/index.html) adds native integer min/max reductions; [Slang](https://docs.shader-slang.org/en/latest/external/core-module-reference/global-decls/waveactivemin-04a.html) targets both Metal and SPIR-V, requiring subgroup arithmetic on Vulkan. Combine elected lanes through workgroup memory with a barrier; never count on subgroup lanes being consecutive pixel numbers ([Vulkan guide](https://docs.vulkan.org/guide/latest/subgroups.html)). [Ada](https://docs.nvidia.com/cuda/ada-tuning-guide/index.html) has up to 48 warps and 65,536 32-bit registers per SM, so even a kernel with no spills may admit less than half that many warps. [Nsight](https://docs.nvidia.com/nsight-compute/ProfilingGuide/index.html) cautions that occupancy isn't performance. The comparisons here use GPU time.

## A frame the mirror already drew

At t the mirror asks for records from t − 3, t − 1, t + 1 and t + 3, as well as its own. Under sequential playback the first three are usually in hand. The **record** is kept but its input, a full first view, normally isn't. At t + 3 that frame draws the same view for itself. The saved work would be the *current* draw, not the future one: a rolling line still needs one of each. In particular a pass called “published product” isn't a copy of the present view. A light algorithm that can read the past alone with no loss would remove this problem without any view storage.

**Is it really the same view?** I compared the original graph hashes, not the times printed on the file. In [the serial probe](../../../cpp/render/sky/tests/hold_view.h) set `PLD_NAMES=1` and pass `60-3800/1080` to the film timer (runs of twelve). [Views](../../../perf/tools/litframe/views.py) compares the +3 node to the unmasked view three frames on. This needs only description; I used the Vulkan trace device. Its small resident allowance limited `down_landscape` to 60–63.

| film | +3 pairs compared | matching first surfaces | matching author results | includes four ids and depths |
|---|---:|---:|---:|---|
| down_landscape | 1 | 1 | 1 | no |
| lens_aperture | 27 | 27 | 27 | yes |
| before_play | 27 | 27 | 27 | no |
| after_rain | 27 | 27 | 27 | yes |
| saddle | 27 | 27 | 27 | no |
| hub_gear | 36 | 36 | none asked | no |
| reading_room | 0 | – | – | – |
| container_port | 36 | 36 | 36 | no |

No +3 first view in the sampled graphs of `reading_room`; its environment has shadow casting off. In `lens_aperture` one of the three runs was a plain rather than a wide view on both sides. No key was shortened. The graft is made from the frame that owns it, not by guessing three frames' travel from here. The kind, view and scene, shutter step, extent, open mask and inputs agree, and storage lookup additionally names the preset (including sample pattern), epoch, output port and layout. Neither a sparse second view nor a hidden view qualifies.

**A hash alone is not a licence to keep the material.** Extra fragments are appended in an order decided on the device. A second drawing of the identical surface may lay them out in another order. The test asks about storing the view only in its private serial plan. To store the material too, the resolver requires the actual surface object beside it and hands that object to the store as a named dependency. If unavailable it computes the material locally. This is why changing a kind's reuse flag isn't the implementation. The general rule forbidding an independent cache of arrays laid out as their inputs is right.

Keep a view only through its own frame; that makes three in hand and four at the instant the next is written. On a retry, forget; on a seek start cold. With several frames in flight, share a promise only from an earlier admitted frame to a later one. Never make an earlier frame wait on work submitted later: compute privately on a miss, a shortage of storage or a dependency in the wrong direction. Bound the live views by bytes too. At a card boundary fetch the same neighbours from the package, not from the previous card. The first few frames repay the cost of the halo; they don't change the shutter or read uninitialised history.

## What to join, what to keep separate

The unit to pass on is **the visible part of a surface at a particular instant**, not a pixel and not a tile. A tile is a cheap way to describe a run of these. At each run carry the identity of the draw and the program, masks for the places and samples needing extra work, and offsets into the exceptional lists. Keep depth, normals and the author's answer separately addressable at the same index. An edge with several surfaces carries several indices and disjoint sample masks, not a colour mixed before light. A tile with one motion can still contain two materials, a crease, a hole, or a shadow. The flags that admit a short kernel are independent; do not compile a kernel for the Cartesian product of all flags.

- Across time share the actual view as above or remove its demand. Within a view, keep the identities on chip until the last local consumer. On Metal the opaque raster can hand ids and depth to a tile function in tile memory, which emits these same surface records and a run header. Keep the raster itself only when glass or another later pass needs it. Neighbouring reads, rays that consult the picture, a second view and effects with reach must see device storage. A tile is not a boundary for a shutter ray. This is a proposed mapping, not a Metal measurement.
- Apply lighting with the author's answer **after** the passes which read it. A general kernel combining the author, lights and resolve would either run the author again, or need to execute *before it has its inputs*: for instance an authored roughness determines whether a mirror ray is sent. A colour kept on a surface in its own coordinates works for an invariant part of a program, not one reading eye, time, light or changing displacement. Prove that dependence and account for filtering at a changed footprint first. A measured win on a still painted plane doesn't cover an animated sky or wet ground.
- Fold point operations and encoding into the last gather only when no later reader wants the picture. Keep the picture where a filter reads across the tile. For an overlay moving differently from the surface, accumulate its correlation with the backdrop at each sample; don't average either alone. These choices change no rule in section 2.
