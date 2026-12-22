# C2, engine half: paints, groups and soft effects on the 2D function

Child of `C2` in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, built on `C12`'s `N5` (`2026-12-22-c12-n5-2d-function-design.md`). It covers what the renderer must be able to draw. What an author writes (the SDK's entries) and what an SVG file imports to are `C2`'s other two parts.

## Purpose

An author can light a flat illustration. Today every fill and stroke is one solid colour, so a sky is a stack of bands, a lamp has no glow, a card has no shadow, and a character cannot fade as one object. After this, a 2D scene can use gradients, grain and pictures as paint; group things so that they fade, clip, mask or blend as one; and use soft shadows, glows and blurs. The finished video takes no longer to make than it does now.

That last point is affordable for a measured reason. On the four reference films the new 2D function leaves the L4's GPU about 85% idle at 4K, and the finished file waits for the video encoder. Picture quality can use that time.

## Progress

- [ ] Draft read by `C12` (contracts) and by `C2-shapes-svg` (importer and schema).
- [ ] The owner's answers: the scope of the inside-pixel rule (section "Contracts this touches"), the default interpolation of a gradient, the default light in which a glow spreads.
- [ ] Architectural review.
- [ ] `N5` on `main` (46th landing), which this waits for.

## Acceptance

1. **The target pictures are drawn.** Three frames (`~/.local/share/palladion-illustration-target/`, committed as scenes under `examples/` when they render) come out of `palladion master` as authored, in motion, and the owner accepts them beside the target pictures.
2. **Against a reference.** Every feature agrees with an independent renderer on small fixtures within a tolerance registered before the first comparison, and `C2`'s in-scope `resvg` categories (`paint-servers`, `masking`, and `structure`'s groups) pass at the rate that plan states.
3. **No seams.** Shapes that share an edge show no background between them inside a faded group, under a clip whose edge runs along theirs, and across the edge of an unfiltered group. The fixture on which one colour per pixel gets 94,644 pixels wrong gets none wrong here.
4. **A glow holds still.** A glow or shadow that moves with its object without changing shape is not blurred again, and does not shimmer: along a slow pan its picture, shifted back, differs by at most one code of 255 from the first frame's.
5. **Speed in finished files.** The four films are no slower. Each target scene, moving, reaches the encoder's own limit on the L4 at 1080p and at 4K (GPU time a frame under about 0.5 and 2 ms). Host time a frame grows by less than 0.2 ms on them. A row that misses is explained, not gated (`P1-D8`).
6. **Same results.** A frame is the same bytes on one host whatever draws beside it, in whatever order and on however many workers, kept or drawn afresh. The CPU and GPU executors agree on every paint, group, clip and blend. A blurred image may differ between the two GPUs by one code.
7. **By name.** Content outside the first version (listed below) is refused at build by name, never drawn otherwise.

## Grounding

- `N5` walks a tile's draws in paint order at every pixel (`shaders/coverage2d/coverage2d_compose.slang`), in integers of 2⁻²⁴, and keeps up to six fragments at a pixel where several edges meet. Its tile record has a reserved extension word an entry for this work. Colour is never in the record, so a change of paint keeps the coverage.
- `S1`'s prototype drew each layer into a picture of its own. On the heavy illustration (52 layers, 41 of them drop shadows, 9 blurs, nesting 2) this cost 0.9 / 3.2 ms for the layers and 3.1 / 4.0 ms for the filters on the L4 at 1080p / 4K, and most of the frame on the M2 Pro. The layers' pictures added up to five times the frame's area, and 650 to 700 MB at 4K.
- In the frame loop, a scene whose frames carry some 80 nodes spends about 0.4 ms of host time a frame instantiating and recording them. A node for each layer would cost more than the layers.
- The package's shape for gradients, clips, masks, isolation and blend modes is agreed (the section "The imported tree, and the package schema proposed from it" of `C2`'s plan): definitions are nodes, a use is `{node, place, unit}`, and in the frame description a draw refers to its gradient by value with each stop list held once.
- The root spec (`I4`) composites overlays in sRGB-encoded values and allows linear-light blending as a per-group option.

## Design

### 1. Groups, clips, masks and blends are evaluated where the pixels are **[binding — it decides the tile record, the memory and what a layer costs]**

An unfiltered group gets no picture of its own. Its begin and its end become entries of the tile's list, and the per-pixel walk keeps a small stack: at a begin it sets the current colour aside and starts from transparent; at an end it applies the group's clip or mask, opacity and blend mode, and puts the result over what it set aside. At a pixel where edges meet, every fragment keeps its own stack, so an edge inside a group and an edge outside it stay exact against each other. That is `N5`'s chosen first form ("fragments at every complex pixel"), without the second picture that form was priced with.

