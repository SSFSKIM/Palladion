# Many soft copies: the form

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (section 3): in which form do thousands of soft, see-through copies (snow, leaves, sparks, smoke, confetti, brush strokes) come out right, sharp and blurred, and fast?

**Copies sorted by depth on the GPU and blended by the raster in that order, one quad a copy that covers its whole way through a slice of the shutter; four slices.** Before that, a light pass finds in each pixel the nearest copy that covers more than half, and what lies behind it is blended before what lies in front. No lists, no limit.

- **7 to 75 times as fast with the shutter open at 1080p** in the nine scenes drawn so, and nearer to the exact picture in seven of them. 36,000 snowflakes: 29 ms today, 1.6 here, error 4.7 and 2.1 steps of 255. 47,000 sparks: 146 and 1.9 ms, 26.7 and 5.6 steps. (The two times don't measure the same thing: see *Times*.)
- **Large soft puffs go to a layer of a quarter of the size,** in one slice: 207 ms today, 0.74 here, 0.18 of a step off. At 4K today's engine refuses that scene.
- **Not better:** the painted bay with a camera that runs is 2.0 steps off where today is 1.4. A field of grass that covers the picture 16 times over is right, and with 13.4 ms still too slow; blended from the front in batches it takes 6.2 (below), and that is the way the engine should take where many layers close a place.

## The form

**One quad for the whole way.** At a pixel, the way of the picture under it is a straight stretch in the picture's own coordinates. How much of that stretch lies in the picture is worked out in closed form, softened by the pixel's square, and the picture is read once along it by the sampler's anisotropic filter. A copy that is smaller than a pixel spreads its light over one, by the same formula.

**The filter's width is a number, not a taste.** The sampler's own tent spreads by a quarter of a texel's square and a pixel's square by a twelfth, so a read across the way is 0.577 of a pixel wide. At a full pixel, snow is 5.1 steps off in place of 2.9.

**Four slices of the shutter.** Smears that overlap are blended as if they were independent, though things that move together hide each other all the time. One slice is enough for lonely flakes and wrong in crowds that hide each other: confetti is 6.7 steps off with one, 2.9 with two, 1.4 with four. Each slice is a target of its own; their mean is taken as light, before the look.

**Parted at the nearest copy with weight.** Sorted by their middles alone, copies that lean and cross are wrong: that by itself is 9.0 steps in the bay, 2.9 in the leaves, 1.4 in the confetti and nothing in snow, sparks, smoke and cells (the exact picture with only the order changed). With the light pass the bay comes from 9.0 to 2.7, everything else included. Half is the best place to part: at 0.3 the bay is 2.9 off, at 0.8 4.1.

**Bright small things need the area they stand on.** A spark that fills a third of a pixel, 60 times as bright as white, isn't a pixel of a third of that light: it is white on a third of the area. A second number a pixel, the area touched, brings sharp sparks from 32 to 21 steps and dust from 17 to 9. With the shutter open it isn't needed.

**What hides a copy** is asked as for lines: the copy's own place in the world, looked up in the solids' depth in the middle of the shutter. A picture of the nearest and farthest solid in 8 x 8 pixels answers for most.

**The sort:** a radix sort of the middles' depths, eight bits a pass. It takes 0.08 ms for 420 copies, 0.09 for 13,500, 0.10 for 36,000, 0.11 for 47,000 and 0.16 for 110,000 (palladion-l4 at 2,040 MHz, warm; the order was read back and is right in all six). The times in the table are without it.

## Errors

RMS in steps of 255 over the pixels that a copy touches, 1080p. The exact picture has 16 places a pixel and 128 instants, or 64 places with the shutter closed. **"Today" is not the engine's own picture** but the same exact renderer with the raster's four places, eight instants and one read a pixel. Pixels where a solid has an edge of its own are left out, since the engine has a rule of its own there; within 4 pixels of such edges the smoke is 1.0 step off at the full size and 1.4 at a quarter.

| In view | Sharp: today, this form | Open: today | one slice | **four** |
|---|---|---:|---:|---:|
| Snow, 36,000 flakes, camera walking | 7.6, **2.8** | 4.7 | 3.3 | **2.1** |
| Autumn leaves, 13,500, some tumbling | 9.7, **3.1** | 6.3 | 3.7 | **1.8** |
| Sparks, 47,000, light alone | 36.4, **20.9** | 26.7 | 8.8 | **5.6** |
| Smoke, 420 puffs, 40 screens | 0.10, 0.26 | 0.03 | 0.10; quarter size 0.18 | 0.11 |
| Confetti, 8,200, turning fast | 5.0, **2.4** | 1.7 | 6.7 | **1.4** |
| The painted bay's strokes, 13,300 | 3.2, **2.7** | 2.8 | 2.7 | **2.4** |
| The bay, camera running (22 pixels a shutter) | the same | **1.4** | 4.5 | 2.0 |
| *Held back:* cells, 770 large discs | 0.27, 0.23 | 0.12 | 0.75 | 0.14 |
| *Held back:* dust, 110,000 specks, turning camera | 19.5, **9.0** | 11.6 | **2.4** | 2.5 |
| *Held back:* grass, 19,700 blades, 16 screens | 2.3, **0.8** | 1.7 | 2.4 | **0.8** |

*Held back* were written with the others but first drawn when the form stood; none of its numbers was chosen on them. The batches from the front came after I had seen the grass, and because of it.

**4K,** open, today and four slices: snow 2.3, 1.9; leaves 3.7, 1.1; sparks 33.0, 4.8; confetti 2.0, 1.3. The other scenes have no exact picture at 4K.

**From frame to frame,** six consecutive frames: how much the error itself changes, today and four slices: snow 5.0, 2.4; leaves 7.7, 2.3; confetti 2.1, 1.7. I looked at five consecutive frames of each beside the exact ones and can't tell which is which; today's show combs on fast confetti.

Pictures, exact, exact mean light developed once, today, the form, errors four times enlarged below: `~/.local/share/palladion-3d-picture/soft-copies/` on the MacBook (`leaves_b.png` first; `motion_*.png` consecutive frames: exact, today, form).

## Times

palladion-l4, 2026-12-25, under the lock, processes warmed for 12 s or a whole first round. ms.

**The two columns differ in what they hold.** *Today* is the 51st's whole frame, solids and encoder with it (`palladion master`, 24 frames none of which the daemon had drawn before; mean of the second and third run). *The form* is its own passes in a small runner, with the last step over every pixel and without solids, sort or encoder. The same frame without copies took about 1.3 ms in one scene. The clock wasn't held: it stood near 2,000 MHz in today's rows and at 1,100 to 1,450 in the form's, which were against the card's 72 W, so the form is shown slower than at an equal clock.

| | 1080p sharp: today, form | 1080p open: today | **form** | 4K open: today | **form** |
|---|---|---:|---:|---:|---:|
| Snow | 5.0, 0.68 | 29 | **1.6** | 90 | 4.4 |
| Leaves | 6.5, 0.99 | 28 | **2.9** | 92 | 9.0 |
| Sparks | 4.6, 0.66 | 146 | **1.9** | 406 | 5.4 |
| Smoke, quarter size, one slice | 94, 0.69 | 207 | **0.74** | refused | 3.6 |
| Smoke, full size | 94, 1.8 | 207 | 10.3 | refused | 40 |
| Confetti | 2.8, 0.67 | 28 | **1.5** | 78 | 4.5 |
| Bay | 6 to 12, 1.0 | 15 | **3.0** | 71 | 8.9 |
| Bay, camera running | 6 to 10, 1.0 | 39 | **4.2** | 151 | 14.4 |
| Cells | 6 to 11, 0.88 | 40 | **2.9** | 151 | 10.3 |
| Dust | 4.6, 0.85 | 34 | **2.6** | 122 | 5.2 |
| Grass | 41, 3.0 | 122 | 13.4 | 396 | 41 |

*A trap in taking today's times:* a daemon keeps what it has drawn. My first rows gave today 1.1 ms for sharp confetti, because the camera hardly moved; every run now has a film of its own.

**The grass.** Its time goes to blades that nobody sees. Throwing out what stands behind a nearest blade that is opaque through the whole slice was measured first, and it isn't enough: 9.7 to 9.4 ms in one run, 13.4 to 12.2 in another. One blade alone closes 63 % of the touched pixels through a slice; the crowd together closes 97 %. The rest of the way is to blend from the front, in batches, and to shut the pixels that are full between two batches, so that the depth test throws out what comes later. On the shared card, where other jobs ran beside it, the grass goes from 15.4 ms to 6.2 with four batches and 4.8 with eight, and with one slice from 9.4 to 3.0. These rows sort by middles alone, without the parting at the nearest copy; the error is the same with and without batches (2.09 and 2.09 open, 2.67 and 2.67 sharp), since a pixel is shut only when less than 1/512 gets through.

Clean rows of the whole form, with the parting, on palladion-l4 at 1080p (ms at the clocks the card chose, 1100 to 1470 MHz, 66 to 78 W; the last column holds the picture of eight batches against the one of none):

| Scene | no batches | 1 | 2 | 4 | 8 | largest difference, steps of 255 | pixels off by over half a step, in a million |
|---|---|---|---|---|---|---|---|
| Grass | 13.4 | 12.1 | 9.2 | 6.8 | **6.2** | 11.8 | 221 |
| Leaves | 2.92 | 2.88 | 2.89 | 3.01 | 3.33 | 32.7 | 6844 |
| Bay | 3.04 | 3.38 | 3.45 | 3.55 | 3.90 | 1.6 | 81 |
| Snow | 1.57 | 1.91 | 1.98 | 2.14 | 2.43 | 0.04 | 0 |
| Cells | 2.90 | 3.35 | 3.57 | 3.97 | 4.80 | 0.2 | 0 |

So the batches halve the grass and cost everybody else, and the picture is *not* quite unchanged, which this page first claimed. The differences are there with one batch already and hardly grow with more, so they come from the shutting and not from the order: 1/512 of a bright light behind a dark leaf is several steps where the picture is dark. The engine therefore shuts a pixel only where the slab's cover is 1 to the last bit, where the blend adds nothing at all; what that costs the grass is measured there, not here.

## Tried and left

- *Batches from the front everywhere:* they pay only where many layers close a place. Nothing in the smoke (1.26 to 1.18 ms), slower in the bay. So the number of batches has to come from how many screens the crowd covers.
- *Shutting pixels behind one opaque copy only:* see *the grass*.
- *Two stretches a copy in place of one:* dearer than two slices and no better.
- *A shorter first pass with corners of its own:* its depth differs in the last bits, and copies lose against themselves. All passes share one vertex shader.
- *Plain reads behind what is nearly opaque:* saves 0.03 ms.

## What it means for the parts

- **Handed on:** a slab for each slice, light and what it lets through in one binary16 target, and with the shutter closed the area touched. Each slice's slab lies over what stood behind it in that slice: laid over the mean of the whole shutter it would double-count things that move together. The colours are `S` or `O` as the design says; the look comes after the slices' mean.
- **The class is a copy's own:** how fine its picture lies on the screen and how far it moves say whether it goes to the coarse layer. Where both classes mix, the order by depth has to hold across them. Not tried.
- **Tiles that move as one** (the bay with a running camera) read one finished picture along their way in the design; there the sharp crowd goes into that picture. It should mend the one case that is worse than today. Not tried.
- **Light:** once for each small copy, from its middle. The scenes here carry light of their own, so nothing of it is measured. Shadows of crowds are 3d-light's; from here they would need the sorted copies toward the lamp.
- **Words that authors lack:** a row that picks its picture from a sheet; copies that add their light and hide nothing (sparks); a share of the shutter for a crowd. An opacity by row and materials on copies are on `c5/materials-on-copies`.

## What is not known

- **A pane or a card in the middle of a crowd.** One slab at one depth would be wrong for half of the snow. The way is to part the crowd at that depth as at the nearest copy with weight. Not tried.
- The lens, Metal, and anything inside the engine.
- Two copies under a half that cross are still laid in the order of their middles.
- The viewers' score (`C11`).

## To repeat it

Branch `scratch/soft-copies`, `spikes/soft-copies/`: `cases.py` makes the scenes, `truths.sh` and `big.sh` count the exact pictures, `soft.slang` is the form, `go.sh` draws and judges, `timed.sh` times it, `engine_today.py`, `engine_build.sh` and `engine_time.sh` do the same scenes with today's engine. `b-k4-g1-core` is the form with the shutter open, `s-core-xAREA=1` with it closed, `b-k1-g1-xLOW=4` the coarse layer.

## In the engine: what whole frames are held to (2026-12-26)

Branch `c12/soft-copies`, `cpp/render/view3d/tests/shutter_crowd_gpu_test.cpp`. The copies are the 53rd's: on this date they are not good enough to be the default.

**The reference** is 64 steps drawn three times as fine and averaged over each pixel, for every case and for both sides. A pixel is the mean over its area once (root `I4`). A step's picture is already filtered over a pixel, so steps that also look from other places in the pixel average twice, and their mean is too soft. The fine picture does it once, but for its own filter of a third of a pixel.

This reference was chosen after the first one, 64 such jittered steps, had put the copies behind eight plain steps in 16 of 16 cases (`still` 6.1 against 3.1, `moving` 4.6 against 2.7). The reason above holds without that result, but the order of events belongs beside the numbers.

**The bar:** no further from it than eight plain steps are in the same case, over the whole frame. The limit is measured in the test and never set from what the copies reach.

The limit is no less than half a step: a right picture is 0.29 off by its rounding to 8 bits alone, and the eight steps less, since they are rounded as the reference's own steps are. The reference itself isn't rounded.

Root of the mean square in steps of 255, 256x144, L40S, copies on one view / eight steps:

- no further: still 2.5/3.4, still light 2.1/3.1, still behind glass 2.4/3.4, over things at rest 1.7/2.2, light 3.8/3.9, light with glass 4.6/4.6, marks flat on a floor 2.7/2.7, the same at rest 2.8/2.9, large puffs at rest 0.43/0.33 (under the half step)
- further, by the view's own fault (a turning cube uncovers what one view has not seen; where the view is right without copies, they are nearer than eight steps): moving 3.2/2.6, glass 3.9/2.9, cards 3.2/2.7, a solid panel through the crowd 3.0/2.7, a clear one 2.7/2.4, both kinds of light 4.3/3.5, a turning camera 2.2/1.8
- the same, by less: overlays 1.8/1.7, overlays with glass 2.3/1.9
- further, by the copies' own part and the view's: large leaning puffs 0.87/0.38, the same all facing the camera 0.78/0.38

**Two faults behind the first numbers** (large puffs were at 1.5, at rest at 0.6):

1. *The look saw dimmed light.* `C`, by which the look knows how light was sent, is at each instant the cover times the light. A copy that is shown as it is dims both, so it leaves `C` its square and not itself. Without that the view ran on light that copies had dimmed: a bright lit wall behind puffs came out up to 7 steps too bright, a dark one too dark. Found by working the frame out on the CPU: the reference agreed with it to half a step, the copies didn't at any choice of what hides what.
2. *The order.* See below.

**The order, counted in a film that others made** (C5's painted bay, 17,000 to 18,000 strokes seen, all composited on the CPU at 960x540 in the order of their depth at each pixel, and in cheaper orders; colours from the film's own picture):

| | frame 124 | frame 48 | pieces, frame 124 |
|---|---|---|---|
| by the distance of their middles | 8.6 | 8.0 | 17,234 |
| cut into parts of 8 px, each by its middle | 8.4 | 7.6 | 78,138 |
| cut along squares of 64 px, by the depth in the square's middle | 1.8 | 1.3 | 28,735 |
| squares of 32 px | 1.3 | 1.5 | 42,718 |
| squares of 16 px | 1.3 | 1.4 | 77,695 |

- By their middles 9 to 12% of the pixels gave more than a fifth of themselves to the wrong stroke, in all seven frames counted. 98 to 99% of that comes from the 1,828 strokes that lie flat on the water; the leaves, which lean over one another, add next to nothing.
- Size is not the reason, the place of comparison is. Two marks on a floor lie millimetres apart and metres deep, so their depths tell which is on top only at one common place. That is why parting them does nothing and one grid for all does.
- Against it speak small steep things, whose planes run off far on the way to a square's middle: tumbling leaves of 22 px go from 0.7 by their middles to 1.4 with squares of 32 px, and to 0.6 with squares of 8.

So copies longer than 16 px whose depth isn't one all over are cut along one grid over the picture, in the same sort; the grid is the finest of 8, 16, 32, 64 and 128 px (twice that in the coarse layer) for which there is room. No list for each cell is built. What is left of the order is stairs of 8 or 16 px along the line where two puffs pass through each other.

**Whole frames of the engine against the exact picture** of the same package, worked out on the CPU (16 places a pixel, 64 instants, the look once a pixel), 1920x1080, frame 6 of each scene, root of the mean square in steps of 255. In brackets: where copies are.

| | copies on one view | eight steps |
|---|---|---|
| bay | 0.74 (0.98) | 2.58 (3.53) |
| leaves | 1.27 (1.85) | 2.25 (3.56) |
| snow | 1.17 (2.08) | 2.37 (4.25) |
| sparks | 4.45 (6.14) | 18.97 (26.51) |
| grass | 0.65 (0.76) | 0.91 (1.11) |
| cells | 0.31 (0.32) | 0.32 (0.32) |
| smoke | 0.38 (0.39) | 0.33 (0.30) |
| dust | 1.45 (2.46) | not drawn |

- Smoke is the one that is no nearer than eight steps; both are under the half step.
- The mean brightness is within 0.1 of a step in all but smoke (-0.12) and sparks (-0.69; eight steps -1.31).
- The bay with the running camera has a frame but no exact picture yet. Confetti's cards are opaque, so they stay on today's path.
- Not a like-for-like judge of the author's words: the exact picture takes the package as it is, with its straightened cards and its 8-bit pictures.

**The bay's brightness.** It came out 0.9 of a step brighter than by eight steps, 2.3 in the water. The exact picture says that the eight steps are too dark (mean -0.94; the copies -0.06). Where a card gives off light by the picture that is its opacity too, today's path reads the picture's colour and its opacity apart, each filtered by itself, and multiplies them. The black under texels that nobody sees comes into the colour, and every stroke gets a dark rim. The copies read light times opacity in one.

**Times in the engine**, L4 alone, 1080p, `palladion master` over 24 frames without the frame cache, ms a frame, the second and third of three runs; clocks 1.89 to 2.03 GHz, 47 to 71 W; read after the daemon said twice that its pipelines were ready and at least 12 s of work. Not the final rows: with clip distances, since taken out.

| | copies on one view | eight steps |
|---|---|---|
| snow | 6.4, 6.3 | 28.9, 29.6 |
| cells | 8.9, 8.9 | 40.6, 39.3 |
| sparks | 11.0, 8.8 | 146.3, 146.6 |
| dust | 10.1, 10.0 | 34.1, 34.2 |
| grass | 14.7, 14.7 | 121.5, 122.6 |
| leaves | 15.7, 15.8 | 28.5, 28.3 |
| bay | 16.7, 16.1 | 15.4, 15.2 |
| bay, running camera | 18.0, 17.9 | 42.0, 36.4 |
| smoke | 22.9, 23.0 | 206.5, 206.6 |

The bay is no faster yet, and leaves, bay and smoke are far from the study's 2.9, 3.0 and 0.7 ms for the copies alone. Which pass takes it isn't measured yet.

## The first head, for the 56th (2026-12-29)

Branch `c12/soft-copies` (170ebfc0f5), on `c12/one-view-54` (5c4e3dd28b), both on `c1/55-next` (e7b7a616a6). What the two sections above say of the engine's copies is of the 26th; this is what stands now.

**What a film gets.** Thousands of flat copies in motion are drawn once a frame and laid over one view in the middle of the shutter, in place of eight times with everything else. That is so for see-through ones (leaves, snow, sparks, smoke) with a colour or a picture, a glow or a lamp's light on them, and for opaque ones from 64 rows on (confetti) whose longest side is under 48 px at 1080p. An author does nothing for it.

- *Opaque cards* are found where and when each is the nearest: four places of a pixel by eight moments of each of four slices (`engine.crowd.cards`).
- *Light and shadow:* a copy is lit at its middle as it stands at both ends of each slice, by the lamps' own functions, with the lamps' shadows (`shadows::add_crowd_light`), an opaque one at up to eight moments of a slice. What the scene's surfaces send on reaches it from the same grid as everything else (`engine.sent_grid`).
- *What hides them* is `engine.solids`, as for lines. A pane or a glass parts them: those behind it are laid under it.
- *The glow* begins from them too.

**How near.** Root of the mean square in steps of 255 against 64 steps drawn three times as fine, 256x144, copies on one view / eight steps, an L4 (palladion-l4), where the view is right without copies:

- *Opaque cards:* few 2.26 / 2.08, dense 1.82 / 1.75, large 1.26 / 1.33, confetti 2.48 / 2.17, flutter 3.43 / 2.81, wall 1.39 / 1.31, wall slow 2.26 / 2.26, leaping 2.96 / 2.39, small 4.48 / 4.41, cards glass 2.13 / 1.95, cards sent 2.51 / 2.34.
- *Leaves and the like:* still 2.19 / 3.22, still light 1.75 / 2.81, still glass 2.18 / 3.20, moving 1.18 / 1.83, over things at rest 1.13 / 1.87, glass 1.16 / 1.84, cards 1.16 / 2.03, gate 1.63 / 2.45, clear gate 1.49 / 2.12, overlays 0.84 / 1.20, overlays glass 0.82 / 1.21, light 2.45 / 3.35, lamps 1.96 / 1.96, light glass 2.71 / 3.90, both 1.54 / 1.81, camera 1.23 / 1.51, leaping leaves 4.17 / 1.54, one sided 1.33 / 1.90, matt 1.52 / 1.72, other glow 1.61 / 2.50, sent 2.18 / 2.19, floor still 2.38 / 2.49, floor 2.33 / 2.30.
- *Large soft puffs:* coarse 0.77 / 0.25, coarse as sharp 0.64 / 0.25, coarse facing 0.60 / 0.25, coarse facing as sharp 0.45 / 0.25, coarse facing still 0.35 / 0.22.
- *Lit cards and leaves in one frame:* mixed 4.61 / 3.31, mixed glass 4.56 / 3.28.

The bar was: no further than eight steps, whose own error in the same case is the limit. Of 41 cases 23 are at or below eight steps, and the five of puffs are under one step of 255. The other 13 are above: ten by 1.01 to 1.24 times, all but one of them opaque cards; the two mixed ones by 1.39; and leaves that leap to another place in the shutter by 2.7. So by the letter it isn't kept for opaque cards: a pixel asks for them at 32 moments, but each place of it at eight of its own, and the tests allow 1.2 to 1.5 times there. The mix and the leap are named limits below.

**By eye,** beside 64 steps at 1080p (1,000 lit cards; 1,000 leaves; [cards](2026-12-25-3d-picture-study-13-soft-copies/cards-64-one-eight.png) and [leaves](2026-12-25-3d-picture-study-13-soft-copies/leaves-64-one-eight.png), left 64 steps, middle the copies, right eight steps): rms 1.62 for the cards against 1.54 for eight steps, 1.54 for the leaves against 1.26. What differs: a copy whose dark side is seen near a wall or the floor is a little too light, since the sky's light reaches it unhindered; fast dark cards show a comb slightly stronger than eight steps do.

**Times**, palladion-l4-spot3 (an L4), alone, the build of 85ac9b20dc, 24 frames, the median of the warm runs, ms a frame with everything in it, shutter 180 degrees:

| | 1080p | 4K | 4K at eight steps |
| --- | --- | --- | --- |
| 1,000 lit cards | 6.2 | 18.6 | 78 to 177 (five runs that didn't agree) |
| 1,000 leaves | 5.9 | 17.3 | refused: the frame needs 26.5 GB of the card, and an L4 gives frames 11.5 |
| 400,000 cards | 54.7 | not timed | not timed |

That refusal isn't this head's: the build under it (c517ec1372) gives the same one. Of the 4K frames the card works 16.9 ms on the cards' (3.8 on the copies themselves) and 16.0 on the leaves' (3.6).

- Earlier, on palladion-l4-spot alone with an older build (28 Dec, 1080p): 1,000 cards 6.5 against 19.6 at eight steps; 1,000 leaves 6.1 against 30.6; 400,000 cards 53 against 126.
- *The next step for 400,000 cards:* 17.9 of their 53 ms are the raster of cards of a few pixels. A raster in a compute shader for those is the known way; it isn't built.
- *What it costs a film without copies:* nothing that shows. Whole films at 1080p, base c517ec1372 against 85ac9b20dc in one job, the median of six, seconds: classroom 9.695 / 9.712, diorama 8.858 / 8.875, gearbox 15.491 / 15.492, noon 34.47 / 34.12, street lamps 24.02 / 23.96.

**Pipelines** with nothing kept by the driver, none may take over 30 s: the longest takes 6.5 s. Seconds of each new or changed entry, same job: `csPlaces` 3.54, `csGeneral` 3.17, `crowdLight` 2.69, `csStill` 2.42, `csGlowMoved` 2.17, `csSolids` 2.00, `crowdPieces` 0.69, `crowdCuts` 0.59, `crowdKeys` 0.52, `fsCrowdMore` 0.52, `crowdCardsSum` 0.28, `crowdWrite` 0.23, `fsNearest` 0.18, `crowdAsks` 0.17, the rest 0.15 or less. Those for glass beside copies, timed apart on the same card while others worked on that machine: `csGlass` 6.5, `csPlacesGlass` 6.5, `fsCrowdMoreParted` 0.69, `fsCrowdParted` 0.43, `fsLayMoreParted` 0.39. Not timed: `csOver` and `csOverGlass`, 0.63 and 0.81 MB of SPIR-V where `csPlacesGlass` has 1.40.

**What it doesn't do**

- These frames stay on today's path: an orthographic camera; entity ids; copies that aren't flat, or that an author's shader paints; another number of steps than eight; under 64 opaque rows; lines in space, a clear solid or a changing field in the same frame; air; cards with a stroke, a gradient or a picture on them; pictures over 8192 px; Metal.
- Lit cards and see-through leaves in one frame are up to 1.45 times as far off as eight steps where they cross at their edges.
- A leaf that leaps to another place is kept where it was until its slice closes. A shadow on a copy is that of the shutter's middle. One light a copy, from its middle, so lit cards longer than 48 px at 1080p stay with the view. The sky and the light from all round reach copies unhindered, and they mirror no surroundings. More than eight casting lamps don't shade them. Large soft puffs lose the coarse layer where copies of both kinds of light are in the frame. In the glow all coarse copies count as before a pane.

**Checked.** On 43e2c8de3d, from which the head differs in three tests and a comment: ctest 333 of 333, Python 32,498 passed (209 skipped, 97 known failures). On L4 cards:

- the copies' own suites `pld_view3d_shutter_crowd_gpu_test` 45 of 45 and `pld_view3d_crowd_gpu_test` 12 of 12;
- what they touch: glow 9 and copies 4 tests, glass 3, lines 44, materials 69, shadows 37 and their frames 2, copies' frames 1, finish 15, all green;
- `pld_source_forms_gpu_test`, which makes every pipeline of a daemon's registries under the validation, after a mend of the test itself: it laid one view's registry over two views';
- `pld_view3d_shutter_gpu_test` 91 of 92. The one, bars before a pane from one view, is one view's own limit; it fails alike without the copies and has a bar of its own in 5c4e3dd28b.

Not run: `pld_view3d_cards_gpu_test`, which has to be alone on a card, and the suites of what the head doesn't touch (sky, mirrors, clear solids, air, 2D, the daemon's). The times are of an older build (85ac9b20dc), before the merge with the 55th.

An independent review of the whole head returned ten findings, all mended; one more came out of its test: a frame with leaves and a drawing with a line round it was refused, since one view has its cards from their paths; it now keeps its two views. **Nobody ran it on a Mac.** The copies are registered for Vulkan alone, but `finish_light.slang` and `placed.slang` changed, which Metal compiles too.

**To run it again,** the folder [beside this page](2026-12-25-3d-picture-study-13-soft-copies/) has the pool's jobs: `suites.sh` and `gpu.sh` for the suites; `build.sh timing`, `scenes.sh` (of `cards_scene.py`) and `rows.sh` for the times. The head of each says what it takes.

**Next, after the pause, in this order**

1. *Merge it with the 55th*, together with `c12/one-view-54`, as one piece of work. The 55th's trial (`c1/55-trial` a0e78876c3) meets the two branches in 52 files, 37 of them one view's; most of it comes from C5's `c5/copies-on-row` (75d7e161db), where two views draw a moving copy between two moments and blur it by its own motion.
   Take one view as it stands at 36e5eda06f or later, not at the 5c4e3dd28b that this head has: until then a film with a bloom can show sparks with halos beside edges under lamps, since a cleaned pixel's gap below 0 made a glow below 0 (mended in e82ef821ba). It meets this head in three places of `finish_light.slang`, and each needs both sides: `composed` lays the copies and then takes `max(mostOf(...), 0.0)`; `moved` keeps `crowdAt`; and `whole` is `given(glowOf(lined...))` of the `lightAt` that is told of the copies. With that the copies' glow is guarded too, since it is part of `lined`. Run `pld_view3d_glow_gpu_test` and the copies' `CopiesThatGlow` after it.
2. *Measure against that first.* The times above are against eight steps, which the 55th no longer takes for many moving copies. Two views still keep only what is nearest, so many see-through copies one over another are where this head should stay ahead; for opaque cards it is open. If two views are as fast and as near there, `engine.crowd.cards` can go, and most of what the merge meets with it.
3. *One run on a Mac* (below), then the offer.
4. The raster of cards of a few pixels, if 400,000 of them are wanted.

## Copies that an author's shader paints (stopped 2026-12-28 with the owner's pause)

Branch `c12/painted-copies` (b62acd6174, on `c12/soft-copies`). **It is written and wired, and has never been built as it stands.** C5's bay is what it is for (its scene: `shot5_placed.py` of 5e8e4790ba): of its 376 ms a frame at eight steps, 205 are the strokes' shader, asked anew at every step for every fragment (`c12/n6-marks-once`, plan M16).

- **How it goes.** `engine.crowd.marks` gives each painted copy that is seen a tile of texels, about one for each pixel that it takes in the middle of the shutter; where all of them don't fit, all are as much coarser. `engine.materials.tiles` (N6's, on `main`) asks the author's shader once for each texel, once a frame. The slabs then read a copy's picture out of its tile, along its way, as they read an image.
- **Which copies:** see-through ones whose shader is a painted surface's, reads neither colours nor values of the vertices, and either looks at no light or says where its light is asked (`ILitAtPlace`). One that looks at the light of its own points stays with the views, since nothing tells a tile what hides a lamp from them.
- **To do next, in this order:** build it; `pld_materials_gpu_test --gtest_filter='PaintedCopies.*'` holds it against 64 moments (written, not run); measure what room the texels and their points take (the first guess is about 100 bytes a texel, 800 MB for 1080p, likely too much); the bay's films against today's, for picture and time, both cameras; then a review and an offer of its own.
