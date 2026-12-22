# C2, engine half: paints, groups and soft effects on the 2D function

Child of `C2` in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, built on `C12`'s `N5` (`2026-12-22-c12-n5-2d-function-design.md`). It covers what the renderer must be able to draw. What an author writes (the SDK's entries) and what an SVG file imports to are `C2`'s other two parts.

## Purpose

An author can light a flat illustration. Today every fill and stroke is one solid colour, so a sky is a stack of bands, a lamp has no glow, a card has no shadow, and a character cannot fade as one object. After this, a 2D scene can use gradients, grain and pictures as paint; group things so that they fade, clip, mask or blend as one; and use soft shadows, glows and blurs. The finished video takes no longer to make than it does now.

That last point is affordable for a measured reason. On the four reference films the new 2D function leaves the L4's GPU about 85% idle at 4K, and the finished file waits for the video encoder. Picture quality can use that time.

## Progress

- [x] (2026-12-22) Draft read by `C12` (contracts) and by `C2-shapes-svg` (importer and schema, with the count below); both folded in.
- [x] (2026-12-22) Read by `N5` against its code: a set of fragments a level, a kernel for tiles with groups, windows for the coarse pictures; folded in.
- [ ] Read by the 3D view (paints on cards).
- [ ] The owner's answers: the scope of the inside-pixel rule (section "Contracts this touches"), the default interpolation of a gradient, the default light in which a glow spreads.
- [ ] Architectural review.
- [ ] `N5` on `main` (46th landing), which this waits for.

## Acceptance

1. **The target pictures are drawn.** Three frames (`~/.local/share/palladion-illustration-target/`, committed as scenes under `examples/` when they render) come out of `palladion master` as authored, in motion, and the owner accepts them beside the target pictures. Two imported Commons files join them, read from `S2`'s manifest and not committed: `Anime_Girl.svg`, a finished character with 347 blurs from very narrow to wide, and `Saltwater_Limpet_Diagram-en.svg`, the worst count, with 600 narrow blurs of which 467 sit under a clip. They wait for the importer.
2. **Against a reference.** Every feature agrees with an independent renderer on small fixtures within a tolerance registered before the first comparison, and `C2`'s in-scope `resvg` categories (`paint-servers`, `masking`, and `structure`'s groups) pass at the rate that plan states.
3. **No seams.** Shapes that share an edge show no background between them inside a faded group, under a clip whose edge runs along theirs, and across the edge of an unfiltered group. The fixture on which one colour per pixel gets 94,644 pixels wrong gets none wrong here.
4. **A glow holds still.** A glow or shadow that moves, turns or grows with its object, or under a camera push, is not blurred again and does not shimmer: along a slow pan its picture, shifted back, differs by at most one code of 255 from the first frame's.
5. **Speed in finished files.** The four films are no slower. A sky over the whole frame and the target scenes have rows of their own. Each target scene, moving, reaches the encoder's own limit on the L4 at 1080p and at 4K (GPU time a frame under about 0.5 and 2 ms). Host time a frame grows by less than 0.2 ms on them. On the M2 Pro, where authors preview and the GPU is what a frame waits for, a row gives each target scene's time at 1080p and names the dearest effect. A row that misses is explained, not gated (`P1-D8`).
6. **Same results.** A frame is the same bytes on one host whatever draws beside it, in whatever order and on however many workers, kept or drawn afresh. The CPU and GPU executors agree on every paint, group, clip and blend. Where a kept picture lies in memory, and whether it was kept at all, never reaches the bytes. A blurred image may differ between the two GPUs by one code.
7. **By name.** Content outside the first version (listed below) is refused at build by name, never drawn otherwise.

## Grounding

