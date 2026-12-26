# The 3D picture, study 16: what stands between lit 3D films and their aim

Written as it goes, 25 and 26 December 2026, on the 51st's head (`c12/on-51st`), branch `scratch/lit-films`. The aim is section 1's of the [design page](../specs/2026-12-24-c12-3d-picture-design.md): five minutes of 1080p60 with blur in 60 s under one sun and 90 s under three large lamps, which is 3.3 and 5.0 ms a frame on one L4. Eight shots by authors nobody knew take 389 s, 21.6 ms a frame.

The eight: `down_landscape`, `lens_aperture`, `before_play`, `after_rain` (`perf/c11/unseen/2`), `saddle`, `hub_gear`, `reading_room`, `container_port` (`perf/c11/unseen/1-again`).

## 1. Where the time goes

`pld-lit-film` draws a package's frames as a master does (preset `master-1080p`, 8 moments over 180 degrees, two views, NV12), one after another with nothing read back, and times every pass. Runs of 12 frames stand every 40 frames over each whole film, the first 4 of each uncounted: 4,928 frames in all, with the sky's key views at the rate at which a film has them. palladion-l4, alone, 14 s of drawing before what counts. So the card isn't kept full, and runs at 1.77 to 1.97 GHz; in a film its 72 W hold it at about 1.55. The table is brought to the clock that each film had in [the 50th's reading](../../../perf/c11/unseen-2.md), 1.55 GHz where none is known.

| ms a frame | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port | mean | share |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| **Whole** | 16.1 | 13.8 | 25.6 | 23.6 | 14.1 | 31.8 | 23.7 | 17.2 | 20.7 | |
| Lamps' shares | 2.5 | 2.6 | 8.9 | 3.8 | 1.1 | 9.1 | 13.7 | 4.7 | 5.8 | 28% |
| Sky and fill, for each frame | 3.6 | 4.0 | 6.3 | 10.2 | 3.0 | 7.5 | 0 | 4.2 | 4.8 | 23% |
| The sky's key views, spread | .2 | .4 | 1.3 | .7 | .2 | .3 | 0 | .9 | .5 | 2% |
| Structures for rays | 1.1 | .3 | 1.6 | .9 | .5 | .9 | .6 | .7 | .8 | 4% |
| Authors' materials | 3.2 | .6 | 1.6 | 2.5 | 3.0 | 0 | 1.4 | 2.7 | 1.9 | 9% |
| Shading | 1.1 | 1.5 | 2.0 | 1.4 | .9 | 3.1 | 1.9 | 1.4 | 1.7 | 8% |
| Surfaces, from ids to normals | 2.9 | 1.2 | 1.6 | 1.8 | 1.1 | 1.9 | 2.0 | 1.1 | 1.7 | 8% |
| Blur, and glass over the shutter | .9 | 2.7 | 1.8 | 1.7 | 1.4 | 5.2 | 2.6 | .9 | 2.2 | 10% |
| 2D | 0 | .2 | 0 | 0 | 2.3 | 3.4 | 0 | 0 | .7 | 4% |
| Authors' effects | .3 | 0 | .4 | .2 | .2 | 0 | 1.2 | .3 | .3 | 1% |
| Output, formulas, rest | .2 | .3 | .2 | .4 | .4 | .4 | .4 | .4 | .3 | 2% |

- **The sum is the film.** 20.7 ms against 21.6 of the 389 s, so nothing large is missing.
- **Joules go as the time does.** The card's energy counter over 616 runs, split by a fit: passes of rays draw 97 ± 5 W while they run at 1.9 GHz, passes over pixels 97 ± 10, an idle gap 42. The table may be read as joules.
- **The encoder** is busy 3 to 5% of the time beside it.
- **Light is 57%, and all else is 8.8 ms, 2.6 times the whole budget under one sun.** Light for nothing doesn't reach the aim.
- Half of the time of the authors' materials (.59 to 1.30 of 1.1 to 2.6 ms) goes to finding a second time what a pixel shows.

## 2. How much of it is new

### The light

`pld-light-over-time` takes one frame in 101 of each film (25 to 36 of them), in it blocks of 8 by 8 pixels, and follows each point on its own thing to the frames before and after. There it asks for the light of all lamps by 64 rays each and for the sky's and the fill's by 64, the same directions everywhere, so that what differs is the light and not the grain. A step is one of 255 of a matte surface of a half.

