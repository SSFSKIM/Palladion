# C2: a blur whose width grows over the picture

Child of `2026-12-23-c2-paints-groups-effects-design.md` (its sections 2 and 5: a soft effect's picture at the blur's own resolution, drawn by the card where it changes). Written by `light-transport`, 2026-12-26, after the Palladion-advisor's first point on soft pictures and `C2-rigs`' figures for cast shadows. Status: designed, not built.

## What it is for

A shadow is crisp where its caster stands and soft where it ends; a lock's shadow is crisp at the hairline; a reflection on a floor, a mist, a far part of a flat scene lose their edges with distance. Today each has one width all over, or two whole pictures faded over each other by hand, which shows both edges at once.

**The primitive:** `SoftPicture` gets a growth: its width at a point `p` of the source's space is `blur_sigma * max(0, (a + g . p) / (1 + h . p))`, five numbers that animate like any other. With `h` zero the width is affine, which is a sheet seen straight on; a sheet seen in perspective needs `h` (from `C2-shapes-svg`: the way a shadow has come is affine on the floor, the place on the floor is a projective map of the drawn place, and the width shrinks once more with the floor's distance; exact for a far lamp, near enough for one at a place). It is what the point that is looked at gathers from (a receiver's width), which is what a shadow, a reflection and a lens out of focus all are.

**What else it opens:** any glow, blur, inner shadow or softened group whose softness runs along it: tilted focus over a map or a page, a title that comes into focus from the left, smoke that thins out, a ground's marks that lose their edges toward the horizon.

**Where it ends:** the width is one affine function over another in the source's plane, positive below; past the horizon, where the lower one is not positive, the picture is empty. A blur along one axis alone, or more than 16 times as wide along one as along the other, stays at most 900 pixels wide. A shadow that climbs a wall is two pieces, each clipped to its side and with its own numbers. A width given by a picture (depth, a painted mask) needs no other pictures and no other mix, only another rule for which parts of them are made; it is left for when somebody has a scene for it.

## What a rig asks for (`C2-rigs`, 2026-12-26)

- A figure's shadow under a near lamp: 0 at the foot to 60–100 pixels of sigma at the head over 500–900 pixels at 1080p, linear along the shadow, constant across. Under the sun .005 of the length.
- A lock's shadow on a brow: 0 to 5–15 pixels at its tip.

## Design

- **[binding: the picture, and what is kept] It is a mix of two neighbouring widths out of a fixed ladder.** The ladder's steps are a factor of the square root of 2 apart, counted from a fixed width in the source's units, so that a growth that animates, or a camera that pushes, asks for the same pictures. At a point the two steps beside its width are mixed by the width's logarithm. Against the true Gaussian a straight edge is then off by at most 1.2 codes of 255 (mixed by variance 2.1; with steps of 2 it would be 4.6 and 8.0). The mix is continuous in the point and in the numbers, so nothing pops.
- **A step is made only where it is read:** the strip of the source's plane whose widths lie within a step of it, and the reach of its own blur round that. Lines of equal width are straight for the ratio too (`a + g . p = w (1 + h . p)`), so a strip is a convex piece between two of them. The strip's length goes with the width and so does a cell, so a step has about as many cells along the growth as the next: a shadow of 900 by 200 pixels with 0 to 100 of sigma is 144 thousand cells in 19 steps as built, against 2 million pixels of a frame, and 265 thousand at 4K (its crisp end lies on the frame's own pixels).
- **At the crisp end** the ladder stops at a quarter of a pixel of the output, and below it the picture without a blur is mixed in by the width's square, which is what a blur of that size is today. The foot of a shadow is the content's own edge. The step at which it stops changes in a push; at half a pixel a dot of a pixel would jump by 25 codes for it, at a quarter by one.
- **A content is drawn once for several steps** (`CellsJob::drawn`). Those on the output's own pixels lie on one grid and share one drawing. The others go by fours of the ladder: the first two lie on cells of a third of the first one's width, the next two on cells of twice that, which are the means of two by two of the finer ones. So a drawing is the content on the finest cells that its steps need, over all of their windows: four strips that grow with their widths take about twice the cells of four drawings of their own, and a fourth of the lay-outs, uploads and passes, which is where the time was. Eight steps to a drawing would take three times the cells of a thin shadow, and ten times those of a growth over a whole frame. It is no rule of the device: the processor makes a step's cells out of the same drawing.
- **Each step is a picture as they are now** (`CellsJob` with its window): kept by its name where it rests, drawn by `engine.soft2d` where it changes, the processor's where that refuses. The device takes the ones on the output's own pixels too, of a blur of one width as well: two passes of up to 17 weights a side, which may lie along a slanted line. New is only that a paint reads two of a list and mixes them, on the processor (the definition) and in the kernels, by the same integers.
- **Who else can read it.** The ladder belongs to a picture and the places it is read at, not to the paint: `FormCaster.softer` (the sheets of `c2/ground`, a ladder of whole pictures with steps of 2, seven to a caster) is to read this one instead once both stand. So which part of a step is made is asked with a region and a range of widths, and not worked out inside the paint.
- **What a tile is told** comes from the steps that can be read in it.

## Shown when it is built

1. Against a numeric convolution with the growing width: a straight edge along, across and aslant of the growth, a corner, a disc, at growths up to a sigma of a third of the length: 2 codes at most from 1.5 pixels of width on, 3 where a thing is no larger than its blur (any mix of two widths by one number is that far off there; by the logarithm least), and what the narrow pictures allow below.
2. A push, a turn and an animated growth: no pixel steps by more than it does with one width.
3. The card's cells and frames are the processor's, bit for bit.
4. A growth of 0 is today's blur, byte for byte, and costs what it does.
5. The scholar with a lamp's shadow by the rig, looked at in motion; its processor time a frame within half a millisecond of the same shadow with one width. **Missed as built** (C2-rigs, 2026-12-27, an L4 alone, whole films whose caster changes every frame, all processor threads together, against two pictures of one width): a boy who walks 4.7 -> 8.3 ms at 1080p and 4.9 -> 11.4 at 4K, with three lamps 6.8 -> 13.6 and 9.0 -> 21.6. In the code each step lays out and draws the whole content again, and the steps narrower than the card draws are the processor's. In the parts of it that need no card (`pld-soft-film-times`, one thread of a busy 48-core machine, microseconds a frame before and after a content was drawn once for its steps, the narrow ones on the card, and tiles asked once where a box covers them all): the boy at 1080p 2,030 -> 1,110 beside 680 -> 580 of the two widths, at 4K 3,970 -> 2,300 beside 1,860 -> 1,220; three lamps at 1080p 5,390 -> 2,230 beside 1,200 -> 900, at 4K 9,830 -> 4,140 beside 3,440 -> 1,900. What a card's film takes with it is not measured yet.

## Order

Schema and description (`blur_growth`, one field), the processor's paint and its tests against the convolution, the ladder's windows, the kernels, tiles, then `P.CastShadow` and the rigs' forms with `C2-rigs`.
