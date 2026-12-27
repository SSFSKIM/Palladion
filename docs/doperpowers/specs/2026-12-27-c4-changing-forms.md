# Blur of flat drawings that change shape

> C4, 2026-12-27. A proposal with a trial on the processor; no shader yet. The trial's source and all its figures: `docs/doperpowers/ledgers/2026-12-27-c4-changing-forms/`.

**The gap.** With the shutter open a flat drawing is drawn at 8 moments. What moves more than a pixel or two between them shows 8 outlines: a walk drawn in paths, a wing, a turning line, a morph.

**The proposal.** Keep the 8 steps. In a pixel whose edges move more than half a pixel within a step, give each of its 64 sample points its own time in that step as well as its own place, and test it against the edges as they stand at that time. Then mix the pixel as many times as the movement asks for (2, 4 or 8, each time of 32, 16 or 8 points), and take the mean as light. Every other pixel is drawn as today. Up to 8 mixings is the default, up to 4 the option for speed (the coordinator, 2026-12-27).

In general terms this is coverage in space and time by the points that the kernels already count. So it holds for any fill or stroke under any movement, and for whatever later becomes an edge.

## Why not the cover averaged along the way

The first idea was to average each edge's signed area over its straight way through the step. The trial computes that average nearly exactly, and it still falls short for two reasons:

1. **A share of time is not a share of area.** Cover is mixed in encoded values, as edges are to be; instants are averaged as light. A dark limb that is on a pixel for half a step gives a cover of .5, which mixed as area is far too dark. This makes most of the error: rms 3.6 codes where 8 moments have 5.1. Mixing it as light instead mends a single form (1.0) but lets the background through where two forms touch (4.7, worse than today), since it no longer knows which was there when.
2. **Winding must be held to 0 or 1 at each instant,** as C2 said. A form that passes over itself is off by more than 4 codes in 79 % of its pixels.

A ramp widened by the movement is an approximation of the same average, so it has the same two faults.

Points with times have neither. Each point has one winding at one time, and all drawings, clips and groups of the pixel are asked at the same points and times, so two forms that touch still meet.

## The trial

True pictures: 2,048 instants with exact areas; for `rig_drawn`, C9's exact picture (the trial's own agrees with it to rms .05). Error in codes of 255 over the pixels that the drawing reaches: rms / largest. "Edges" is how many tests of an edge against a tile, "mixing" how many times a drawing is laid on a pixel, both against 8 moments, and both for the drawn tiles alone. A moving edge's test is counted as 2.2 still ones, which is an estimate. For points, a pixel that looks the same at all 64 times counts as mixed once; for the rival all pixels of a tile count, though it could leave such pixels out as well.

| | 8 moments | area along the way | more moments by tile, 1 px | points, to 4 mixings | points, to 8 |
|---|---|---|---|---|---|
| `rig_drawn`, frame 40, open all the frame | 2.9 / 29 | 1.6 / 12 | .36 / 8, edges ×4.4, mixing ×4.2 | **.45 / 8, ×2.3, ×1.5** | .44 / 8, ×2.3, ×1.9 |
| a limb, to 4 px a step | 3.7 / 40 | 2.2 / 18 | .34 / 7, ×2.9, ×2.7 | .52 / 7, ×2.0, ×1.3 | the same |
| a limb, to 30 px a step | 5.1 / 49 | 3.6 / 19 | .27 / 7, ×52, ×35 | .71 / 4, ×4.6, ×3.4 | **.36 / 4, ×4.6, ×5.7** |
| a figure of five limbs, fast | 5.3 / 37 | 3.7 / 19 | .24 / 5, ×40, ×31 | .74 / 7, ×4.2, ×3.9 | .41 / 7, ×4.2, ×7.2 |
| a line 2 px wide, 10 px a step | 5.3 / 11 | 1.9 / 2 | .05 / 0, ×24, ×23 | .73 / 2, ×3.3, ×2.9 | .16 / 1, ×3.3, ×4.9 |
| a line that turns | 5.3 / 12 | 2.2 / 6 | .07 / 1, ×77, ×71 | .83 / 3, ×5.3, ×3.7 | .40 / 4, ×5.3, ×5.8 |
| a bar 6 px wide, 20 px a step | 6.2 / 10 | 2.8 / 3 | .03 / 0, ×70, ×53 | .91 / 1, ×4.8, ×4.7 | .30 / 1, ×4.8, ×8.8 |
| a morph, star to square | 5.8 / 44 | 3.1 / 16 | .08 / 1, ×20, ×16 | .59 / 5, ×3.5, ×2.3 | .35 / 5, ×3.5, ×3.5 |
| a ring with a hole | 6.0 / 19 | 4.9 / 12 | .02 / 0, ×50, ×35 | .99 / 3, ×4.4, ×3.4 | .37 / 2, ×4.4, ×6.0 |
| two forms that touch | 4.4 / 19 | 3.0 / 7 | .08 / 0, ×22, ×21 | .64 / 2, ×3.2, ×3.3 | .30 / 2, ×3.2, ×5.5 |
| still edges under a moving line | 3.6 / 11 | 1.3 / 2 | .02 / 0, ×27, ×19 | .58 / 2, ×2.4, ×2.1 | .20 / 1, ×2.4, ×3.3 |

