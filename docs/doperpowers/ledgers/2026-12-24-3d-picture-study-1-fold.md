# The last step of a blurred 3D frame, tile by tile

Study 1 of the [3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md). The question: a frame with motion blur goes today through a chain of passes that hand each other whole pictures. What does it cost if the picture's tiles are sorted first, and one small program for each kind of tile makes the video's codes directly, without storing a picture in between? That last step is called the *fold* here, as in the design.

A trial of it runs in the engine, on the branch `scratch/3d-fold`, behind switches. It is not meant to land as it is. Three of its parts are worth having in today's chain at once and are on `scratch/shutter-lean`.

## The verdict

**Yes: the passes that the fold replaces take 35% less GPU time at 1080p and 34% less at 4K**, summed over three scenes. The aim was a third. By scene it is 45% in `kirchhoff`, 33% in `container_port` and 26% in `classroom`. Measured against the chain as it was before tiles were sorted at all, a few days ago, it is 60%, 43% and 39%.

- Within the budget of 0.6 ms at 1080p: `classroom` 0.42 and `kirchhoff` 0.52. Not `container_port`: 1.05 (why: [below](#why-container_port-stays-above-its-budget)).
- **Most of the gain doesn't come from storing less.** It comes from three things: code that a tile doesn't need is left out of its program, a tile that moves as one is read once for each column of texels instead of 16 texels at each of 8 moments, and the pass that reads the raster's samples stores the finished pixel at the same time, so that nobody reads those samples again.
- One program for light, look and codes together is right. Two or three smaller ones in a row are slower, and running them in bands of rows doesn't help.
- The picture is as good as today's where today's looked right already. Where a thin edge moves over an empty background it is a little worse, because today draws that edge from two views and the fold from one: @@AREAS_SHORT@@

## Times

Milliseconds of GPU time a frame; L4 with its clock held at 2,040 MHz (the 4K rows of `classroom` and `container_port` dipped below it at times, all forms alike); means over frames 100 and 200 of `classroom`, 100 and 1400 of `container_port`, 400, 1000 and 3200 of `kirchhoff`, four frames each, twice in turns. No light, no shadows: today's fused node. The card drew 31 to 45 W, far from its limit of 72.

**The passes that the fold replaces:**

| | `classroom` | `container_port` | `kirchhoff` | together |
|---|---:|---:|---:|---:|
| **1080p** | | | | |
| Before tiles were sorted | 0.69 | 1.84 | 1.29 | 3.82 |
| Today, with sorted tiles | 0.56 | 1.56 | 0.95 | 3.08 |
| The fold as the draft describes it | 0.55 | 1.53 | 0.90 | 2.98 |
| ... no code for an overlay where a tile has none | 0.45 | 1.39 | 0.83 | 2.66 |
| ... and one read for each column, glass that moves along read as one picture, the empty background too | 0.47 | 1.14 | 0.53 | 2.14 |
| ... and the pixel stored by the pass that reads the raster | **0.42** | **1.05** | **0.52** | **1.99** |
| **4K** | | | | |
| Today, with sorted tiles | 2.34 | 5.59 | 3.24 | 11.17 |
| The fold | **1.75** | **3.85** | **1.82** | **7.41** |

**The same by pass, 1080p.** The last form against today's:

| | `classroom` today | fold | `container_port` today | fold | `kirchhoff` today | fold |
|---|---:|---:|---:|---:|---:|---:|
| Each tile's motion (in the fold, the pixel is stored here) | 0.19 | 0.16 | 0.48 | 0.44 | 0.25 | 0.21 |
| Storing the rest of what a tile's neighbours read | – | 0.02 | – | 0.03 | – | 0.03 |
| Still tiles, to codes | } | 0.03 | } | 0.01 | } | 0.07 |
| Tiles that move as one, to codes | } 0.30 | 0.18 | } 0.96 | 0.28 | } 0.62 | 0.10 |
| All other tiles, to a picture | } | 0.04 | } | 0.29 | } | 0.10 |
| Pixels where the overlay changes | – | – | – | – | 0.02 | 0.01 |
| The picture to codes | 0.08 | 0.01 | 0.13 | 0.01 | 0.07 | 0.01 |

**What stands around them and isn't replaced:**

| 1080p, then 4K | `classroom` | `container_port` | `kirchhoff` |
|---|---:|---:|---:|
| The lists of motions a tile meets, and the sorting | 0.10, 0.25 | 0.18, 0.57 | 0.16, 0.53 |
| the same with one thread for each list | 0.08, 0.14 | 0.12, 0.29 | 0.10, 0.26 |
| Clearing textures and lists | 0.02, 0.07 | 0.03, 0.12 | 0.03, 0.12 |
| The second view, in its tiles | 0.19, 0.85 | 0.41, 1.13 | 0.19, 1.08 |
| ... in the fold, which needs it in fewer tiles | 0.18, 0.72 | 0.41, 1.08 | 0.09, 0.42 |
| The whole 3D node, today | 1.36, 5.28 | 5.18, 17.2 | 1.65, 6.35 |
| The whole 3D node, the fold | 1.21, 4.5 | 4.63, 15.3 | 1.15, 4.06 |