- `N5` walks a tile's draws in paint order at every pixel (`shaders/coverage2d/coverage2d_compose.slang`), in integers of 2⁻²⁴, and keeps up to six fragments at a pixel where several edges meet. Its tile record has a reserved extension word an entry for this work. Colour is never in the record, so a change of paint keeps the coverage.
- `S1`'s prototype drew each layer into a picture of its own. On the heavy illustration (52 layers, 41 of them drop shadows, 9 blurs, nesting 2) this cost 0.9 / 3.2 ms for the layers and 3.1 / 4.0 ms for the filters on the L4 at 1080p / 4K, and most of the frame on the M2 Pro. The layers' pictures added up to five times the frame's area, and 650 to 700 MB at 4K.
- In the frame loop, a scene whose frames carry some 80 nodes spends about 0.4 ms of host time a frame instantiating and recording them. A node for each layer would cost more than the layers.
- The package's shape for gradients, clips, masks, isolation and blend modes is agreed (the section "The imported tree, and the package schema proposed from it" of `C2`'s plan): definitions are nodes, a use is `{node, place, unit}`, and in the frame description a draw refers to its gradient by value with each stop list held once.
- What illustrations use, counted by `C2-shapes-svg` in 50 Wikimedia Commons files and 257 Fluent emoji (573 more emoji files use only flat fills):

| | Commons, of 50 files | Fluent, of 257 files |
|---|---|---|
| Gradients | 34 | 257 |
| Blurs, shadows, inner shadows | 12 (1,289 groups) | 227 (1,745 groups) |
| Group opacity, on more than one path | 1,000 groups | none |
| Clips, one shape each | 13 | 29 |
| Masks | 5 | 4 |
| Blend modes | none | 3 |

  In the Commons files blurs are narrow and many: 0.14% of the picture's height at the median (1.5 pixels at 1080p), 15 a file at the median, 347 at the 90th percentile. In the Fluent files they are wide and few: 0.8% at the median, 3% at the 90th percentile, 7 and 17 a file. Nine in ten filtered groups in the first set, and seven in ten in the second, hold a single path.
- The root spec (`I4`) composites overlays in sRGB-encoded values and allows linear-light blending as a per-group option.

## Design

### 1. Groups, clips, masks and blends are evaluated where the pixels are **[binding — it decides the tile record, the memory and what a layer costs]**

An unfiltered group gets no picture of its own. Its begin and its end become entries of the tile's list, and the per-pixel walk keeps a small stack. At a pixel where edges meet, `N5` holds a set of fragments: groups of samples that share a colour. **Each level has a set of its own.** A begin puts the current set aside and starts with one transparent fragment. An end applies the group's fragments, one after another, to the set below, each on its own samples, with the clip or mask, the opacity and the blend mode. Edges stay exact by sample across the group's border, and every level follows today's rules for joining fragments unchanged.

*Why not a stack inside each fragment:* two fragments could then join only where their colours agree at every level below, so they would run out sooner, and "the nearest colour", the rule when all six are taken, would have no meaning.

*Why not a picture for each group, as `S1` and browsers do:* it costs memory and time by the layer's bounds, not by what a tile shows, and it brings seams back or needs the fragments stored. *What it gives up:* the picture of an unchanged group cannot be kept apart from its surroundings. Its coverage still is, by tile, which is the expensive part.

- **Most tiles must not pay.** A tile folds what it can prove, by rules that are part of the function, so every executor folds alike: a group with full opacity, normal blending and no clip is not there at all; a clip that covers the whole tile is dropped, and one that misses it drops its content; a group with one entry left in the tile folds its opacity into that draw. The cut behind an opaque draw reaches out of a group exactly when the group is folded away.
- **A clip is a filled path with nothing painted,** combined sample by sample with its content. A clip inside a clip is one more level. A clip made of several shapes is united on import where it does not change with time, and refused by name where it does; none of the counted files has one. A clip of a blurred picture is applied per pixel. A clip that is an axis-aligned rectangle on whole pixels only trims.
- **A mask is an isolated group read as one number,** its alpha or its luminance in a named space.
- **Tiles that still hold a group after folding have a list and a kernel of their own.** State carried through the plain kernels costs every tile: on the L4, state carried across batches cost a third of their speed. In the groups' kernel three levels set aside fit in 14 KB of group memory. A deeper tile goes on to the next list, whose kernel keeps its stack in a buffer. That is `N5`'s existing way for a tile a kernel cannot take, and it cannot be decided before recording, because only the GPU knows what folding leaves. So the GPU executor draws every group itself, and one deep tile never sends a frame to the CPU.
- **Begin and end entries** pass through the walk's batches of 32, and both shortcuts behind an opaque draw, the tile's and the pixel's, stop at a begin.
- **Alpha at the 3D sample positions** follows the same stack: a group of opacity `o` lets through `1 − o(1 − Π)` at each position.