At rest nothing changes. A limb at under a pixel a step has .47 / 7 today, which is where the slow and fast cases end up too.

One case has no fair figure: a path of two limbs that cross. The trial's true picture adds the areas of two edges that lie on one another, so single pixels at the hip differ by 76 where nothing is wrong with the points. Elsewhere it behaves as the others do.

**Against the plain rival, more moments in the tiles that need them.** It is as good or better in every row, needs no new arithmetic, and near ordinary speeds costs little more: 4.4 against 2.3 on `rig_drawn`. But its price grows with the speed, 20 to 77 times on fast things, and held to a fixed most it shows outlines again. The price of points hardly grows: an edge is tested once a step however fast it goes, and mixing ends at 8. My pick is points. **The rival becomes the better one** if the kernel's test of a moving edge turns out to cost four or more still ones.

The default would be up to 8 mixings, with 4 as the option for speed.

## Where points take over from areas

By pixel and drawing, not by tile, and at **half a pixel a step**. An edge that turns, so that its speed grows from 0 to 2 px a step along it, against the truth, in the pixels of the edge (rms / largest):

| px a step | area at 8 moments | points | the change at .5 |
|---|---|---|---|
| under .12 | .15 / 0 | .71 / 2 | .15 / 0 |
| .25 to .38 | .60 / 2 | .79 / 3 | .60 / 2 |
| .38 to .50 | .87 / 2 | .94 / 4 | .87 / 2 |
| .50 to .62 | 1.23 / 3 | .84 / 4 | .84 / 4 |
| .88 to 1.0 | 2.05 / 7 | .78 / 5 | .78 / 5 |
| 1.9 to 2.0 | 5.15 / 18 | .93 / 6 | .93 / 6 |

The two errors are equal at .5, so at the change neither side is off by more than about 1 code rms, and a pixel that goes over from one frame to the next moves by that much. Mixing the two between .4 and .8 gains nothing that can be told apart (.80 to .91), so there is no overlap to build. At 1 px, which I had first, the two differ by 2 codes rms and up to 8, which could flicker.

An edge that rests must stay with areas even beside a fast one: by points an edge at rest is off by 1.6 to 3.1 codes rms, and at exactly 45° by 13. So the choice can't be the tile's.

The figures in the table above are with a change at 1 px and by tile. By pixel at .5 more pixels count as moving and fewer in each tile; the timing will show which way that goes.

## Longer steps where all is fast

Edge tests and bins cost per step, mixings per step and time. The same points in fewer steps, steps × mixings (rms / largest):

| | 8 × 8 | 8 × 4 | 4 × 16 | 4 × 8 | 2 × 16 |
|---|---|---|---|---|---|
| a bar, a ring, two that touch | .30 to .37 / 2 | .64 to .99 / 3 | .41 to .50 / 2 | .68 to 1.0 / 3 | .8 to 1.1 / 4 |
| a line that turns | .40 / 4 | .84 / 3 | .54 / 9 | .89 / 7 | 1.1 / 20 |
| a morph | .35 / 4 | .59 / 5 | .56 / 7 | .72 / 6 | 1.0 / 13 |
| the limb, the figure | .41 / 7 | .73 / 7 | 1.1 / 26 | 1.1 / 24 | 3.3 / 78 |

So for what goes straight, 4 steps are worth as much as 8 at the same number of mixings, with half the edge tests; at a joint that turns fast they are wrong. Which of the two a drawing is, is known when it is evaluated: how far the border in the middle lies from the straight way between its neighbours. Where that is under a quarter of a pixel, two steps become one. This is a second gain, for after the first timing: it changes which steps a tile has, so the bins must be shaped to allow it.

## What a step hands on

Over 3D and in a layer in the world the background is known only later, and there our films need this most. The overlay hands on one colour and alpha a step today. Tried with the background put in afterwards (rms / share of pixels off by more than 4 codes):

