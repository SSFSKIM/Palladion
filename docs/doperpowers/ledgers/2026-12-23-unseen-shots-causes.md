# Why the unseen shots render slower than the aims

Diagnosis of the twelve shots of the unseen set that render (`perf/c11/unseen/1`, first timed on the closed forty-seventh, c904f6461), against the [aims by subject](../specs/2026-12-11-below-package-design.md). `ivt` does not render there (`PLOT_UNRESOLVED`); with #850 it does, and is slow for the same reason as `fourier`. Nothing here changes the engine. Each cause was tested by changing one thing, unless the row says otherwise.

## One row a shot

Seconds are wall time of `palladion master` for the whole shot, 1080p, `--no-cache`, a later video of a running daemon.

- **Reading:** the 47th on palladion-l4 (`perf/c11/unseen/1/reading.json`), median of its two later videos.
- **Before** and **after:** palladion-l4-spot2, another machine of the same kind. Compare these two with each other, not with the reading. "Before" is the 47th or the 48th's c408a90e7. A dash means it was not timed there.
- **"Quiet"** after a figure: the same tree (850fa493e, the 48th's line with the formula node) on palladion-l4 with nothing else on the GPU, so it does compare with the reading.
- "Limits" after a figure means an expectation, not a measurement: what the shot would take if this one cause cost nothing.

| Shot | Reading | Before | Cause | Fix | Owner | Landing | After |
|---|---:|---:|---|---|---|---|---|
| `cats` | 112 | 109 | Drawn light on cards: each translucent path is its own entry in every pixel it covers, up to 41 deep. Pixels with more than 32 entries, 7% of them, took 27 of 37 ms of GPU time in the heaviest scene (`cpp/render/view3d/src/tail_pages.h`) | Sort long lists once; then one entry a card | gpu-driven-rendering; C12-cards | #880 (`c12/n4-long-lists`), meant for the 48th; `c12/cards`, under way | **51** with long lists and the formula node. Trial of cards as pictures, the 3D view without the cards that change: 0.7 to 1.2 ms a frame in its four scenes, against 39 in the heaviest |
| `container_port` | 54 | 38 | About 200 formula surfaces a frame, each a shared product of its own. The loop looks each one up in a list while it holds both engine locks (`Engine::keeps`, `cpp/render/loop/src/engine.cpp:1665` on the 47th) | One node for all of a frame's formula surfaces | cinematic-rendering | #869 | **8.8**; quiet 8.9 |
| `kirchhoff` | 41 | 31 | The same, 178 to 363 formula surfaces a frame. Here the graph's instantiation and the lookups cost more than the list | The same | cinematic-rendering | #869 | **3.5**; quiet 3.4 |
| `reading_room` | 35 | 32 | 490 to 664 see-through surfaces a frame, most of them films of light at opacity 0.01, since the scene has no lamps. The GPU lists and sorts every one | Flat see-through surfaces read from bits a tile, as cards are, not from lists (2.5 to 3.1 of its 3.2 to 3.8 layers a pixel are flat); or true lamps | gpu-driven-rendering, on C12-cards' reading and its order in depth (built); 3d-light for the lamps | under way | 31, unchanged; quiet 31.5. Limits: 1.0 to 1.2 ms a frame instead of 9.7, about 4 s |
| `saddle` | 15 | – | See-through surfaces, 111 to 173 a frame over few pixels: they take the whole picture off the fused path (about 0.8 ms), then come lists and sorting. Behind it, 4,400 opaque objects a frame that are recorded and described one by one | Keep tiles without see-through surfaces on the fused path; still objects in shared runs | gpu-driven-rendering; #870 for the objects | both meant for the 49th | 12.6 on the 48th; quiet 12.7. Limits: 1.4 to 1.6 ms a frame, about 5 s |
| `hub_gear` | 12 | – | See-through surfaces: 100 rings of road glow over most of the screen, then the fading bicycles | As for `reading_room` | the same | none | Not timed after. Limits: 0.9 to 1.2 ms a frame, about 4 s |
| `forces` | 8.5 | – | See-through electron clouds in about half of the shot: 1.8 to 1.9 ms a frame there, 0.7 to 0.9 elsewhere | As for `saddle` | gpu-driven-rendering | meant for the 49th | 5.8 on the 48th. Limits: about 3 s |
| `orbits` | 5.5 | – | The GPU draws the planet's stack of about 200 shapes in every picture (`coverage2d.batches`, 0.52 to 0.63 of 1.2 to 1.5 ms). Not tested by removing it | Keep still 2D layers between pictures | render-research | none | 5.2 on the 48th |
| `fourier` | 3.7 | – | From about frame 2000 to 2900, partial sums whose terms change every frame are sampled from nothing, each chord proved by intervals (`eval::sample_curve`, `cpp/eval/src/plot.cpp:235`): 14 ms of processor time a frame | Curves as cubics, keyed by what they read | C3 (`c3/curves`) | meant for the 49th | 3.7 on the 48th |
| `accumulation` | 2.2 | – | The encoders. The loop alone needs 0.40 ms a frame, the video 0.80 | Code only the strips that changed | #877 | #877, meant for the 48th | 2.2 on the 48th. Limits: 1.2 s, the loop alone |
| `rotation` | 1.8 | – | The same: 0.43 against 0.73 | The same | #877 | #877 | 1.8 on the 48th. Limits: 1.3 s |
| `vector_spaces` | 1.7 | – | The same: 0.33 against 0.59 | The same | #877 | #877 | 1.7 on the 48th. Limits: 1.1 s |

What the authors wrote is fair in every shot. Formula surfaces, stacked translucent discs for a glow and faint films for light are what the library offers for those looks.

## The causes across shots

The weight of a cause is how far its shots lie over their aim, scaled to five minutes of video. For the four 3D shots the aim is the 60 s set for light with motion blur, though neither is built yet, so their weight is understated.

| Cause | Shots | Over the aim, reading | Still over, after what is measured above |
|---|---|---:|---:|
| Everything see-through: translucent paths on cards and see-through surfaces | `cats`, `reading_room`, `forces`, `saddle`, `hub_gear` | 620 s (57%) | 323 s (86%) |
| The shared products' bookkeeping, one per formula surface | `container_port`, `kirchhoff` | 423 s (39%) | 8 s |
| 2D drawn again though it stands still | `orbits` | 21 s | 19 s |
| Curve sampling | `fourier` | 16 s | 16 s |
| The encoders | `accumulation`, `vector_spaces`, `rotation` | 11 s | 11 s |

The first column is from palladion-l4 and the second mostly from spot2, so read the order, not the digits. `forces` fell from 36 to 21 s over its aim for no reason I tested.

**Transparency is what is left.** With every see-through surface hidden, the same frames of `reading_room` go from 6.6 to 12.6 ms down to 1.0 to 1.2, of `saddle` from 3.4 to 4.0 down to 1.4 to 1.6, of `hub_gear` from 1.7 to 4.2 down to 0.9 to 1.2. Those pictures are wrong, so this is a bound. Its three parts, in GPU time at 1080p:
- **Building the lists:** 2.9 to 4.4 ms in `reading_room`, 5.2 in `cats`, up to 1.3 in `hub_gear`.
- **Sorting and blending them:** 2 to 5 ms in `reading_room`, about 27 in `cats` before `c12/n4-long-lists`.
- **The price of the first one:** about 0.8 ms as soon as one see-through surface is in the picture, because the fused opaque path is given up for all of it.

In `reading_room` the light of moon and sun on floor, tables and in the air (348 films) is the largest part: without it 12.6 becomes 5.1 ms, and 10.8 becomes 3.8. Without the lamps' 387 films only 11.0 and 9.6.

## A daemon's first video

Extra seconds of the first video over the second, with the formula node:
- **Pipelines, when nothing is cached** (a new host, driver or engine build): 5 to 8 s. The first frame waits for all 115 of the engine's, made on eight threads in the registry's order. The first 300 frames of a shot use 11 or 12 of them (`rotation`, `reading_room`). The slowest one used takes 1.3 to 1.6 s, which bounds the wait if the needed ones came first and the rest behind the drawing. `loop.fused.linear`, which every one of these videos needs, starts only after 3.4 to 5.6 s. **#908 makes the needed ones first and draws beside the rest:** the first picture of a cold daemon comes after 2.5 s in place of 6.0 (`rotation`), 2.0 for 9.7 (`volume`), 4.5 for 11.4 (`kirchhoff`), 7.4 for 13.4 (`reading_room`). With warm caches all of them take 0.2 to 0.3 s.
- **The plan**, which describes every frame before the first is drawn, after which the loop describes each again: 3.5 s in `fourier`, 2.2 to 2.8 in `orbits` and `saddle`, 1.0 to 1.5 in `container_port`, `reading_room` and `cats`, under 0.7 in the others.

## What `cats` would cost with one picture a card

Counted per frame, 60 frames of each scene, at a quarter of 1080p in each direction. Opaque meshes in front of a card are not taken off.

| Scene | Cards in view / paths | Entries a pixel now, mean / most | Cards a pixel, mean / most | Covered by cards, Mpx | Cards that change content / Mpx |
|---|---|---|---|---:|---|
| `branch` | 24 / 464 | 11.0 / 41 | 2.6 / 7 | 5.40 | 12 / 0.138 |
| `echoed` | 21 / 448 | 9.1 / 40 | 2.8 / 8 | 5.76 | 5 / 0.014 |
| `trick` | 20 / 118 | 7.0 / 33 | 1.5 / 3 | 3.19 | 0 / 0 |
| `drops` | 5.5 / 74 | 1.8 / 5 | 1.4 / 3 | 2.82 | 1.5 / 0.009 |

So lists would hold at most 8 entries, and at most 0.14 Mpx a frame would be drawn anew, against 2.07 in the picture. In `branch` the camera moves every card on screen in every frame, so the picture has to live in the card's plane. The nearest trial of this study, each glow drawn as one disc, takes `branch` from 35 to 4.5 ms a frame. C12-cards' trial with pictures takes the 3D view of `branch` from 39.0 to 1.23 ms, of `echoed` from 38.7 to 1.15, of `trick` from 8.3 to 1.03 and of `drops` from 2.5 to 0.74, without the cards that change.

## Findings that were wrong on the way

- *Pictures drawn more than once, because a list's room is learned with 12% to spare.* True of short runs on a fresh engine only. Over whole shots `reading_room` records each picture 1.03 times and `saddle` 1.04, and 50 or 150% to spare makes neither faster.
- *A linear search costing 56 ms a frame in `container_port`.* That trial walked a slower kind of list than the engine's. The engine's own costs 12.1 ms a frame over the whole shot against 5.7 with an index. #862, the index, gave 45 / 29 / 24 s against 82 / 68 / 69 (the host was loaded during the latter) and is closed in favour of #869.
- *Describing limits `orbits`.* It does not: with every frame described beforehand the loop is no faster. It still costs its processors and its first frame: 94% of its 580,000 curve samplings gave the points of the frame before, and keying a curve by what it reads takes describing from 4.0 to 0.8 ms a frame on one thread (N1's trial; the key lands with `c3/curves`).

## A used daemon

Without the formula node a daemon that had drawn other shots took 52 s for `container_port` where a fresh one took 35.5 (palladion-l4, quiet, five fresh daemons), and `orbits`, which has no formula surface, went from 5.2 to 6.4 s after one video of `kirchhoff`. **The cause is measured:** after three videos of `kirchhoff`, 104 of the scheduler's 145 samples are in `Engine::reclaim`, which walks every product in the store at each step (benchmark-evidence-audit, on da790f565). The formula node (#869) ends it for these shots, since it leaves few products behind; the walk itself is a row of N4's plan, "A step costs the same whatever the store holds". **On an ordinary day the closed 48th doesn't slow down:** 250 edits and 80 videos through one daemon leave a light video at 0.85 s, `raindrop` at 2.5 and an edit's picture at 0.10. Its memory grows from 3.0 to 5.2 GB and stops there, at the bound for opened scenes (`perf/c11/used-daemon.md`).

## The closed 48th, and what the default blur costs

benchmark-evidence-audit's reading of all thirteen shots at 4f7297a04, 1080p, palladion-l4 to itself, a later video of a warm daemon. Finished 3D has motion blur by default since #885.

| Shot | 47th, sharp | 48th, sharp | 48th, as delivered | Blur costs |
|---|---:|---:|---:|---:|
| `kirchhoff` | 29.4 | 3.5 | 16.8 | 4.8x |
| `forces` | 8.5 | 5.7 | 20.0 | 3.5x |
| `saddle` | 15.2 | 12.4 | 36.9 | 3.0x |
| `hub_gear` | 12.4 | 10.1 | 30.2 | 3.0x |
| `container_port` | 53.8 | 9.4 | 25.1 | 2.7x |
| `reading_room` | 34.1 | 31.6 | 72.6 | 2.3x |
| `cats` | 111.6 | 50.7 | 115.7 | 2.3x |

Five minutes of video, seconds, sharp then as delivered: science 23 and 61, 3D 84 and 220, illustrated film 208 and 475; mathematics 32 with `ivt` in it. At 4K as delivered: 159, 691 and 1,845, where the 47th took 107, 292 and 1,899 without blur.

**Why blur costs that** (incremental-animation, 1080p, GPU ms a frame by pass, timed one after another beside other work: read shares). No frame of the seven shots falls back to eight 3D pictures. Every moving frame draws two views, at the shutter's opening and at its close, and looks the eight moments up in them.

| | `kirchhoff` | `cats`, `branch` | `cats`, `trick` |
|---|--:|--:|--:|
| see-through things, both views (lists built, long ones sorted) | 0.6 | 59.8 | 34.9 |
| each pixel's motion, both views | 1.15 | 1.8 | 1.7 |
| the lookup of eight moments | 1.17 | 3.7 | 3.8 |
| solid raster, both views | 0.29 | 0.6 | 0.4 |
| labels, all eight, drawn and laid on | 0.19 | 0.3 | 0.4 |

- **The film pays twice for see-through lists,** so cards as pictures and see-through triangles by number count double there.
- **`kirchhoff` pays for the two passes that touch every pixel, and for its processors:** labels described eight times a frame, 5.3 ms, 22 s over the shot on all threads. Drawing them costs the GPU almost nothing.
- **Under way (incremental-animation):** the second view only in the tiles where things move against one another, then a label described at the shutter's opening and close alone. The five lit shots are split by 3d-light.
- **Not the cause:** the new shading (#843). It takes 14 to 16% off the lit `classroom` with blur, leaves other scenes as they were, and made `cube_shell` 1.6 to 1.75 times as slow only on the 47th's tree, where that scene still drew eight pictures; on the closed 48th blur adds 0.2 ms to its 1.8.

## What is not known

- What limits `container_port` now, at 2.6 ms a picture. Its opaque pass took 2.6 ms of GPU time on the 47th (1.25 million triangles), measured with stamps that slow the passes.
- `saddle`'s glass plate alone, and whether #870 lowers its second limit.
- That the encoders hold the three light shots is inferred: the loop alone is about twice as fast. #877 reports 7.9 to 5.1 s for eleven other mathematics shots on palladion-l4, which agrees. I did not run these three with it.
- `hub_gear` on the 48th: its script does not build with that branch's SDK (`Node.__init__() got an unexpected keyword argument 'smooth'`).
- 4K was timed but not diagnosed. On spot2, after: `kirchhoff` 11, `container_port` 25, `cats` 200, `reading_room` 111, `saddle` 32, `forces` 23, `orbits` 13.
- `pld-frame-stages` stops on some whole shots with "missing submission GPU interval" (`forces`, `kirchhoff`). The daemon renders both. Not traced.

## How it was measured

- The stage tool is `perf/workloads/debris/stages.cpp` on the branch `scratch/unseen-causes`, with the trials used here, on the 47th. The pipeline and spare-room trials ran on the 48th with #869 (850fa493e), on `scratch/unseen-causes-48`.
- `rate` is the loop on an encoder's surfaces without the encoder, `held` the same with every frame described beforehand, `passes` the GPU's time by pass, `cards` the counts above, `plan` describing alone.
- All GPU rows took their turn through `tools/measure`, without `--quiet-gpu`, so the load of others' processor work varies between rows. The rows for 850fa493e at 1080p ran at a load of 1.7 to 5; `cats` with both branches began at 19 at 1080p and 6 at 4K.