### 2. A soft effect's picture belongs to the object, at the blur's own resolution **[binding — it decides the cost of every soft effect, and what is kept]**

A blur of width σ holds no detail finer than about σ. So its input is not drawn at the output's resolution and then reduced: the 2D function draws the group's shapes **directly** on a coarse grid laid in the group's own space, with cells of σ/3. The function's exact area in a cell is the average a reduction would have computed. Two short passes of a Gaussian run on that grid, and the result is a small picture.

*What the 2D function needs for it:* today its front passes assume one picture a step, with its origin at the frame's corner. A draw gets a window of tiles and an offset by whole tiles of its own, so that all missing pictures go through one dispatch. The offset is added after the points are snapped to the grid, never to the map before it, and a picture kept in blocks is snapped in the whole picture's coordinates; so no byte depends on where a picture lies, and no seam shows between blocks. Strokes get outlines of their own for the coarse grid.

**The blurred picture is a paint.** Drawing it is a draw whose paint reads that picture through the draw's own map. It needs no second compositor, and it can be clipped, faded, tinted and blended like any other draw.

Because the grid is the object's and its cells follow only σ:

- **The camera does not remake it.** A pan, a turn, a push-in and a change of the object's size all read the same picture. It is made again when the group's own content or σ changes.
- **It costs the same at 1080p and at 4K.** A glow of 32 pixels over a whole 4K frame is a 360 × 203 picture.
- **Every blur wider than 1.5 pixels has the same kernel,** three cells wide, whatever its σ.

A picture that reaches far beyond the frame, such as a blurred background under a push-in, is kept in blocks, and only the blocks a frame reads are drawn.

*The alternative, a full-size picture blurred for each frame,* is `S1`'s, and is the 3 to 4 ms above.

**Reading it.** The shader addresses cells by the picture's own whole numbers and interpolates by itself, with a quadratic B-spline over 3 × 3 cells; a hardware sampler rounds by where the picture lies in a shared texture. The spline and the cell widen the blur by a known amount, which the kernel's σ gives back. On a computed edge, bar and thin line at full contrast the result is within 0.9 of a code of 255 of the ideal Gaussian; bilinear reading of the same picture is within 1.9.

**Narrow blurs.** Cells of σ/3 are finer than a pixel once σ is under 3 pixels, and most blurs in the rich files are. Cells are therefore doubled until one covers at least half an output pixel, so a narrow blur costs up to four times its area once, and then follows the camera until the scale has changed by two. A blur under about 0.4 of a pixel wide is narrower than its own reading and is not applied. *Provisional:* half a pixel, against one pixel or the output's own grid, is chosen on the imported targets.

**Only the channels it needs.** Content of one colour keeps its alpha alone, and the colour is the paint's. That is most shadows and most of the counted groups, at a quarter of the memory, and a change of colour then blurs nothing.

**The light a blur mixes in is a field of each effect:** encoded sRGB or linear. SVG's default is linear, every counted Commons file uses it and every Fluent file the other. It matters only where a group has several colours. The owner's answer sets the default for authored scenes.

**Each soft effect is a recipe, not a kernel:**

