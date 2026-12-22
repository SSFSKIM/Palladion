# Motion blur from few views

**Question (2026-12-22):** the engine blurs by averaging eight sharp instants, which read as eight ghosts. How few 3D
views, each blurred along its own motion, look like a long exposure?

**Answer: two, with the lookup below and a second layer, over a shutter open for half a frame.** Everything here is the
CPU's work: pictures, errors and read counts. No GPU time has been measured with it.

## The lookup

A pixel's light at an instant of the shutter is that of the surface which is there then. Each view stores, per pixel, its
nearest surface's motion `v` over the view's part of the shutter, and its nearness (1 / distance). At `f` parts past the
view's instant, the surface at `x` is the pixel `q` with `q + f v(q) = x`, the nearest such one first.

- **Views** lie in the middle of equal parts of the shutter. Their motion comes from the scene's own matrices at the ends
  of each part: K views need K + 1 instants.
- **Motions to try:** each 16-px tile lists up to 8 motions, at least 2 px apart, of the tiles that can reach it. A search
  starts from each, and from what it found at the sub-instant before, and repeats `q = x - f v(q)` until it holds still.
- **Sub-instants:** one every 2.5 px of the tile's longest motion, at least 4, evenly spaced. A tile with less than 1 px of
  motion copies its pixel; one that lists a single motion needs no search.
- **Hidden in this view:** ask the others, nearest in time first. Hidden in all: the second layer, if what lies beside the
  hiding object is farther away than it; else the light beside it.
- **The second layer** is view 0's opaque surfaces drawn again, each pixel without the object nearest there.
- **Transparent surfaces** are a layer of their own with their own motion, put over the solid one at each sub-instant.
- **An overlay** goes over the light at each sub-instant, so the root spec's "Correlated resolve across the shutter" holds
  as written.

## Error

RMS in 8-bit codes over the pixels in motion, against 128 instants. 1080p, half-frame shutter, `2.5,8,2,0,4,0`. `+`: with
the second layer.

| frame (longest motion) | 8 steps | 16 steps | game filter, K=2 | K=1 | K=2 | **K=2+** | K=3 | K=4 |
|---|---|---|---|---|---|---|---|---|
| flight 14, cube (69 px) | 4.57 | 1.98 | 8.33 | 0.90 | 0.76 | **0.77** | 0.78 | 0.94 |
| flight 18, cube over boxes (53) | 3.38 | 1.42 | 6.48 | 5.67 | 3.85 | **1.31** | 3.28 | 1.93 |
| flight 22, the same, slower (21) | 2.47 | 0.86 | 6.20 | 3.66 | 1.63 | **1.65** | 1.22 | 1.32 |
| flight 44, tumbling (87) | 3.67 | 1.52 | 7.64 | 3.55 | 1.94 | **1.94** | 1.36 | 1.17 |
| flight 50, tumbling (41) | 3.85 | 1.45 | 8.36 | 11.87 | 3.81 | **3.81** | 2.27 | 2.23 |
| flight 74, glass (83) | 2.46 | 1.07 | 8.01 | 0.36 | 0.36 | **0.36** | 0.39 | 0.31 |
| flight 104, thin legs over glass (81) | 2.95 | 1.32 | 9.72 | 3.23 | 1.20 | **1.05** | 0.99 | 0.75 |
| flight 106, thin legs (79) | 4.66 | 1.83 | 10.16 | 3.98 | 1.15 | **1.15** | 0.96 | 0.94 |
| flight 110, the same, slower (42) | 2.96 | 0.97 | 6.70 | 8.87 | 1.89 | **1.81** | 1.13 | 1.07 |
| Classroom, 13 frames (2–136) | 0.46–1.14 | 0.22–0.43 | 1.49–3.21 | 1.45–2.98 | 0.98–1.84 | **0.98–1.84** | 0.92–1.22 | 0.79–1.05 |

