# What was held back so that new pictures would equal the old ones

Until 2026-12-24 the renderer that is being replaced was also the reference: a new form had to give its bytes. The owner ended that (below-package design 4.1, principle 5; `B16`): a picture is judged against the exact one, and a form that is faster with no visible loss, or nearer to the exact picture, is taken. This page looks for what the old rule had kept out, on the 49th (cd23cdf8c).

**The large ones were found already and have owners:** see-through lists, cards as pictures, curves as cubics, blur from two views, 2D layers that are kept, 2D coverage. They hold most of the time over the aim ([where it goes](2026-12-23-unseen-shots-causes.md)). **What was left is worth more to the picture than to the clock.** Of the two that were to save time, the back faces (5) turned out to bring nothing on an L4, and the blur's filter (3) is left. I found nothing of this kind in the time to a first picture.

| | What | Gain | Known how | Owner |
|---|---|---|---|---|
| 1 | Luma that allows for the coarse colour of 4:2:0 | Every video: brightness error 0.18–0.90 → 0.04–0.12 codes, for one small step a pixel | measured on pictures, not timed | render-delivery |
| 2 | Shutter steps in the middle of their intervals | Blurred 2D, labels over moving 3D, plain steps: error 1.6 to 11 times smaller at no cost. Five such steps beat today's eight | measured on pictures | `C3` (`cpp/eval`), incremental-animation |
| 3 | The blur's reads through the hardware's filter | 8% of a 4K frame of the classroom: at most 55 s of the 691 s that five minutes of 4K 3D film take | timed once by the pass's author | incremental-animation |
| 4 | More than four samples at 3D edges | 3D frames are 0.6 to 1.9 codes from the same drawn finer, 2D ones 0.04 to 0.22. 16 samples cut the first by 1.5 to 3 | measured on pictures; the cost is an estimate | gpu-driven-rendering |
| 5 | Back faces left out by the raster | **Nothing.** With every back face gone, right or wrong: 0.05 to 0.19 ms of a 1080p view | timed on an L4 | – |
| 6 | Curves cut twice as fine | 2D edges 1.2 to 2.5 times nearer, for 0 to 0.07 ms of GPU a 1080p frame | measured on pictures, timed on an L4 | render-research |

"Codes" are steps of 0 to 255 in the shown picture, root mean square over the whole frame unless said otherwise. All pictures were made on software Vulkan with one frame or four a scene, so they say what changes and not what it costs on a GPU. The times in 5 and 6 are from an L4.

**What was decided** (Palladion-advisor, 2026-12-24):

- **1, built and then replaced by sharper chroma** (render-delivery): brightness is the small part of what one sees. After the encoder the luma step brought a shown picture 1% nearer in CIEDE2000; [chroma sharpened for the player that spreads it](../plans/2026-12-24-c12-n4-chroma-for-420.md) brings it 19% nearer at normal size, for less work.
- **2, taken:** centred moments for everything but the frame's opening itself, by incremental-animation, with `C3` for `step_time`. Labels over 3D get theirs together with the description at the shutter's opening and close alone.
- **3, after the second view is drawn in tiles** (incremental-animation), which takes most of the lookup away first.
- **4, when the exact renderer draws 3D** (`C9`): then it is known how much of the error is edges. It is the largest known distance of finished 3D from the exact picture, so it is not dropped.
- **5 is dropped, 6 is taken** (after the timing). Leaving back faces out brings nothing, so clusters of triangles get no cone of normals either. 0.025 px costs at most 0.07 ms of GPU at 1080p; render-research switches the default, after a look at why `raindrop` at 4K took 7.1 to 7.6 GB from the driver in place of 3.4 to 3.7 and stood still once for 50 ms.

## 1. Luma that allows for the coarse colour of 4:2:0

