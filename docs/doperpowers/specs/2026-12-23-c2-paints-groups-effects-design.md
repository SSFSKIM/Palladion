# C2, engine half: paints, groups and soft effects on the 2D function

Child of `C2` in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, built on `C12`'s `N5` (`2026-12-22-c12-n5-2d-function-design.md`). It covers what the renderer must be able to draw. What an author writes (the SDK's entries) and what an SVG file imports to are `C2`'s other two parts.

## Purpose

An author can light a flat illustration. Today every fill and stroke is one solid colour, so a sky is a stack of bands, a lamp has no glow, a card has no shadow, and a character cannot fade as one object. After this, a 2D scene can use gradients and pictures as paint; add light to what is below, or darken it; group things so that they fade, clip or mask as one; and use soft shadows, glows and blurs. `~/.local/share/palladion-illustration-target/png/overview.png` shows three reference-sample scenes as the engine could draw them before this work and as the new primitives enable. The finished video takes no longer to make than it does now.

That last point is affordable for a measured reason. On the four reference films the new 2D function leaves the L4's GPU about 85% idle at 4K, and the finished file waits for the video encoder. Picture quality can use that time.

## Progress

- [x] (2026-12-22) Draft read by `C12` (contracts) and by `C2-shapes-svg` (importer and schema, with the count below); both folded in.
- [x] (2026-12-22) Read by `N5` against its code: a set of fragments a level, a kernel for tiles with groups, windows for the coarse pictures; folded in.
- [x] (2026-12-22) Read by the 3D view (paints on cards): no objection; a card shares a paint's definition and not its bits, and what a glow on a card costs is its area in the lists.
- [x] (2026-12-22) The three target frames drawn, today and target, and each family left out in turn.
- [x] (2026-12-22) The owner's answers. The look: "Yes, this look (Recommended)", to the right-hand column of `png/overview.png`. A gradient mixes in OKLab by default: "OKLab (Recommended)". A glow spreads in encoded sRGB by default, the stronger one: "Neon, middle panel (Recommended)". An author can pick another way for one gradient or one glow, and imported SVG keeps its own. Inside a pixel, only 3D blurred by motion is excepted ("Contracts this touches").
- [x] (2026-12-22) Architectural review, once. It kept the architecture and corrected isolation and folding, narrow blurs, content of several colours, `plus` over 3D, and what each child closes on.
- [x] (2026-12-23) `B`'s study on the CPU (`perf/tools/softeffects/README.md`, #777). The method holds on 1,314 blurs of real files. It changed how a kept picture is read, where the narrow method begins, which width decides, and settled the average of several colours.
- [x] (2026-12-23) `G`: groups, clips, masks and group blends in the reference, on the CPU and in kernels of their own on both backends. The front passes fold and draw them too, so a step with groups no longer goes to the CPU for its size (`g-dispatch.md`, *Groups in the front passes*). What building it changed in section 1 is marked there.
- [x] (2026-12-23) `B`: blurred pictures and images as paint, on the CPU and in the kernels, their words in the resident store (#876). The four pictures of acceptance 1 take 2.31, 2.66, 1.39 and 1.96 ms of the L4 at 1080p, and 5.65, 7.15, 3.65 and 4.92 ms at 4K. About half is colouring. What was tried to make that cheaper is at the end of section 3.
- [x] (2026-12-24) The passes before colouring made cheaper (`c2/fold-occupancy`): the same four take 2.00, 2.38, 1.26 and 1.68 ms at 1080p, and 4.56, 5.93, 2.91 and 4.01 ms at 4K.

## Acceptance

1. **The reference-sample pictures are drawn (regression check; unseen work below closes acceptance).** Three reference-sample frames (`~/.local/share/palladion-illustration-target/`: a landscape at dusk, the inside of a cell, a calculus lesson; committed as scenes under `examples/` when they render) come out of `palladion master`, in motion, with the grain and the two conic gradients added when `I` lands, and are checked beside the reference-sample pictures. Two imported Commons files join them, read from `S2`'s manifest and not committed: `Anime_Girl.svg`, a finished character with 347 blurs from very narrow to wide, and `Saltwater_Limpet_Diagram-en.svg`, the worst count, with 600 narrow blurs of which 467 sit under a clip. They wait for the importer.
   **A picture that none of this was built on** closes it: `C10`'s added film, in another style than `raindrop`. To judge this part it has to hold, in motion: a sky or ground in a gradient over the whole frame; a glow that moves or grows with its object; a soft shadow under something that crosses a gradient; a push-in on a blurred picture, from under a pixel of blur to well over one; a faded group whose shapes overlap; and light added over a 3D scene.
2. **Against a reference.** Every feature agrees with an independent renderer on small fixtures within a tolerance registered before the first comparison, and `C2`'s in-scope `resvg` categories (`paint-servers` without its patterns until `I`, `masking`, and `structure`'s groups) pass at the rate that plan states.
3. **No seams.** Shapes that share an edge show no background between them inside a faded group, under a clip whose edge runs along theirs, and across the edge of an unfiltered group. The fixture on which one colour per pixel gets 94,644 pixels wrong gets none wrong here.
4. **A glow holds still.** A glow or shadow that moves, turns or grows with its object, or under a camera push, is not blurred again and does not shimmer: along a slow pan its picture, shifted back, differs by at most one code of 255 from the first frame's. In a slow zoom from far away to close (1% a frame), through the width where a narrow blur changes its method, the change of method alone moves no pixel by more than 2 codes between two frames. A glowing stroke whose object changes size keeps the right width.
5. **Speed in finished files.** The four films are no slower. A sky over the whole frame and the reference-sample scenes have rows of their own. Each reference-sample scene, moving, reaches the encoder's own limit on the L4 at 1080p and at 4K (GPU time a frame under about 0.5 and 2 ms). Host time a frame grows by less than 0.2 ms on them. On the M2 Pro, where authors preview and the GPU is what a frame waits for, a row gives each reference-sample scene's time at 1080p and names the dearest effect. A row that misses is explained, not gated (`P1-D8`).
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
- **What each family adds, on the three reference-sample frames.** Each was drawn again without one family, with the best stand-in today's engine has. The figure is the mean distance from the reference sample in OKLab, times 100; the order by eye is the one to build by, because the figure follows overall tone.

