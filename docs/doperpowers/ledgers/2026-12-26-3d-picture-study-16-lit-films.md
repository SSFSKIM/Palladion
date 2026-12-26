# The 3D picture, study 16: what stands between lit 3D films and their aim

**In short:** light is 57% of these films' time. Read from stated instants 16, 8 and 4 frames apart (form A) it falls from 10.7 to 4.1 to 4.9 ms a frame by the sum of its parts and holds as still as today's, a fast crowd included; the frame falls from 20.8 to 14 to 15 ms. With all else that is promised 9 to 10 ms remain, so the aim of 3.3 to 5.0 isn't reached by light alone: what isn't light is 9.6 ms (sections 8 to 10).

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

*These were the first bounds, on which form A was chosen. Section 8 replaces A's row: the fresh share, the price of a fresh place and the reading are measured there.*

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

## 4. Form A: does it hold still?

Section 2 already said that two keys which agree don't prove the middle. What that does to the picture was measured before anything else was built on the form.

**How.** 3d-light's measure (`perf/tools/sky_swings.py` on `c5/sky-places-page`): means of tiles of 24 pixels, luma, in codes of 255; the error against the exact picture is followed over windows of 24 frames, and a tile swings by its RMS about its own mean. 48 frames at 1080p, blurred. "Exact" is the same frame by the same build with the most rays (`master-1080p` fine), so that only the light differs. Drawn by `pld-lit-kept` on an L4. Two stretches: `container_port` from 2708, where the sky trial of 3d-light swung, and `forces` from 36, a crowd of molecules that tumble by about 10 pixels a frame (`perf/c11/unseen/1/forces`, its key lamp and its sky made to cast). Levels 16, 8 and 4, keys with fine rays.

| | container_port: off | over .9 | over .34 | worst | forces: off | over .9 | over .34 | worst |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Today | .038 | 1 | 76 | 3.3 | .049 | 2 | 273 | 4.0 |
| A, taken wherever the two keys agree | .051 | 16 | 208 | 9.9 | .614 | 646 | 696 | 145 |
| the same, fresh places with a key's rays | .049 | 15 | 208 | 9.9 | | | | |
| with a witness at one place in 16, one condemns | .038 | 3 | 78 | 3.7 | | | | |
| with witnesses, three of 36 condemn | .045 | 5 | 139 | 8.0 | | | | |
| **closed, and never by one key alone** | **.034** | **0** | **62** | **3.9** | **.046** | **6** | **281** | **10.6** |
| the same over twice the reach | | | | | .046 | 4 | 277 | 6.1 |

So the form holds as still as today's, in a crowd too, once four things are right. Each was found by looking at the worst tile:

1. **A strip of sun over a thing that runs through it.** The place is dark at both keys and lit between. The keys know it all the same: where the strip was at one key and where it is at the other, they differ. What lies *between* places that differ is therefore asked. Built as a closing of the map of differences, by tiles of 8 and part by part: a tile is marked where at least 2 of its pixels differ by more than .05 of a lamp or of the sky, the map is grown and shrunk again by 4, 2 and 1 tiles at the levels of 16, 8 and 4.
2. **A place that one key alone shows** tells nothing of how it goes on. In a calm film taking it was harmless, in `forces` it was wrong by up to 145 codes. It is never taken.
3. **A key stands at the shutter's middle**, not at its frame's start, where a one-step frame stands today. A quarter of a frame between them made crescents of 40 codes along shadows in `forces`.
4. **The key has a margin**, the widest that any frame which reads it has (128 pixels at 1080p).

**Changing the source of a place isn't what swings here** (third row): a place only changes at a key's instant, and there both ways say the same.

**What closing can't cure:** `wheel`, whose teeth go on by one pitch between two keys, and whatever goes by wholly between them (a flash, a lamp whose period is the grid's). There nothing differs at either key. Without a witness 944 tiles of it swing over .9, with witnesses 8, today 6. What is needed under the closing is the scene's word, which 3d-light and the advisor describe the same way: for each lamp the boxes of what moves, swept over the span and thrown onto the tiles; a tile that none reaches is proven, and one that is reached by something faster than the closing's reach, or by something that repeats, isn't held at that level. **Not built and not measured.** And a cheaper sign from the keys' own rays: a ray that met something which moves.