- **What is held back.** `shaders/media/convert.slang` (`csBuffer`) and `shaders/loop/output_codes.slang` take luma from the pixel alone and colour from the mean of four pixels. The second says "summed as csBuffer sums it": it was ported to give the old converter's bytes. A player then puts the blurred colour on the sharp luma, and beside a coloured edge the pixel comes out too dark or too light. Thin coloured lines and small coloured text lose the most.
- **The reason falls.** The layout of the file stays, and so does every player.
- **The change.** Choose luma so that, with the colour a player will put there, the brightness is the frame's. One closed step does nearly all of it: `Y + (wanted − got) / slope`. This is known practice for HDR video (["luma adjustment"](http://www.jacobstrom.com/publications/DCC_Strom_et_al.pdf), and [ITU-T H Suppl. 15](https://www.itu.int/epublications/publication/itu-t-h-suppl-15-2017-01-conversion-and-coding-practices-for-hdr-wcg-y-cbcr-4-2-0-video-with-pq-transfer-characteristics)). PQ gains more than sRGB there; I did not measure PQ.

Brightness error of the decoded frame, 1080p, 10-bit codes, before any encoder:

| | today | one step | full search | full search, a player that repeats colour | today, that player | full search, a player that ignores the siting tag | today, that player |
|---|--:|--:|--:|--:|--:|--:|--:|
| `rotation` | 0.183 | 0.041 | 0.040 | 0.169 | 0.209 | 0.123 | 0.209 |
| `vector_spaces` | 0.246 | – | 0.091 | 0.194 | 0.256 | 0.154 | 0.271 |
| `orbits` | 0.230 | – | 0.071 | 0.183 | 0.245 | 0.110 | 0.241 |
| `illustration` | 0.456 | 0.099 | 0.080 | 0.363 | 0.500 | 0.246 | 0.511 |
| `forces` | 0.484 | – | 0.081 | 0.334 | 0.475 | 0.213 | 0.517 |
| `container_port` | 0.902 | 0.122 | 0.078 | 0.609 | 0.863 | 0.421 | 1.017 |

- **It is better with all three kinds of player,** so it does not depend on how one reads the file.
- **Size beside the encoder:** the 10-bit setting of `c12/n4-encoder-quality` leaves 52.5 dB of luma, about 0.6 codes. In `container_port` the conversion is the larger error of the two. Together they would fall from 1.09 to 0.62 there, from 0.76 to 0.61 in `illustration`, from 0.63 to 0.61 in `rotation` (added as squares).
- **The colour itself** stays as far off as it is (error of all three channels −3 to +4%).
- **Cost, an estimate:** six powers and a division a pixel, under 0.1 ms of a 4K frame on the L4. The real price is the pass's shape. A pixel needs the colour of the blocks beside it, so a tile and a strip need a border of one block, and a strip that was kept must be coded again when its neighbour's edge row changes.
- **Not known:** the size of the files, and the look in motion. **Reference:** the lossless frames of render-delivery's quality study, with their brightness beside coloured edges as a new row.

## 2. Shutter steps in the middle of their intervals

- **What is held back.** `step_time` (`cpp/eval/src/scene.cpp:2815`) puts step `s` of `N` at `s/N`, so the shutter is always read a little early. The reason written in `scene.h` ("Step 0 opens at the start whatever the shutter: the static path and a StepClip's hold rest on it") is about which step is the frame's opening. Nothing says that the moments of a blur must include it.
- **Where it shows.** Plain steps: `--shutter-steps`, blur asked for in 2D films, all blur on a Mac. And also a default 3D film, which the [research index](2026-12-22-c12-advisor-research-index/README.md) (finding 1) did not have: the two-view form takes 3D light at the middle of each interval (`shaders/regions/shutter.slang:799`), but the labels over it at the start. A label trails the thing it is pinned to by 1/16 of the shutter: 1 pixel at half a frame's shutter and 32 pixels a frame.

Error against 64 steps, half a frame's shutter, 960×540, four frames (worst pixel in brackets):

