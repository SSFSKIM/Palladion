# What the study found

Frames of 1920 x 1080, first-step lighting, film look. Error is the distance to 1,024 rays a pixel in OKLab times 100, about 2 of which is just visible in a flat field: mean and 99th of 100 pixels. "Crawl" is how much that error moves from a frame to the next along still surfaces: mean, and the 99.9th of 100 in the average frame. The exact picture against itself with other rays gives the floor. Times are ms on an L4 for the lamps' light of one view, 1080p and 4K.

**What is older than the code.** The tables of the two ways left, the films and the times were made before two later changes: a lamp's point under the horizon is replaced, and rays leave from a seen place where parts pass through one another. Repeated single frames after both: classroom 0.052 before and after, gearbox 0.037 and 0.038, ripple 0.018 and 0.019, diorama 0.022 and 0.022; times within 4 %. The changes matter under a lamp half below a surface's horizon (the classroom under three lamps close to its ceiling: 0.064 without, 0.055 with) and at single pixels. The numbers by class of neighbours are older still, from before a pixel that asks for itself shared along an axis, and are marked so.

## Ways left out, and why (error in 8-bit codes, one frame, classroom; the chosen way there: 0.21)

| way | error | time | why not |
|---|---|---|---|
| one map, blockers searched, wide filter | 1.98 | 0.78, 2.7 | wrong shape wherever two edges meet, the worst error by far |
| 1 ray and a wide filter | 0.78 | 2.1, 7.7 | grain moves with the camera |
| 4 rays and a small filter | 0.56 | 2.5, 9.3 | beaten twice over by sharing the same rays |
| 64 whole maps | 0.81 | 27, 33 | page and cache misses; 716 MB a lamp |
| shared rays, no list, no tiles | 0.38 | 2.3, 7.0 | the chosen way before it was written for speed |

## The two left

| scene | way | error | crawl | floor of the crawl |
|---|---|---|---|---|
| classroom, dolly | 4 rays | 0.048, 1.24 | 0.035, 3.4 | 0.011, 0.9 |
| | 2 rays | 0.050, 1.35 | 0.042, 3.9 | |
| | 16 maps | 0.192, 4.88 | 0.042, 4.2 | |
| classroom at a tenth of the pace | 4 rays | 0.033, 0.90 | 0.027, 3.6 | 0.008, 0.9 |
| | 16 maps | 0.115, 3.06 | 0.030, 4.0 | |
| diorama | 4 rays | 0.023, 0.58 | 0.010, 1.1 | 0.005, 0.3 |
| | 2 rays | 0.026, 0.70 | 0.011, 1.2 | |
| | 16 maps | 0.063, 1.59 | 0.018, 1.8 | |
| blinds | 4 rays | 0.165, 0.96 | 0.073, 0.7 | 0.056, 0.4 |
| | 2 rays | 0.222, 1.22 | 0.089, 0.8 | |
| | 64 maps | 0.331, 1.86 | 0.091, 0.8 | |
| wires of 1 to 8 mm | 4 rays | 0.016, 0.39 | 0.013, 1.3 | 0.004, 0.2 |
| | 16 maps | 0.034, 0.86 | 0.012, 1.7 | |
| gearbox, a lamp drifting | 4 rays | 0.039, 0.51 | 0.008, 0.4 | 0.006, 0.2 |
| | 64 maps | 0.062, 0.76 | 0.013, 0.6 | |
| gearbox turning, 3 lamps | 4 rays | 0.040, 0.52 | 0.018, 0.8 | 0.013, 0.2 |
| | 2 rays | 0.050, 0.63 | 0.020, 0.8 | |
| | 64 maps | 0.063, 0.77 | 0.018, 0.6 | |
| ripple, 3 lamps | 4 rays | 0.020, 0.34 | 0.015, 0.4 | 0.013, 0.3 |
| | 64 maps | 0.028, 0.45 | 0.017, 0.4 | |
| the diorama's trees alone | 4 rays | 0.051, 1.53 | 0.032, 3.0 | 0.007, 0.5 |
| | 2 rays | 0.056, 1.69 | 0.033, 3.2 | |
| | 16 maps | 0.231, 4.81 | 0.075, 4.3 | |

Among the trees 0.24 pixels in 100 change by more than 2 from a frame to the next beyond the exact picture's own change, with 16 maps 0.57.

Two views of a blurred frame, mean and 99th: 2 rays each 0.050, 1.24 classroom, 0.020, 0.53 diorama, 0.037, 0.47 gearbox; the second taking the first one's light 0.064, 1.61, 0.027, 0.71 and 0.049, 0.62.

## Where the error of the shared rays sits

