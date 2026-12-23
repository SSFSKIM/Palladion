# Cards as pictures: drawn content standing in 3D

> **Parent:** `C12` (`2026-12-11-below-package-design.md`), beside the kept layers of `N5` (`2026-12-23-n5-kept-layers-design.md`), whose picture it reads. Status: **proposed**, 2026-12-23; counted on the CPU, no GPU time of it measured yet. Owner: `C12-cards`.

## What it is for

An illustrated film with depth is drawn cards on a 3D stage under a moving camera. `cats`, the first such film by an author who knew nothing of the renderer, takes 25 ms a picture at 1080p on an L4; the aim is 1.6. Every path on a card is its own see-through entry in each pixel it covers, and 27 of 37 ms sort them. A card also takes plain fills only: no gradient, stroke, blend, group, clip or blur.

Afterwards a card costs a pixel at most one entry, and none where it is opaque; it is painted by the 2D function, so all that works flat works on a card and looks the same; and it keeps its sharpness in perspective and in motion.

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

**2. Content that stands still is kept; content that changes is drawn for its picture** (binding that the package decides, never the job). Still means what `N5`'s rule 6 means, by the same function: the content is the same for a stretch of frames around this one. So an edit at second 40 draws again only the frames near it, and a card and a flat layer never disagree. The word is in the hashed description, since a kept card and a drawn one have different pixels. The card's own plane may move.
- *Kept:* `engine.layer2d`, a product for each part, shared by all frames, as in `N5`.
- *Drawn:* `engine.cards2d`, one node a frame, which draws every changing card in view in **one run** of the front passes, each on its own ground of one tile grid, into one product of the same words. A card parallel to the picture is drawn on the frame's own pixels, one cell each, which is exact and a quarter of the cells; any other at the density of a kept one.

**3. Cells follow the angle.** The two sizes in a picture's name go up the √2 ladder separately, so a floor or a turned wall has fewer cells along the axis that is foreshortened. Where the scale changes across a card, near and far take different steps of the ladder, each a product of its own. A pixel picks its step from its own footprint, so the choice is a function of the card and the camera. Where it passes from one step to the next, both are read and mixed over a narrow band, so that no line travels across a floor with the camera; how wide the band must be, and what its second read costs, is decided on a scene of fine lines in motion. The steps made for a card are bounded from its corners in view, and a test holds that no pixel asks for another.

**4. One reading rule** (binding). A pixel's footprint on the card is the parallelogram of the map's slopes at its middle. Every cell counts by its place along the footprint's two sides (`N5`'s turned read with a general 2 x 2 matrix in place of a turn), over the sum. Where the footprint is longer than a tile's border allows, which happens only for a skewed one, up to 16 such reads lie along it. Both passes of rule 5 call this one function with the same pixel.

