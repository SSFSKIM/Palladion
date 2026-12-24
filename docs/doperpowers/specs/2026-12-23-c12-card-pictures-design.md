# Cards as pictures: drawn content standing in 3D

> **Parent:** `C12` (`2026-12-11-below-package-design.md`), beside the kept layers of `N5` (`2026-12-23-n5-kept-layers-design.md`), whose picture it reads. Status: steps 1, 2 and, of step 4, `engine.shutter` are built and timed on an L4, and on by default (`graph::TodayRoots::cards`, off: from their paths), 2026-12-25. Owner: `C12-cards`.

## What it is for

An illustrated film with depth is drawn cards on a 3D stage under a moving camera. `cats`, the first such film by an author who knew nothing of the renderer, takes 25 ms a picture at 1080p on an L4; the aim is 1.6. Every path on a card is its own see-through entry in each pixel it covers, and 27 of 37 ms sort them. A card also takes plain fills only: no gradient, stroke, blend, group, clip or blur.

Afterwards a card costs a pixel at most one read of a picture, and none where a nearer card is opaque; it is painted by the 2D function, so all that works flat works on a card and looks the same; and it keeps its sharpness in perspective and in motion.

## What was counted

`pld-cards-count` (`perf/workloads/cards`), 8 frames spread over each shot, 1080p, cards against cards (3D objects hide some more):

| entries a pixel, mean | branch | echoed | trick | drops |
|---|---|---|---|---|
| today, one a path | 10.5 | 9.3 | 7.1 | 1.9 |
| one a card | 2.6 | 2.9 | 1.5 | 1.4 |
| one a card, none in or behind an opaque tile of 16 x 16 pixels | 0.52 | 0.41 | 0.55 | 0.06 |
| pixels without any entry, then | 54% | 63% | 46% | 94% |

Of 29 cards in `branch`, 17 never change their content and hold nearly all the area; the 12 that change in every frame show on 5% of the picture. All cards of the four shots lie parallel to the picture. What is not cards takes `branch` about 0.9 ms (one run, with the glows made single), so cards have 0.7.

## The design

**1. A card's content is one picture, in the layer's format** (binding). The words of `engine.layer2d` (`layer_layout.h`) have two readers, the flat draw and the 3D view. There is no second painter and no second format. Within a card, draws blend as they do flat, in encoded values. The picture is then laid on what is behind it as light, which is `C4`'s rule 5. *This changes a look:* today a card's see-through paths blend among themselves as light, so a stack of discs falls off differently. It becomes what the same drawing is when flat.

**2. Content that stands still is kept; content that changes is drawn for its picture** (binding that the package decides, never the job). Still means what `N5`'s rule 6 means, by the same function: the content is the same for a stretch of frames around this one. So an edit at second 40 draws again only the frames near it, and a card and a flat layer never disagree. The word (`scene::Card::still`) is in the hashed description, since a kept card and a drawn one have different pixels; it is said only where a frame is described with kept layers, as `N5`'s are. The card's own plane may move.
- *Kept:* `engine.layer2d`, a product for each part, shared by all frames, as in `N5`.
- *Drawn:* `engine.cards2d`, one node a frame, which draws every changing card in view in **one run** of the front passes: each pass has a dispatch for each card, on a ground of its own, and nothing waits between them, so no kernel had to change. One product holds the words of all. A card parallel to the picture is drawn on the frame's own pixels, one cell each, which is exact, a quarter of the cells, and one fetch to read; any other at the density of a kept one.

**3. Cells follow the angle.** The two sizes in a picture's name go up the √2 ladder separately, so a floor or a turned wall has fewer cells along the axis that is foreshortened. Where the scale changes across a card, near and far take different steps of the ladder, each a product of its own. A pixel picks its step from its own footprint, so the choice is a function of the card and the camera. Where it passes from one step to the next, both are read and mixed over a narrow band, so that no line travels across a floor with the camera; how wide the band must be, and what its second read costs, is decided on a scene of fine lines in motion. The steps made for a card are bounded from its corners in view, and a test holds that no pixel asks for another.

