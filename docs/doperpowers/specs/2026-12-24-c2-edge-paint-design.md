# Soft edges, and lines whose width varies (C2)

2026-12-24, `C2-shapes-svg`. Status: agreed with `palladion-architecture-design`. Lines of varying width and the soft edge are built; pictures along a line are not. The soft edge came out simpler than the proposal this page was: what changed and why is in "What the proposal had".

## Why

`cinematic-2d`'s study (`docs/doperpowers/ledgers/2026-12-23-c2-cinematic-2d-study.md`) ranked what a viewer misses in four cinematic shots. Five of its rows are one missing thing in the renderer, a pixel that knows how far it is from an edge and where along it:

| Row of the study | What it needs |
|---|---|
| 2. Light laid on the form | shapes of light and shade whose edge is soft by a width that changes along it; the warm band where light turns to shadow; a rim of uneven thickness |
| 9. Washes, paper, painted texture | a wash that is darker at its edge, that stops short of its line, whose edge breaks up in grain |
| 11. Shade edges hard in one place and soft in another | the same softness along the edge |
| 13. Line of varying weight | a width along the line |
| (its engine list, 11) Textured lines | a brush's texture that runs along the line |

What the engine has instead: a blur, which has one width for a whole shape, cannot be hard anywhere and is made again whenever the shape bends; and a stroke of one width.

The owner chose painterly light as the first of the four looks to finish (2026-12-24); rows 2 and 11 are its brush.

A line of varying weight alone ranks 13th of 15, so it is not worth an engine step of its own. It is the first and cheapest part of this one.

**The trial** (`~/.local/share/palladion-c2-edges/`, each picture with its script) is three drawings and one sheet of plain shapes:

- `still.png`, a pear and an orange: flat; with one softness; with edges soft and hard by place. The third reads as painted light, the second looks out of focus.
- `scholar.png`, the drawing of an old man from `cinematic-2d`'s study under other light: flat; one softness; by place; by place with grain. By place, a fold is crisp on the lamp's side and dies away on the other, a thin shade has a crisp edge and a deep one a soft one, and the shadow on the wall softens with its distance. With one softness the same layers look airbrushed. The widths come from two rules of one line each, not from hand work.
- `fox.png`, a new one: flat with even lines; the same with lines of varying width; with washes that stop short of the line, dry darker where their edge is crisp and break up in the paper's grain where it is soft, and a dry brush. The varying width alone turns a diagram's line into a drawn one, which is more than its rank says.
- `wide-nearest.png`, `wide-gaussian.png`: shapes softer than they are wide. They changed the formula (below).

## A soft edge

**An edge belongs to a fill, whatever the fill is painted with.** `Path2D.edge` names an `Edge`: how wide it is, places where it is wider or narrower, colours across it, a grain. A colour, a gradient, a picture, a mix of light or a form under a lamp all end by it in the same way. It is no paint of its own, so nothing has to be said twice and a new paint has soft edges from its first day.

What each look is then:

| Look | Edge |
|---|---|
| Light or shade, soft here and hard there | places: a direction, or an object that is followed |
| Penumbra, a shadow softer the further it falls | the same |
| Wash, darker at its rim | colours across the edge, multiplied into the fill |
| Rim light, the warm band where light turns | the same, clear further in |
| Edge that breaks up in the paper or the brush | grain |

### What an author writes

```python
shade.set_edge(.3)                                       # .3 units wide, half of it inside
shade.set_edge([(P.LEFT, 0), (P.DOWN, .3)])              # hard on the left, soft at the bottom
shade.set_edge([(lamp, 0), (hem, .4)], grain=.7)         # by objects, which it follows; broken up
wash.set_edge(.5, colors={0: P.WHITE, .45: "#c9a27a", .5: ("#c9a27a", 0)})
scene.play(shade.edge.soft.animate.set_value(.5))
```

- Said of a group or an artwork, it is one edge for all its shapes, by directions in the box of the whole.
- A width counts in the scene's units where it is said, and grows with the shape from then on.
- Said by itself, `set_edge()`, it is a tenth of the smaller side.
- Colours without opacities go out as a plain edge does; with one opacity said, all are as said.

### What a pixel shows

The outline's inside is seen through a round kernel of finite reach, `(1 - r^2)^2`, whose diameter is the softness, but never less than a pixel's own width. It is round on the frame, where the distances to the places are measured too: a length of the shape's coordinates counts there by the root of the area that its map gives, so a stretched shape is as soft across as along. For an outline of straight pieces the share that lies inside is, at every pixel exactly,

    share = | winding - sum over the pieces nearer than R of +-term |
    term  = 1/(2 pi) (the angle under which the piece, cut to the disc, is seen + h p * the integral of (-3 + 3 q - q^2) along it)

