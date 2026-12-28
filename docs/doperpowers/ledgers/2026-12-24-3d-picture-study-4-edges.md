# Study 4 of the 3D picture: solids' edges

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (sections 6 and 9): what cleans the edges of solids best for its time and memory? The bar was half of today's error for 0.3 ms at 1080p, then, after the viewers' scores, the worst places alone for 0.15 ms.

**Take exact areas, and only where the picture around a pixel differs visibly.** The raster keeps its four places. After the light, a pixel is cleaned if it and the eight around it differ by more than 16 (OKLab times 100, where 2 is just visible). That is 1 to 7% of the pixels. Each gets the areas of the triangles that touch it, as shares of 64 places.

- **It costs 0.12 ms in `kirchhoff` and 0.28 ms in `classroom` at 1080p,** and 0.47 to 0.65 ms in the three densest frames. So the 0.15 ms are met in `kirchhoff` (0.12, 0.15 and 0.19 in three frames) and missed in `classroom`. A threshold of 32 brings `classroom` to 0.20 and gives away half of the gain. One of 8 is calmer in motion and costs 0.53 there.
- **At the edges it is about as good as sixteen places,** for 40 to 70% of their time, and with no more memory for ids and depth.
- **Eight places are no alternative.** They cost about as much (0.10 to 0.59 ms) and leave 1.3 to 3 times as much visible error at edges.
- **Areas at every edge** are nearly exact, and cost 0.28 to 1.3 ms. They are the preset's option for finished films.
- **At small picture sizes the lean form isn't enough.** At 480x270 in `hub_gear` a quarter of the treated pixels are touched by more than 16 triangles, and those the lean form leaves as they are (4.5 instead of 2.5 at edges, today 8.6). There the areas need their second kernel for crowded pixels.

## As built (2026-12-28)

**`--edges areas` and `--edges every` draw the edges of solids by area, in sharp frames on Linux. Nobody has them without asking.** The head is `c12/edges-55`, for the 56th: ready, checked, and to be joined with the 55th first (below). The build follows the finding above, not its passes: no tile names triangles any more.

1. A pixel counts if two of its own four samples show colours that a viewer tells apart (16 OKLab times 100, or 2 for `every`), and with it the eight round it.
2. It starts from the triangles that its samples and the nearest twelve round it see, and goes on over the mesh across each side that passes through the pixel, until no side is left. So a thing that no sample sees is found from the part of it that one does see, and small triangles need no list. Pixels of more than 32 triangles have a kernel of their own.
3. A third half plane decides which of two triangles is in front, 64 places a pixel. Where two lie in one plane, what the pixel's samples show is in front.
4. **Nothing is lit again.** Each surface has the light of the samples that see it. For one that none of the pixel's own sees, the light is the nearest sample's up to two pixels on.
5. The pixel's record holds its four lights, a fifth, and the places of each (`shaders/regions/area_record.slang`). The look is taken of each light and then the mean (`I4`), and an overlay takes its places from the same 64.

**What it mends,** 1080p against the same frame at 4K; RMS over the frame, then pixels more than 16 of 255 off:

| | Samples | `areas` | `every` |
|---|---|---|---|
| `life_and_the_body` 200 | 4.69, 82,853 | 3.59, 49,673 | 3.53 |
| `mathematics_in_space` | 3.01, 27,348 | 2.86, 21,999 | 2.84 |
| `animals_and_people` 280 | 2.81, 23,113 | 2.36, 13,542 | 2.30 |
| `kirchhoff` 1200 | 1.89, 11,555 | 1.47, 8,693 | 1.41 |
| `disc_method` | 1.48, 4,050 | 1.20, 2,435 | 1.19 |
| `gearbox` 300 | 1.99, 6,371 | 1.85, 4,800 | 1.82 |
| `church_window` | 1.21, 526 | 1.15, 90 | 1.15 |
| `street_lamps` | 1.20, 238 | 1.18, 86 | 1.17 |
| `classroom` | 3.56, 26,016 | 3.47, 23,958 | 3.43 |
| `container_port` | 3.28, 31,880 | 3.15, 29,184 | 3.13 |
| `forces` | 2.71, 16,512 | 2.64, 14,688 | 2.63 |
| `saddle` | 1.84, 8,110 | 1.82, 7,755 | 1.81 |
| `hub_gear` 2000 | 8.08, 95,993 | 7.89, 86,736 | 7.87 |
| `history` 184 | 12.44, 334,137 | 12.41, 327,920 | 12.41 |