**4. One reading rule** (binding). A pixel's footprint on the card is the parallelogram of the map's slopes at its middle. Every cell counts by its place along the footprint's two sides (`N5`'s turned read with a general 2 x 2 matrix in place of a turn), over the sum. Where the footprint is longer than a tile's border allows, which happens only for a skewed one, up to 16 such reads lie along it. Both passes of rule 5 call this one function with the same pixel.

**5. Opaque tiles are surfaces, the rest is read by the resolve** (the split binding, the passes provisional). A pass ahead of the raster goes through the tiles in view of each card. Opaque tiles, joined along a row, become quads of the depth pass, drawn as any opaque surface: they hide what lies behind them, take 3D's shadows and motion, and are coloured once a pixel after hiding is settled. For partly covered ones the pass sets a bit, one for each card in each 8 x 8 pixels that such a tile reaches. Empty ones leave nothing.

The resolve then reads the cards itself. At a pixel with nothing else see-through it takes the cards of its 8 x 8 pixels from the nearest on, finds each one's tile, and lays the read colour on what is behind, until nothing shows through: no list, no entry, no sort. Only where a pixel also has a list, because something curved or crossing is see-through there, do its cards join that list, one entry each on the card's exact plane, in a pass between the raster and the resolve. The first trial put every partly covered tile through the raster into the lists; that took `branch` 1.90 ms where this took 1.17, since writing entries (0.40) and reading them back (0.34) cost more than reading the picture.
- *No seam between the two:* an opaque card holds the samples inside its opaque quads, and the resolve gives the same card only the samples that its own quads do not hold, so nothing counts twice. The colour of both comes from the same read at the pixel's middle. A tile is opaque only if its cells and a border of 3 around it are, so that read has alpha one on either side of the line. For a longer footprint the pass asks the neighbouring tiles as well.
- *Order:* where every card is parallel to the picture, the bits' own order, nearest first, is right at every pixel, and the CPU says so. Otherwise the resolve finds the order at the pixel: it keeps the nearest eight by the depth of their planes at the pixel's middle, lays them, and goes round again behind them while light still comes through, so nothing overflows. Where two of them cross between a pixel's four samples it does so for each sample alone. It costs 0.01 to 0.05 ms in the four shots, whose pictures come out the same byte for byte.
- *More than cards:* whatever is flat and see-through can answer the same three questions at a pixel, which samples it is in, the depth of its plane, and its colour with alpha. `gpu-driven-rendering` adds flat surfaces so (in `reading_room` they are four fifths of the see-through layers); lists remain for what is curved.
- *Colour without alpha:* light and glow have colour where alpha is 0 (#811). A tile is empty only if both are, the resolve and the lists keep a read of alpha 0 with colour, as does `engine.shutter`, and the read does not cut colour to alpha.
- *Two cards that cross, and a card through a mesh,* are decided at each sample by depth, opaque against partly covered included.
- *Cards in one plane* keep the scene's order, the later one in front, as their paths do. Which share a plane is said by the CPU: those whose depths differ by less than 2^-17 of themselves everywhere in view. It then moves each one's depth nearer by steps of 2^-20 of itself, in the matrix of the card's record, so that raster, tile lists and see-through lists all compare the same moved depths and rounding decides nothing.
- *Which cards are pictures today:* those parallel to the picture (`w` changes by no more than 2e-6 of the in-plane scale over it, or under an orthographic camera the tilt is no more than 1e-5), with plain fills. One wholly outside the near and far planes is a picture that shows nothing. A card wider than the grid of parts is read by several records. What `engine.cards2d` cannot draw (folds, a layout the front passes refuse, more than 16 frames' worth of cells) stays with its paths, in the same frame as cards that are pictures.

**6. A card that is lit** is shaded once a pixel, its picture as the surface's colour, by the function that lights surfaces. Today it is shaded once a path.

**7. Motion blur without views of the cards** (binding that a card is read at the shutter's moments; the passes provisional). `engine.shutter` draws two views and looks every instant up in them. A card's place is known exactly at every moment, so no view of it is needed: a pixel asks the cards at the moments themselves. It is the 3D picture's rule for layers. (First built with the cards drawn into both views, which laid them twice and then looked them up at every moment; step 4's table below has what that cost.)
- *Its content is the frame's one.* A card that changes is drawn once for a frame, on the pixels of the first view: only its place moves within a shutter. Between those pixels it is read through Catmull and Rom's cubic, for a linear read there softens lines.
- *Moments:* at (k + 0.5) / 8 of the shutter. A tile of 16 x 16 takes 1, 2, 4 or 8, half a pixel apart while eight reach, each standing for a whole run of the lookup's instants. Where cards go so far that eight places would show as eight copies, a tile takes up to 64; what they let through is still kept at eight moments. Cards that move are read with four linear reads, those at rest exactly.
- *Order by rank.* The cards have one order through the shutter, the nearest first. What a view shows at a pixel is placed by its rank, the number of cards before it; at a pixel whose samples show two things, the nearer one's share, light and rank are kept beside the farther one's. So a solid that travels with a card stays on its side of the card, and a depth is compared once, in the view that measured it, and never between moments.
- *One word for each tile:* no card, cards over all that the views can show there, cards that also hide it, or something that may lie before one of the cards. It is written after the views' motions, from the ranks that the tile's reads can meet, and drops the cards that lie behind a solid all over it. Cards over all: their mean light, and what they let through at each of the eight moments; the lookup multiplies its light by that moment by moment, before the mean, so that a solid's edge which travels with a card gets no fringe. Cards that hide all: no lookup. Among solids or glass (`shaders/regions/shutter_among.slang`): what the views show at up to eight instants is found first, as parts that each have a place among the pixel's cards, nearly always one; then the cards are gone through once, the nearest first, each at all its moments. The two are asked as often as each needs: ground that rests is looked up once under a card that flies. Tiles where neither moves have a kernel of their own. Under an overlay that changes within the shutter, which mixes in encoded values, the cards are asked by instant too.
- *One sheet of glass.* The views' transparent surfaces, and cards that are drawn from paths, are one layer with one depth a pixel. A card that one of these may cut through or pass from front to back, and so be partly nearer and partly farther than the card, would need two layers, and is drawn from its paths as well. The things and the cards are compared by their boxes: their pixels meet, and their depths overlap. So a card inside a glass box, or with a pane standing through it, comes from its paths, and a card wholly before or behind the glass from its picture.
- *Refused:* the frames that `engine.shutter` itself refuses, which are drawn step by step from paths.

Reading a slide once, with a filter stretched along it, would lose what is behind the edge at each instant, so it is not used.

**8. Focus.** A card out of focus is the same content with a blur in its name, on cells of a quarter to an eighth of the blur's radius, so the softer, the fewer cells and the cheaper to read. It is made on the GPU from the sharp picture's own words, averaged down and blurred along each axis, never from the paths again. A parallel card has one blur; a focus pull goes up a ladder of blurs and mixes the two nearest, a leaning card likewise along itself. Its soft rim is one entry a pixel, its opaque middle still a surface, and because it is blurred before it is laid down, what a sharp card hides stays hidden and what a soft one half covers shows through. Which card has which blur is `C4`'s to say, from its distance, the focus and the aperture. This is the second step; the first one reserves the place in the name.

**9. What is asked of the package.** The snapshot's card gains its groups, in the form an overlay step has them, and the word of rule 2. Then strokes, gradients, pictures, blends, clips, masks and groups on a card are no longer refused. A screen-width line or grain fixed to the screen makes a card one that changes.

**10. Its shadow.** The picture's alpha is the card's shape for light as well, but not the camera's picture: that one follows the camera's distance and holds only what is in view, so a shadow made of it would have blocks, change with the camera, and miss a card behind it. A card that casts has a picture for light: whole, at cells that follow from the card's size alone (512 along the longer side to begin with), made when its content changes. It is another name of `engine.layer2d`, in the same words. A ray stops at the card's one quad, reads the tile's word and, where that is neither empty nor opaque, the alpha there; a shadow map drops what is below a level. `3d-light` builds that reader and asks for the mean alpha a tile. Which cards cast is the author's to say (`casts_shadows`, not unless asked).

**11. Entities.** An entry has the card's entity. A frame asked for its entities (selection, checks) draws them as today, path by path, beside the picture.

## What it costs

Measured on an L4 with nothing else on it, 1080p, sharp, the passes of `engine.view3d` alone, kept pictures and parallel cards:

| ms a picture | today | as pictures |
|---|---|---|
| `branch` | 39.0 | 1.23 |
| `echoed` | 38.7 | 1.15 |
| `trick` | 8.28 | 1.03 |
| `drops` | 2.50 | 0.74 |

The clocks dipped in 9 of 123 samples; an earlier run gave `branch` 1.17. Its parts there: 0.26 for the resolve's fixed work, 0.31 for reading opaque cards, 0.35 for the partly covered ones (0.09 to find them, 0.26 to read them), 0.16 for the opaque raster, 0.02 for sorting tiles. Beside the view stand the formula surfaces (0.36), the picture's output (0.10) and the changing cards, whose one run is estimated at 0.3 to 0.6; drawn one run a card, as the trial does, they take 5.7. That makes 1.9 to 2.2 against 1.6. The star fields weigh most in that run: four sky-wide cards of small discs whose opacity alone changes. A card where only opacity or colour changes could keep its coverage.

**Step 2, whole frames.** 1080p, sharp, an L4 with nothing else on it, clocks free, 120 frames, on the 49th's base with its shared formula surfaces; the package itself says what stands still:

| ms a frame, steady | paths | pictures | GPU, with the making of kept pictures spread over the 120 |
|---|---|---|---|
| `branch` | 13.96 | 1.75 | 1.98 |
| `echoed` | 13.09 | 1.70 | 1.89 |
| `drops` | 2.91 | 1.01 | 1.09 |
| `trick` | 9.15 | 4.1 to 5.4 | 1.48 |

`branch`, passes in µs: the resolve 926, the opaque raster 149, the changing cards 240 (`engine.cards2d`: 7 cards take one run of its passes, so 12 dispatches wait for nothing), output 102, sorting and joining 55, formula surfaces 21, lists 58. What is left above 1.6 is the resolve.

`trick` is not the GPU's: it works 27% of the time. Its camera moves along the view, so its cards go up the ladder of sizes at different frames, and each new part is made behind the frames already in flight, while all its readers wait for it. A window of 6 frames gives 1.9 ms, one of 26 gives 3.1, and once no part is new both give 1.5. The frame loop should hand in what makes a product ahead of the frames that don't need it (`N4`); the flat kept layers of a zoom meet the same.

**Step 4, with motion blur.** 1080p, 8 moments from two views, an L4 (`palladion-l4-spot2`), clocks free, 120 frames from frame 500 (`drops`: 400), before the 49th was merged in:

| ms a frame, steady | paths | pictures | GPU |
|---|---|---|---|
| `branch` | 31.3 | 6.0 | 6.6 |
| `echoed` | 29.1 | 5.35 | 5.7 |
| `drops` | 9.0 | 3.9 | 4.3 |
| `trick` | 20.6 | 10.1 | 5.3 |

`branch`, passes in µs: the lookup of the picture 1547, the two views 626 and 663, their layers of cards about 633 each, their motion 393 each, the tiles' lists 107, output 98. So the cards are laid twice and then looked up at every moment.

**What one more card costs.** Cards over the whole picture, one on another, all see-through, sharp, 1080p; the resolve's ms by their number:

| cards | 1 | 2 | 4 | 8 | 16 | 32 |
|---|---|---|---|---|---|---|
| order known to the CPU | 0.32 | 0.44 | 0.69 | 1.20 | 2.37 | 5.16 |
| order found at each pixel | 0.36 | 0.51 | 0.84 | 1.59 | 3.89 | 10.6 |

Eight cards of one flat colour take 0.97 and 1.31, little less than eight full of drawing, so most of the cost is finding a card's record and tile, not reading its cells. With the depth in the record and not worked out at each pixel, 32 flat cards whose order is found at the pixel went from 15.1 to 9.4, and busy ones from 11.9 to 10.6.

**In the 50th** (9f837ffedd, 2026-12-24, L4 `palladion-l4-spot` beside other jobs, so only good for a rough comparison; blurred frames described at two moments):

| ms a frame | paths | pictures | `shutter.picture` of it |
|---|---|---|---|
| `branch` | 18.7 | 11.3 | 8.4 |
| `echoed` | 21.0 | 9.5 | 4.0 |
| `trick` | 13.3 | 11.7 | 4.4 |
| `drops` | 4.5 | 7.6 | 4.3 |

That pass asked every card anew for each of the lookup's instants, up to sixteen times what a tile's cards needed, and kept what four places among them saw. With one walk over a pixel's cards, on an idle L4 (`palladion-l4-spot2`), the line at ffe2d7770a, 120 frames from the same ones:

| ms a frame | paths | pictures before | pictures now | `shutter.picture`, before and now |
|---|---|---|---|---|
| `branch` | 18.0 | 11.1 | 3.1 | 6.2, 0.47 |
| `echoed` | 16.8 | 8.7 | 3.0 | 3.9, 0.31 |
| `trick` | 11.8 | 8.0 | 4.5 (the GPU's 2.2; the rest is the CPU's) | 3.1, 0.28 |
| `drops` | 4.0 | 6.1 | 2.2 | 4.3, 0.42 |

The kernel for tiles where nothing moves gave 0.3 to 0.4 of that by itself: 14% of `echoed`'s tiles are such, among cards. No shot is slower than from its paths any more. Next largest are the light of the cards that lie over everything (`shutter.cards.light`, 0.19 to 0.58) and the views' motion (0.13 to 0.29).

## Risks, and what settles each

- *Many small quads.* A card over the whole picture has 32,000 tiles at 2 cells a pixel. Joined along rows they are a few hundred to a few thousand. Settled by the trial: 0.02 ms to sort them, 0.16 for the whole opaque raster.
- *A first frame after a cut* makes all its kept pictures: about 20 ms for `branch`, by `N5`'s rate. Acceptable in a video; for a preview, several in one run.
- *Text at an angle.* The exact pictures for comparison are today's path-by-path cards for plain fills, which are exact-area, and 64 x 64 samples a pixel for anything else.
- *Memory:* 250,000 tiles for `branch`'s still cards, most of them empty or smooth; `N5`'s mean of 0.4 KB a tile makes 100 MB, and 400 at 4K. Only parts in view are asked for, and the frame loop lets go of what it has not read for longest; a Mac with 16 GB must hold a 4K shot so.
- *Curved rings that let little light through* (`saddle`: 100 surfaces of opacity 0.02) gain nothing here: they are no cards.
- *Small labels* (axis numbers, a formula in space) are the most common cards. Many tiny pictures, each a product, may cost more than their few paths do today: they are timed beside today's, and small still cards share a product, and the products in view stay near a hundred.
- *A card of glows alone* is one read a pixel. Ten cards of one glow each are ten, over all the pixels they cover.

## Order of building

1. GPU trial on `branch` and `trick`: kept pictures and tile lists read by `engine.view3d`, parallel cards alone. It answers the 0.7 ms. If it does not, this page changes before anything else is built.
2. `engine.cards2d`, and the writer's word for what stands still.
3. Any angle: sizes for each axis, steps along a card, the skewed read, against exact pictures, in motion.
4. `engine.shutter`, `engine.lit3d`, Metal.
5. Groups and paints of the package on cards, and the refusals gone.
6. Focus, with `C4`.

Steps 1, 2 and `engine.shutter`'s landed switched off and were switched on together (2026-12-25), after four shots of the owner's films had been compared at 1080p with frames of 64 moments, with 4K frames averaged down, and in motion. A frame that casts a card's shadow, or shows its card in nodes that light two views, still draws it from its paths: that is step 5.

## Accepted when

- `cats` takes 1.6 ms a picture at 1080p on an L4 (with the formula surfaces' node), or a measurement says what stops it.
- A drawing on a parallel card at rest is within 1 of 255 of the same drawing flat over the same ground, in every kind of paint.
- Lines, edges and text at 0, 45, 75 and 85 degrees, near and far, in motion and blurred: mean distance from exact pictures no larger than today's where today draws them, and no step, seam or flicker to be seen enlarged.
- A frame drawn alone has the bytes of the same frame in a sequence, on both backends.