@@HUB@@

@@TWOLIGHTS@@

## How many tiles are of which kind

| Share of the tiles, 1080p | `classroom` 200 | `container_port` 1400 | `kirchhoff` 400 | `kirchhoff` 3200 | `kirchhoff` 1000 |
|---|---:|---:|---:|---:|---:|
| Nothing moves | 8 | 0 | 48 | 13 | 82 |
| All moves as one | 85 | 91 | 47 | 82 | 18 |
| Something else: two views | 7 | 9 | 5 | 5 | 0 |
| Mean way within the shutter, in moving tiles | 1.1 px | 3.6 px | 0.9 px | 1.6 px | 0.04 px |

In the two moving frames of `kirchhoff` the first draft found only 28 and 20% of the tiles moving as one. Those tiles have a moving thing in front of an *empty* background that stands still or moves differently. A background of one colour looks the same wherever it is read, so it may go along with whatever else the tile has. This rule alone halves the second view's time there. Its price is in the next table.

## The picture

Mean difference in steps of 255 of the luma from a picture with 64 shutter steps; then where the worst hundredth of the pixels begins, in OKLab times 100, where 2 is just visible. "Borders" are the pixels along the edges of the 16-pixel tiles, "inside" all others: a difference between the two would show as a grid.

| Frame | Today | borders, inside | worst 1% from | Fold | borders, inside | worst 1% from |
|---|---:|---:|---:|---:|---:|---:|
| `classroom` 200 | 0.082 | 0.081, 0.082 | 0.77 | 0.076 | 0.076, 0.076 | 0.77 |
| `container_port` 1400 | 0.232 | 0.233, 0.232 | 1.22 | 0.235 | 0.237, 0.235 | 1.25 |
| `kirchhoff` 400 | 0.110 | 0.131, 0.104 | 1.13 | 0.144 | 0.158, 0.140 | 1.65 |
| `kirchhoff` 1000 | 0.017 | 0.017, 0.017 | 0.31 | 0.016 | 0.017, 0.016 | 0.30 |
| `kirchhoff` 3200 | 0.139 | 0.140, 0.139 | 1.23 | 0.177 | 0.179, 0.176 | 1.39 |

All of it stays under the owner's first value of 2. No grid shows.

@@AREAS@@

## Why `container_port` stays above its budget

Its 1.05 ms are three things. 0.44 ms is the pass that reads the raster and finds each pixel's motion, more than twice `classroom`'s: here the same pass also hands out the work for every pixel under something see-through, which `classroom` has none of. I haven't timed that part by itself. 0.28 ms are the 91% of tiles that move as one, whose way is three times as long as `classroom`'s, so each pixel reads more columns. 0.29 ms are the 9% that don't move as one, nearly all because of moving glass in front of them: **those 9% cost more than the other 91%**. Slabs (the design's fragments) are meant for them; the fold itself can't make them cheaper.

## What to change in the design's section 2

1. **A tile that moves as one, and a still one: the finished pixel is stored, 8 bytes, by the first pass that reads the raster.** The draft wants still tiles shaded in the fold, stored nowhere. That reads the raster's four samples twice, once for the motion and once in the fold: 48 bytes a pixel each time. Storing 8 bytes while they are read anyway is quicker in every scene and size (0.01 to 0.09 ms at 1080p, 0.3 to 0.4 at 4K). In the graph the fold then no longer reads the raster at all, except for pixels under an overlay.
2. **Moments are no property of a tile that moves as one.** The light along a straight way can be integrated exactly: one read for each column of texels that the way crosses, with the filter's integral as its weight. It costs about the way's length in pixels plus four reads instead of 8 times 16, and has no steps to hide. How many moments a tile needs is then asked only for overlays that change, layers that move against the picture, and tiles that need both views.
3. **A tile's motion is an affine function of the place: 12 bytes** (six numbers in binary16), fitted to the tile's own pixels. A second function for a tile with two motions, or each pixel's own motion where the fit is off by over 1/8 px, gains nothing (at most 0.0003 of a step; the second was built, the first follows from it).
4. **The empty background goes along with whatever else a tile has.**
5. **Tiles are sorted by "has an overlay" before anything else,** as the draft now says. A program that merely contains the code for an overlay takes 1.4 to 1.9 times as long on tiles without one.
6. **See-through things that move along are read as part of the one finished picture,** as the draft says. It is part of the third step in the table, and its own share wasn't measured.
7. **All kinds of tile can go into one pass,** one indirect dispatch for each kind: no slower than a pass each, and an empty kind costs 0 to 3 µs.

### Which of the fold's inputs must be stored