**What is left everywhere is light, not shape**: a highlight narrower than a pixel, a mirrored edge, a pattern that a shader draws. More places at edges mend none of it.

**What it costs,** an L4 at 1080p, ms a frame, the least of several turns on a card that others used too; the passes that find and lay the areas alone in brackets:

| | Edges by samples, before the head | with the head | `areas` |
|---|---|---|---|
| `default` of `tests/landing`, frames 10 to 12 | 2.32 | 2.33 | 2.63 (.26) |
| `ripple` 58 to 60 | 8.40 | 8.35 | 9.67 (.41) |
| `classroom` 298 to 300 | 15.55 | 15.65 | 16.80 (.51) |
| `hub_gear` 1593 to 1595 | 46.4 | 46.2 | 48.6 (.78) |
| `life_and_the_body` 198 to 200 | | 49.1 | 56.3 (4.5) |

So a film that doesn't ask for it pays nothing that can be measured, blurred ones included (`classroom` 21.22 and 21.23, `gearbox` 37.7 and 36.7), and its frames are the same bytes as before the head in 18 scenes at 960x540, sharp and blurred. What `areas` takes past its passes is mostly the opaque surfaces drawn anew (below).

**Limits.** Films with motion blur are drawn from two views by samples, whatever is asked for. A pixel in which an image cuts holes into a surface, which the near plane cuts, or which a card fills, stays as its samples have it. The two findings that its review left are on issue #2. On a Mac the word changes nothing.

**What was checked,** on 00cc8a6ea8 (2026-12-29; what is newer on the branch is documents):

- *On an L4 with validation:* the suites `edges`, `lit`, `glass`, `surfaces`, `images`, `cuts`, `raster`, `shutter`, `air`, `glow` and `cards` of `view3d`, `pld_loop_finish`, `pld_render_copies_frames` and `pld_render_sky_frames` pass. So do 30 of the 34 closed forms. One of the others is a known miss, and three with the AgX look didn't run, since the program looks for that look's file where it was built. `copies`, `way_of` and `painted` passed on this head on the 55th's first state (7ce4927624) and were not run again.
- *Without a card:* Python passes (32,497). 331 of 332 programs pass at once, and `pld_loop_trace_test` when run again: it counts the frames that the loop makes while the card stands still, and missed one of eight on a machine that had itself stood still for ten minutes. Nothing here touches it.
- *From 7ce4927624, not measured again:* the times above, the frames that are the same bytes as before, and that all Metal texts compile.
- *Not run:* anything on a Mac.

**Next step: join it with the 55th.** It stands on `c1/55-next` at 57bfd4a7d2. What came into the 55th after that (`c1/55-trial` a0e78876c3) meets it in 13 files. Four of the meetings are more than two lists of names, and each side is right about its own part:

- *A mesh's coarser lists* (`coarser_meshes`, `mesh_rings(…, rungs)` with rings behind the mesh's own). Here a frame's rings are found by `Residence` in the meshes' order, and seams lead from a mesh that ends into the next one (`mesh_seams`). A copy drawn by a coarser list needs that list's rings, and a mesh with coarser lists takes no part in a seam unless its finest one is drawn.
- *Surfaces that the picture cuts into patches* (`edges_patches.slang`, `besideInPatches`). A triangle's neighbours are read in one place now, `TriangleRead` in `edges_plane.slang`, so the patches belong there, and their words behind `EdgeFrame` beside those of the seams (`laid()` in `edge_step.cpp`).
- *The air over a blurred frame* (`finish_light.slang`, `AIRED`): it goes over each of a pixel's four places there, and here a pixel has up to five lights with shares (`Under`). One loop over the lights with `throughAir` in it serves both.
- *The C of a pixel's samples in `resolve_pixel.slang`*: the 55th leaves out values below 0, which `areasBehind` of the first build put there. That function is gone here. So the line stays without its `max`, and the air's `sentOfAll` comes in beside it.

