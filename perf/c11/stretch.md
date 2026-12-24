# Does anybody see the difference, in motion?

The owner's floor for the picture (2026-12-24): *at normal size and in motion, nobody notices a difference from the exact
picture* ([the 3D picture's design](../../docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md), section 1). [`stretch.py`](stretch.py) asks
that of a tree: it draws a stretch of neighbouring frames as a finished video has them, blur and light and all, and holds them against
the exact renderer's pictures of the same frames.

**No tree has been judged yet:** the exact renderer is still drawing the two stretches, `gearbox` and `classroom`, frames 300 to 323.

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
- One screen and one distance. A larger one, or a pause on a still, shows more.
- Two stretches of 24 frames at 480 by 270. Fine shadows and thin wires are coarser there than in a 1080p video of the same scene.
- What the video's encoder adds is not in it: at 1080p the finished files are 55 to 60 dB from the drawn pictures ([unseen shots](unseen-1-48.md)).