By surfaces, before own rays shared on along an axis: with every neighbour there, 0.03 to 0.05 in the gearbox and the ripple, 0.24 in the blinds and the diorama, 0.28 in the classroom (99th of 100 under 1.2 but for the classroom, 2.5). A surface that asked for itself: 0.12 to 0.22. Taking the filter over a quarter of an edge instead of half of it took nearly a third off the classroom's error; 256 points for wide edges took more than half off the blinds'.

## The thinnest stripes, in motion

One line of pixels from 60 frames on end, across the classroom's stripes of light, frames stacked. While the camera is still the lines stand still. While it moves, the stripes that are a pixel wide show short dashes that change from frame to frame: they belong to the pixels, not to the floor. The exact picture steps from pixel to pixel in the same places, more softly. Along these lines the error's change between frames is 0.55 to 0.78 codes. 32 own rays take most of the dashes away.

## Rays left out where first rays agree

The way beside itself with every ray in every tile: a change between frames of more than one 8-bit code at 66 pixels in a million with the wires, 8 with the blinds, 144 in the diorama; the 99.99th of 100 is 0.7, 0.2 and 1.7 codes. The worst single pixels are 12, 37 and 71 codes: lone pixels between leaves, one frame each. Tile borders change as little as the insides.

## The sky, moving

The sky's light alone beside 2,048 rays, the lamps' shadows the same in all: OKLab times 100, error mean and 99th, crawl mean and 99.9th.

| | error | crawl |
|---|---|---|
| classroom 1080p, 4 rays in 2 x 2 | 0.45, 3.8 | 0.19, 3.8 |
| 4 rays, every pixel | 0.31, 2.6 | 0.15, 2.7 |
| 4 rays in 4 x 4, no contacts | 0.88, 7.2 | 0.34, 9.3 |
| exact, other rays | 0.05, 0.3 | 0.04, 0.4 |
| classroom 4K, 4 rays in 4 x 4 | 0.47, 4.0 | 0.05, 1.3 |
| the same, no contacts | 0.67, 6.0 | 0.07, 2.0 |
| diorama 1080p, 4 rays in 2 x 2 | 0.18, 2.7 | 0.04, 2.8 |
| 4 rays, every pixel | 0.13, 1.9 | 0.03, 2.3 |

The 1080p classroom runs over 90 frames, the 4K one over its first 40, where the camera starts slowly: their crawl is not to be compared.

## The sky from key views

What neither of a frame's two key views shows, in 100 pixels: mean, and the worst frame. A key view every 8, 16 or 32 frames.

| | 8 | 16 | 32 |
|---|---|---|---|
| classroom, dolly | 1.2, 3.2 | 2.6, 7.4 | 5.0, 12 |
| 90 degrees of turn in a second | 0.04, 0.1 | 0.2, 0.6 | 0.9, 2.2 |
| 2.5 m sideways in a second | 1.6, 3.5 | 3.7, 8.4 | 7.9, 17 |
| diorama | 0.01, 0.02 | 0.02, 0.02 | 0.02, 0.02 |

The sky's light alone, as above, over 50 to 60 frames of full movement at 1080p. Key views are spaced by the camera's path.

| | error | crawl |
|---|---|---|
| classroom, dolly: 4 rays in 2 x 2 | 0.39, 3.1 | 0.30, 5.0 |
| 4 rays, every pixel | 0.29, 2.2 | 0.22, 3.5 |
| **key views of 4 rays** | 0.27, 1.9 | 0.08, 1.8 |
| key views of 8 rays | 0.22, 1.9 | 0.08, 1.8 |
| exact, other rays | 0.06, 0.3 | 0.08, 0.6 |
| the turn: 4 rays, every pixel | 0.25, 1.9 | 0.19, 3.0 |
| **key views of 4 rays** | 0.24, 1.7 | 0.07, 1.3 |
| the sideways move: 4 rays, every pixel | 0.25, 1.7 | 0.12, 2.4 |
| **key views of 4 rays** | 0.24, 1.6 | 0.07, 1.3 |
| diorama: 4 rays, every pixel | 0.13, 1.9 | 0.03, 2.3 |
| **key views of 4 rays** | 0.12, 1.7 | 0.01, 0.8 |
| gearbox turning: 4 rays, every pixel | 0.08, 1.1 | 0.02, 1.0 |
| **key views of 4 rays** | 0.07, 1.0 | 0.02, 0.6 |

Key views of half the side, over 10 to 16 frames: classroom 1080p 0.36 against 0.28 at full size, 4K 0.29 against 0.24 (4 rays at every pixel: 0.25); diorama 4K 0.12 against 0.09 (0.10). The crawl is the same in all of them.

## Thousands of moving rocks