| | Stored | Form | When |
|---|---|---|---|
| Solids | the raster's samples, once; then the finished pixel in every tile that doesn't need both views' solids apart | 8 bytes a pixel (16 with light and shadow's share apart) | by the pass that finds the tile's motion |
| Motion | for each tile; for each pixel only in tiles that need both views | 12 bytes a tile; 4 bytes a pixel | the same pass |
| Shares | not tried here. They have to be in the finished pixel, so that pass would have to come after them | – | – |
| Layers | nothing, where a formula answers. Not tried | – | – |
| Fragments | folded into the finished pixel where they move along; both views' own pictures of them elsewhere, as today | 8 bytes a pixel, twice | before the fold |
| Overlay | today's stored tiles | as today | before the fold |

### Bytes a pixel

Counted from what the passes read and write, without the card's own compression, one light, a tile without overlay or glass. The raster writes 32 bytes of colour and 16 of depth in every form.

| Tile | Today | Fold as drafted | Fold with the pixel stored at once |
|---|---:|---:|---:|
| Moves as one | about 97 | about 97 | about 66 |
| Stands still | about 114 | about 82 | about 66 |

The measured times follow these figures only loosely: what a program does and carries counts for more than what it reads.

## One program, or several in a row

4K, the last step alone, milliseconds:

| | `classroom` | `kirchhoff` | `container_port` |
|---|---:|---:|---:|
| Light, look and codes in one | **0.85** | **0.48** | **1.19** |
| A picture, then codes | 0.97 | 0.65 | 1.37 |
| Light, then look, then codes | 1.12 | 1.05 | 1.61 |
| The last in 8 bands | 1.12 | 1.09 | 1.60 |
| The last in 16 bands | 1.17 | 1.17 | 1.66 |

The same order at 1080p. The look and the codes together are only about 0.03 ms of `classroom`'s frame at 1080p, so there is little to win by taking them apart. The gain that bands had for sharp frames came from pictures that no longer had to leave the card's cache; here only 8 bytes a pixel lie between two steps.

## Does anything stop it from being one family of programs?

- *See-through layers:* no. Where they move along they are in the finished pixel. Where they don't, the tile takes the general program, which exists today.
- *Labels that differ at each moment:* no. The overlay is laid over each moment's light. The few pixels where it changes take a program with that loop, 0.006 ms in `kirchhoff`.
- *Tone mapping once for each run of moments that share an overlay:* no. With one overlay for all moments the light is averaged first and mapped once; with several, once for each.
- *Picks* don't ask the fold. They need an id and a depth, which the raster leaves.
- *Stills* and sharp frames are the same with every tile standing still.
- *A finish or an effect* that wants light instead of codes: only the last lines differ. Not built.

@@COLD@@

## What is not known

- **Light and shadow.** Every row is the unlit node. In a lit frame the finished pixel must hold the shares, which are made from the surfaces that the raster left, so the pass that stores it stands later, and whether "stored as it is read" survives is open.
- **Apple's GPUs.** Nothing ran on Metal. There the finished pixel could be made in tile memory, where the samples never leave the chip.
- **Crowded pictures** with hundreds of small things moving apart. The three scenes have at most 9% of their tiles of that kind.
- **Whether anyone sees the difference** in motion. The errors above are for single frames.
- The still parts' own stair-steps aren't in the error table, since the 64-step picture has the same four sample places there. Study 4 measures those.

## How it was measured, and how to do it again

The tool is `pld-frame-stages` (`perf/workloads/debris/stages.cpp`): `passes PACKAGE FIRST COUNT WIDTH HEIGHT 8v` prints each pass's GPU time, `dump` with `PLD_DUMP=FILE` appends the frames as NV12. The scenes are the unseen set's, built with the 47th's SDK. Switches, all read once from the environment (`Trial` in `cpp/render/view3d/src/shutter.cpp`):

- `PLD_FOLD=1` the fold; `PLD_LOOKUP=2` the read by columns (0: 16 texels a moment, 1: the sampler, 3: one texel); `PLD_STORE_ALL=1` the pixel stored as it is read; `PLD_SERIAL_LISTS=1` one thread a list. These four are the last row above.
- `PLD_LEAN=1` or `2` two or three programs in a row, `PLD_BANDS=N` in bands; `PLD_FOLD_SPLIT=1` a pass for each kind; `PLD_LADEN=1` the overlay's code in every general program; `PLD_NO_MASK=1` today before tiles were sorted; `PLD_TWO_LIGHTS=1` 16 bytes a pixel; `PLD_NO_LIT=1` the unlit node for scenes with light; `PLD_FOLD_SHOW=1` paints each tile's kind; `PLD_JITTER="x y"` shifts what every sample place sees.

Two things to know before repeating it. A 64-step picture must run alone on a card: beside other programs, two of them hung palladion-l4-spot on 2026-12-24 (the driver couldn't switch away from their long work in time, as far as we can tell). And today's chain exists twice, once inside `engine.shutter` and once as nodes for lit frames; the trial replaces only the first.