| Left out | Landscape | Cell | Calculus | By eye |
|---|---|---|---|---|
| Gradients | 6.3 | 6.5 | 3.4 | first in the first two: without them a sky is a striped poster and a body has no volume |
| Soft effects | 1.1 | 2.5 | 1.7 | first in the lesson, whose glowing curve nothing else gives; second in the cell |
| Blend modes | 2.6 | 5.0 | 1.1 | second in the landscape: screen is what makes the sun look hot |
| Grain | 0.7 | 0.3 | 0.1 | fourth or last |
| Group opacity | 0.2 | 0.0 | 0.2 | last in stills; it matters when things fade |
| All of them (today's engine) | 9.9 | 9.0 | 4.8 | |

  The frames hold 77 to 490 gradients, 18 to 148 blurs (nine in ten at σ under 12 pixels at 1080p, the widest 60), 42, 3 and 2 clipped groups, and nesting to 2. Blend modes sit on single shapes almost always: 206 uses of screen, 83 of multiply, 40 of soft light. Most round glows are a radial gradient in screen, with no blur. The conic gradient is used twice, and both uses have a near substitute.
- The root spec (`I4`) composites overlays in sRGB-encoded values and allows linear-light blending as a per-group option.

## Design

### 1. Groups, clips, masks and blends are evaluated where the pixels are **[binding — it decides the tile record, the memory and what a layer costs]**

An unfiltered group gets no picture of its own. Its begin and its end become entries of the tile's list, and the per-pixel walk keeps a small stack. At a pixel where edges meet, `N5` holds a set of fragments: groups of samples that share a colour. **Each level has a set of its own.** A begin puts the current set aside and starts with one transparent fragment. An end applies the group's fragments, one after another, to the set below, each on its own samples, with the clip or mask, the opacity and the blend mode. Edges stay exact by sample across the group's border, and every level follows today's rules for joining fragments unchanged.

*Why not a stack inside each fragment:* two fragments could then join only where their colours agree at every level below, so they would run out sooner, and "the nearest colour", the rule when all six are taken, would have no meaning.

*Why not a picture for each group, as `S1` and browsers do:* it costs memory and time by the layer's bounds, not by what a tile shows, and it brings seams back or needs the fragments stored. *What it gives up:* the picture of an unchanged group cannot be kept apart from its surroundings. Its coverage still is, by tile, which is the expensive part.

- **Whether a group is isolated is its own property,** decided from the description before any tile is looked at. Opacity under 1, a blend mode, a mask or the author's flag isolate it: what is inside then blends only with what is inside. **A clip alone does not isolate.** An author who clips a multiplied shade to a body wants it to darken the body; SVG says otherwise, so the importer sets the flag.
- **A clip that does not isolate needs no level.** It narrows the samples of each draw inside it, so a shade inside a clip still blends with what lies under the clip. A pixel that the clip's edge crosses keeps samples as soon as two draws meet there.
- **Most tiles must not pay, and no fold may change a picture.** A clip that covers the tile is dropped, and one that misses it drops its content. An isolated group is folded away in a tile only where every draw of its level there is `normal`: with full opacity and normal blending it vanishes, and with one entry left it hands its opacity and blend mode to that draw. In every other case the level stays, or the tiles along a clip's edge would show a staircase. The rules are part of the function, so every executor folds alike. The cut behind an opaque draw reaches out of a group exactly when the group is folded away. *Found in building it:* a group of full opacity and normal blending also vanishes where its level begins with an opaque solid; and one of several entries stays where something in it adds light, since light has colour without alpha, and a bright ground would saturate under one part before the rest is there. What a draw takes over from its group is a paint computed ahead, so records, keys and kernels know nothing of a folded group.
- **A clip is a filled path with nothing painted.** A clip inside a clip narrows once more. A clip made of several shapes is united on import where it does not change with time, and refused by name where it does; none of the counted files has one. A clipped blurred picture is a draw like any other. A clip whose edges in a tile all lie on pixel borders only trims. Clips have no begin and no end: they narrow the draws inside, whether their group isolates or not, so a tile with clips alone runs the plain kernels.
- **A mask is an isolated group read as one number,** its alpha or its luminance in a named space. At the 3D sample positions an alpha mask has its value there; so has a luminance mask, whose content is then read at the four positions where 3D lies below.
- **A paint that few draws use must not slow the others.** The dearest path in a kernel sets the registers of every pixel it draws. So a gradient's mean, a hard stop, several reads of a picture, its four alphas over 3D and an image are marked rare in the paint, and a tile that shows one goes to the kernel of many levels, which knows everything; the other kernels know only what is common. On the L4 that took the target scenes' colouring from 1.67 to 1.12 ms (landscape) and from 2.01 to 1.42 (cell) at 1080p.
- **Tiles that still hold a group after folding have a list and a kernel of their own.** State carried through the plain kernels costs every tile: on the L4, state carried across batches cost a third of their speed. One kernel holds two levels in registers and serves nearly every tile; the next holds sixteen, and more at one place are refused by name (in 880 real files two nest deeper than two). *Before:* three levels in group memory, and a stack in a buffer behind them. That a deeper tile goes on to the next list is `N5`'s existing way for a tile a kernel cannot take, and it cannot be decided before recording, because only the GPU knows what folding leaves. So the GPU executor draws every group itself, and one deep tile never sends a frame to the CPU.
- **Begin and end entries** pass through the walk's batches of 32, and both shortcuts behind an opaque draw, the tile's and the pixel's, stop at a begin.
- **Alpha at the 3D sample positions** follows the same stack: a group of opacity `o` lets through `1 − o(1 − Π)` at each position.

### 2. A soft effect's picture belongs to the object, at the blur's own resolution **[binding — it decides the cost of every soft effect, and what is kept]**

A blur of width σ holds no detail finer than about σ. So its input is not drawn at the output's resolution and then reduced: the 2D function draws the group's shapes **directly** on a coarse grid laid in the group's own space, with cells of σ/3. For content of one colour, the function's exact area in a cell is the average a reduction would have computed. Two short passes of a Gaussian run on that grid, and the result is a small picture.

*What the 2D function needs for it:* today its front passes assume one picture a step, with its origin at the frame's corner. A draw gets a window of tiles and an offset by whole tiles of its own, so that all missing pictures go through one dispatch. The offset is added after the points are snapped to the grid, never to the map before it, and a picture kept in blocks is snapped in the whole picture's coordinates; so no byte depends on where a picture lies, and no seam shows between blocks. Strokes get outlines of their own for the coarse grid.

**The blurred picture is a paint.** Drawing it is a draw whose paint reads that picture through the draw's own map. It needs no second compositor, and it can be clipped, faded, tinted and blended like any other draw.

Because the grid is the object's and its cells follow only σ:

- **The camera does not remake it.** A pan, a turn, a push-in and a change of the object's size all read the same picture. It is made again when the group's own content or σ changes.
- **It costs the same at 1080p and at 4K.** A glow of 32 pixels over a whole 4K frame is a 360 × 203 picture.
- **Every kept blur has the same kernel,** three cells wide, whatever its σ. A σ that differs in x and y only makes the cells oblong.

A picture that reaches far beyond the frame, such as a blurred background under a push-in, is kept in blocks, and only the blocks a frame reads are drawn.

*The alternative, a full-size picture blurred for each frame,* is `S1`'s, and is the 3 to 4 ms above.

**Reading it.** The shader addresses cells by the picture's own whole numbers and interpolates by itself, with a quadratic B-spline over 3 × 3 cells; a hardware sampler rounds by where a picture lies in memory. A tile loads the cells it covers once, which is under two loads a pixel. The spline and the cell widen the blur by a known amount, which the kernel's σ gives back. **The read is the mean over the pixel, not the value at its centre:** the same nine cells, with weights that add the spline's second derivatives scaled by the pixel's size in cells. Without that, a kept picture is up to 6 codes of 255 off where σ is one pixel; with it, 1.5. On the study's files the worst pixel is within 2 codes of the ideal Gaussian, and within 1 at the median. The result is held between 0 and its alpha, and its alpha between 0 and 1, since the weights can be slightly negative.

**Narrow blurs are drawn on the output's own pixels.** Where σ is under a pixel on screen, cells of σ/3 would be many times finer than a pixel. There the content is drawn at the output's resolution and blurred by a few taps, whose variance is σ² and which go to nothing as σ does. Such a picture belongs to its frame and is made again when the camera moves. It is the weaker method at every width below 2 pixels (5 to 9 codes off at one pixel, 36 at a third), so it is used only there:

- **From 1.25 pixels on the kept picture is shown, under 1 the narrow one, and between them a mixture,** its weight linear in σ. A switch would jump by up to 12 codes at one pixel, and by up to 5 even at two. Mixed, the change of method moves a pixel by 0.5 codes a frame for a round blur in a push of 1% a frame, and 1.6 for one four times as wide as narrow. Between the two widths both pictures are drawn.
- **The wide side of an uneven blur decides.** A glow whose object is squeezed flat stays kept, and is read once for every four cells the pixel spans, along the squeezed direction, each read weighed by how much of the pixel lies there (equal weights left the last degrees of a turn 8 to 19 codes off). The squeezed object covers fewer pixels as each needs more reads. On the output's pixels the same glow is 43 to 64 codes off and crawls.
- **Under 1 pixel an uneven blur is two passes,** along the rows and along a slanted line.

The width is a function of the frame's own map, never of the frame before, and that is the only place where the camera decides anything. In the counted files at 1080p this leaves 0.3 million pixels a moving frame to draw afresh, at the most. *Advisory:* the two widths; moving them trades memory for pixels drawn a frame.

**The average in a cell is taken in the blur's own light,** after the content is composited. `N5` averages encoded values, which is right for content of one colour and for blurs in encoded values, and far off for a linear blur over fine detail (59 codes in the study; still 27 on a grid four times as fine). So a kernel that draws content for a linear blur **converts each fragment before the mean.** Six fragments are enough, even for detail much finer than a cell (1.9 codes).

*A linear blur that fades out* must end on the picture without a blur, whose mean is the frame's encoded one. The narrow method therefore mixes the two means, with a weight that goes smoothly from the encoded one at σ = 0 to the linear one at 1 pixel. Otherwise the last step is a jump, 73 codes on the study's fixtures.

**A linear picture is encoded when its cells are made,** after the blur, and read like any other. The spline then widens an encoded picture and not the light, so its share is taken off again in the cells: under one code against the ideal for white beside black, from 1.3 pixels of blur on. Converting at each pixel instead cost `Anime_Girl.svg`, all of whose blurs of several colours are linear, 1.39 ms on the L4 at 1080p against 0.74.

**Only the channels it needs.** Content of one colour keeps its alpha alone, and the colour is the paint's. That is nine in ten blurs of the target frames and the Commons files, and eight in ten of the emoji's, at a quarter of the memory, and a change of colour then blurs nothing. A frame of the counted files holds at most 35 MB of kept pictures at 4K.

**The light a blur mixes in is a field of each effect:** encoded sRGB or linear. SVG's default is linear, every counted Commons file uses it and every Fluent file the other. It matters only where a group has several colours. For authored scenes the default is encoded sRGB (the owner's choice, 2026-12-22: the stronger, neon glow), and linear is there by name.

