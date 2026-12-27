# Blur of flat drawings that change shape

> C4, 2026-12-28. A proposal with trials on the processor and one on the card; nothing of it is in the engine yet. Sources and all figures: `docs/doperpowers/ledgers/2026-12-27-c4-changing-forms/`. The first version of this page proposed points with a time each; the timing overturned that (last section).

**The gap.** With the shutter open a flat drawing is drawn at 8 moments. What moves more than a pixel or two between them shows 8 outlines: a walk drawn in paths, a wing, a line that turns, a morph. On a dark ground the outlines stand out by up to 84 codes of 255. Even one slow straight edge (`shear`, 2 px a step) shows a checkerboard of 2 to 6 codes and a leading row darker by up to 30.

**The proposal.** Keep the 8 steps. A tile whose edges move further than half a pixel within a step gets more moments in it: 2, 4, 8 or 16, whatever leaves no edge more than half a pixel between two of them. So a frame has 8 to 128 moments by tile; up to 64 is the option for speed. Each moment is drawn as today, with exact areas, mixed in encoded values, and the moments are averaged as light. A tile in which nothing goes further than half a pixel a step is drawn as today, to the bit.

**In general terms** this is more moments where the picture needs them, for whatever has numbers at each moment: an outline, a stroke's sides, a paint's place, a colour, an opacity. It needs no new kind of coverage, so all fills, clips, groups and blend modes hold as they are.

## Where the added moments come from

**Nothing more is evaluated.** The film gives a drawing's outline at the 8 moments, as now. A moment between them is found on the card: each piece's ends go on a cubic curve through the four nearest of the 8. Straight ways aren't enough: where a joint turns 9° a step they are off by 12 codes on a light ground and 28 on a dark one.

| the figure on a dark ground, to 128 | rms / largest, codes |
|---|---|
| straight between the borders of the steps | .94 / 27.7 |
| a curve through four borders (9 poses) | .77 / 6.7 |
| **a curve through four of today's 8 moments** | **.77 / 6.7** |
| the film asked at each of the 128 | .77 / 6.7 |

For this the pieces of a drawing must be the same in number and order at all 8 moments: a curve takes the largest count of chords that any of them asks for. A drawing whose verbs change within the frame (a glyph swapped, a trim that passes a corner, a dash that begins) keeps today's moment for its step, also in a tile with more.

What turns more than about 30° a step at a large radius (over a turn in 1.5 frames) strays from the curve by more than a quarter of a pixel. How far is known: it is how far one of the 8 lies from the curve through its neighbours. Such a drawing can be asked for 16 moments; not built at first.

## What it gives and costs

1920x1080, the shutter open all the frame, on an L4. These are looks beside other work, with the clocks free: good for proportion. The run with held clocks, alone, is in line and its table will replace this one. Milliseconds are for bins, cover and mixing of these drawings; error in codes of 255 against exact pictures, over the pixels that differ from the ground: rms / largest.

| | today, 8 | **to 128** | to 64 |
|---|---|---|---|
| `rig_drawn`, frame 40 | .17 ms, 2.3 / 29 | **.58 ms, .05 / 1.4** | .44 ms, .05 / 1.4 |
| `shear`, frame 41 | .30 ms, .83 / 30 | **.48 ms, .08 / 5.1** | the same |
| a figure of five limbs, fast | .16 ms, 5.6 / 57 | **1.4 ms, .25 / 1.8** | .64 ms, .58 / 5.0 |
| the same, light on dark | .16 ms, 19 / 84 | **1.4 ms, .77 / 6.7** | .64 ms, 1.8 / 15 |
| the same, slow | .14 ms, 1.8 / 23 | **.29 ms, .07 / 2.2** | the same |
| a bar, 60 px a step, on dark | .19 ms, 45 / 47 | **.59 ms, 2.2 / 7.3** | .38 ms, 4.8 / 14 |