- **Classroom's rows measure edge smoothing more than blur.** Eight steps have 32 samples a pixel, two views 8. At 2 px of
  motion two views equal two plain steps. At 4K two views are below eight steps on frames 90 and 110 and above on 38.
- **One view is not enough:** what turns, and what is hidden, has no other view to ask.
- **The game filter** (McGuire 2012, Guertin 2014) shows plateaus at the blur's ends and grain, at every K.
- **What is left at K=2+:** a face that turns out of sight between the views (flight 50) has a slightly ragged edge, and
  there are faint one-pixel dashes behind the thin legs.

FULL_SHUTTER

## Reads

Per pixel at 3840x2160, K=2 without the second layer, `5,8,4,0,4,0` (5 px apart). Kinds are shares of the picture.

| | copied | one motion | searched | motion reads | colour reads |
|---|---|---|---|---|---|
| Classroom 38 | 20.3% | 72.9% | 6.9% | 2.5 | 5.9 |
| Classroom 90 | 0.9% | 87.8% | 11.3% | 4.9 | 9.7 |
| Classroom 110 | 0.3% | 93.1% | 6.5% | 7.5 | 9.9 |
| flight 104 | 95.1% | 0.5% | 4.3% | 6.4 | 4.0 |

The tile lists take one more pass over each view's motion, not counted. A view stores 8 bytes a pixel and layer beside its
colour (motion as two half floats, nearness as a float) until the frame is composited.

## A label that travels with an object

An opaque label pinned to the fast cube's outline (`LABEL=6`), error over the pixels it touches:

| | flight 14 | 18 | 22 |
|---|---|---|---|
| truth, the overlay linked per pixel and not per 3D sample | 0.03 | 0.06 | 0.02 |
| 8 plain steps | 4.85 | 4.68 | 2.66 |
| K=2, the label at every sub-instant | 1.08 | 1.71 | 1.63 |
| K=2, the label at 8 instants | 5.17 | 5.05 | 3.64 |
| each view blurred first, then the label at 32 instants over it | 1.56 | 2.60 | 0.49 |

The link to each 3D sample inside a pixel is lost where the lookup runs, and is worth nothing there. The label needs as
many states as the light has sub-instants, or it shows its own ghosts.

## Tried and dropped

- **Views at the shutter's two ends** (the last setting, `1`), to show what an object uncovers: streaks behind the thin
  legs and dirt on the tumbling cube. The second layer does it better.
- **Sub-instants jittered from pixel to pixel:** grain, and a larger error at every setting.
- **The second layer for every hidden place:** a turning object's new face got the background.
- **Fewer motions a tile:** two do as well as four, except on what tumbles (flight 50, 1 px apart: 6.89 with two, 5.07 with
  four, 3.58 with eight).

## Is the rasterizer the engine's?

Its one-instant frames against the engine's own (`master-1080p`, schema 37, an L4): flight 14, 50, 74 and 104 differ by
more than one code in at most 0.056% of the pixels, Classroom 80 in 0.013%, with an RMS of 0.16 to 0.37 codes.

## Run it

```
python perf/tools/motionblur/scenes.py flight flight.wire && pld-ir build flight.wire -o flight.pldn
cmake --build --preset release --target pld-motion-blur
pld-motion-blur flight.pldn 1920 1080 16 2.5,8,2,0,4,0 0.5 OUT- 14 18 50 104
python perf/tools/motionblur/crops.py sheet.png OUT-18- 680 420 300 260 3 2 truth steps8 trace2 trace2+
```

The settings are: px between sub-instants, motions a tile, px between two motions, jitter, fewest sub-instants, views at
the ends. Then the shutter, 0.5 or 1 frame. `LABEL=<draw>` scores the label, `CLIP=1` draws only what a clip shows. `flight`
is 120 frames, a second each of a cube, a tumbling cube, glass, and a table; `classroom` is the shipped scene with a
4-second move.