**5. Opaque tiles are surfaces, the rest one entry** (the split binding, the passes provisional). A pass ahead of the raster goes through the tiles in view of each card and writes two lists of quads: opaque tiles, joined along a row, for the depth pass, and the partly covered ones for the lists. Empty ones are gone. An opaque tile is drawn as any opaque surface, so it hides what lies behind it, takes 3D's shadows and motion, and is coloured once a pixel after hiding is settled. A partly covered tile gives a pixel one entry, on the card's exact plane.
- *No seam between the two:* an entry covers the samples that lie inside its own tile, a surface likewise, so nothing counts twice, and the colour of both comes from the same read at the pixel's middle. A tile is opaque only if its cells and a border of 3 around it are, so that read has alpha one on either side of the line. For a longer footprint the pass asks the neighbouring tiles as well.
- *Colour without alpha:* light and glow have colour where alpha is 0 (#811). A tile is empty only if both are, an entry of alpha 0 with colour is kept by the lists and by `engine.shutter`, and the read does not cut colour to alpha.
- *Two cards that cross, and a card through a mesh,* are decided at each sample by depth, opaque against partly covered included.
- *Cards in one plane* keep their order: an entry is compared with an opaque card by the two planes' own depths, as entries are among themselves today, and opaque tiles of cards in one plane are set apart by their order.

**6. A card that is lit** is shaded once a pixel, its picture as the surface's colour, by the function that lights surfaces. Today it is shaded once a path.

**7. Motion blur.** `engine.shutter` draws two views, not one a step, so a card is read twice a pixel at any number of steps, and no more often for a slide. Its opaque part is a surface there with its own motion, where today everything see-through at a pixel moves with the nearest card. Only frames that the node refuses pay for every step. I estimate twice the card's share of a sharp frame; that is to be measured with the rest, and so is the rim: the entry at an edge and the surface beside it have the same motion, since they lie in one plane. Reading a slide once, with a filter stretched along it, would lose what is behind the edge at each instant, so it is not used.

**8. Focus.** A card out of focus is the same content with a blur in its name, on cells of a quarter to an eighth of the blur's radius, so the softer, the fewer cells and the cheaper to read. It is made on the GPU from the sharp picture's own words, averaged down and blurred along each axis, never from the paths again. A parallel card has one blur; a focus pull goes up a ladder of blurs and mixes the two nearest, a leaning card likewise along itself. Its soft rim is one entry a pixel, its opaque middle still a surface, and because it is blurred before it is laid down, what a sharp card hides stays hidden and what a soft one half covers shows through. Which card has which blur is `C4`'s to say, from its distance, the focus and the aperture. This is the second step; the first one reserves the place in the name.

**9. What is asked of the package.** The snapshot's card gains its groups, in the form an overlay step has them, and the word of rule 2. Then strokes, gradients, pictures, blends, clips, masks and groups on a card are no longer refused. A screen-width line or grain fixed to the screen makes a card one that changes.

**10. Its shadow.** The picture's alpha is the card's shape for light as well, but not the camera's picture: that one follows the camera's distance and holds only what is in view, so a shadow made of it would have blocks, change with the camera, and miss a card behind it. A card that casts has a picture for light: whole, at cells that follow from the card's size alone (512 along the longer side to begin with), made when its content changes. It is another name of `engine.layer2d`, in the same words. A ray stops at the card's one quad, reads the tile's word and, where that is neither empty nor opaque, the alpha there; a shadow map drops what is below a level. `3d-light` builds that reader and asks for the mean alpha a tile. Which cards cast is the author's to say (`casts_shadows`, not unless asked).

**11. Entities.** An entry has the card's entity. A frame asked for its entities (selection, checks) draws them as today, path by path, beside the picture.

## What it costs, expected

| `branch`, 1080p, sharp | ms |
|---|---|
| what is not cards, as measured | 0.9 |
| sorting tiles, opaque quads, lists, reads | 0.3 to 0.5 |
| changing cards, one run | 0.3 to 0.6 |
| making what is kept, over the shot | under 0.1 |

So 1.5 to 2.1 against 1.6. If one run costs its upper figure, the star fields decide it: four sky-wide cards of small discs whose opacity alone changes. A card where only opacity or colour changes could keep its coverage.

## Risks, and what settles each

- *Many small quads.* A card over the whole picture has 32,000 tiles at 2 cells a pixel. Joined along rows they are a few hundred to a few thousand. The first GPU trial times this pass alone.
- *A first frame after a cut* makes all its kept pictures: about 20 ms for `branch`, by `N5`'s rate. Acceptable in a video; for a preview, several in one run.
- *Text at an angle.* The exact pictures for comparison are today's path-by-path cards for plain fills, which are exact-area, and 64 x 64 samples a pixel for anything else.
- *Memory:* 250,000 tiles for `branch`'s still cards, most of them empty or smooth; `N5`'s mean of 0.4 KB a tile makes 100 MB, and 400 at 4K. Only parts in view are asked for, and the frame loop lets go of what it has not read for longest; a Mac with 16 GB must hold a 4K shot so.
- *Small labels* (axis numbers, a formula in space) are the most common cards. Many tiny pictures, each a product, may cost more than their few paths do today: they are timed beside today's, and small still cards share a product if so.
- *A card of glows alone* is an entry a pixel for each glow it does not hold in one picture. Glows of one card are one entry; ten cards of one glow each are ten.

## Order of building

1. GPU trial on `branch` and `trick`: kept pictures and tile lists read by `engine.view3d`, parallel cards alone. It answers the 0.7 ms. If it does not, this page changes before anything else is built.
2. `engine.cards2d`, and the writer's word for what stands still.
3. Any angle: sizes for each axis, steps along a card, the skewed read, against exact pictures, in motion.
4. `engine.shutter`, `engine.lit3d`, Metal.
5. Groups and paints of the package on cards, and the refusals gone.
6. Focus, with `C4`.

Each step lands switched off, as `engine.lit3d` did; one line switches it on after step 5, so that no card changes its look before then. Before that line the owner sees one pair of pictures for rule 1, a stack of see-through discs as light and as encoded values.

## Accepted when

- `cats` takes 1.6 ms a picture at 1080p on an L4 (with the formula surfaces' node), or a measurement says what stops it.
- A drawing on a parallel card at rest is within 1 of 255 of the same drawing flat over the same ground, in every kind of paint.
- Lines, edges and text at 0, 45, 75 and 85 degrees, near and far, in motion and blurred: mean distance from exact pictures no larger than today's where today draws them, and no step, seam or flicker to be seen enlarged.
- A frame drawn alone has the bytes of the same frame in a sequence, on both backends.