| | 8 at the start, today | 16 at the start | 8 centred | 6 centred | 5 centred | 4 centred |
|---|--:|--:|--:|--:|--:|--:|
| `illustration` | 0.790 (24) | – | **0.071** (4) | 0.093 (6) | 0.118 (8) | 0.166 (14) |
| `orbits` | 0.651 (22) | 0.337 | **0.074** (4) | 0.090 (5) | 0.106 (8) | 0.137 (12) |
| `raindrop` | 0.430 (26) | – | **0.075** (3) | 0.088 (6) | 0.100 (8) | 0.120 (13) |
| `rotation` | 0.452 (38) | 0.241 | **0.208** (38) | 0.279 (53) | 0.322 (53) | 0.292 (53) |
| `volume`, from 420 | 0.232 (49) | – | **0.120** (34) | 0.161 (38) | 0.192 (42) | 0.242 (49) |
| `classroom` | 0.233 (21) | 0.145 | **0.121** (19) | 0.147 (20) | 0.166 (25) | 0.193 (27) |
| `cube_shell` | 0.083 (11) | – | **0.033** (5) | 0.037 (6) | 0.032 (10) | 0.037 (8) |
| `diorama` | 0.091 (28) | – | **0.056** (18) | 0.066 (18) | 0.078 (32) | 0.142 (165) |

- **At eight steps it costs nothing and does as well as sixteen.** Still pictures do not change.
- **It can also buy time.** Five centred steps are nearer than today's eight in all eight scenes. A label over blurred 3D is described once a step: 5.3 ms of processor time a frame in `kirchhoff`, 22 s over the shot on all threads. Five would take about 14 s (in proportion; an estimate). incremental-animation's plan to describe it twice takes more, and then the moments between are free to be centred. The limit is a fast thing: with few steps its copies stand apart (`diorama`, 165), so the number should follow the fastest motion in the frame.
- **To take care of:** a pick still wants the frame's opening, a separate evaluation. `scene.cpp:1438`, `scene_impl.h:148` and `frame_snapshot.cpp:5` rest on the first step being the opening; eleven scenes ran without a fault, which is no proof. In the two-view form only the labels move; the views stay at the opening and the close.
- **Reference:** the exact renderer's shutter, which is the limit of many steps.

**Beside it:** in `volume` from frame 420 the two-view form is twice as far from 64 steps as eight plain steps are (0.487, worst 83, against 0.232 and 49; 540p). Its author may know why; I did not look for the cause.

## 3. The blur's reads through the hardware's filter

- **What is held back.** Each moment of a blurred pixel is looked up in a view through a cubic of sixteen loads. `shaders/regions/shutter.slang:4` says: the hardware's filter "would save 8% of Classroom 90 at 4K on L4 (tried: at most 0.4 codes away); the layer has no samplers, and this is not worth them".
- **The reason is gone.** The layer has samplers since the 49th (`Device::samplerHandle`, `cpp/gpu/include/palladion/gpu/gpu.h:2263`), and 0.4 codes from the cubic is no fault.
- **Gain.** Blur is the default of a finished 3D film, and five minutes of one take 691 s at 4K on the L4: at most 55 s if every shot were like the classroom (an estimate). The lookup is 1.2 ms of a 1080p frame in `kirchhoff` and 3.8 in `cats`.
- **To take care of:** the cubic keeps its result between the four nearest pixels, which wants a gather beside the filtered reads.
- **Reference:** many shutter steps, as its author used. **Wants:** the trial again on today's tree, 4K, `classroom` and `kirchhoff`.

## 4. More than four samples at 3D edges

- **What is held back.** Four samples came from the old renderer. `cpp/render/regions/src/composite.cpp:585` refuses another number, and no other has been tried in the new one. Root `I4` allows it: a change "regenerates the 2D patterns", which must contain the 3D positions.

A frame against the same frame drawn four times as large and averaged, 1080p, sharp:

| | today | today, where the picture changes fast | drawn twice as large: 16 samples and 4 shades | there, where it changes fast |
|---|--:|--:|--:|--:|
| `classroom` | 0.89–0.96 | 3.9–4.3 | 0.40–0.45 | 1.7–2.0 |
| `container_port` | 1.83–2.17 | 6.2–7.2 | 0.63–0.74 | 2.1–2.3 |
| `kirchhoff` | 0.97–1.78 | 6.8–12.7 | 0.61–0.72 | 4.3–5.1 |
| `saddle` | 0.58–0.70 | 3.2–4.0 | 0.23–0.27 | 1.2–1.5 |
| `disc_method` | 0.62–1.32 | 6.8–14.8 | 0.41–0.49 | 4.5–5.4 |
| `forces` | 1.91–2.78 | 7.2–10.7 | 0.96–1.09 | 3.7–4.2 |

The higher figure of a pair averages light, which is right for 3D and wrong for a label's edge. The lower one takes for each pixel the nearer of that and the average of codes, so it leaves labels out and counts some 3D edges too low. For comparison, 2D frames are 0.04 to 0.22 from theirs (table in 6).

- **So this is where the picture is furthest from exact,** beside the light itself. It shows on thin 3D lines and on edges that creep in a slow camera move.
- **Part of the gain is not edges:** the larger drawing also shades four times a pixel and reads finer textures.
- **Cost, an estimate for eight samples:** the ids and depth of a 4K view go from 265 to 531 MB, twice that with blur; the raster is 0.83 of the classroom's 2.12 ms at 4K on the L4 and would grow by half to double, and edge pixels shade more. I expect 0.5 to 1 ms a 4K view, 0.15 to 0.3 at 1080p. For the lighter 3D shots the encoder hides that; for heavy ones it is a choice for a preset.
- **It is construction** (the raster's targets, the fold, the 2D patterns), so I stopped at the estimate. **Reference:** the exact renderer's 3D pictures. Worth deciding once they exist, since they will say how much of this error is edges and how much is shading.

## 5. Back faces left out by the raster: not worth it

- **What looked held back.** The old renderer had three cull modes (`cpp/render/tier1/src/tier1.cpp:786`). The new layer draws every triangle from both sides (`cpp/gpu/vulkan/device_vk.cpp:2133`, `cpp/gpu/metal/device_mtl.mm:1809`), and `fsId` (`shaders/view3d/ids.slang`) throws a back face away in the pixel, by `discard`. No reason is written.
- **The switch.** `PLD_CULL=1` on this branch (Vulkan) lets the raster cull and takes the `discard` out. The frames are the same bytes in nine scenes, two frames each. Most heavy shots declare their surfaces two-sided, which is `Surface`'s default (all 1.25 million triangles a frame in `container_port`, all 1.40 million in `saddle`), so there it only lets depth be written early.
- **The bound.** `PLD_CULL=2` leaves out the back faces of everything, two-sided surfaces and glass too. Its picture is wrong where a surface is open. Its solid pass is the least that an engine could reach which knew every closed mesh.

`palladion-l4`, sharp, milliseconds. The solid pass is the mean of 48 frames, two runs or more; the frame (without an encoder) is the median of three runs of 100 to 240 frames, two for `container_port`'s bound; switches in turn:

| | solid pass: today | `PLD_CULL=1` | the bound | whole frame: today | `PLD_CULL=1` | the bound, glass too |
|---|--:|--:|--:|--:|--:|--:|
| `container_port`, 1080p | 0.423 | 0.410 | 0.371 | 2.68 | 2.65 | 2.52 |
| 4K | 1.36 | 1.34 | 1.17 | 8.01 | 7.99 | 7.92 |
| `saddle`, 1080p | 0.701 | 0.697 | 0.512 | 3.62 | 3.61 | 2.49 |
| 4K | 1.58 | 1.58 | 0.965 | 11.2 | 11.3 | 6.96 |
| `classroom`, 1080p | 0.211 | 0.207 | 0.131 | 0.485 | 0.486 | 0.424 |
| 4K | 0.784 | 0.784 | 0.626 | 2.64 | 2.65 | 2.51 |

- **The switch alone brings nothing** (within 0.02 ms). The late depth write costs nothing that shows.
- **Knowing closed meshes is worth at most** 0.05 to 0.19 ms of a 1080p view and 0.16 to 0.62 at 4K. The largest is `saddle`; I did not check how many of its surfaces are closed. My estimate, 1.3 ms in the heaviest shot, rested on the solid pass of the 47th, 2.6 ms. The new form of shading has since taken that to 0.42.
- **The bound's whole frames of `saddle` are no promise.** They are faster mostly because see-through surfaces lose one of their sides, and both must be drawn.

## 6. Curves cut twice as fine

- **What is held back.** Curves become chords within 0.05 px, Tier 0's number (`cpp/render/tier0/include/palladion/render/tier0/strips.h:60`, taken over in `cpp/render/coverage2d/src/frame_data.cpp`). It was lowered from 0.1 px to pass `FD15` and never tried lower on the new 2D function, where only the front passes see the count.

Error of the frame against the same frame drawn four times as large, 1080p, two frames, and what a frame's input holds:

| | 0.1 px | **0.05, today** | 0.025 | 0.0125 | 0.003 | chords, thousands: 0.1 / 0.05 / 0.025 |
|---|--:|--:|--:|--:|--:|--:|
| `one_stroke` | 0.375 | **0.177** | 0.071 | 0.042 | 0.052 | – |
| `illustration` | 0.349 | **0.184** | 0.119 | 0.097 | 0.104 | 55.8 / 75.3 / 104.0 |
| `raindrop` | 0.360 | **0.224** | 0.187 | 0.178 | 0.183 | 67.8 / 92.4 / 129.1 |
| `rotation` | 0.343 | **0.175** | 0.104 | 0.072 | 0.081 | 9.7 / 11.3 / 13.6 |
| `unit_circle` | 0.120 | **0.056** | 0.034 | 0.030 | 0.039 | 2.3 / 2.9 / 4.0 |
| `gears` | 0.090 | **0.039** | 0.017 | 0.012 | 0.021 | 1.0 / 1.3 / 1.8 |
| `projectile` | 0.122 | **0.049** | 0.037 | 0.033 | 0.039 | 1.6 / 2.1 / 2.8 |

- **Looser is refuted.** 0.1 px doubles the error and saves a quarter of the chords.
- **0.025 px takes the cutting out of the error;** what is left is sampling. It costs 1.2 to 1.4 times the chords, 1.2 to 1.3 times the pieces in tiles, and 0 to 10% more processor time for the input (`illustration` 1.89 → 2.08 ms on one thread).
- **On the L4** (GPU time a frame, and the frame without an encoder; medians of three runs of 146 to 300 frames in turn, milliseconds; the GPU's figure counts a run's first frames, the frame's does not):

| | GPU: 0.05 px | 0.025 px | frame: 0.05 px | 0.025 px |
|---|--:|--:|--:|--:|
| `rotation`, 1080p | 0.329 | 0.330 | 0.400 | 0.406 |
| 4K | 0.668 | 0.671 | 0.685 | 0.681 |
| `illustration`, 1080p | 0.513 | 0.533 | 0.501 | 0.545 |
| 4K | 1.246 | 1.287 | 1.282 | 1.321 |
| `raindrop`, 1080p | 1.032 | 1.097 | 1.059 | 1.106 |
| 4K | 2.527 | 2.613 | 2.532 | 2.969 |

- **So it costs 0 to 0.07 ms at 1080p and 0 to 0.09 at 4K,** 6% of the GPU's time at most, nearly all of it in the front passes (`any`, `count`, `chords`).
- **One thing to look at first:** `raindrop`'s 4K frame of 2.97 ms is one stop and not a slower frame. Near the end of the stretch the engine asked the driver for more memory (7.1 to 7.6 GB in place of 3.4 to 3.7), in all three runs, and stood still for about 50 ms. The other frames take 2.6 to 2.7.
- **Small to the eye:** the worst pixels move by 8 to 20 codes, on tight curves. Curves as cubics (`C3`) would make the question go away for what they cover.

## Too small, or not held back by bytes

| | Size | |
|---|---|---|
| One draw call for each opaque object, in node order | 16,000 copies of a mesh in one call: 3.89 → 3.62 ms sharp, 20.8 → 18.9 with blur ([many objects](2026-12-23-many-objects-3d.md)) | Built on `scratch/heavy-3d-grouped`. Consecutive copies change nothing. The table of rows replaces it for large counts |
| The camera factored out of view groups only (design 4.4) | 0.5 ms of processor time a frame of heavy illustration; the rate did not change when 26% of that work went away | Goes with kept layers |
| 8-bit pictures without dither | Bands in slow dark gradients of stills, previews and 8-bit files. Finished videos have 10 bits | Has an owner: design 4.14, `C7` |
| sRGB codes by a search over 255 thresholds (`output_codes.slang`) | 8 bits only, a fraction of a 0.4 ms frame | – |
| Y and colour of a stored picture as half floats, 36 bytes moved for 24 | Under 1 ms of a 4K frame (from bandwidth), and only where the output is not fused | Falls as more frames are fused |
| Shading at the pixel's centre, once a triangle | – | Taken: `engine.lit3d` shades each surface at its own point |
| Things off screen are still described | 16,000 rocks round the camera: 3.84 → 0.63 ms | The picture stays the same, so this was never forbidden. I found no owner; many-objects names it |
| The view transform (AgX) at every pixel of a 3D frame | `classroom` without it: 0.05 ms less at 1080p, 0.23 of 2.53 at 4K (GPU, L4) | The most a cheaper form could save; what it gives must stay within `A3` of OpenColorIO's |
| Less detail for far meshes | 1.25 million triangles are 0.42 ms at 1080p | Never tried, and no document mentions it. The GPU is hardly the limit with them; not worth it now |

## Rules that look like this and stay

- **Contraction off in shaders** (`B10`). A fused pass must equal its unfused form. It costs nothing that could be measured.
- **The CPU and GPU forms of the 2D function give the same bytes.** Which one draws a frame changes from run to run, and `NA2` wants one answer.
- **Light tone-mapped once for each run of shutter steps with the same overlay, overlay and light held together in each 3D sample, and overlays mixed in encoded values** (root `I4`). These define the exact picture. That a label moving over blur is laid on once for each step follows from them.
- **A fixed order for things at the same depth.** Any fixed order would do; without one, two runs differ.
- **Binary64 where the evaluator decides structure, and hashes over exact values.** They keep a frame a pure function of its inputs, and an edit's reuse right.
- **Encoder settings** are the owner's ruling and have nothing to do with bytes.

**A question and not a candidate:** 2D is byte-equal between Metal and Vulkan by a ruling of 2026-12-11 (design section 9, item 5). The rule of 12-24 asks only for `FD15` between backends, and `NA2` only for one answer on one host. Each new part of the 2D function pays for that in integer arithmetic. I found no part where it costs enough to raise it now.

## What was run

The switches are on `scratch/old-bytes`, read from the environment and off by default: `PLD_TOL` (px), `PLD_CENTRE`, `PLD_CULL` (1 or 2), and `PLD_PLAIN_VIEW`, which leaves the view transform out and so bounds its price. `pld-frame-stages` has two more modes: `dump` writes raw frames to `$PLD_DUMP`, `curves` counts chords by tolerance.

```
pld-frame-stages rate|passes|dump PACKAGE FIRST COUNT WIDTH HEIGHT 1|8|8v
```

The comparisons are in `spikes/old-bytes/`: 4:2:0 (`oldbytes-420*.py`), shutter steps (`oldbytes-err.py`), curves (`oldbytes-tolcmp.py`), 3D edges (`oldbytes-3dedge.py`). Each reads such dumps. The timed rows are made by `rows.sh` there and kept in `rows.jsonl` (`table.py` prints them), under `tools/measure --quiet-gpu` on `palladion-l4` on 2026-12-24, with nothing else on the GPU before or after each block. One block, `container_port` with blur, had another program's test beside its end and is left out.

**Not timed:** the filter in the blur (3), whose trial has to be written again.

`PLD_CENTRE` moves the views of the two-view form too, which is wrong there; its figures for that form were left out.
