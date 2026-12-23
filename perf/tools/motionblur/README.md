# Motion blur from few views

**Question (2026-12-22):** the engine blurs by averaging eight sharp instants, which read as eight ghosts. How few 3D
views, each blurred along its own motion, look like a long exposure?

**Answer: two, with the lookup below and a second layer.** Fast things leave one smooth sweep instead of eight bands. Edges
that move by only a pixel or two step slightly more than with eight steps, unless each view has 8 samples a pixel.
Everything here is the CPU's work: pictures, errors and read counts, with the shutter open for half a frame unless said
otherwise.

## The lookup

A pixel's light at an instant of the shutter is that of the surface which is there then. Each view stores, per pixel, its
nearest surface's motion `v` over the view's part of the shutter, and its nearness (1 / distance). At `f` parts past the
view's instant, the surface at `x` is the pixel `q` with `q + f v(q) = x`, the nearest such one first.

- **Views** lie in the middle of equal parts of the shutter. Their motion comes from the scene's own matrices at the ends
  of each part: K views need K + 1 instants.
- **A margin** round each view, for what comes in from outside the picture: 48 px at 1080p here. A view needs half the
  longest motion over its part of the shutter.
- **Still tiles** (16 px; under 0.02 px of motion in every view) are view 0's pixels, so a held shot does not change when
  something else starts to move.
- **Motions to try:** each other tile lists up to 8, at least 2 px apart, of the tiles that can reach it. A search starts
  from each, and from what it found at the sub-instant before, and repeats `q = x - f v(q)` until it holds still.
- **No search** where a tile lists one motion and every tile its reads can land in holds only that motion.
- **Sub-instants:** one every 2.5 px of the tile's longest motion, at least 4 a view, evenly spaced.
- **Hidden in this view:** ask the others, nearest in time first. Hidden in all: the second layer, if what lies beside the
  hiding object is farther away than it; else the light beside it.
- **The second layer** is view 0's opaque surfaces drawn again, each pixel without the object nearest there.
- **Transparent surfaces** are a layer of their own with their own motion, put over the solid one at each sub-instant.
- **An overlay** goes over the light at each sub-instant, so it stays matched to the light across the shutter.

## Error

RMS in 8-bit codes against 128 instants whose samples together fill each pixel, over the pixels that differ from one
instant's picture. 1080p, `2.5,8,2,0,4,0`. `+`: with the second layer.

| frame (longest motion) | 8 steps | 32 steps | game filter, K=2 | K=1+ | K=2 | **K=2+** | K=3 | K=4 |
|---|---|---|---|---|---|---|---|---|
| flight 14, cube (69 px) | 5.78 | 4.06 | 8.59 | 4.12 | 4.08 | **4.08** | 4.08 | 4.11 |
| flight 18, cube over boxes (53) | 5.69 | 4.89 | 7.44 | 5.13 | 5.90 | **4.97** | 5.64 | 5.15 |
| flight 22, the same, slower (21) | 6.64 | 6.37 | 7.92 | 6.59 | 6.49 | **6.49** | 6.43 | 6.44 |
| flight 44, tumbling (88) | 5.54 | 4.51 | 8.03 | 5.05 | 4.80 | **4.80** | 4.65 | 4.60 |
| flight 50, tumbling (41) | 6.44 | 5.66 | 8.85 | 11.23 | 6.44 | **6.44** | 5.93 | 5.91 |
| flight 74, glass (83) | 4.54 | 3.96 | 8.30 | 3.96 | 3.96 | **3.96** | 3.96 | 3.96 |
| flight 104, thin legs over glass (81) | 3.80 | 2.56 | 9.71 | 3.12 | 2.76 | **2.70** | 2.68 | 2.61 |
| flight 106, thin legs (79) | 5.14 | 2.60 | 10.06 | 2.96 | 2.77 | **2.77** | 2.67 | 2.67 |
| flight 110, the same, slower (42) | 4.22 | 3.21 | 7.02 | 4.08 | 3.66 | **3.61** | 3.37 | 3.35 |
| Classroom, 13 frames (3–151) | 0.69–2.04 | 0.27–1.99 | 1.49–3.30 | 1.47–2.99 | 1.00–2.45 | **1.01–2.45** | 0.94–2.20 | 0.82–2.15 |

**Every frame of both shots** (`CLIP=1`), which is the check to keep: frames picked by hand hid three defects that this
found or would have found (a tile that skipped its search, things that enter the picture, slow motion).

