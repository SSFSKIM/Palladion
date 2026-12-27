# Blur of flat drawings that change shape

> C4, 2026-12-27. A proposal with a trial on the processor; no shader yet. The trial's source and all its figures: `docs/doperpowers/ledgers/2026-12-27-c4-changing-forms/`.

**The gap.** With the shutter open a flat drawing is drawn at 8 moments. What moves more than a pixel or two between them shows 8 outlines: a walk drawn in paths, a wing, a turning line, a morph.

**The proposal.** Keep the 8 steps. In a tile where an edge moves more than a pixel within a step, give each of a pixel's 64 sample points its own time in that step as well as its own place, and test it against the edges as they stand at that time. Then mix the pixel as many times as the movement asks for (2, 4 or 8, each time of 64, 32 … 8 points), and take the mean as light. Every other tile is drawn as today.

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

## What it means in `coverage2d`

- **Evaluating:** the outlines at the 9 borders of the steps instead of at their 8 middles. Between two borders a point goes straight. Over an eighth of the shutter that costs nothing visible above: the fast limb's shin turns 9° a step.
- **Pieces** must be the same at both borders, in number and order; a curve gets the larger count of chords. A drawing whose verbs change within the step (a glyph swapped, a trim that passes a corner, a dash that begins) takes today's moment for that step.
- **Bins** hold what an edge sweeps: 1.2 times today's on `rig_drawn`, 1.5 to 2.5 on the fast ones. The tile also needs the winding at its corner at each of the 64 times, since an edge can pass the corner itself. This is the one new piece of bookkeeping and the likeliest place for mistakes.
- **Cover:** the kernels already test 64 points a pixel as a mask, and count windings in bits. A moving edge's test takes each point's time into the two ends.
- **Mixing:** pixels that more than one edged drawing meets are already mixed by their masks. A moving pixel goes the same way, by groups of points, each group mixed in encoded values and the groups averaged as light.
- **Strokes** need nothing of their own once #1104's sides are pieces: a width that changes moves the sides.

No GPU time is measured. The two factors above aren't frame times: tiles without a fast edge, which are most of a frame, stay as they are.

## What it does not cover

1. **Paints go by the step's moment:** a gradient, a picture or the light on a form still stands at 8 places. A smooth paint doesn't show it; a detailed picture that moves by itself does.
2. **Shadows, glows and soft edges** are kept pictures at 8 places. It shows where a step is longer than the blur is wide.
3. **A mean as light needs to know what lies behind.** In a flat frame the background is there. Over 3D or in a layer in the world the overlay hands on one colour and alpha a step, and one such pair can't say "there for half the time". The way I see is two pairs and a share of time where a moving edge passes, twice the overlay's store in those pixels. That is a second step, with its own trial.
4. **Movement that isn't straight within a step:** a wheel's rim at half a turn a frame.

## Next, if this is the way

1. The oracle: the 64 points' times, the corner's winding, and the choice by tile, in `cpp/render/coverage2d`'s processor form. Checked against C9's exact pictures: `rig_drawn`, a limb that swings, an outline that folds over itself.
2. One kernel's test of a moving edge, timed on an L4 against the still one. This decides between points and more moments before anything else is built.
3. Then bins, cover and mixing. C2, `render-research` and `light-transport` are told before the fold's tile word changes.
