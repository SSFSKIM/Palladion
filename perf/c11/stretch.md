# Does anybody see the difference, in motion?

The owner's floor for the picture (2026-12-24): *at normal size and in motion, nobody notices a difference from the exact
picture* ([the 3D picture's design](../../docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md), section 1). [`stretch.py`](stretch.py) asks
that of a tree: it draws a stretch of neighbouring frames as a finished video has them, blur and light and all, and holds them against
the exact renderer's pictures of the same frames.

**The light that is being built for 3D is there in one of three scenes, and far off in two.** Twelve paused frames, sharp, 480 by 270, against the exact ones. The floor's first value is 9.75:

| Four frames of each | Whole picture | Worst place | Places under 9.75 | Its edges alone | All but the edges |
|---|---:|---:|---:|---:|---:|
| `diorama` | 9.77 to 9.79 | 9.47 to 9.58 | 6 or 7 of 18 | 9.76 to 9.78 | 9.92 to 9.95 |
| `gearbox` | 8.38 to 8.40 | 6.09 to 6.45 | 12 of 18 | 8.46 to 8.49 | 8.98 to 9.04 |
| `classroom` | 7.99 to 8.09 | 5.83 to 6.85 | all 18 | 8.46 to 8.53 | 8.62 to 8.81 |

The branch `c5/surface-light` at 70b9ef0e7, not on `main` yet: what `main` draws has no shadow from the sky at all. The moving stretches with blur follow when the exact renderer has drawn them.

## The worst places, and who cures them

![Exact, the engine, and their difference eight times as large: classroom 300 above, gearbox 300 below](stretch/lit-stills.png)

| Score | Where, in frame 300 | What one sees | Cause | Cured by |
|---:|---|---|---|---|
| 6.3 | `gearbox`, the spare gear on the desk (357, 225) | brass without its dark sides, 17 to 21 codes too light | metal mirrors a sky that the gear itself hides | 3d-light, its sky branch |
| 6.7 to 6.8 | `classroom`, the chairs in front (357 and 435, 225) | tubes that shine in a dark room | the same: the room hides that sky | 3d-light, its sky branch |
| 6.8 to 7.1 | `classroom`, the blackboard and its wall (279 and 357, 135) | a grid of blotches, about 5 codes, on a surface of 5 to 25 | the sky's light is found for coarse blocks | 3d-light |
| 7.7 | `gearbox`, the wheels behind the glass (201 and 279, 135) | bright and flat, no wheel darkens the next | the same as the spare gear, and polished rings mirror nothing near them | 3d-light: the sky branch, then reflections by ray |
| 7.8 | `gearbox`, the foot and its shadow (279, 225) | the shadow too light, 9 to 11 codes | part the same; the rest is open | 3d-light |
| 9.6 | `diorama`, six places | nothing at normal size; edges when enlarged | four places in a pixel | study 4, for the places that need it |

The causes are read from the difference picture and from what 3d-light knows of that commit; the last two of the first five are my reading. Every tile's score: [`lit-stills.json`](stretch/lit-stills.json).

**Edges by themselves are at the limit, not over it.** With exact light and nothing else wrong, four places in a pixel leave the worst place of a paused frame at 9.66 to 9.70 (480 by 270; `classroom`, `diorama`, `gearbox`) and 9.75 (`kirchhoff`,
1920 by 1080); eight places leave 9.80 to 9.89. The bright slivers that jump on `gearbox`'s rims while it turns are the hardest case known: 9.65 to 9.87, sharp, at 1080p.
"Its edges alone" in the first table is lower because metal that is too light is brightest at its edges.

## The two numbers

**How much of a difference a viewer sees, for the whole picture and for its worst place.** The viewer is
[ColorVideoVDP](https://doi.org/10.1145/3658144) (Mantiuk and others, 2024), a model of what the eye resolves in space and time, fitted to people's judgements
of videos beside their originals. 10 is no difference. At 9 three of four people prefer the original, at 9.75 about 57 of 100, where 50 would by
guessing. It looks at a 24-inch 1080p screen from 0.6 m, twice the picture's height, and one pixel of the stretch is one pixel there.

The worst place is the lowest of the tiles of 90 by 90 pixels, each seen twice: with the eye at rest, and with the eye going along with what the
exact pictures show moving there.

## Why not a limit on the difference itself

The design's first value was "the worst hundredth of a frame's pixels under 2" (OKLab times 100). One number can't do it: **at the size where each is
just seen (9.75), kinds of error lie ten times apart.**

| Just seen | Codes, RMS | Difference, worst hundredth | Its change from frame to frame |
|---|---:|---:|---:|
| Brightness that jumps once | 0.89 | 0.5 | 0.5 |
| Brightness that flickers from frame to frame | 1.14 | 0.4 | 0.9 |
| Blotches that stand on the screen | 1.23 | 1.1 | 0.1 |
| Blotches that lie on the surface | 1.28 | 1.2 | 0.3 |
| Grain that stands on the screen | 1.34 | 1.2 | 0.1 |
| Grain that lies on the surface | 1.34 | 1.2 | 1.7 |
| Blotches, new ones in every frame | 1.75 | 1.7 | 2.3 |
| Grain, new in every frame | 1.94 | 1.7 | 2.5 |
| Edges from four places in a pixel | 2.20 | 4.3 | 6.1 |
| A shade that is off, on part of the surface | 2.44 | 1.3 | 1.3 |

[`stretch_errors.py`](stretch_errors.py) makes them: a wide picture with soft shades and hard edges goes by at two pixels a frame, 60 frames a second, and each error is made
larger until it is seen, by the eye at rest or going along, whichever sees it sooner.

- **What changes all over the picture at once is dearest:** a step in exposure or fill, or light taken from another view, is seen at half a unit.
- **Noise that is new in every frame may be half as large again** as noise that stands still or lies on the surface, since the eye averages it.
- **Edges cost little:** four places in a pixel are off by twice the "2" and just seen.
- **The change from frame to frame, taken at a pixel, misleads by itself.** Grain that travels with a surface changes at every pixel, and grain that stands on the
  screen while the surface passes under it changes at none. Both are seen alike.

The per-pixel numbers stand beside the viewer's all the same: flat places and edges apart they say where an error comes from.

## How to take one

    python3 perf/c11/stretch.py take HOST COMMIT ~/.local/share/palladion-exact/stretch/gearbox --out DIR

It builds the commit on the host, draws the frames, judges them there and fetches the result: `judged.json`, and for each form a film to look at, the exact stretch and the engine's
above, their difference and its change below, sixteen times as large, looped at full speed and at a quarter of it. `--form NAME="FLAGS"` judges another way of drawing beside or instead of the delivered one, such as
`--form eight="--shutter-steps 8"`. On a host with a queue of its own `--under` names the command that waits in it.

An exact stretch is good for a tree while the scene is the same, so the command compares what `pld-ir evaluate` says of both packages and names what differs. A new definition of light needs new exact pictures.

## Limits

- The viewer is a model. It was fitted to other people's videos, mostly of compression, noise, blur and flicker, and to none with a renderer's sampling errors at edges.
- One screen and one distance: 200 cd/m², a contrast of 1000, an office's light. 4K at twice the picture's height is easier, since a pixel is half as large to the eye; at once its height
  (65 inches from 0.8 m) a pixel is as large as here. The paused frames have a score of their own.
- Two stretches of 24 frames at 480 by 270. Fine shadows and thin wires are coarser there than in a 1080p video of the same scene.
- What the video's encoder adds is not in it: at 1080p the finished files of flat shots are 54 to 56 dB from the exact picture ([unseen shots](unseen-1.md)).