| % of the picture | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| The surface rests | 100 | 93 | 87 | 100 | 37 | 70 | 96 | 95 |
| and so do all lamps and the sky, over 16 frames | 35 | 93 | 26 | 64 | 0 | 61 | 19 | 50 |
| Light the same to a step 8 frames before and after | 83 | 97 | 66 | 80 | 62 | 52 | 91 | 90 |
| Right to a step as the mean of 4 before and 4 after | 99.4 | 98.8 | 92.7 | 99.4 | 99.4 | 76 | 95.6 | 96.9 |
| of 8 and 8 | 98.6 | 98.3 | 84.4 | 98.5 | 86.9 | 70 | 95.4 | 94.3 |
| of 16 and 16 | 96.3 | 97.1 | 83.0 | 96.4 | 73.8 | 65 | 88.9 | 86.9 |
| The two (4 and 4) agree to 2 steps, or one alone sees it | 95 | 98 | 82 | 93 | 99 | 84 | 94 | 95 |
| of those, the mean off by over 3 steps | 0 | .1 | .9 | 0 | .1 | 2.9 | 0 | .3 |
| In neither of the two, 4 and 4 / 8 and 8 | 0/0 | .3/.4 | .5/.8 | .2/.3 | .1/.4 | 1.7/2.9 | .2/.2 | .4/.8 |
| Even to a step over 2 by 2 / 4 by 4 pixels | 99/97 | 97/87 | 90/69 | 87/57 | 99/97 | 91/76 | 82/61 | 93/76 |
| More than one surface in the pixel | .3 | 1.5 | 3.9 | 8.3 | .2 | 3.0 | 11.4 | 4.1 |
| A lamp arrives in part | 13 | 23 | 55 | 4 | 1 | 79 | 48 | 23 |
| Polished or metal, by the draw's own numbers | 0 | 19 | 20 | 7 | 1 | 35 | 24 | 0 |
| Moves over 1 / 4 pixels in the shutter | 27/3 | 12/2 | 21/1 | 0/0 | 0/0 | 36/12 | 12/0 | 46/14 |
| Wears an author's material | 100 | 26 | 71 | 93 | 100 | 0 | 65 | 100 |

In `hub_gear` 64 rays are worth about a step under its large lamps, so its rows are too low.

**What it says.** Lamps and sky are hardly ever all at rest, and it doesn't matter: light changes slowly even where a lamp, the sun or the thing goes. "Things at rest under lamps at rest" serves 0 to 93%; two stated frames held against each other serve 82 to 99%, things that move among them.

### By view

One view in place of two takes away 2.5 to 3 of 20.7 ms and no more: the second view and the layer under the first are drawn only in the tiles that want them. The first has 92% of the lamps' time, 85% of the sky's, 91% of the materials', 76% of the shading's and 68% of the surfaces'.

### Whole colours

The same places, 11 to 33 frames a film, with the frames' own colours beside the light. Keys stand on a fixed grid of the film's frames, every 32, 16, 8, 4 and 2; a frame reads the two about it. "Taken": both show the place and agree to 2 steps, or one alone shows it. "Off": the two's mean in time beside the frame itself, pixels with an edge left out. `wheel` and `push` are made to be hard: a wheel whose teeth go on by one pitch in 8 frames before a small lamp, beside a lamp that flickers with a period of 8; and a slow push at a fine brick wall.

| % of the picture | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port | wheel | push |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Light alone: taken at 16 | 100.0 | 97.8 | 81.2 | 76.1 | 97.7 | 83.4 | 87.8 | 90.2 | 96.2 | 100.0 |
| its middle off by 4 steps | 0.0 | 0.1 | 0.8 | 0.0 | 0.2 | 3.1 | 0.0 | 0.5 | 61.5 | 0.0 |
| Light alone: taken at 8 | 100.0 | 98.5 | 83.7 | 87.8 | 99.1 | 85.9 | 86.4 | 94.3 | 96.2 | 100.0 |
| its middle off by 4 steps | 0.0 | 0.1 | 0.6 | 0.0 | 0.1 | 1.5 | 0.0 | 0.3 | 60.9 | 0.0 |
| no level of 32, 16, 8, 4 serves | 0.0 | 0.4 | 2.5 | 0.1 | 0.2 | 3.2 | 11.0 | 2.9 | 6.0 | 4.5 |
| Whole colour: taken at 16 | 94.3 | 90.6 | 79.9 | 88.7 | 70.6 | 78.4 | 75.7 | 75.9 | 88.8 | 88.5 |
| its middle off by 4 steps | 0.1 | 0.4 | 1.1 | 0.4 | 3.0 | 3.9 | 0.6 | 1.6 | 57.5 | 2.5 |
| Whole colour: taken at 8 | 96.5 | 94.2 | 84.4 | 94.4 | 82.5 | 80.8 | 75.0 | 84.0 | 89.8 | 88.7 |
| its middle off by 4 steps | 0.1 | 0.3 | 1.0 | 0.4 | 3.1 | 2.1 | 0.6 | 1.3 | 56.9 | 2.2 |
| no level of 32, 16, 8, 4 serves | 1.1 | 2.2 | 3.9 | 1.6 | 4.7 | 8.2 | 15.1 | 5.0 | 9.2 | 8.1 |
| Whole colour without what is mirrored: taken at 16 | 93.7 | 95.0 | 81.9 | 90.2 | 69.1 | 94.6 | 82.6 | 79.6 | 89.0 | 88.3 |
| its middle off by 4 steps | 0.2 | 0.3 | 1.0 | 0.3 | 3.6 | 0.5 | 0.6 | 1.3 | 57.3 | 2.5 |
| Whole colour without what is mirrored: taken at 8 | 95.9 | 96.2 | 86.3 | 94.9 | 81.2 | 96.0 | 80.9 | 86.4 | 90.6 | 88.6 |
| its middle off by 4 steps | 0.2 | 0.2 | 0.9 | 0.4 | 3.9 | 0.3 | 0.6 | 1.1 | 56.8 | 2.2 |
| no level of 32, 16, 8, 4 serves | 1.2 | 1.6 | 3.2 | 1.5 | 5.3 | 1.5 | 13.2 | 4.1 | 8.8 | 8.3 |