**Each soft effect is a recipe, not a kernel:**

| Effect | Made of |
|---|---|
| Blur of a group | the group's blurred picture, drawn in its place |
| Drop shadow | the blurred alpha, tinted, moved, drawn under the group |
| Glow | one to three blurred pictures of growing σ, added over the group |
| Inner shadow, inner glow | the shape drawn again, its paint the blurred inverse of its alpha |
| Rim light, clipped shading | no blur: a gradient-painted shape clipped to the body |

A group may carry several effects in order, and opacity beside them: they are draws in one group. **The inside of a pixel is kept over 3D:** a kept picture is read at the four sample positions and not once at the centre, since a blur of 3 pixels still changes by 13 codes over that distance. A narrow blur over 3D has them in a second picture beside its colour. Its cells stand a pixel apart, and a sharp edge taken at points a pixel apart is up to half a pixel off, so the content is drawn four times, moved to each position, and averaged over a pixel's square there, whose width comes off the blur's. As the blur goes to nothing, what the content has at the positions themselves takes over, so without a blur the picture is the content's own. The colour is the read over the whole pixel; the four alphas are reads at their points. A luminance mask resolves its edges by samples and reads each position's own; what varies inside a pixel without an edge, a gradient or a blur in the mask, counts once a pixel.

A blurred group may hold another, one level deeper. The inner picture is read on the outer one's cells by the same rules, with cells in the place of pixels. An SVG filter's region, a hard rectangle that can cut a blur short, is the shape of the draw that shows the picture, and a clip on its input.