*Why not a picture for each group, as `S1` and browsers do:* it costs memory and time by the layer's bounds, not by what a tile shows, and it brings seams back or needs the fragments stored. *What it gives up:* the picture of an unchanged group cannot be kept apart from its surroundings. Its coverage still is, by tile, which is the expensive part.

- **Most tiles must not pay.** A tile folds what it can prove, by rules that are part of the function, so every executor folds alike: a group with full opacity, normal blending and no clip is not there at all; a clip that covers the whole tile is dropped, and one that misses it drops its content; a group with one entry left in the tile folds its opacity into that draw. The cut behind an opaque draw reaches out of a group exactly when the group is folded away.
- **A clip is a filled path with nothing painted,** combined sample by sample with its content. A clip of a blurred image is applied per pixel. A clip that is an axis-aligned rectangle on whole pixels only trims.
- **A mask is an isolated group read as one number,** its alpha or its luminance in a named space.
- **Depth.** The walk holds four levels in registers. A tile that needs more after folding goes to the member that keeps its stack in memory, chosen before recording by the same per-frame choice `N5` already uses.
- **Alpha at the 3D sample positions** follows the same stack: a group of opacity `o` lets through `1 − o(1 − Π)` at each position.

### 2. A blur is drawn from the shapes at the blur's own resolution **[binding — it decides the cost of every soft effect, and what is kept]**

A blur of radius σ holds no detail finer than about σ. So its input is not drawn at the output's resolution and then reduced: the 2D function draws the group's shapes **directly** on a grid `F` times coarser, where `F` is the largest power of two that leaves σ/F at 2.5 or more. The function's exact area at a coarse pixel is the box average a reduction would have computed. The two short passes of a Gaussian run on that grid, and the result is a small picture.

- A glow of 32 px over a whole 4K frame is a 480 × 270 picture: 1/64 of the pixels, 1 MB. A contact shadow of 3 px still runs at full resolution, over the shadow's bounds only.
- *The alternative, a full-size picture reduced afterwards,* is `S1`'s, and is the 3 to 4 ms above.

**The blurred picture is a paint.** Drawing it is a draw whose paint reads that picture, smoothly interpolated. It needs no second compositor, and it can be clipped, faded, tinted and blended like any other draw.

**So each soft effect is a recipe, not a kernel:**

| Effect | Made of |
|---|---|
| Blur of a group | the group's blurred picture, drawn in its place |
| Drop shadow | the blurred alpha, tinted, moved, drawn under the group |
| Glow | one to three blurred pictures of growing σ, added over the group |
| Inner shadow, inner glow | the blurred inverse of the alpha, tinted, clipped to the shape |
| Rim light, clipped shading | no blur: a gradient-painted shape clipped to the body |

*Adding light* is a blend mode of its own (`plus`): colour without alpha. The overlay's stored form can hold it, so a glow also adds over a 3D scene.

**The grid belongs to the object, not to the screen.** It is laid in the group's own space under the linear part of its map, as `N5` builds stroke outlines, and the picture's place on screen is part of the paint. A glow that moves with its object is therefore one kept picture moved by a fraction of a pixel. It is not blurred again and cannot shimmer. A turn or a change of size makes a new one.

**The definition is this method,** with its rounding, not the ideal Gaussian: `S1` measured a reduced Gaussian at 58 dB or better against the ideal one, and the ideal costs seven times the frame. The difference against the ideal is registered with the other tolerances.

### 3. A paint is a place and a table **[binding — both executors, the cards of the 3D view and the cache read one definition]**

A paint maps a pixel's centre to a coordinate, and the coordinate to a colour.