## 5. What a fresh place and a kept one cost

The first try to say this divided by the wrong count (section 3). So here the places asked follow a pattern that knows nothing of the light (`PLD_PATTERN`), palladion-l4 alone, the 51st's kernels, all eight films, ms a frame:

| asked | lamps | sky | |
|---|---:|---:|---|
| everything | 4.85 | 3.85 | |
| nothing | .75 | .94 | fixed: 15% and 24% |
| one tile of 8 × 8 in eight | 1.76 | 1.98 | a fresh place costs 2.0 and 2.9 times one in a whole view |
| one pixel in eight | 3.27 | 5.13 | 4.9 and 11.5 times |

- **The fixed part** is what runs over the whole picture whatever is asked (`shadows.first`, `sky_light.knots`, `fill`, `sky_now.near`). It goes away with lists of tiles.
- **Tiles, not pixels.** For the sky a lone pixel is so dear because its neighbours' knots are hidden with them. The verdict is by tile anyway.
- **What has come of it:** 3d-light's list kernels for the lamps (`c5/fresh-path`, 414bcabfb6) do a fresh tile at 1.14 times in `gearbox` and 1.46 in `hub_gear`. The sky's half is being made by the same rule.

**Reading the keys.** The trial finds every pixel's place in two keys and tests four texels of each. ms a frame:

| | down_landscape | hub_gear | saddle |
|---|---:|---:|---:|
| three levels one after another, 40 bytes a pixel and key | 1.93 | 5.14 | 1.74 |
| three levels, 20 bytes | 1.56 | 4.27 | 1.53 |
| one level, 40 bytes | 1.32 | 2.23 | 1.21 |
| one level, 20 bytes | 1.08 | 1.81 | .98 |
| one level, 16 bytes | 1.13 | 1.77 | .94 |

Bytes hardly matter; finding the place does. So the verdict has to name one level before anything is read, and the place has to be found by tile.

## 6. The contract with the coarser places (study 10) and the fresh path (3d-light)

Agreed on 26 December with render-delivery, 3d-light and its agents for the lamps' and the sky's half. One way to name and join places, two contents, one word that says who answers.

- **Surfaces** at another size, instant and margin are one product, `surfaces.v1` as it is. `by` (how many of the picture's pixels one of its pixels is wide; 1 for a key), `margin` (read from the product, never worked out from the reader's width), and the instant as a description of its own through `node_frame`, which stands at the shutter's middle.
- **Joins** say for a surface which surface of each of four places it is, whether something stands before its plane there, and that it is the same thing (each copy a thing of its own). Keys add the place in 1/16 pixel.
- **Content.** Of a key: the lamps' shares, 10 bits a lamp, and the sky's parts, 8 bytes, with 8 more for its directions only where something mirrors. Of coarser places at the same instant: light by surface, two colours. Shares stay apart because the verdict does: in `container_port` one lamp asks 17% of the places, another 5, the sky 11.
- **One word a tile of 8 × 8, part by part, before anything is read:** 0 the frame asks, 1 its own coarser places, 2 to 4 the keys 16, 8 and 4 frames apart. A light's maker takes its list from its own bits. The reader of keys reads the one pair that is named.
- **The light of kept places stands in the frame's own images before the fresh tiles are asked,** so that these may take from their neighbours. Surfaces are found 4 pixels past a fresh tile.
- **Which places a light's maker is asked for** is a record of its own, since a tile asks only its fresh places (section 8). 3d-light holds its order (`c5/shares-by-list`, `askedAt` and `theTile` in `shaders/shadows/shared_rays.slang`). For each part and each tile of 8 × 8 of the view, two words with a bit a place: bit x + 8 y, low word first, for all surfaces of the pixel. The three lamps of a node lie together, so lamp l's pair begins at word 6 (row × across + column) + 2 l. After the bits, the tiles that have any, by rows, as column | row << 16, and their count in a head that can be a dispatch's arguments. The sky's record has the single places after the tiles; the lamps' doesn't until a measurement says that it pays. The word above says who answers a tile; whoever writes it writes these bits too.
- A finer key asks only the tiles that no coarser one holds, and says of the others that it doesn't know them.
- **The verdict belongs to the span and not to the frame.** It follows from the span's two keys and the scene; made once in the key's own picture, every frame of the span reads it there.