Clear solids are in this head already, laid over the areas as glass is, with their own edges by samples; no picture of one beside an edge by area has been looked at.

To be asked again afterwards: the edges suite, `lit`, `glass`, `copies`, `shutter` and `raster` on a card, the frames of films that don't ask for areas against the 55th's own bytes, and the times of `ripple` and `life_and_the_body`.

## Things thinner than two pixels without being asked: not finished

The aim was a rule that is on in every film, still and preview: areas only where four samples leave gaps. Its bars: `ripple` under .5 ms with no gap in its grid at 480x270 and 1080p and over 12 frames; `life_and_the_body` at most 3 % of the frame; nothing where nothing is thin. **The first is met. The second is missed by more than four times (12 to 16 %), and the third by .2 ms.** So it isn't on, and is no part of this head. Branch `c12/edges-thin`, where `--edges thin` asks for it.

*The sign:* one of a pixel's samples shows what no four pixels in a square beside it show as a whole. *And a finer one:* a line narrower than about a third of a pixel passes by the samples of three pixels and more in a row. Round such a line the pixels two on count too. Each looks at every sample up to two pixels on for another thing, and walks over that thing's mesh to itself. By the branch's test (`Edges.AFineLineHasNoGap`) a line of a fifth of a pixel then has between .17 and .27 of a pixel's light in every column, where samples have none to .5. One of an eighth of a pixel that lies nearly along the rows still has gaps.

An L4 at 1080p, ms a frame. The gaps are places on the lines of `ripple`'s floor at 480x270 that have less than half of their light, of 1,045, the mean of 12 frames:

| | Gaps | `ripple`, 8.35 | the same at 480x270, 3.11 | `hub_gear` 1595, 46.5 | `life_and_the_body`, 48.4 | `default`, 2.35 | `classroom` 300, 15.6 |
|---|---|---|---|---|---|---|---|
| Samples | 131 | | | | | | |
| `areas` | 35 | +.42 | | +1.1 to 1.4 | +5.5 to 7.8 | +.30 | +1.2 |
| Narrower than one pixel, and the eight round each | 35 | +.19 | +.35 | +.7 to .9 | +4.4 to 6.2 | | |
| Narrower than two, and all up to two on | 13 | +.47 | +.42 | +1.3 | +5.7 to 7 | | |
| **Narrower than two and the eight round each; two on round fine lines alone** (the branch) | 14 | +.44 | | | +8 | | |
| Narrower than two; two on round fine lines alone | 65 | +.32 | +.39 | +.9 | +6.4 | +.21 | the passes .45 |