| behind it | | one pair | two pairs and a share | three | all 8 mixings |
|---|---|---|---|---|---|
| a limb | bright | 3.6 / 31 % | .50 / 0 | .41 / 0 | .41 / 0 |
| | dark | 2.6 / 11 % | .44 / 0 | .35 / 0 | .35 / 0 |
| two limbs that cross | bright | 4.6 / 46 % | .76 / 0 | .57 / 0 | .56 / 0 |
| | dark | 14 / 72 % | 2.9 / 10 % | 2.1 / 3 % | 2.0 / 3 % |
| the figure | bright | 3.7 / 29 % | .57 / 0 | .43 / 0 | .43 / 0 |
| | dark | 7.9 / 49 % | 1.3 / 2 % | .76 / 1 % | .73 / 0 |
| a thin line that turns | bright | 2.2 / 3 % | .56 / 0 | .41 / 0 | .40 / 0 |

- **One pair throws most of the gain away.** On a dark ground two crossing limbs are then as wrong as with 8 moments or worse.
- **Two pairs and a share of time do it,** also where three or four states occur: there the two nearest are put together. A third pair gains .1 to .8 rms and isn't worth half as much store again.
- How the two are chosen: the first mixing, then the one farthest from it in colour and alpha; every other joins the nearer. Within a pair the mean is taken in encoded values, as area is.
- **So the hand-over must hold,** for a pixel with a moving edge: two colours with alpha, each with its four 3D positions, and one share (8 levels). For all others what it holds now. A tile says which of the two it is. The flat frame needs none of it, since it knows its background and hands on the finished light as one opaque colour.
- What reads it: the composite, for each class of steps that share an overlay, resolves both and takes their mean as light by the share. The 3D of that step is taken as one moment, so a limb in front of a fast solid has the correlation of the step and no finer one.

I give this to `light-transport` before anything is fixed.

## What it means in `coverage2d`

- **Evaluating:** the outlines at the 9 borders of the steps instead of at their 8 middles. Between two borders a point goes straight. Over an eighth of the shutter that costs nothing visible above: the fast limb's shin turns 9° a step.
- **Pieces** must be the same at both borders, in number and order, as two of the 8-word records that C2 and `render-research` agreed on, not a new form; a curve gets the larger count of chords. A drawing whose verbs change within the step (a glyph swapped, a trim that passes a corner, a dash that begins) takes today's moment for that step.
- **Borders are shared:** a border is evaluated once and used by the step on either side. The first and the last of a frame are at the film's own times, so that a frame drawn alone is the film's (C2).
- **"Filled" means at all 64 times,** clips and masks included, so that the kernels for tiles that one paint fills need no change (C2). An entity id is taken at the step's own moment, as now.
- **Bins** hold what an edge sweeps: 1.2 times today's on `rig_drawn`, 1.5 to 2.5 on the fast ones. The tile also needs the winding at its corner at each of the 64 times, since an edge can pass the corner itself. This is the one new piece of bookkeeping and the likeliest place for mistakes.
- **Cover:** the kernels already test 64 points a pixel as a mask, and count windings in bits. A moving edge's test takes each point's time into the two ends.
- **Mixing:** pixels that more than one edged drawing meets are already mixed by their masks. A moving pixel goes the same way, by groups of points, each group mixed in encoded values and the groups averaged as light.
- **Strokes** need nothing of their own once #1104's sides are pieces: a width that changes moves the sides.

No GPU time is measured. The two factors above aren't frame times: tiles without a fast edge, which are most of a frame, stay as they are.

## What it does not cover

1. **Paints go by the step's moment:** a gradient, a picture or the light on a form still stands at 8 places. A smooth paint doesn't show it; a detailed picture that moves by itself does.
2. **Shadows, glows and soft edges** are kept pictures at 8 places. It shows where a step is longer than the blur is wide.
3. **Movement that isn't straight within a step:** a wheel's rim at half a turn a frame.

## Next

1. **The oracle:** the points' times, the corner's winding, and the choice by pixel, in `cpp/render/coverage2d`'s processor form. Against C9's exact pictures: `rig_drawn`; a limb that swings; an outline that folds over itself; two limbs of one path that cross, with a true picture sampled by many points; a shape clipped by its own moving outline, and two such whose shares add to 1 (C2's, for `Transform(as_one=True)`).
2. **The timing on an L4** of the whole, clocks held and the tile lists in it: `rig_drawn` 40 and the figure of five limbs at 1080p, for today's 8 moments, points to 4 and to 8, and more moments by tile, all in one program.
3. Bins, cover and mixing in the kernels, on the heads of #1104, #1113 and #1119; then the hand-over, with `light-transport`.

**What would be too dear, set before the timing:** more than 1 ms added to a frame like `rig_drawn` at 1080p, or anything measurable on a frame in which nothing moves by more than half a pixel a step. And if a moving edge's test costs four still ones or more, the rival is built instead.