| Effect | Made of |
|---|---|
| Blur of a group | the group's blurred picture, drawn in its place |
| Drop shadow | the blurred alpha, tinted, moved, drawn under the group |
| Glow | one to three blurred pictures of growing σ, added over the group |
| Inner shadow, inner glow | the shape drawn again, its paint the blurred inverse of its alpha |
| Rim light, clipped shading | no blur: a gradient-painted shape clipped to the body |

A group may carry several effects in order, and opacity beside them: they are draws in one group. A blurred group may hold another, one level deeper. An SVG filter's region, a hard rectangle that can cut a blur short, is the shape of the draw that shows the picture, and a clip on its input.

*Adding light* is a blend mode of its own (`plus`): colour without alpha. The overlay's stored form can hold it, so a glow also adds over a 3D scene.

**Motion blur.** At eight shutter steps a moving glow is one picture read at eight places. Steps at the same place join by hash, as the overlay's sections do.

**The definition is this method,** with its rounding, not the ideal Gaussian. The difference against the ideal is registered with the other tolerances.

### 3. A paint is a place and a table **[binding — both executors, the cards of the 3D view and the cache read one definition]**

A paint maps a pixel's centre to a coordinate, and the coordinate to a colour.

- **Kinds in the first version:** solid; gradients, linear, radial (with a focal point and radius) and conic; a picture (the blurred ones first, an author's raster images on the same path); and grain. Spread is pad, reflect or repeat.
- **Every choice about colour ends before the GPU.** Interpolating in encoded sRGB, linear light or OKLab, premultiplied or not, is resolved into one list of places and premultiplied encoded colours, straight between them, with as many as keep it within a quarter of a 10-bit code of the chosen curve. Two entries at one place are a hard stop, which a table of even steps would smear. The step is an edge and is averaged over the pixel like one. The kernel has one way to read the list. A new interpolation space is then a change on the CPU alone.
- **A gradient's coordinate is computed in the function's pinned integer arithmetic,** the square root and the angle included, so the CPU and GPU executors agree and may take turns within a video.
- **Opaque** means that every colour of the list is opaque, and is the one fact about paint the tile record keeps, as today.
- **A tile wholly inside a gradient** is no longer one value. Such tiles have a list of their own: every pixel stored, no coverage read. A sky over a whole 4K frame should cost at most 0.45 ms on the L4.
- **A gradient on a stroke** is the same paint on the stroke's outline.
- **Grain is a function of the place in the object's space and a seed,** and by default not of time. Grain that changes every frame makes every row of every frame different, so nothing can be held, repeated or encoded in strips. It stays available, by name.

Values are kept at more than 8 bits up to the output, so whether a dark gradient shows bands is decided there: a dither and 10-bit output are measured beside this work (`C12` design, 4.14, item 2).

### 4. Blurred pictures live in a store, and one node a level fills it **[binding — host time, and `NX6`]**

- **Each picture, or block of one, is an entry of its own,** named by its content, σ and light, in textures the engine shares. It is not a node's product: a product is immutable and keyed whole, so one moving shadow would redraw the fifty beside it.
- **One node a nesting level draws what the frame lacks,** all its missing pictures together, and they are blurred together. A frame with 50 new shadows adds the same handful of passes as one with a single shadow, and a frame that lacks nothing adds none.
- **Entries follow the loop's rules** (`B5`): pinned at lookup, released when their reader completes, visible to others after the frame's last accepted verdict. No frame waits for another's entry; it draws its own copy, with the same bytes.
- **A full store never fails a frame.** Its size is fixed when the engine is made. A picture that finds no room is drawn for its frame alone. The cells a frame needs at worst are counted on the CPU before recording, and the loop admits it by that count.
- This is `N5`'s open request `D`, a store for kept coverage, with many small entries in place of one large one. `N3` designs one form for both.

### 5. What changed, and where it can reach

A blurred picture is shown by a draw with a shape, so its tiles name the rows it changes as any draw's do, and `N5`'s list of changed rows needs no second function. A tile's name takes in each draw's paint: a gradient by its list, a blurred picture by its content's name, and a group's begin and end by their values.

The shape must be large enough. It is the content's bounds widened by the kernel's real support: the taps on the grid and the cells the interpolation reads. A bound of 3σ alone can miss a row by a pixel, which is an error in the file and not a cost.

## Contracts this touches

- **The package schema** takes the agreed shape and the next free number (40). The frame description gains, by value: paints, stop lists, groups with clip, mask, opacity, blend and isolation, and blurred uses. A blurred group's content is given in the group's own space with the group's map beside it, so the name of its picture holds no camera and no placement. An absent field means today's behaviour, with today's hashes.
- **`N5`'s tile record:** the extension words, group entries, and a new record version. A tile without groups costs one flags word, as now.
- **`I4`, the match between an overlay's edge and the 3D samples inside a pixel** (the owner's open question, the `C12` design's section 9, item 6a). Groups, clips and blends keep it. A blurred picture gives one alpha a pixel; it changes so slowly there that the four positions read the same value to well under a code. The rule asked of the owner is the general one, together with motion blur: *an overlay's edge matches the 3D samples inside a pixel wherever both still have samples. A pass that turns either into one value a pixel ends the match there, and only on the pixels that pass really changes.*
- **Blending with what is under the overlay.** In a frame without 3D, the background colour counts as the lowest layer, so `multiply` acts on it as an author expects. Over a 3D scene, `normal` and `plus` are exact. The other modes would need the scene's own pixels; the first version refuses them there by name.

## Outside the first version

Refused by name, each with the place where it attaches:

- **Reading what is behind** (frosted glass): the walk is cut in two at that point, and the lower half becomes a blurred picture.
- **Displacement and mesh warp:** need their input at full size; a node of their own.
- **Groups on a card in the 3D world:** need the card drawn to a picture first. Gradients and blurred pictures on a card are paints, which the 3D view reads by the same definition.
- **Turbulence** (`feTurbulence`): SVG defines it exactly, and the grain here is not it.
- **A filter on a clip's own shapes.** A filtered group inside a clipped one is in the first version.
- **Blend modes over 3D** other than `normal` and `plus`: the one-step output pass has the scene's samples and could apply them.
- **Animated grain in strips,** and **patterns** (a picture paint with repeat, once an author's images are in).

## Children

The count puts gradients first and soft effects second, and the soft effects need no groups. What each adds to the target pictures goes here before the review.

- **P: paints.** Gradients on fills and strokes, grain, the tables, the schema's paint part, the same on cards. *Closes when* the paint fixtures pass on both executors and both GPUs, a frame where only paint changes draws no coverage, and the four films are no slower.
- **B: blurred pictures.** The coarse drawing, the Gaussian, the store, the picture paint, `plus`, the recipes' rows and regions. *Blocked by* P's paint record; it does not need G. *Closes when* acceptance 4 holds and the target scenes' speed is reported.
- **G: groups.** The stack, clips, masks, opacity, blend modes, the folds. *Blocked by* nothing in P but shares the compose shader with it, so one accountable owner takes both or they agree on the entry layout first. *Closes when* acceptance 3 and 6 hold, with nesting past three levels in the fixtures.
- **I: raster images as paint,** colour-managed from their tags. *Blocked by* B's picture paint.
- **Whole:** the target scenes in `examples/`, speed rows on the L4 and the mini, the owner's look at them.

`C2-shapes-svg` maps imported files onto the same records; the SDK's entries follow the owner's order for `C2`.

## Risks

- **The walk gets slower for everyone.** Groups have their own kernel, and gradients their own lists, so what is left is the choice of the list. The four films are the check.
- **A small group with a wide blur far outside the frame** still colours the frame's edge. Bounds are cut after widening, never before.
- **Content that changes every frame inside a wide glow** is drawn and blurred every frame. The coarse grid bounds it; the target scenes show the cost.
- **Many narrow blurs appear at once,** at a cut or when a push-in has doubled the scale. The imported targets measure that frame.