## 7. Four trials on form A, each once

**A proof from what moves** (`PLD_PROVE`). At places where two keys agree: is the light another in the frame between, does the closing mark it, and does the box of anything that moves stand in the way to the light at one of the frames between? One place in 16, 12 frames a film, levels 16 / 4, many rays, lamps at rest and going taken together.

| | truly different | closing marks | closing misses | boxes mark |
|---|---:|---:|---:|---:|
| container_port, lamps | .3% / .2% | 14 and 27% / 6 and 13% | .01% / .04% | 100% |
| hub_gear, lamps | 1 to 2% / .5 to 1% | 59 to 67% / 22 to 30% | up to .2% / up to .6% | 100% |
| forces, what rests | .01% | .6% | .01% | .3% |
| forces, the crowd | 5% lamp, 45% sky | 93%, 100% | .04% | 100% |
| wheel, what rests | 20 and 9% / .5 and .7% | 1% / 2% | **20 and 9%** / .1% | not asked: the film has no sky, and only a sky's frame lists what moves |

The boxes miss nothing and say nothing: one mover as large as the scene (the water in `container_port`, a road in `hub_gear`) is enough for all to be marked. They would have to be of a mover's parts. So closing stays, and `wheel` needs the scene's word on what repeats.

**Closing only where differences of both signs lie near** (what passes leaves one place and arrives at another): holds as still, and saves one point of 28 in `container_port`, nothing in `forces`. Not worth its rule.

**Fresh places at 2 × 2** (`PLD_COARSE`): of the places asked, how many lie on one surface whose four places two pixels apart agree to .05, and how many of those are then wrong by over .05, by many rays:

| | hub_gear | before_play | container_port | reading_room |
|---|---:|---:|---:|---:|
| lamps answered by every second place | 68% | 61% | 16 and 41% | 22% |
| sky | 58% | 53% | 36% | |
| answered and wrong | under .02% | under .02% | under .04% | under .01% |

So `hub_gear`'s fresh light falls to about a half, not to a third: a quarter of its fresh places lie at an edge or on several surfaces.

**Keys at half size** (`PLD_KEY_BY=2`). A place is taken only where the key's four places about it agree to .05; the rest goes fresh in this trial, in a finished form the key would ask there more finely.

| | container_port: off | over .9 | over .34 | forces: off | over .9 | over .34 | after_rain 1900: off | over .9 | over .34 | uneven in the key |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| today | .038 | 1 | 76 | .049 | 2 | 273 | .045 | 0 | 0 | |
| A, whole keys | .034 | 0 | 62 | .046 | 6 | 281 | .039 | 0 | 3 | |
| A, half keys | .049 | 5 | 100 | .049 | 4 | 279 | .053 | 1 | 21 | 23%, 11%, 18% |

A half key asks about .4 of the places. **It swings a little more than today in two of three stretches**, and a stricter test (.03) didn't change that, so the cause is something else, probably the coarser grain. It is a second step, to be taken when that is found.

## 8. Form A, film by film

ms a frame at each film's clock. Counts over the whole films with the form that holds still (levels 16, 8, 4, closed, never by one key alone, with margin), lamps and sky apart. "Light" is lamps and sky without the sky's key views, on both sides. The parts in brackets: fresh places, keys, reading.