**Motion blur.** At eight shutter steps a moving glow is one picture read at eight places. Steps at the same place join by hash, as the overlay's sections do.

**The definition is this method,** with its rounding, not the ideal Gaussian. The difference against the ideal, in codes of 255 at the worst pixel (`soft_test.cpp` holds each):

| Fixture | At most |
|---|---|
| any turn, from 1.25 pixels of blur on; under 0.7 pixels along the narrow side | 1.5; 3 |
| a flip through edge on, turned or not, from one kept picture; under 0.7 pixels along the narrow side and turned | 1.5; 3 |
| white beside black in linear light, from 1.3 pixels on | 1 |
| stripes finer than a cell in linear light | 1 |
| a blur of 4 pixels over one of 1 or 3 | 1.2 |
| a narrow blur of 1, 0.6 and 0.3 pixels | 9.5, 25, 37 |
| the alpha at a 3D sample's position, from 1.3 pixels on; at 1, 0.6 and 0.3 | 1; 10, 25, 60 |
| a push of 1% a frame from 1 to 3 pixels: the change of the error between two frames | 2 |
| a linear blur from 1.5 pixels to none, 0.02 pixels a frame: the change between two frames, all told | 6 |
| a pan: the same picture some whole pixels later | 0.3 |

### 3. A paint is a place and a table **[binding — both executors, the cards of the 3D view and the cache read one definition]**