- **Kinds in the first version:** solid; gradients, linear, radial (with a focal point and radius) and conic; a picture (the blurred ones first, an author's raster images on the same path); and grain. Spread is pad, reflect or repeat.
- **Every choice about colour ends before the GPU.** Interpolating in encoded sRGB, linear light or OKLab, premultiplied or not, is resolved into one table of premultiplied encoded colours, with as many entries as keep it within a quarter of a 10-bit code of the chosen curve. The kernel has one way to read a table. A new interpolation space is then a change on the CPU alone.
- **A gradient's coordinate is computed in the function's pinned integer arithmetic,** the square root and the angle included, so the CPU and GPU executors agree and may take turns within a video.
- **Opaque** means that every colour of the table is opaque, and is the one fact about paint the tile record keeps, as today.
- **A gradient on a stroke** is the same paint on the stroke's outline.
- **Grain is a function of the place in the object's space and a seed,** and by default not of time. Grain that changes every frame makes every row of every frame different, so nothing can be held, repeated or encoded in strips. It stays available, by name.

Values are kept at more than 8 bits up to the output, so whether a dark gradient shows bands is decided there: a dither and 10-bit output are measured beside this work (`C12` design, 4.14, item 2).

### 4. One node a level, not one a layer **[binding — host time]**

All blurred pictures of one nesting level are drawn into one shared picture by one node, whose input is the list of them, and blurred together. A frame with 50 shadows adds the same handful of passes as one with a single shadow. A picture that is unchanged since the last frame keeps its place; what to keep, and for how long, follows the loop's existing store.

### 5. What changed, and where it can reach

One function answers both "which part of the frame can this effect touch" and "which rows changed": a blurred picture's bounds are its content's bounds widened by 3σ, and its changed rows are its content's changed rows widened by the same. The first is the region its node states; the second goes into the list of changed rows that lets the encoder skip the rest of the picture. A paint's values enter a row's hash in full. A row is never left out of the list wrongly; one named without need costs bytes only.

## Contracts this touches

- **The package schema** takes the agreed shape and the next free number (40). The frame description gains, by value: paints, stop lists, groups with clip, mask, opacity, blend and isolation, and blurred uses. An absent field means today's behaviour, with today's hashes.
- **`N5`'s tile record:** the extension words, group entries, and a new record version. A tile without groups costs one flags word, as now.
- **`I4`, the match between an overlay's edge and the 3D samples inside a pixel** (the owner's open question, the `C12` design's section 9, item 6a). Groups, clips and blends keep it. A blurred picture gives one alpha a pixel; it changes so slowly there that the four positions read the same value to well under a code. The rule asked of the owner is the general one, together with motion blur: *the match holds up to the last product that still has samples; a pass that gives one value a pixel ends it there.*
- **Blending with what is under the overlay.** In a frame without 3D, the background colour counts as the lowest layer, so `multiply` acts on it as an author expects. Over a 3D scene, `normal` and `plus` are exact. The other modes would need the scene's own pixels; the first version refuses them there by name.

## Outside the first version

Refused by name, each with the place where it attaches:

- **Reading what is behind** (frosted glass): the walk is cut in two at that point, and the lower half becomes a blurred picture.
- **Displacement and mesh warp:** need their input at full size; a node of their own.
- **Groups and soft effects on a card in the 3D world:** need the card drawn to a picture first. Plain gradients on a card come with paint's own row, since the 3D view reads the same definition.
- **Blend modes over 3D** other than `normal` and `plus`: the one-step output pass has the scene's samples and could apply them.
- **Animated grain in strips,** and **patterns** (a picture paint with repeat, once an author's images are in).

## Children

Order follows what each adds to the target pictures; numbers from the pictures and from the count over 880 illustration files go here before the review.

- **P: paints.** Gradients on fills and strokes, grain, the tables, the schema's paint part, the same on cards. *Closes when* the paint fixtures pass on both executors and both GPUs, a frame where only paint changes draws no coverage, and the four films are no slower.
- **G: groups.** The stack, clips, masks, opacity, blend modes, the folds. *Blocked by* nothing in P but shares the compose shader with it, so one accountable owner takes both or they agree on the entry layout first. *Closes when* acceptance 3 and 6 hold, with nesting past the register depth in the fixtures.
- **B: blurred pictures.** The coarse drawing, the Gaussian, the shared picture, the picture paint, `plus`, the recipes' rows and regions. *Blocked by* P's paint record. *Closes when* acceptance 4 holds and the target scenes' speed is reported.
- **I: raster images as paint,** colour-managed from their tags. *Blocked by* B's picture paint.
- **Whole:** the target scenes in `examples/`, speed rows on the L4 and the mini, the owner's look at them.

`C2-shapes-svg` maps imported files onto the same records; the SDK's entries follow the owner's order for `C2`.

## Risks

- **The walk gets slower for everyone.** Paint kinds and the stack sit in the hottest loop. The plain walk stays a permutation of its own, chosen by tile list, and the four films are the check.
- **Register pressure:** six fragments by four levels is 24 colours. If that spills on either GPU, complex pixels inside deep groups take a pass of their own; they are a small share.
- **A small group with a wide blur far outside the frame** still colours the frame's edge. Bounds are cut after widening, never before.
- **Changing size keeps remaking glows** under a zoom. The cost is bounded by the coarse grid; if a zoom shows a step where `F` changes, the grids on both sides are blended across it.