- **In `shear` the checkerboard and the dark row are gone,** looked at and in figures: inside the sweep .0 to .1 codes, where today has up to 4; in the leading row 1 code, where today has 5 to 30.
- The price is the moving tiles' alone. A tile at 16 times the moments costs about 8 times today's.
- In the trial the processor finds each tile's count. In the engine a pass on the card does: for each piece how far it moves across itself, the largest by tile. That pass isn't timed; it is of the kind of the bins' counting.

## At the cap

Past 128 moments an edge goes further than half a pixel between two: over 4 px a step, which is a screen's width in 5 frames. Averaging the cover along the way left between two moments, for the tiles at the cap (rms / largest, light on dark):

| | to 128 | to 128, averaged past the cap |
|---|---|---|
| a bar 18 px wide, 60 px a step | 2.2 / 7.4 | 1.7 / 4.6 |
| the same, 4 px wide | **.8 / 8.3** | 4.3 / 6.4 |
| a spoke, to 100 px a step | 5.2 / 30 | 5.5 / 30 |
| the figure | .59 / 14 | .63 / 14 |
| two that touch | .49 / 2.3 | .46 / 3.4 |

It helps one of five and spoils a thin one, for the old reason: a share of time isn't a share of area. **Left out.** The spoke is what the cap can't do: 30 codes at its tip. If a film needs that, the cap goes to 256 for such tiles; it is one number.

## Tiles of different counts side by side

**No seam.** One long edge turned, so that it passes through tiles of 16 to 128 moments. The error differs across a border between two counts by .0 to .8 codes, as between two neighbours inside a tile (.3 to 1.5).

**No flicker.** A straight edge, 5 % faster from frame to frame: just below a change of count the edge's pixels are on average .5 codes too dark at 8 moments, just above it .15; at every later change the jump is under .15 codes. So half a pixel is the right bound; at one pixel these would be about three times as large.

The counts are powers of two so that a tile's moments fill its steps evenly. Their moments don't nest (they are the middles of equal parts), and nothing above asks for it.

## What a step hands on

Over 3D and in layers in the world the background is known only later. Today a step hands on a colour and what the drawing lets through, at the 3D's four places in a pixel. For a step of many moments one such pair is wrong on a dark ground by more than today's outlines are. Tried, with the background put in afterwards (16 moments a step; rms / largest / share of pixels off by more than 4 codes):

| behind it | | one pair | two pairs and a share | **three sums** | all 16 |
|---|---|---|---|---|---|
| a limb | bright | 3.6 / 17 / 31 % | .75 / 5.6 / 0 | **.01 / .2 / 0** | 0 |
| two limbs that cross | bright | 4.6 / 10 / 46 % | .93 / 5.2 / 0 | **.04 / .4 / 0** | .04 / .4 / 0 |
| | dark | 14 / 30 / 70 % | 2.5 / 13 / 11 % | **.15 / 3.2 / 0** | .15 / 3.2 / 0 |
| | dim | 11 / 24 / 66 % | 2.3 / 13 / 9 % | **.14 / 2.9 / 0** | .14 / 2.9 / 0 |
| the figure | dark | 7.8 / 29 / 48 % | 1.8 / 15 / 4 % | **.39 / 5.2 / 0** | .39 / 5.2 / 0 |
| | green | 3.6 / 17 / 17 % | 1.0 / 9 / 1 % | **.25 / 2.3 / 0** | .25 / 2.3 / 0 |
| a limb, and the 3D's own outline goes through the pixel | dark, bright | 2.7 / 12 / 16 % | .56 / 3.9 / 0 | **.33 / 15 / .2 %** | 0 |
| two that cross, the same | dark, above white | 7.1 / 23 / 62 % | 1.2 / 8.3 / .2 % | **.58 / 23 / .3 %** | .03 |

**Three sums** is the better hand-over. The first version had two pairs. What the reader needs is the step's mean light as a function of the background `b`: the mean over the moments of `light(c + k b)`, where `c` is a moment's colour and `k` what it lets through. Each of these is close to `A + B b + C light(b)`, so the three numbers a channel say it for every background at once:

- **They are sums of light over the moments,** so any number of moments goes in, in any order, with nothing to choose. The fold adds up the light at `b` = 0, .2 and 1 and makes A, B, C of the three at the end.
- **They are close for any one moment:** at worst 1.9 codes over all colours, alphas and backgrounds from black to white, exact where a pixel is covered or bare. Averaged over a step the largest seen is .5. Past white the largest grows with the light: 5 codes at 1.5 (encoded), 13 at 2.
- **The four places** of the 3D in a pixel each have their share of the drawing's effect, by how much light it takes away there. With the same background at all four the sum is exact whatever the shares are. The last two rows show the rest: a drawing's edge and a 3D outline in the same pixel, .2 % of the drawing's pixels, off by up to 23 codes there.
- **Room:** nine numbers of 16 bits and four shares, 26 bytes: two of today's records. So `light-transport`'s layout for two pairs fits as it is: a third sentinel in the tile's record, the second 256 from a budget of its own, and no change in how classes of steps are made. The composite does one evaluation instead of two and needs `light(b)`, which it has.
- **What it opens:** steps before the same backdrop could be added into one, so that a drawing moving before a still 3D world would have its backdrop resolved once and not 8 times. Not at first.

Tiles without added moments hand on what they do today. The flat frame needs none of this: it knows its background. Kept layers in the world are left out at first (`light-transport`).

## What it means in `coverage2d`

- **A tile's count** is found by step from the pieces of neighbouring moments, and is the largest over the frame's steps at first (as in the trial).
- **Bins:** a tile with more moments has a list for each. A drawing goes only into the bins of the counts that its tiles have. On `rig_drawn` this makes 132,000 pieces of 8,800, in .13 ms against .03.
- **Cover and mixing** are today's kernels with a moment's own pieces. Tiles with more moments go to a pass of their own, so that the others keep their waves and group memory.
- **Paints:** a gradient's or picture's place, an opacity and a colour that change are found for a moment as the pieces are, so a detailed picture that moves by itself gets the same moments. (Points could not do that.) First with outlines alone.
- **Shared numbers:** the reader of `motion.overlay.v2` and `coverage2d_record` are in `light-transport`'s and `render-research`'s hands too. Base: #1104, #1113 and #1119, whichever of them are in main when the work begins.

## What it does not cover

1. **Shadows, glows and soft edges** are kept pictures at 8 places. It shows where a step is longer than the blur is wide. Their places could follow the same curve later.
2. **A stop or a start within a frame:** the curve rounds the corner by up to a fifth of a step's way.
3. **The 3D of a step stays one moment,** so a limb in front of a fast solid has the correlation of the step and no finer one.

## Next

1. In `cpp/render/coverage2d`'s processor form: moments between the 8, the count by tile, the three sums. Checked against C9's exact pictures (`rig_drawn`, `shear` 41), an outline that folds over itself, a shape clipped by its own moving outline, and two such whose shares add to 1 (C2's, for `Transform(as_one=True)`).
2. The kernels, then the hand-over with `light-transport`.
3. C9 runs `rig_drawn` and `shear` 41 on the head.

**What would be too dear:** more than 1 ms added to a frame like `rig_drawn` at 1080p (the trial: .4), or anything measurable on a frame in which nothing moves by more than half a pixel a step.

## Why not something else

- **Points with a time each** (64 a pixel and step, the first proposal): on the card a moving edge's tile costs as much as five still ones. `rig_drawn` .44 ms with .27 / 4.2; the figure 1.2 ms with .47 / 13; on dark 1.7 / 32. The same price for four times the error, and outlines were tested against 64 times but paints were not.
- **The cover averaged along the way** (an area in time): a share of time isn't a share of area. A dark limb that is on a pixel for half a step gives a cover of .5, and mixed as area that is far too dark (rms 3.6 where today has 5.1). Mixed as light it lets the background through where two forms touch. And a form that passes over itself is wrong in 79 % of its pixels, since its winding must be held to 0 or 1 at each instant.
- **A ramp widened by the movement** is an approximation of that average, with the same two faults.
