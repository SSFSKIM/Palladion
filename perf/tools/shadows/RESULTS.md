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