`debris.py`; the field is `perf/workloads/debris`: 1.28 million triangles in all, rocks over three quarters of the picture. 1080p, quiet L4, 2 rays a pixel, one view, the shutter open 1/60 s, best and middle of the runs in ms. The sun is 1 degree wide; the lamps are 16 x 12 m, 60 m and more away. The error is of the share of light, in 100, beside 1,024 rays (which differ by 0.1 to 0.2 for the sun and 0.5 to 0.6 for the lamps from another 1,024).

**Rays.** One top structure holds the moving rocks once a moment, told apart by the mask; all rocks share one bottom structure (320 triangles 21 KiB, 80 triangles 7 KiB; the body of 2 million triangles 133 MiB).

| rocks, moving | records at 8 moments, at 2 | memory, MiB | build at 8 | build at 2 | trace and filter, sun | three lamps | error, sun: 8, 2, 1 moments |
|---|---|---|---|---|---|---|---|
| 4,000, a tenth | 6,800, 4,400 | 2.0, 1.3 | 0.18, 0.19 | 0.17, 0.17 | 3.1, 4.0 | 9.0, 11.7 | 0.79, 0.82, 0.94 |
| 4,000, all | 32,000, 8,000 | 9.2, 2.3 | 0.27, 0.29 | 0.17, 0.18 | 3.2, 4.1 | 9.6, 12.4 | 0.93, 1.18, 2.31 |
| 16,000, a tenth | 27,207, 17,601 | 7.8, 5.1 | 0.26, 0.27 | 0.22, 0.23 | 5.0, 6.5 | 14.0, 18.1 | 1.24, 1.25, 1.33 |
| 16,000, all | 128,000, 32,000 | 36.8, 9.2 | 0.66, 0.68 | 0.28, 0.28 | 5.1, 6.6 | 15.2, 19.5 | 1.38, 1.55, 2.44 |
| 16,000, all, and the body | 128,001, 32,001 | 36.8, 9.2 | 0.67, 0.69 | 0.28, 0.29 | 4.8, 6.3 | 14.8, 19.0 | 1.00, 1.14, 1.87 |

The build at 8 moments is not what costs; the trace is, because nearly every tile of this picture holds an edge. Two moments save 0.4 ms at most and trace at most 8 % faster. A structure for each of 8 moments costs 1.3 to 1.7 ms to build, with the still rocks in every one, and is traced up to half again as slowly. The records of the instances (64 bytes each, 8 MiB at 128,000) were written beforehand: an engine writes them on the GPU each frame, which is not in these times. Nor is the scratch memory of the build in the memory.

**Maps.** 16 of 2048 x 2048 for the sun, 64 of 1024 x 1024 for each lamp; five levels, each drawn.

| rocks, moving | what moves, drawn each frame: sun | three lamps | reading and filter: sun, lamps | still maps, once: sun, lamps | error: sun, lamps |
|---|---|---|---|---|---|
| 4,000, a tenth | 2.1 | 13.7 | 2.1, 36 | 9.6, 94 | 3.5, 4.7 |
| 4,000, all | 10.8 | 104 | 2.0, 35 | none | 3.6, 4.7 |
| 16,000, a tenth | 2.0 | 12.9 | 2.9, 44 | 9.0, 89 | 3.4, 4.8 |
| 16,000, all | 10.3 | 99 | 2.6, 38 | none | 3.5, 4.9 |
| 16,000, all, and the body | 12.1 | 100 | 2.6, 36 | 23, 282 | 3.7, 5.3 |

The triangles do it, not the draws or the count of rocks: 4,000 and 16,000 rocks of the same triangles cost the same, and a draw for each of 16,000 rocks in place of one draw for all adds 0.2 ms of 3.5 in the first level (what recording them costs the processor is not in it). The first level is about a third of the time for the sun and a fifth for the lamps. For a sun the maps' whole price passes the rays' somewhere between 0.13 and 1.28 million moving triangles; for three large lamps they are the dearer at every count tried, by their reading alone. Their error is that of the texel: the field is 70 m wide. These are the L4's times and say nothing of a Mac's.

## Leaving out rays that the key views could answer

`known.py`. A key view keeps, for each surface and lamp, whether it and the 2 pixels about it on its plane are all lit or all dark (4 rays a pixel to the lamp, 2 bits a lamp). Where the key views that show a place agree, a frame asks no ray; near a moving thing's shadow it asks against the moving things alone. For a lamp that moves, as the diorama's sun does, a key view tests it where it stands between the key view before and the one after. 2 rays a pixel, moving camera, one view; the counts are means over a second.

**It pays in the classroom and nowhere else, because the rays that go are the cheap ones.** Quiet L4, ms, middle of 40; "now" is the lamps' passes, "reading" what the verdicts add to the sky's own read of the key views:

