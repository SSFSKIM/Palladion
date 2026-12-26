# Does anybody see the difference, in motion?

The owner's floor for the picture (2026-12-24): *at normal size and in motion, nobody notices a difference from the exact
picture* ([the 3D picture's design](../../docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md), section 1). [`stretch.py`](stretch.py) asks
that of a tree: it draws a stretch of neighbouring frames as a finished video has them, blur and light and all, and holds them against
the exact renderer's pictures of the same frames.

**On the fiftieth's lit 3D everything but the edges and polished metal is within the floor.** Paused frames, sharp, 480 by 270, against the exact ones. The floor's first value is 9.75:

| Paused frames | Whole picture | Worst place | Places under 9.75, of 18 | Its edges alone | All but the edges |
|---|---:|---:|---:|---:|---:|
| `diorama`, 4 | **9.61** | **9.12** | 6 | 9.61 | 9.99 |
| `hub_gear`, 1 | **9.62** | **9.38** | 13 | 9.62 | 10.00 |
| `gearbox`, 4 | **9.56** | **9.15** | 11 | 9.55 | 9.86 |
| `classroom`, 4 | **8.47** | **6.77** | 18 | 8.49 | 9.88 |

Means of the frames, and the worst place of any, on the fiftieth as it closed for new work (4b3ac101a7), `hub_gear` on 383ae9ed84 from just before. On trial heads before it, with other lamps, all but the edges stood at 9.02 and then 9.73 in `gearbox`, and at 8.74 and 9.13 in `classroom`.
In `classroom` seven pixels of ten lie at an edge, so what is wrong on the chairs' tubes counts as edges.

**In motion the same faults are seen sooner.** The same tree, eight frames at 60 a second with blur as a finished video has it:

| Frames 300 to 307 | Whole picture | Worst place | the same frames paused | What flickers or crawls, by itself | a perfect picture of 8 bits |
|---|---:|---:|---:|---:|---:|
| `gearbox` | 9.27 | **8.71** | 9.54, 9.19 | 9.60, 8.81 | 9.97 |
| `classroom` | 7.62 | **5.50** | 8.52, 7.19 | 8.46, 7.14 | 9.99 |

- **Moving adds no error of its own:** in codes both are as far off as the paused frames (C9 has measured it). But a steady error scores lower in motion than paused, 8.70 against 9.19 on `gearbox`: one looks at it longer.
  So the table of paused frames is too friendly where it is bad.
- **What is left is where the paused frames have it:** the chairs' tubes and trays, the wheels behind the glass and the spare gear.
- **Matte surfaces are clean in both,** all but the edges at 9.79 and 9.82, and no place's brightness steps.
- **On a trial head before it** (dfcfb2201, other lamps, the light's earlier definition, 24 frames) `gearbox` stood at 7.33 and `classroom` at 5.18, with a flicker of 5.23 at thin bright edges in the dark, where a line narrower than a pixel is seen by four places in it.
- **At 1080p `classroom` was no nearer there.** 480 by 270 pixels of its frame 300 drawn at 1920 by 1080, paused, stood at 7.96, their worst place, the legs of the chairs, at 5.46.

[Record](stretch/moving.json).

## The worst places, and who cures them

![Exact, the engine, and their difference four times as large: a chair of classroom 199, the lake of diorama 300, the spare gear of gearbox 223](stretch/lit-stills.png)

| Score | Where | What one sees | Cause | Cured by |
|---:|---|---|---|---|
| 6.8 to 7.4 | `classroom`, the chairs in front | tubes without their dark rims and stripes, and the metal trays under the desks one flat grey where the exact picture has a dark band across them | polished metal knows how much of the sky is hidden round about, and not whether the mirrored direction is open | 3d-light, rays along the mirrored direction |
| 9.1 | `diorama`, the lake under its shore (279, 135) | the water in the shade is too red, by 21 codes on average along the far shore, and in blocks along the near one | the same, on water | the same rays |
| 9.1 to 9.3 | `diorama`, the waterfall (201, 45) | threads thinner than a pixel come out as dots | four places in a pixel | study 4 |
| 9.4 | `hub_gear`, the spokes | about a pixel wide, they come out dotted | four places in a pixel | study 4 |
| 9.15 to 9.3 | `gearbox`, the spare gear and the wheels behind the glass | the gaps between the teeth lit where they are dark | the same as the chairs | the same rays |

The causes are read from the difference picture and from what 3d-light and C9 know of the code. Every tile's score: [`lit-stills.json`](stretch/lit-stills.json).

**What metal mirrors of its neighbours is the largest thing still missing.** The table above asks for metal that mirrors the sky alone, as the engine draws it today. Against exact pictures whose metal mirrors all that stands round it (frame 300, paused):

| Metal mirrors | `gearbox`: whole, worst place | `classroom`: whole, worst place |
|---|---:|---:|
| only the sky, the engine | 8.50, **6.74** | 8.07, **6.32** |
| only the sky, exact | 8.54, **6.65** | 8.18, **6.32** |
| one neighbour, and the sky in that | 9.67, **8.84** | 9.79, **9.54** |
| two neighbours in a row | 9.91, **9.68** | 9.97, **9.87** |

One neighbour isn't enough for the floor: brass that faces brass, between the teeth of a gear, shows the second. [Record](stretch/mirror.json).

**Edges by themselves are at the limit, not over it.** With exact light and nothing else wrong, four places in a pixel leave the worst place of a paused frame at 9.66 to 9.70 (480 by 270; `classroom`, `diorama`, `gearbox`) and 9.75 (`kirchhoff`,
1920 by 1080); eight places leave 9.80 to 9.89. Bright lines a pixel wide on black are harder: `hub_gear` at 480 by 270, where nothing but edges is wrong, stands at 9.38. At 1080p its spokes are four times as wide. The bright slivers that jump on `gearbox`'s rims while it turns are the hardest case known: 9.65 to 9.87, sharp, at 1080p.
"Its edges alone" in the first table is lower, because metal that is too light is brightest there.

## What the finished file takes away

**In every one of thirteen new authors' shots the finished 1080p video is over the floor somewhere, by itself, and in most of them only because a video keeps colour at half the picture's size.** The pictures that the forty-ninth draws, and the
same frames out of its finished files. How much is lost hangs on how the player spreads the half-size colour over the picture again, linearly as most do, or by a curve:

| Twelve frames of | Colour spread linearly: whole | **worst place** | of that, half-size colour alone | By a curve: whole | worst place | half-size colour alone |
|---|---:|---:|---:|---:|---:|---:|
| `accumulation` | 9.91 | **9.17** | 9.40 | 9.91 | 9.45 | 9.43 |
| `fourier` | 9.87 | **9.33** | 9.58 | 9.94 | 9.40 | 9.71 |
| `vector_spaces` | 9.92 | **9.61** | 9.64 | 9.93 | 9.68 | 9.70 |
| `ivt` | 9.88 | **9.41** | 9.51 | 9.94 | 9.70 | 9.81 |
| `orbits` | 9.79 | **8.82** | 8.92 | 9.84 | 8.92 | 9.05 |
| `kirchhoff` | 9.83 | **9.01** | 9.21 | 9.90 | 9.46 | 9.56 |
| `forces` | 9.86 | **9.53** | 9.57 | 9.87 | 9.64 | 9.69 |
| `rotation` | 9.92 | **9.67** | 9.87 | 9.91 | 9.68 | 9.90 |
| `saddle` | 9.64 | **9.36** | 9.80 | 9.64 | 9.37 | 9.85 |
| `hub_gear` | 9.89 | **9.48** | 9.59 | 9.90 | 9.70 | 9.77 |
| `reading_room` | 9.79 | **8.62** | 9.01 | 9.82 | 8.86 | 9.31 |
| `container_port` | 9.79 | **9.11** | 9.17 | 9.85 | 9.33 | 9.33 |
| `cats` | 9.81 | **9.21** | 9.30 | 9.81 | 9.30 | 9.41 |

- **Thin coloured things go pale:** orange letters on dark blue, a line of lights two pixels high. A dark hairline between two blues turns blue. It is what every ordinary video does (4:2:0), and a file that kept the colour whole would play in few places.
- **The encoder itself adds little,** 0.04 to 0.25 at the worst place, but for `reading_room` (0.4) and `saddle` (0.4). `saddle`'s is no loss: its ground is made of thousands of facets of one colour each, and the encoder smooths them.
- **Our files say that the colour lies in the middle of its four pixels, and a player that doesn't read that takes it to lie on the left,** as in files that say nothing. Then the worst place of `accumulation` falls from 9.17 to 8.49,
  of `orbits` from 8.82 to 8.57 and of `kirchhoff` from 9.01 to 8.85.

So the renderer's own error and the file's have to be told apart, and a scene is judged by its drawn pictures. [Record](stretch/files.json).

**Since the fiftieth the colour is [sharpened before it is halved](https://github.com/SSFSKIM/Palladion/pull/963), and the worst places are nearer by 0.1 to 0.5 where thin coloured things made them; not one shot is within the floor by it.** The pictures drawn are the fiftieth's own:

| Twelve frames of | the forty-ninth's file: worst place | **the fiftieth's** | of that, half-size colour alone |
|---|---:|---:|---:|
| `accumulation` | 9.17 | **9.43** | 9.40 |
| `fourier` | 9.33 | **9.46** | 9.58 |
| `vector_spaces` | 9.61 | **9.65** | 9.64 |
| `ivt` | 9.41 | **9.57** | 9.51 |
| `orbits` | 8.82 | **8.92** | 8.92 |
| `kirchhoff` | 9.01 | **9.48** | 9.21 |
| `forces` | 9.53 | **9.60** | 9.62 |
| `rotation` | 9.67 | **9.69** | 9.87 |
| `saddle` | 9.36 | **9.33** | 9.80 |
| `hub_gear` | 9.48 | **9.71** | 9.60 |
| `reading_room` | 8.62 | **8.94** | 9.13 |
| `container_port` | 9.11 | **9.34** | 9.10 |
| `cats` | 9.21 | **9.30** | 9.29 |

**A 4K file is within the floor of 9.75 on an ordinary 1080p screen, where no 1080p file is.** At 4K the colour has the size of a 1080p picture. It takes 2.2 to 3.1 times as long to make and 2.1 to 2.4 times the bytes:

| The same moments | 1080p file, 1080p screen | **4K file, 1080p screen** | 4K file, 4K screen of the same size |
|---|---:|---:|---:|
| `reading_room` | 8.94 | **9.81** | 9.50 |
| `orbits` | 8.92 | **9.83** | 9.82 |
| `kirchhoff` | 9.48 | **9.84** | 9.89 |

[Record](stretch/files-50.json). From the fifty-first on the colour lies on the left ([#1013](https://github.com/SSFSKIM/Palladion/pull/1013)), so that a player that doesn't read the mark shows it right too: on the same twelve frames `accumulation` then stands at 9.42 in both kinds of player, for 9.43 and 8.86,
`orbits` at 8.92, for 8.92 and 8.59, and `kirchhoff` at 9.41, for 9.51 and 9.17.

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

| Just seen | Codes, RMS | in the dark | in the finished file | Difference, worst hundredth | Its change from frame to frame |
|---|---:|---:|---:|---:|---:|
| Brightness that jumps once | 0.89 | 1.15 | 0.60 | 0.5 | 0.5 |
| Brightness that flickers from frame to frame | 1.14 | 1.52 | 0.81 | 0.4 | 0.9 |
| Blotches that stand on the screen | 1.23 | **0.34** | 1.33 | 1.1 | 0.1 |
| Blotches that lie on the surface | 1.28 | **0.39** | 1.19 | 1.2 | 0.3 |
| Grain that stands on the screen | 1.34 | 1.34 | 1.73 | 1.2 | 0.1 |
| Grain that lies on the surface | 1.34 | 1.45 | 1.50 | 1.2 | 1.7 |
| Blotches, new ones in every frame | 1.75 | 0.58 | 1.55 | 1.7 | 2.3 |
| Grain, new in every frame | 1.94 | 2.03 | 1.75 | 1.7 | 2.5 |
| Edges from four places in a pixel | 2.20 | 1.20 | 2.05 | 4.3 | 6.1 |
| A shade that is off, on part of the surface | 2.44 | 0.86 | 2.06 | 1.3 | 1.3 |

[`stretch_errors.py`](stretch_errors.py) makes them: a wide picture with soft shades and hard edges goes by at two pixels a frame, 60 frames a second, and each error is made
larger until it is seen, by the eye at rest or going along, whichever sees it sooner. *In the dark* the same picture lies between 4 and 30 codes and the room is dark, as somebody
watches a film of a night scene (`--night`). *In the finished file* both go through the encoder of a finished video first (`--encoded`); as the forty-ninth sets it; the picture without any error then stands at 9.79.

- **In a dark picture blotches are seen at a third of a code.** That is below one step of an 8-bit picture. So a dark room's light has to be right to about a quarter of what a bright one allows.
- **The encoder alone brings this picture to 9.79, and the floor is 9.75.** With the settings before the forty-ninth it was 9.77. So a finished video has little left for anything else ([real shots](#what-the-finished-file-takes-away)). It hides none of the kinds,
  and noise that is new in every frame, just seen, more than doubles the file.
- **What changes all over the picture at once is dearest:** a step in exposure or fill, or light taken from another view, is seen at half a unit.
- **Noise that is new in every frame may be half as large again** as noise that stands still or lies on the surface, since the eye averages it.
- **Edges cost little, but lines thinner than a pixel cost much:** four places in a pixel are off by twice the "2" and just seen. By [`stretch_contrast.py`](stretch_contrast.py), which draws edges and lines of
  known contrast, a line a pixel wide is at the floor at a contrast of 24 (OKLab lightness times 100), one of a third of a pixel at about 16, for whole pieces of it are missed. The darker the place, the less the same contrast shows.
- **The change from frame to frame, taken at a pixel, misleads by itself.** Grain that travels with a surface changes at every pixel, and grain that stands on the
  screen while the surface passes under it changes at none. Both are seen alike.

The per-pixel numbers stand beside the viewer's all the same: flat places and edges apart they say where an error comes from.

## How to take one

    tools/env python3 perf/c11/stretch.py draw TREE gearbox 300 24 --size 480x270 --out DIR    # on a host with a GPU, where TREE's release build is
    uv run perf/c11/stretch.py judge ~/.local/share/palladion-exact/stretch/gearbox DIR --partly    # anywhere: two minutes for eight frames on eight threads

It says the table's row and writes `judged.json` and for each form a film: the exact stretch and the engine's
above, their difference and its change below, sixteen times as large, looped at full speed and at a quarter of it. `--form NAME="FLAGS"` judges another way of drawing beside or instead of the delivered one, such as
`--form eight="--shutter-steps 8"`. `compare` does the same with two folders of pictures that somebody else drew.

An exact stretch is good for a tree while the scene is the same, so the command compares what `pld-ir evaluate` says of both packages and names what differs. A new definition of light needs new exact pictures.

## Limits

- The viewer is a model. It was fitted to other people's videos, mostly of compression, noise, blur and flicker, and to none with a renderer's sampling errors at edges.
- One screen and one distance: 200 cd/m², a contrast of 1000, an office's light. 4K at twice the picture's height is easier, since a pixel is half as large to the eye; at once its height
  (65 inches from 0.8 m) a pixel is as large as here. The paused frames have a score of their own.
- Two stretches at 480 by 270, 24 frames each. Fine shadows and thin wires are coarser there than in a 1080p video of the same scene.