| | 8 steps, mean | K=2+, mean | K=2+ worse in | K=2+, 8 samples a view |
|---|---|---|---|---|
| flight, 120 frames | 7.25 | 6.99 | 25 frames, by at most 1.3 | 2.98, never worse |
| Classroom, 120 frames | 1.73 | 2.09 | 90 frames, mostly by 0.05 to 0.7; 114–119 by 1.8 to 2.9 | on 25–119, 1.27 against 1.18 with eight steps; 115–119 by 1.7 to 2.3 |

- **What is left is edge smoothing.** Eight steps have 32 samples a pixel, two views 8, and where nothing moves both have
  the same four. That floor is why no arm goes below 4 on the cube. Reading between pixels also softens an edge that
  moves by about a pixel, by up to some 12 codes; reading the nearest pixel hides motion of under half a pixel instead.
- **One view is not enough** for what turns (flight 50).
- **The game filter** (McGuire 2012, Guertin 2014) shows plateaus at the blur's ends and grain, at every K.
- **To be seen at K=2+ if one looks for it:** faint one-pixel dashes in glass behind thin legs.

**A shutter open for the whole frame,** each arm against its own truth, on the same frames: flight 3.77–6.25 with eight
steps, 2.55–6.48 with K=2+, which is worse only on the tumbling cube in frame 50 (6.48 against 5.25). Classroom 0.75–1.56
and 0.76–2.07.

## Reads

Per pixel at 3840x2160, K=2 without the second layer, `5,8,4,0,4,0` (5 px apart). Kinds are shares of the picture.

| | still | one motion | searched | motion reads | colour reads |
|---|---|---|---|---|---|
| Classroom 38 | 0.9% | 91.9% | 7.2% | 2.9 | 7.9 |
| Classroom 90 | 0.0% | 88.0% | 12.0% | 5.0 | 9.9 |
| Classroom 110 | 0.0% | 93.4% | 6.6% | 7.2 | 10.0 |
| flight 104 | 94.5% | 1.1% | 4.5% | 6.7 | 3.1 |

The tile lists take one more pass over each view's motion, not counted. A view keeps 8 bytes a pixel and layer beside its
colour (motion as two half floats, nearness as a float) until the frame is composited.

## A label that travels with an object

An opaque label pinned to the fast cube's outline (`LABEL=6`), error over the pixels it touches, against 128 instants with
a step's own samples:

| | flight 14 | 18 | 22 |
|---|---|---|---|
| truth, the overlay matched per pixel and not per 3D sample | 0.03 | 0.06 | 0.02 |
| 8 plain steps | 4.85 | 4.68 | 2.66 |
| K=2, the label at every sub-instant | 1.08 | 1.71 | 1.64 |
| K=2, the label at 8 instants | 5.17 | 5.05 | 3.71 |
| each view blurred first, then the label at 32 instants over it | 1.56 | 2.60 | 0.87 |

The label needs about as many states as the light has sub-instants, or it shows its own ghosts.

## Tried and dropped

- **Views at the shutter's two ends** (the last setting, `1`), to show what an object uncovers: streaks behind the thin
  legs and dirt on the tumbling cube. The second layer does it better.
- **Sub-instants jittered from pixel to pixel** (the fourth setting): grain, and a larger error.
- **The views' samples at different places of a pixel,** for 8 in all: shifted by 1/16 px each way, two views beat eight steps on all
  eight flight frames tried, but a still edge then changes when something starts to move. With view 0 unshifted, taking view 1's
  shift out again blurs as much as the samples gain.
- **The second layer for every hidden place:** a turning object's new face got the background.
- **Fewer motions a tile:** two do as well as four, except on what tumbles.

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

The settings are: px between sub-instants, motions a tile, px between two motions, jitter, fewest sub-instants a view,
views at the ends. Then the shutter, 0.5 or 1 frame. In the environment: `CLIP=1` draws only what a clip shows, `SAMPLES`
is 4, 8 or 16 a view, `MARGIN` and `STILL` are in px, `NEAREST=1` reads one pixel, `FOUR_PLACES=1` gives the truth a step's
own samples, `LABEL=<draw>` scores the label. `flight` is 120 frames, a second each of a cube, a tumbling cube, glass, and
a table; `classroom` is the shipped scene with a 4-second move.
