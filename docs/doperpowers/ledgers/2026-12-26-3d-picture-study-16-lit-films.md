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