- **Two ends that agree don't prove the middle.** In `wheel` nearly all of the light is taken and 6 of 10 pixels are then off by more than 4 steps. A proof is needed that doesn't come from the two keys.
- **Whole colour is worse than light,** and not for its highlights: without what is mirrored only `hub_gear` gains. What fails is material that moves (the waves of `saddle`) and texture read between pixels (`push`).

## 3. What each form would cost

`perf/tools/litfilms/bounds.py`, from section 1's times and section 2's counts. A: light from keys, all else in the frame. B: the whole colour from keys. C: as B, and the frame's own view is never coloured. Assumed: .5 ms to read two keys, a key's light twice as dear as a frame's, one view, a surface found once.

**One assumption was wrong, and it was the one that the forms rest on.** The first bounds, on which A was chosen, took a fresh pixel's light for 1.5 times as dear as a pixel's in a whole view. Form B, drawn in the engine as a trial (`pld-lit-kept`, levels 16, 8 and 4, today's kernels at the fresh places, whole films in runs of 12 frames, palladion-l4 alone, each film beside today's in the same turn), says 2.1 to 5.9:

| | Fresh, of the views with their margin | Tiles with one | Lamps: today, with keys | A fresh pixel | Sky: today, with keys | A fresh pixel | Materials and shading | A fresh pixel |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| down_landscape | 14% | 26% | 2.00, .90 | 3.3 | 2.79, 2.01 | 5.2 | 3.27, .97 | 2.1 |
| lens_aperture | 14% | 27% | 1.97, 1.32 | 4.7 | 2.74, 2.09 | 5.4 | 1.74, .90 | 3.7 |
| before_play | 31% | 55% | 7.50, 4.92 | 2.1 | 5.01, 4.38 | 2.8 | 2.94, 1.36 | 1.5 |
| after_rain | 23% | 56% | 3.32, 2.63 | 3.4 | 8.84, 8.30 | 4.0 | 3.40, 1.75 | 2.2 |
| saddle | 17% | 27% | .96, .62 | 3.9 | 2.44, 1.48 | 3.6 | 3.30, 1.11 | 2.0 |
| hub_gear | 21% | 41% | 8.05, 4.81 | 2.8 | 6.61, 5.23 | 3.7 | 2.83, 1.11 | 1.8 |
| reading_room | 35% | 54% | 12.10, 9.45 | 2.2 | | | 2.75, 1.68 | 1.8 |
| container_port | 15% | 47% | 3.93, 2.53 | 4.2 | 3.42, 3.12 | 5.9 | 3.65, 1.47 | 2.6 |

Light falls from 9.0 to 6.7 ms a frame, a quarter. The keys are not in it.

**The first two columns, and with them every price of a fresh pixel, are of the view and not of the picture, and they mislead.** A blurred frame's first view has a margin round the picture (48 pixels at 1080p, 12.5% of the view; at places of `before_play` 25%), and this trial's keys had none. No key could show the margin, so all of it was fresh:

| fresh | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| of the views, margin and all | 13.9% | 14.2% | 30.8% | 23.4% | 16.7% | 21.3% | 34.8% | 15.4% |
| points of it that are only margin | 10.5 | 11.5 | 11.1 | 12.4 | 12.4 | 7.5 | 12.4 | 10.8 |
| of the picture without its margin | 3.8% | 3.0% | 22.2% | 12.6% | 4.9% | 15.0% | 25.6% | 5.1% |