with `p = 1/R^2`, `h` the distance to the piece's line and `q` the squared distance over `R^2`: one arc tangent and a small polynomial a piece. The page's trial had a Gaussian and Owen's T, sampled in a pass of its own and read back by a spline.

- Nothing is made beforehand or kept: no pass, no margin, no picture. What bends costs what stands still costs.
- With one width it is that blur of the shape. With width 0 it is a hard edge, and it goes from one to the other along the outline without a seam. Shapes thinner than their softness fade as they should, with no ridge along their middle.
- **The width at a pixel is a mean over the places**, each weighed by 1 / its distance squared. So the outline carries no numbers: any path has such an edge, also one that morphs, comes from operations or has forty contours, and a place may be an object that moves.
- With colours, `t` is the depth at which a straight edge would show the same share: -1/2 where the edge begins inside, 0 on the outline, 1/2 at its end. So a colour lies equally deep on every shape.
- **Grain** moves `t` by the grain's value less a half, `t' = (t + s (g - 1/2)) / max(1 - s, the least that a pixel resolves)`, where `s` is the strength times how much wider the edge is than a pixel. At strength 1 the edge is grains alone, as many as the share was; a hard edge has none; and where a figure is so small that a grain is less than a pixel, the edge is soft again. The SDK's own grain has as many pixels of each value, which is what keeps the mean.
- Where the path has a drawing at rest (`Path2D.rest`), the grain lies on that, so paper does not slide on an arm that bends.

Contours that lie the other way round, or inside what is filled already, are turned or left out first, so that the inside is winding 1. Contours that cross each other stay as they are: the edge about the crossing is slightly wrong, and a figure eight shows a thin gap there. `P.Union` mends it.

### The same grain between a gradient's colours

Row 5 of the study, "gradients with grain", is the light, air and depth of its fourth look. `P.LinearGradient(a, b, c, grain=.5)` breaks up each way from one colour to the next as an edge is broken up, `f' = 1/2 + (f - 1/2 + s (g - 1/2)) / (1 - s)`, with `f` the share of that way. So the colours an author named stay as clean areas and the grains lie between them; at 1 there are grains of the two colours alone, as many of each as before. The other rule tried, moving the place in the whole gradient by the grain, muddies the named colours and shows all of them everywhere (`~/.local/share/palladion-c2-edges/grain-rules.png`, that rule above, the built one below, at 0, .25, .5 and 1).

It works on fills and strokes, linear and radial, animates with the gradient's colours, and lies at rest where the gradient does. It ends where a way is a pixel wide, or where two of the grain's own pixels fit in one.

### In the kernels

A draw with an edge covers the rectangle that the edge reaches, and is a rare paint: only tiles with one run that code. `PAINT_MORE` names the edge's record and the record names what stood there, so every paint is as it was. The record: 24 words, two for each cell of 16 to 256 pixels, the lists, the pieces near enough (four words each: two ends) and the places (four words). `cpp/render/coverage2d/src/edge.cpp` makes it, `edge_read.cpp` reads it on the CPU and `shaders/coverage2d/coverage2d_soft_edge.slang` in the kernels, bit for bit alike.

Times on an L4, clocks held (2026-12-24), of the pass that draws the step, 1080p / 4K:

| Step | ms |
|---|---|
| 40 hard shapes, for comparison | 0.03 / 0.05 |
| 40 soft shapes of 2 % of the frame each | 0.48 / 1.63 |
| 30 soft shapes of 15 % | 1.45 / 5.5 |
| 100 soft shapes of 2 % with grain | 1.84 / 6.2 |
| a picture of nine shapes, grain over the whole frame (`edge2.png`) | 0.43 / 1.59 |

**On the processor** one thread first made the records of those 40 shapes in 12 / 35 ms on the L4's machine, most of it in the test of each piece against each cell. Now each piece finds its cells row by row, from where the row crosses what is near it, and the reach of a row's cells is worked out at once: 7.5 / 20.6 ms became 1.0 / 2.6 ms on a build machine (one thread, 2026-12-24), with the same lists. What is left to gain: a still shape's record could be kept between frames, and the shapes of a step be shared out among threads.

A fill far enough zoomed in to be re-based is cut at the frame's margin; the cut's own sides are edges too, so with an edge the margin is as much wider as the edge reaches (`RebaseInput::soft`).