| | rays a frame, millions: today, now | gone | today | now + reading + key views' share = together |
|---|---|---|---|---|
| classroom 1080p | 3.4, 1.2 | 65 % | 0.72 | 0.42 + 0.08 + 0.08 = 0.58 |
| key views of 540 lines | 3.4, 1.3 | 62 % | 0.73 | 0.43 + 0.08 + 0.03 = 0.53 |
| classroom 4K, key views of 1080 | 10.2, 2.8 | 72 % | 2.11 | 0.63 + 0.68 + 0.09 = 1.39 |
| diorama 1080p | 3.0, 1.2 | 60 % | 0.71 | 0.55 + 0.15 + 0.02 = 0.72 |
| key views of 540 lines | 3.0, 1.3 | 55 % | 0.71 | 0.57 + 0.17 + 0.01 = 0.75 |
| diorama 4K, key views of 1080 | 9.4, 3.1 | 67 % | 1.91 | 1.05 + 1.17 + 0.02 = 2.24 |
| gearbox, three lamps, 1080p | 12.6, 9.9 | 21 % | 2.55 | 2.89 + 0.30 + 0.04 = 3.22 |
| gearbox 4K, key views of 1080 | 38.9, 29.3 | 25 % | 9.45 | 9.44 + 1.98 + 0.04 = 11.5 |

What becomes of the surfaces that face a lamp, by lamp, in 100, and the tiles:

| | decided | near an edge | seen by neither | a mover near | on a mover | surfaces with no ray | tiles with no ray |
|---|---|---|---|---|---|---|---|
| classroom 1080p, 4K | 90.5, 90.5 | 6.8, 6.8 | 2.7, 2.7 | none | none | 92, 92 | 85, 88 |
| diorama 1080p, 4K | 87.7, 87.8 | 11.8, 11.6 | 0.0 | 0.5 | 0.1 | 90, 90 | 84, 87 |
| gearbox 1080p, 4K | 36.7, 37.1 | 26.0, 25.9 | 0.0 | 29.7 | 7.5 | 8, 8 | 7, 8 |

Without the test over the lamp's way every surface of the diorama would count as "a lamp that moves", and nothing would be saved.

**The picture does not suffer.** Three to four frames each, 1080p, error and crawl as above (mean, 99.9th):

| | today | known |
|---|---|---|
| classroom | 0.035, 4.2 and 0.039, 4.5 | 0.034, 4.2 and 0.038, 4.5 |
| diorama | 0.026, 2.6 and 0.011, 1.3 | 0.026, 2.6 and 0.011, 1.3 |
| gearbox | 0.045, 1.8 and 0.017, 0.8 | 0.045, 1.8 and 0.017, 0.8 |
| wires of 1 to 8 mm | 0.016, 1.6 and 0.013, 1.4 | the same |
| blinds | 0.212, 2.2 and 0.082, 0.8 | the same |

No thin shadow was lost or doubled. Wires and blinds: no decided pixel is off by a tenth of a lamp at 1080 lines, and 4 a frame, by at most a fifth, at 540; with 8 rays none. Classroom, frame 95: 87 pixels are worse by over 6 codes and 101 better, the largest patch 14 pixels, on a curved tube where 1 to 5 % of a very strong sun arrives and today's form is as far off. Diorama: 24 worse, 12 better, no patch over 3 pixels. 8 or 16 rays, or 3 pixels about, change little. A key view's change was crossed in the classroom alone (frame 98: 0.042 both ways). The errors at 4K were not measured.

**Where today's time is**, ms a view: first rays, other rays, own rays, finding who is alone, filter, lists:

| | first | other | own | alone | filter | lists | together | structure |
|---|---|---|---|---|---|---|---|---|
| classroom 1080p | 0.26 | 0.06 | 0.22 | 0.07 | 0.10 | 0.04 | 0.75 | none |
| 4K | 1.04 | 0.14 | 0.35 | 0.13 | 0.21 | 0.07 | 1.94 | none |
| diorama 1080p | 0.17 | 0.09 | 0.27 | 0.09 | 0.11 | 0.04 | 0.76 | 0.14 |
| 4K | 0.71 | 0.20 | 0.48 | 0.15 | 0.22 | 0.08 | 1.83 | 0.14 |

Only the first rays, and the few others where neighbours happen to disagree, can go: 0.17 to 0.26 ms at 1080p, and reading the verdicts takes 0.08 to 0.17 of it back.

**The diorama's extra time**, of the lamps' light: nothing moving saves the structure's 0.14 ms and no more; water that lets light by adds 0.04 at 1080p and 0.11 at 4K; edges and lone surfaces (other, own, alone, filter) cost 0.11 more than the classroom's at 1080p and 0.22 at 4K, own rays 0.05 and 0.13 of it; its first rays cost less than the classroom's. For the sky, what moves costs 0.38 and 1.07 more.

`fast.slang` now decides sharing lamp by lamp, as the engine does, and asks the other rays only of the lamps that a tile needs.