A paint maps a pixel's centre to a coordinate, and the coordinate to a colour.

- **Kinds in the first version:** solid; gradients, linear and radial (with a focal point and radius); and a picture, the blurred ones first, an author's raster images on the same path. Spread is pad, reflect or repeat.
- **Every choice about colour ends before the GPU.** Interpolating in OKLab (the default for authored gradients, the owner's choice), encoded sRGB or linear light, premultiplied or not, is resolved into one list of places and premultiplied encoded colours, straight between them, with as many as keep it within a quarter of a 10-bit code of the chosen curve. Two entries at one place are a hard stop, which a table of even steps would smear. The step is an edge and is averaged over the pixel like one. The kernel reads the list by even cells, at most 1,024 of them, each straight between its two ends, as fine as keeps a corner within one code of 1023; a pixel that spans more than a cell can show, or a hard stop, takes the list's mean, from the integrals its entries carry. A new interpolation space is then a change on the CPU alone.
- **A gradient's coordinate is computed in binary32, one rounded operation at a time in a written order,** without a division, a root or a fused step, which devices round differently, so the CPU and GPU executors agree and may take turns within a video. *Before:* 64-bit integers, which took the L4 more than twice as long for the target scenes. A card in the 3D world shares the paint's definition and its list of colours, not these bits: perspective gives its coordinate by a division at each pixel, so a card's gradient is compared with the 2D one by tolerance and never by bytes.
- **Opaque** means that every colour of the list is opaque and the paint is defined everywhere (a radial gradient whose focal circle lies outside is not), and is the one fact about paint the tile record keeps, as today.
- **A tile wholly inside a gradient** is no longer one value. Such tiles have a list of their own: every pixel stored, no coverage read. A sky over a whole 4K frame should cost at most 0.45 ms on the L4.
- **A gradient on a stroke** is the same paint on the stroke's outline.
- **Later, on the same record:** grain and the conic gradient. Grain is a function of the place in the object's space and a seed, and by default not of time. Grain that changes every frame makes every row of every frame different, so nothing can be held, repeated or encoded in strips; it would be available by name.

**Tried and dropped: a tile's smooth draws together** (branch `c2/smooth-runs`). Draws that cover a tile and hardly bend over it were drawn at 4 × 4 of its pixels as one run, and every pixel took the cubic through those: a third of the landscape's draws at 4K and 67 to 76% of the others', each within 2⁻¹² of what it is. Colouring at 4K went from 4.34 to 3.75 ms for the cell, 1.79 to 1.45 for the lesson, 2.08 to 1.85 for `Anime_Girl.svg` and 2.96 to 2.87 for the landscape, and at 1080p a first form gained nothing. That is a tenth of a frame at best, for a second way to draw every paint, which the CPU has to follow bit by bit. Mixing in binary32 instead of 2⁻²⁴ gave 6% of colouring on two pictures and lost 11% on one. Letting one lane of a subgroup read a draw's row for the others took 50 to 85% longer, since a broadcast costs more than the read. So colouring falls with the number of draws that reach a pixel, not with cheaper draws: kept layers are the way to less.

**What the passes before colouring cost, and what is left there.** One lane folds a tile and waits for its loads, so what counts is how many tiles a core of the GPU works on at once, and the memory that a group shares among its lanes decides that. With room for the most entries a tile may have (512), a core of the L4 held two. Tiles of up to 64 entries now go in groups of an eighth of the memory, and the few others follow in a pass of their own: folding fell from 1.16, 1.47, 0.84 and 1.05 ms at 4K to 0.33, 0.41, 0.24 and 0.32. Coverage is cut the same way at 24 segments a path and tile, and the pixels that an edge touches have a pass where each has a lane: from 0.61, 0.46, 0.29 and 0.76 ms to 0.31, 0.27, 0.18 and 0.43. A lane a tile with arrays of its own folds two scenes in half that time again and `Anime_Girl.svg` in twice, because a GPU keeps such arrays in memory. *Not done yet:* every draw has a record for each tile of its bounding box, so a sky that fills a 4K frame writes and reads 32,400 of them although each says the same. Records for the tiles with edges alone, and a run for the rest of a row, would take about 0.2 ms off a 4K picture of such scenes.

Values are kept at more than 8 bits up to the output, so whether a dark gradient shows bands is decided there: a dither and 10-bit output are measured beside this work (`C12` design, 4.14, item 2).

### 4. A blend mode belongs to a draw or to a group **[binding — the draw's record, and what an overlay can hold over 3D]**

The walk has the colour below at hand, so a blend mode on a draw is another line in the kernel and needs no group. The first version has `normal`, `plus` (light added, colour without alpha), `screen`, `multiply`, `darken`, `lighten`, `overlay` and `soft-light`; then `atop`, on what lies below in the group alone, for shadows inside shapes and the like. A draw that blends is never opaque.

**The lowest layer.** In a frame without 3D that holds any draw with a blend mode, the background colour is the lowest draw, in the stored form too, so `multiply` darkens it as an author expects. Every step saturates at white.

**Over a 3D scene the first version has `normal` and `plus`.** `plus` is stored as colour without alpha. It saturates in the overlay's own sum and again against the scene, which is not the same as step by step where an opaque draw covers a saturated glow; that difference is registered. Today's composite skips the overlay where its alpha is 0, and the root spec's `I4` says so in words, so `plus` there needs both changed to *colour and alpha both 0*. Where alpha is 0 and colour is not, all samples show through with equal weight, the scene is tone-mapped as if uncovered, and the encoded colour is added. Every shortcut that tests alpha alone changes with it, for tiles as well as pixels: the lists of empty tiles, the sparse composite, the whole-tile test in the 3D view's one-pass outputs (`flatAt` in `fused_picture.slang`; the pixels themselves close through the composite's own function) and the strips' test for equal rows. A missed one shows as a square cut out of a glow.

`screen` and `multiply` could follow, since they too only scale what is below and add to it: *out = colour + pass × below*, each channel by itself. For one value below that is exact. But the resolve pools the scene's samples by the overlay's one alpha and tone-maps the pool once, and a different pass for each channel would need three pools and three tone-maps, or a new rule. So they are refused by name over 3D until the resolve has such a rule. The other modes stay refused there.

### 5. Blurred pictures and images that stand live in the resident store; those that change are drawn by the frame itself **[binding — host time, and `NX6`]**

*Changed on 2026-12-23, when `B` was built.* The design had one node a nesting level draw and blur the missing pictures on the GPU, into `N3`'s kept entries. Measured, one CPU thread makes all of a target scene's pictures in 41 to 94 ms at 4K (3 to 4 ns a byte), once a shot; threads share that work, and a pan or a push makes none of the kept ones again. So there is no GPU maker, no node and no kept entry.

- **Each picture has a name of its own,** made of all that its cells depend on: its content, σ, light and the grid's place, none of which holds the camera. An image's copies are named the same way. Nothing about how a picture is stored enters a key or a pixel.
- **Standing pictures are contents of the frame loop's resident store** (`C12` `N4`'s plan, "A second client"), written once and read by address. They lie in runs of half a megabyte on average, each ended at the latest by the picture that takes it past 1 MB, and one of half a megabyte or more lies alone, since a device range costs its driver about 0.15 ms whatever its size; the pictures' names say where a run ends, so an edit loads one run again, seldom two or three. They take at most half of the resident memory that the frame's 3D leaves, and the others go with the frame. Each run says about how long it takes to write (`writeNs`), by which the loop shares a cut's loads among its threads.
- **A picture that its draw did not have in the frame before goes with the frame's upload,** as one that changes with every frame does. Both ways give the same bytes.
- **A picture's place holds the addresses** and is written while the pass is recorded. The kernel makes no load more than when cells lay in the paint table.

*Changed on 2026-12-26.* That measurement was of illustrations, whose pictures stand. In a film of figures the shadows and glows of what moves are other pictures in every frame: in the scholar's shot 18 a frame, which took the CPU 38 ms of one thread, 44 % of all that the frame loop's threads did, on a card that would have drawn the film six times as fast.

- **What changes from frame to frame the frame draws for itself** (`engine.soft2d`, `drawn_soft.h`): the content on the picture's cells by the front passes and the kernels of groups and paints, all pictures of a node in each pass, then the blur's two passes. The host lays them out in 0.5 ms where it drew them in 38. A picture in another's content is drawn by a node before it.
- **The cells are the CPU's to the bit.** The overlay between the passes holds sixteen bits a channel and not halves, every paint is asked for at every pixel, and the blur is integers. So it is free who makes a picture, and no name says it: the port by which a step reads these nodes is in no hash (`PortDecl::derived`). A picture that stands is the resident store's as before.
- **Where a picture can show is told from its draws' boxes** and not from its cells, which nobody on the host may have; and it is told so whoever makes it, since that decides which pixels have one edge alone.
- **Still made by the CPU:** a blur in linear light, whose cells are means in light; a blur of about a pixel, on the frame's own pixels; the points over 3D; and what the front passes refuse.

On the L4 a frame of the landscape uploads 0.2 MB instead of 12, and `Anime_Girl` at 4K 0.07 instead of 35. The first frame after a cut waits for its pictures: 0.8 to 0.35 of the time that making and uploading them with the frame took, and less once the store splits its loads by time (the forty-ninth).

### 6. What changed, and where it can reach

A blurred picture is shown by a draw with a shape, so its tiles name the rows it changes as any draw's do, and `N5`'s list of changed rows needs no second function. A tile's name takes in each draw's paint: a gradient by its list, a blurred picture by its content's name, and a group's begin and end by their values.

The shape must be large enough. It is the content's bounds widened by the kernel's real support: the taps on the grid and the cells the interpolation reads. A bound of 3σ alone can miss a row by a pixel, which is an error in the file and not a cost.

## Contracts this touches

- **The package schema** takes the agreed shape and the next free number (40). The frame description gains, by value: paints, stop lists, groups with clip, mask, opacity, blend and isolation, and blurred uses. A blurred group's content is given in the group's own space with the group's map beside it, so the name of its picture holds no camera and no placement. A stroke is given by its outline as it is in that space: Palladion applies a stroke's width after the object's own scaling, so a stroked object that changes size does get a new picture every frame, unless its width is set to scale with it. An absent field means today's behaviour, with today's hashes.
- **`N5`'s tile record:** the extension words, group entries, and a new record version. A tile without groups costs one flags word, as now.
- **`I4`, the match between an overlay's edge and the 3D samples inside a pixel.** Everything here keeps it. The owner has excepted one case, a still overlay over 3D that motion blurs, which may meet the finished blurred value (2026-12-22: "Yes, allow it (Recommended)", an option that also said "Titles over sharp 3D keep the old, exact rule"). That is not a licence for the two places in this design where one value a pixel would be simplest: over 3D, a blur under a pixel wide and a luminance mask give their alpha at the four sample positions too. The cost falls on the few pixels where such a thing lies over 3D. If it turns out dear, the owner is asked with the number and a picture.
- **`I4`, an overlay that lets everything through** contributes nothing today when its alpha is 0. With `plus` it must be colour and alpha both 0. No picture of today changes.

## Outside the first version

Refused by name, each with the place where it attaches:

- **Reading what is behind** (frosted glass): the walk is cut in two at that point, and the lower half becomes a blurred picture.
- **Displacement and mesh warp:** need their input at full size; a node of their own.
- **Groups on a card in the 3D world:** need the card drawn to a picture first. Gradients on a card are paints, which the 3D view reads by the same definition.
- **Blurred pictures on a card:** a card in perspective has another scale at every pixel, and far away one read would skip cells. A chain of halved pictures beside the kept one is the place where it attaches. The nine reads a pixel are not what is dear there; the area is. Every pixel of a glow would be a fragment in the view's transparency lists, in every view: by an estimate from `cube_shell`, a glow over a whole 4K frame takes about 3 ms and 265 MB a view, and eight shutter steps pay it eight times. So a wide glow should be drawn once into a picture of its own and placed over the scene, not into the lists.
- **Turbulence** (`feTurbulence`): SVG defines it exactly, and the grain here is not it.
- **A filter on a clip's own shapes.** A filtered group inside a clipped one is in the first version.
- **`screen` and `multiply` over 3D,** until the overlay stores three passes and the resolve has a rule for them; every other blend mode over 3D, unless a pass with the scene's samples applies it.
- **Grain, the conic gradient, and patterns** of drawn things. An image repeats and is mirrored since `P.ImagePaint` (2026-12-24).
- **The blend modes** not named in section 4 (`color-dodge`, `color-burn`, `hard-light`, `difference`, `exclusion`, and the four of hue and saturation): each is one more line when a scene asks.

## Children

The target frames and the count agree on gradients first and soft effects next. Blend modes come with the paints, because they are a field of the draw and give most round glows without any blur. After P, B and G are built side by side: B works in the front passes and a store, G in the compose kernel. A scene with both waits for both.

- **P: paints and blend modes.** Linear and radial gradients on fills and strokes, the lists of colours, blend modes on a draw, `plus` over 3D with the changed composite and shortcuts, the tiles inside a gradient, the schema's paint part. *Closes when* the paint fixtures pass on both executors and both GPUs, `resvg`'s `paint-servers` without patterns pass at the stated rate, a glow with alpha 0 crosses tile borders over a 3D picture without a gap, a frame where only paint changes draws no coverage, and the four films are no slower.
- **B: blurred pictures.** The object's grid, windows in the front passes, the Gaussian, `N3`'s kept entries with this as their first client, narrow blurs, the picture paint, the recipes. Its study on the CPU is done (`perf/tools/softeffects/`), and its program gives the ideal pictures for the fixtures. *Blocked by* P's paint record. *Closes when* acceptance 4 holds and its fixtures agree with the ideal within the registered tolerance: a push through the narrow width, a turn, a flip that squeezes a glow flat, detail finer than a cell in linear light, a linear blur that fades to nothing, a scaled glowing stroke, a nested blur.
- **G: groups.** Isolation, levels, clips, masks, opacity, a group's blend mode, the folds, the kernel for tiles that hold a group. *Blocked by* P, whose entry layout it extends. *Closes when* acceptance 3 and 6 hold, with nesting past three levels in the fixtures; every fixture gives the same picture with folding off, a multiplied shade under a clip's edge that crosses tiles among them; and `masking` and `structure` pass at the stated rate.
- **C: gradients on a card** in the 3D view. Small: the function that gives a card's fragment its colour looks up the paint, from one more word in the glyph's record; the lists do not change. *Blocked by* P, and blocks nothing.
- **I: raster images as paint,** colour-managed from their tags, then grain, patterns and the conic gradient. *Blocked by* B's picture paint.
- Each child refuses by name what it leaves out (acceptance 7).
- **Whole,** after B and G: the target scenes in `examples/` and their speed on the L4 and the mini, the owner's look at them; then the two imported files, once the importer draws them.

`C2-shapes-svg` maps imported files onto the same records; the SDK's entries follow the owner's order for `C2`.

## Risks

- **The walk gets slower for everyone.** Groups have their own kernel, and gradients their own lists, so what is left is the choice of the list. The four films are the check.
- **A small group with a wide blur far outside the frame** still colours the frame's edge. Bounds are cut after widening, never before.
- **Content that changes every frame inside a wide glow** is drawn and blurred every frame. The coarse grid bounds it; the target scenes show the cost.
- **Many blurs appear at once,** at a cut. The fullest counted file has 13 million cells to draw and blur in that frame, about one and a half 4K frames. `pld-source-cut` times it: what the first frame waits for, and how many threads make the pictures.