Not yet: an edge on a text, on a clip (a mask is soft), on an in-world card, and on a shape while it turns into another. Refused by name.

Later, if frames ask for it: keep the record of a shape that stands still from frame to frame; draw the solid inside of a large shape by the plain path and only its rim by this one.

## Lines of varying width

A path's points carry a width each, as a share of the stroke's: `PathD.numbers`, `PathData.widths`. They are coordinates of the curve like x and y. Whatever cuts, bends or chooses paths (trim, dash, warp, a rig) treats them as it treats x and y or leaves them as they are, so a width stays where it was drawn. A path without them has width 1 everywhere, as before, and carries nothing.

The stroker alone knows them, on the CPU: the outline is the envelope of circles along the line, and everything after it stays as it is, on the GPU too. Checked against the circles themselves on 300 random paths. `P.trace` measures them and writes `data-widths`, which the importer reads. `C2-rigs` takes them through outlines whose points move. A morph of such a line is refused until the morph carries numbers.

Next: `stroke_width={0: 0, .2: 9, 1: 2}` in the SDK, a pen that presses and lifts, by shares of the length.

## Light between two places of a lamp

A light shape that changes into another, with no curves in common, is not an outline: `C2-rigs` found that a mix of the *distances* to the two borders shows one light that travels (`docs/doperpowers/ledgers/2026-12-24-c2-light-between.md`). It is the same paint with another way to `t`, settled with `light-transport`, `C2-rigs`, `cinematic-2d` and `palladion-architecture-design` (2026-12-24):

- `t = (sum(w_k * d_k) + offset) / softness`: any number of distances, each a channel of a picture with a weight that moves in time, and an offset that lets the light swell and shrink. `light-transport` writes it, record and kernels, as a third form of the kept picture.
- What stands behind `t` is one function for both ways: the stops, in encoded values, and the grain. `edgeColour` in the paint kernels is that function.
- `C2-rigs` makes the pictures of distances, and this work writes the author's side.

## Next: pictures along a line

A brush, a pencil, dry ink: a picture read at how far along the line a pixel lies and how far across. `render-research`'s textured lines need the same piece of a path, listed by cell, so it is built once (`palladion-architecture-design`, 2026-12-24):

| Words | What |
|---|---|
| 0-3 | f32: its two ends in frame pixels, y down |
| 4 | the half width at each end, two half floats |
| 5, 6 | f32: the distance along at each end, measured on the path at rest |
| 7 | the line it belongs to, unique in the step; a line that crosses itself takes the maximum of its pieces and not their sum |

Pieces that share an end bit for bit share its numbers too. The half floats are rounded to nearest even by one named function, since `f32tof16` may round either way by driver; cutting a curve into pieces depends only on the curve, its widths and the tolerance; a list has no order. The distance along of a trimmed path is that of the whole path, so a brush does not crawl while a line is drawn on.

The soft edge's pieces are the first four of these words and need no more.

## Built in the same kernels: brighter than white

`C4`'s layers with a distance hold light above white (`docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md`). The same lines of the paint kernels take it, so this work does (agreed with `C4-frame-output`, 2026-12-24):

- a draw has a `brightness` b, 1 by default and then absent from its hash: a factor `encode(b)` on its encoded premultiplied colour, its alpha untouched. That is the definition;
- the blends above white follow the camera page (`2026-12-23-c4-one-camera-design.md`, "Blend modes above white"); a flat drawing keeps today's cut and today's bits;
- a blurred picture's cells hold shares of the brightest part, and the draw carries the factor; a shadow takes none;
- the author writes `brightness=3` or `.set_brightness(3)`. The property, its inheritance (a product down the tree) and the refusal outside a layer with a distance are `C4`'s.

## What the proposal had

- **Softness as a number at each point of the outline**, beside the width. Places in the plane do the same with no numbers to carry through trims, morphs and operations, on every path, and can follow an object.
- **A Gaussian by Owen's T**, worked out at samples in a pass of its own and read back by a spline. The kernel of finite reach is exact at each pixel with less work than reading 4 by 4 samples, and there is no pass, no sample grid and no margin to get right.
- **An edge paint**, a paint beside gradients and pictures. As a part of the fill it goes with all of them.
- *A blur of varying width made on pixels*: made again for every bend, never exactly hard. *Strips of gradient along the outline*: they overlap in tight corners. *Distance to the nearest edge*: past a shape's own width it draws the shape's skeleton as bright ridges (`wide-nearest.png`).