At 1080p no form leaves a gap, samples included. There the lines crawl: by samples 7,000 places a frame change by more than 6 of 255 where the exact picture doesn't, in the branch's form 925, by `areas` 245. (The rows with `default` and `classroom` under `areas` are the head's, which draws the surfaces anew.)

*Four things learned on the way.*
- **Surfaces were drawn again.** With edges on, a view asked for `engine.surfaces.drawn`, which isn't kept from frame to frame, only to read its raster's triangle numbers. On the branch a kept kind (`engine.surfaces.named`) holds each sample's triangle: .7 ms less in `ripple`, 2.5 in `life_and_the_body`. **The trunk pays the same in every lit scene with glass or cards** (`over` in `cpp/graph/src/today.cpp`): their opaque surfaces are drawn anew each frame although nothing moves.
- **In `life_and_the_body` nearly everything is thin**: 340,000 to 630,000 pixels are gone over, by any of the signs, and a pixel costs four times what one of a grid does. Nothing done to a kernel brings that to a quarter; fewer pixels do. Asked from a contrast of 32 on instead of 16, 145,000 are left and 4.7 ms, still three times too many.
- **How crowded it is tells nothing.** Among many things that are broken up nobody sees which one is, so thickets could be left out. But counted in a square of nine pixels, the fibres at 1080p are no denser than the crossing of two lines of a grid.
- **A film's blur needs it as much.** Drawn from two views, `ripple`'s grid at 480x270 has as many gaps as without blur (139 of 1,032). One view in the middle of the shutter takes the areas by itself once it is joined with them (`c12/edges-one-view`).

*Next steps, in this order.* (1) Bring `engine.surfaces.named` over by itself; it is a gain for `--edges areas` as it stands. (2) A sign for thickets that tells fibres from a grid. The number of different things in a small square is the one I would try, since `csPick` has the draws of a tile's samples at hand, though all copies of a thing are one draw there and would have to be told apart. (3) The .2 ms that five small passes take over next to nothing: they wait for one another. (4) The same areas in both views of a blurred film, or one view. (5) How wide what a place mirrors is, below.

## How wide what a place mirrors is: not begun

The dots and dashes on thin and strongly bent metal are lamps' highlights and mirrored light narrower than a pixel, asked at one point of it (section 6 of the design). What is known for whoever takes it up:

- *Where to judge it.* `hub_gear` 2000 at 1080p, the two spokes at (975, 278) and (770, 165) and the ring at x 905 to 965, y 440 to 510: 423 and 425 pixels over 16 today, to come under 100. `turning_metal` 17 at 480x270, crop 255,30,130,200: a wire 1.2 pixels wide is dotted, with `--light quick` too, and the bars' bevels have dashes (`~/.local/share/palladion-3d-default-light/round/tm/wire.png`, the exact one is `s.png` there). `clock` 20 at 1080p, x 640 to 1180, y 0 to 560: a coil of wire of 3 to 9 pixels. `music` 10 at 480x270, the strings at x 210, y 72, 40 by 10; and x 60, y 0, 240 by 135, where they are mirrored in the lacquer. That last one can only come right once mirrored rays meet things written `casts_shadows=False` (3d-light's). Nothing flat or sharply mirroring may get duller: `gearbox`, the window in `classroom`, a ball of chrome.
- *What is there already.* `c5/surface-layers` asks the lamps' gloss at 4, 8 or 16 places along the turn of the normal within a pixel (`turningAt`, `bentTo`), but returns the mean of the light, and the look is taken of that. The exact pictures say the look of each place first, then the mean.
- *The form I would try first.* A pixel hands on four lights already. Give each of its four samples a quarter of the places along the turn, and the look and mean that follow do the rest, at no more memory. In a pixel by area a surface's places go to all samples that see it, where today the first has them all (`whose()` in `edges_pixel.slang`).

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

*How it was timed:* palladion-l4, 2026-12-24, under the lock and the guard, nothing else on the GPU, medians of 200 frames in one to four turns. The GPU ran at its power limit of 72 W, so the clock isn't held: medians of 1,350 to 1,550 MHz, 1,845 in one turn. an L4 gives 8% less at 1,560 to 1,725 MHz. Errors of the forms with areas are those of the GPU's own pictures. The rows by contrast are corrected by the time of the raster and the search, which are the same work in each form.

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
- **One view (study 9).** The areas above 16 are the cheap form it asks for. Its rays, twelve more at each edge pixel, add 0.38 ms in `kirchhoff` 1800, 0.40 in 2515 and 0.59 in `classroom` 90 by its own figures (an L4, 2,040 MHz), against 0.19, 0.15 and 0.28 here. They also can't find what the four places miss.
- **Apple.** At 32 bytes a sample, eight samples of 16 x 16 pixels don't fit its 32 KB of tile memory. Areas need 4 bytes a sample, and the samples of the tile itself name enough triangles (error 0.11 to 0.62 on 16 frames).
- **Where nothing helps:** things that no place of the tile meets, and triangles smaller than a pixel, for which coarser meshes are the cure.

## To repeat it

`spikes/3d-edges/` on the branch `scratch/3d-edges`: `edges.cpp` is the study on the processor, `gpu/` the timed passes. The forms above are `4`, `8`, `16`, `4+join:6-24` and `4+few:8`, `16`, `32`; `4+seen:C` also treats crowded pixels. `gpu/rows.sh` runs the timed rows, `gpu/sum.py` sums them up, `errors.sh` and `motion.sh` the errors, and `results/` has the figures behind the tables.