So the milliseconds above are measured, and "a fresh pixel costs 2 to 6 times one in a whole view" is not: in five films most of the fresh pixels were one strip along the edge. Section 4 takes the price apart.

The bounds, first at the measured price and then at the 1.5 that no kernel reaches yet. Both take the count's share of fresh pixels, which the trial did not meet:

| ms a frame | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port | mean |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Today | 16.0 | 13.8 | 25.7 | 23.6 | 14.1 | 31.8 | 23.8 | 17.3 | 20.8 |
| One view, a surface found once | 12.1 | 11.4 | 21.8 | 19.1 | 11.1 | 27.5 | 20.3 | 13.9 | 17.2 |
| A: the frame | 6.7 | 5.6 | 7.0 | 6.5 | 7.7 | 12.7 | 8.0 | 5.4 | 7.4 |
| A: fresh | 0.3 | 0.4 | 1.1 | 0.4 | 0.3 | 1.8 | 3.3 | 1.4 | 1.1 |
| A: the keys, spread | 0.8 | 0.8 | 2.6 | 3.1 | 0.5 | 3.2 | 2.5 | 1.4 | 1.9 |
| **A**, fresh pixels at today's measured price | 7.8 | 6.8 | 10.7 | 9.9 | 8.5 | 17.7 | 13.9 | 8.3 | 10.5 |
| B: the frame | 4.5 | 4.2 | 4.7 | 4.3 | 5.6 | 10.3 | 5.9 | 3.1 | 5.3 |
| B: fresh | 0.6 | 1.3 | 2.4 | 3.0 | 1.1 | 5.3 | 6.1 | 3.3 | 2.9 |
| B: the keys, spread | 1.2 | 1.3 | 4.0 | 3.8 | 1.3 | 3.9 | 4.1 | 2.7 | 2.8 |
| **B**, fresh pixels at today's measured price | 6.3 | 6.7 | 11.2 | 11.0 | 8.0 | 19.6 | 16.2 | 9.1 | 11.0 |
| C: the frame | 3.4 | 2.7 | 3.4 | 3.0 | 4.6 | 8.0 | 4.3 | 2.5 | 4.0 |
| C: fresh | 0.6 | 1.3 | 2.4 | 3.0 | 1.1 | 5.3 | 6.1 | 3.3 | 2.9 |
| C: the keys, spread | 1.2 | 1.3 | 4.0 | 3.8 | 1.3 | 3.9 | 4.1 | 2.7 | 2.8 |
| **C**, fresh pixels at today's measured price | 5.2 | 5.3 | 9.9 | 9.7 | 7.0 | 17.2 | 14.5 | 8.5 | 9.6 |
| A: the frame | 6.7 | 5.6 | 7.0 | 6.5 | 7.7 | 12.7 | 8.0 | 5.4 | 7.4 |
| A: fresh | 0.3 | 0.3 | 0.8 | 0.3 | 0.3 | 1.0 | 2.4 | 0.6 | 0.8 |
| A: the keys, spread | 0.8 | 0.8 | 2.6 | 3.1 | 0.5 | 3.2 | 2.5 | 1.4 | 1.9 |
| **A**, a fresh pixel at 1.5, which no kernel does yet | 7.8 | 6.7 | 10.4 | 9.9 | 8.5 | 16.9 | 12.9 | 7.5 | 10.1 |
| B: the frame | 4.5 | 4.2 | 4.7 | 4.3 | 5.6 | 10.3 | 5.9 | 3.1 | 5.3 |
| B: fresh | 0.4 | 0.6 | 1.7 | 1.4 | 0.7 | 2.8 | 4.4 | 1.3 | 1.7 |
| B: the keys, spread | 1.2 | 1.3 | 4.0 | 3.8 | 1.3 | 3.9 | 4.1 | 2.7 | 2.8 |
| **B**, a fresh pixel at 1.5, which no kernel does yet | 6.1 | 6.0 | 10.5 | 9.5 | 7.6 | 17.1 | 14.4 | 7.1 | 9.8 |
| C: the frame | 3.4 | 2.7 | 3.4 | 3.0 | 4.6 | 8.0 | 4.3 | 2.5 | 4.0 |
| C: fresh | 0.4 | 0.6 | 1.7 | 1.4 | 0.7 | 2.8 | 4.4 | 1.3 | 1.7 |
| C: the keys, spread | 1.2 | 1.3 | 4.0 | 3.8 | 1.3 | 3.9 | 4.1 | 2.7 | 2.8 |
| **C**, a fresh pixel at 1.5, which no kernel does yet | 5.0 | 4.6 | 9.1 | 8.1 | 6.6 | 14.7 | 12.8 | 6.5 | 8.4 |