| light | today | A | with fresh at 2 × 2 and half keys | whole frame: today | A | with both |
|---|---:|---:|---:|---:|---:|---:|
| down_landscape | 6.1 | 1.9 to 2.0 (.3 1.1 .5) | 1.6 | 16.0 | 11.8 to 11.9 | 11.5 |
| lens_aperture | 6.6 | 1.6 to 1.8 (.3 .9 .4) | 1.3 to 1.4 | 13.8 | 8.8 to 9.0 | 8.5 to 8.6 |
| before_play | 15.2 | 5.3 to 6.1 (2.1 2.5 .7) | 3.5 to 3.9 | 25.7 | 15.8 to 16.6 | 14.0 to 14.4 |
| after_rain | 14.0 | 5.2 to 8.7 (1.9 2.4 .9) | 3.7 to 5.6 | 23.6 | 14.8 to 18.3 | 13.3 to 15.2 |
| saddle | 4.1 | 1.4 (.1 .7 .5) | 1.1 | 14.1 | 11.4 | 11.1 |
| hub_gear | 16.6 | 9.7 to 11.5 (4.7 3.9 1.1) | 6.0 to 6.8 | 31.8 | 24.9 to 26.7 | 21.2 to 22.0 |
| reading_room | 13.7 | 4.3 (1.0 2.3 1.0) | 3.2 | 23.8 | 14.4 | 13.3 |
| container_port | 8.9 | 3.1 to 3.8 (.9 1.5 .7) | 2.3 to 2.8 | 17.3 | 11.5 to 12.2 | 10.7 to 11.2 |
| **mean** | **10.7** | **4.1 to 4.9** (1.4 1.9 .7) | 2.8 to 3.3 | **20.8** | **14.2 to 15.1** | 12.9 to 13.4 |

The two ends are the sky's: at the lower one a fresh place costs it what it costs the lamps' new kernels in proportion, at the upper one it asks every touched tile whole. **Places lie in more tiles than their number says:** `container_port`'s first lamp asks 5% of the places and 32% of the tiles, half of these for four places or fewer. A first sum of mine took every fresh place as part of a full tile and came to 3.8.

| touched, % of places / % of tiles | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| any lamp | 6 / 9 | 4 / 7 | 42 / 49 | 19 / 38 | 12 / 12 | 61 / 74 | 35 / 44 | 19 / 29 |
| sky | 1 / 2 | 1 / 4 | 26 / 34 | 16 / 37 | 10 / 11 | 22 / 37 | | 6 / 16 |
| of it shown by no two keys | 0 | 0 | 19 | 9 | 10 | 16 and 12 | 21 | 2 |

So a tile with a few fresh places should ask for these alone and take the rest from the keys, which its images hold already. That is worth up to .9 ms on average and 3.5 in `after_rain`.

These are sums and not a film that was drawn. What is behind them:

- **Measured:** today; the counts; a fresh place of the lamps (3d-light's kernels: 1.14 and 1.46 times one in a whole view in full tiles, 1.7 and 2.8 with one place in eight; between them a tile with m fresh places is taken as 8.7 + 1.16 m); the reading: 1.44 ms pixel by pixel, 1.12 by whole tiles whose verdict is given beforehand, **.74 with 16 bytes a pixel**. An earlier sum of mine had .4 for it, which nothing reached.
- **Aimed at:** a fresh place of the sky at 1.5 in a full tile (today 2.9).
- **Assumed:** things that change shape and copies are found in the keys as rigid ones are (3d-light has that lookup; the trial asks them all fresh). A key has a frame's rays. With half keys, films without a count of their own have 20% uneven, and a finished form asks no more places fresh than with whole keys.
- **With today's kernels A gains nothing:** 10.7 ms of light, as today. Without the lookup of what changes shape about 2 ms more are asked. Both belong in its first version.
- **The worst stretch.** Counted in runs of 8 frames, one every 8 seconds of film, A's light at its worst is 1.1 to 1.4 times its mean (about 6.8 in `before_play`, 7 in `after_rain`, at the lower end). Today's whole frame, in runs every 40 frames, is at worst 1.1 to 1.7 times its mean, 2.5 in `lens_aperture`.

**Which films it serves.** Best where the camera goes and things rest or go slowly. `hub_gear` is the hard kind: teeth turning under large lamps; 28% of its lamps' places differ even between keys 4 frames apart.

## 9. What isn't light

9.6 ms of the 20.8. Same recordings as in section 1. The last column says what I found that shortens it; "none found" means that I saw no branch or page that names it, not that nobody works on it.

| ms a frame | down_landscape | lens_aperture | before_play | after_rain | saddle | hub_gear | reading_room | container_port | mean | promised |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| Shading | 1.1 | 1.5 | 2.0 | 1.4 | .9 | 3.1 | 1.9 | 1.4 | 1.66 | one view (− a quarter), lean kernel (− a third) |
| Blur: which tiles, how they move | .6 | .5 | 1.2 | .9 | .7 | 1.9 | 1.6 | .5 | 1.00 | one view, about half |
| Authors' materials: the material | 1.4 | .2 | .7 | 1.2 | 2.2 | 0 | .6 | 1.3 | .95 | **none found** |
| Authors' materials: the surface found again | 1.7 | .4 | .9 | 1.4 | .8 | 0 | .7 | 1.4 | .90 | found once, all of it |
| Blur: the lookup | .3 | .5 | .6 | .4 | .6 | **3.2** | .8 | .4 | .86 | **none found for hub_gear** |
| 2D that changes | 0 | .2 | 0 | 0 | 2.3 | 3.4 | 0 | 0 | .74 | layers kept |
| Normals and places from the ids | 1.2 | .4 | .7 | .8 | .4 | .9 | .7 | .5 | .69 | lean kernel, down to about .2 |
| Triangles to ids and depth | 1.3 | .3 | .6 | .5 | .5 | .7 | .8 | .5 | .65 | one view (− a third) |
| Structure for rays: the scene's | .5 | .3 | 1.1 | .9 | .5 | .6 | .3 | .6 | .61 | **none found** |
| Under the first surface, and what fades in | .4 | .5 | .3 | .6 | .2 | .3 | .5 | .2 | .36 | one view, most of it |
| Authors' effects | .3 | 0 | .4 | .2 | .2 | 0 | 1.2 | .3 | .30 | **none found** |
| Glass over the shutter | 0 | 1.7 | 0 | .3 | 0 | 0 | .2 | 0 | .29 | layers |
| Structures of shapes that change | .7 | 0 | .5 | 0 | 0 | .3 | .3 | .1 | .24 | A in part: only where fresh tiles ask |
| Output, formulas, copies, rest | .2 | .4 | .2 | .4 | .4 | .4 | .4 | .4 | .35 | |

- **`hub_gear`'s blur is alone in its kind:** 3.2 ms of lookup and 1.2 of search against .2 to .4 elsewhere, in all of its frames. `saddle` also has eight overlays and pays .3, so the 2D isn't the reason. Many motions in a tile (teeth that turn) are likelier; not looked into.
- With every promise in the last column kept, about 6 ms remain.

## 10. What I recommend

**The aim, 3.3 ms under one sun and 5.0 under three large lamps, isn't reached by any form measured or bounded here.** With A complete, half keys, one view, a surface found once and the lean kernels, the eight films come to 9 to 10 ms a frame on average (light 2.8 to 3.3, the sky's views .5, all else about 6): 389 s become 170 to 190. Even with light for nothing the rest is over the budget. No picture is given up for that: A's error is today's or smaller, and today's fold and edges stay.

1. **Build A**, whole keys, with the lookup of what changes shape and the list kernels in its first version. 20.8 → 14.2 to 15.1 ms. Serves all films with lamps or a sky, `hub_gear`'s kind least.
2. **One view and a surface found once**, which go on already. They take about 2.5 ms of what isn't light, on average.
3. **The lean kernels** for triangles, normals and shading: about 1 ms.
4. **Fresh places at 2 × 2** after that: .4 to .7 ms on average, 2 to 3 in `hub_gear`. Its test is right in all but one place in 2,500.
5. **Half keys** when it is known why they swing more: .9 to 1.0 ms.
6. **To be studied, since nothing promises to shorten them:** the material itself (.95), the scene's structure for rays (.61), `hub_gear`'s blur (4.4 in that film), authors' effects (1.2 in `reading_room`).

**Not answered:** 4K; one dense shape that changes, whose structure for rays would be needed at keys alone; how many more keys a grid costs that starts anew with each animation; the scene's word on what repeats (without it `wheel`'s kind of film swings badly, so A must not be the default for such scenes); and form A has never been timed as a whole in its final shape.

**Where things are.** The trial: `pld-lit-kept` (`cpp/render/sky/tests/kept_main.cpp`, its switches are explained at its top; `shaders/sky/study_*.slang`) on `scratch/lit-films`. It is a trial and not code to land: the finding by pixel and the verdict in the frame are what the finished form has to do otherwise (section 6).
