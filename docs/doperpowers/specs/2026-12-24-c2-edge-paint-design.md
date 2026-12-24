# A paint that knows its shape's edge, and lines whose width varies (C2): a proposal

2026-12-24, `C2-shapes-svg`. Status: agreed with `palladion-architecture-design` (it replaces the varying line alone, and `C2-shapes-svg` builds it, its part of the kernels included). The trial is done, in numpy and in kernels timed by themselves; nothing is in the engine.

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

## One idea

**A path carries a number at each of its points, and a paint may read the edge.**

1. *Numbers on points.* Beside its x and y each point of a path, control points included, has two more numbers: a width, and its distance along the path at rest. They are coordinates of the curve like the other two: whatever cuts, bends, mixes or chooses paths (trim, dash, warp, morph, `C2-rigs`' drawings bent by marks, `P.Drawings`) either treats them as it treats x and y or leaves them as they are, so a width stays where it was drawn on the shape and a brush does not crawl when the line bends. A path without them has width 1 everywhere, as today, and carries nothing.
2. *An edge paint.* For a pixel it finds how deep in the edge it lies: `t`, which is -1/2 where the softness begins inside, 0 on the outline and 1/2 where it ends outside; and how far along the outline the nearest place is, `s`. Its colour is a list of stops at `t`, or a picture at (`s`, `t`).
3. *Grain moves the place where the stops are read*, by a picture's value less a half, most in the middle of the edge and not at all where the edge is hard. So a soft edge is made of grains and not of a blur, whatever its stops. The picture lies on the page (paper's tooth) or runs along the edge (a brush's hairs); both were tried on the scholar and both serve.

What each look is then, with no further machinery:

| Look | Edge paint |
|---|---|
| Light or shade, soft here and hard there | one colour, opaque at -1/2 and clear at 1/2, over the widths; clipped to the part by the `Layer` that exists |
| The warm band at the turn of light | a colour that is there only between -.2 and .6 |
| Rim light | clear further in than `w`; the widths make it uneven |
| Wash, darker at its edge | the wash, and over it a line of varying width that is gone where the wash's edge is soft; one that stops short of the line has its stops moved inward |
| Edge that breaks up in grain | `grain=` |
| Brush, pencil, dry ink along a line | a picture at (`s`, `t`) on a stroke |

## What an author writes

```python
shade = P.Difference(face, P.Circle(1.1).shift(.4*P.UR), fill_color="#7a3b2e", fill_opacity=.5, stroke_width=0)
shade.set_edge(soft={P.LEFT: 0, P.DOWN: .3})             # hard on the left, soft by .3 units at the bottom
shade.set_edge(grain=P.ImagePaint("art/paper.png", width=3))   # and what is soft breaks up in the paper's grain
head = P.Layer(face, shade, clip=face)
scene.play(shade.animate.shift(.2*P.LEFT).set_edge(soft=.1))

stroke = P.Arc(1, stroke_width={0: 0, .2: 9, 1: 2})      # a pen that presses and lifts
stroke.set_stroke(color=P.ImagePaint("art/brush.png", along=True, width=3))
wash = P.Circle(2, fill_color=P.EdgeGradient({-1: "#eabf7e", -.1: "#cf9a55", 0: ("#cf9a55", 0)}, width=.2))
brow = P.trace("head.png").select(inside=place)          # its lines come with the widths they were drawn with
```

- A width that varies goes wherever a width goes, written as a dict from a place to a number. A place is a share of the length from 0 to 1, or a point: the nearest place on the outline. Between two places it changes smoothly along the outline.
- `soft` counts in the scene's units and grows with the shape. `stroke_width` keeps its unit and grows with nothing, as today.
- They animate like any other number, and between two dicts of the same places.

## How the renderer draws it

**Lines of varying width: on the CPU, in the stroker alone.** The 2D function's strokes are outlines made on the CPU (`cpp/curve/src/stroke.cpp`) and filled by the non-zero rule. With widths that outline is the envelope of circles along the line; everything after it stays as it is, on the GPU too, and a line that keeps its width runs the code it runs today. The path's hash takes the widths, so keys and kept outlines are right without a rule.

**The softness: a blur whose width varies, exact at every pixel.** The first form tried was the usual one, distance to the nearest edge over the width there. It is right while the softness is less than the shape is wide. Beyond that it draws the shape's skeleton as bright ridges and mitres its corners, which no soft shadow has (`wide-nearest.png`), and light laid on thin forms is just that case.

What replaces it is the amount of a Gaussian, centred on the pixel, that falls inside the outline. For an outline of straight pieces that amount is its winding number less one term for each piece nearer than four standard deviations, and the term is a known function (Owen's T, four evaluations of an exponential at each end). So:

- with one width it equals a Gaussian blur of the shape (star, L and flower at the smaller widths: within .001 to .02 of a blur computed on pixels, where the difference is mostly that blur's own sampling);
- with width 0 it is the hard edge, and it goes from one to the other along the outline without a seam;
- it is worked out where it is read: nothing to make again when the shape bends, no passes, no margins, no picture kept;
- far pieces add nothing, so a cell needs only the near ones.

`t` is then the depth at which a straight edge would show the same amount, so stops, seams and grain mean the same on every shape. The width at a pixel is the mean of the outline's near it, each piece weighed by nearness up to twice the nearest distance, which has no jump where two places are equally near.

**By cells, in two steps.** What is drawn is the shape grown by its reach. For each cell of 16 by 16 pixels that the reach touches, the CPU lists the pieces that count for some pixel in it, and nothing else is read.

1. *A pass of its own* works out the share at samples: every pixel of a cell where the edge is hard, and every 2, 4, 8 or 16 pixels where it is soft, at most one sigma of the cell's least width apart.
2. *The paint kernel* reads them: a sample as it is, or a Catmull-Rom spline over 4 by 4 of them.

The spline is off by less than one code of 255 from the share worked out at every pixel (one shape; half of the pixels by .03, 99 of 100 by .5). One case must be handled: a sample that lies exactly on the outline is not a piece to skip but half inside, so its distance from the piece's line is held at 1e-5 px or more, on the side that the winding's test gives it.

Times on the L4, in ms, eight runs in one submission, the least of 25 (2026-12-24, Slang on Vulkan, outside the engine). Every shape is a lobed ellipse of 64 straight pieces whose softness goes from 0 to half its size:

| Frame | Shapes, each of the frame | Every piece at every pixel, nearest edge | By cells, nearest edge | By cells, Gaussian at every pixel | **By samples, Gaussian** (samples + reads) |
|---|---|---|---|---|---|
| 1080p | 40, 2% | .64 | .08 | 1.13 | **.41** (.36 + .05) |
| 1080p | 100, 2% | 1.98 | .88 | 2.80 | **.99** (.91 + .10) |
| 1080p | 30, 15% | 2.83 | .20 | 3.78 | **1.12** (.95 + .16) |
| 4K | 40, 2% | 2.92 | .53 | 3.23 | **1.46** (.82 + .70) |
| 4K | 100, 2% | 6.66 | .85 | 8.62 | **3.00** (2.03 + 1.05) |
| 4K | 30, 15% | 11.90 | .83 | 14.16 | **2.76** (1.91 + 1.09) |

So a figure's few dozen light shapes cost about half a millisecond at 1080p. The samples hold still as long as the shape does, so a later version can keep them from frame to frame.

It is a rare paint, in the kernels that only tiles with one run, as pictures are (`docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md`, "A paint that few draws use must not slow the others").

One condition: the outline must not cross itself, or the terms are summed for the wrong inside. The shape operations already give such outlines (`P.Difference` and its kin), and the CPU can pass any other through them.

Considered and not chosen:

- *A blur of varying width made on pixels.* Made again for every bend, never exactly hard, and it knows no place along the edge.
- *Strips of gradient along the outline.* They overlap in tight corners and leave wedges at blunt ones.
- *A distance field kept as a picture.* Good for what holds still, and the edge paint can be kept in a layer as any draw is (`render-research`). Figures bend on most frames.

## Light between two places of a lamp

A light shape that changes into another, with no curves in common, is not an outline: `C2-rigs` found that a mix of the *distances* to the two borders shows one light that travels (`docs/doperpowers/ledgers/2026-12-24-c2-light-between.md`). It is the same paint with another way to `t`, settled with `light-transport`, `C2-rigs`, `cinematic-2d` and `palladion-architecture-design` (2026-12-24):

- `t = (sum(w_k * d_k) + offset) / softness`: any number of distances, each a channel of a picture with a weight that moves in time, and an offset that lets the light swell and shrink. `light-transport` writes it, record and kernels, as a third form of the kept picture.
- What stands behind `t` is one function for both ways: the stops, in encoded values, and the grain. Whoever gets there first writes it.
- `C2-rigs` makes the pictures of distances, and this work writes the author's side.

## The record both kinds share

The edge paint and `render-research`'s textured lines read the same *piece of a path*, listed by cell, so that neither is built twice (`palladion-architecture-design`, 2026-12-24). A piece is straight and stands alone, so a later GPU pass can make the lists without changing the paint:

| Words | What |
|---|---|
| 0-3 | f32: its two ends in frame pixels, y down |
| 4 | the width at each end, two half floats: a line's half width, or an edge's softness |
| 5, 6 | f32: the distance along at each end, measured on the path at rest |
| 7 | the line it belongs to, unique in the step; a line that crosses itself takes the maximum of its pieces and not their sum |

Pieces that share an end bit for bit share its numbers too, so both give the same value on the line between them. A list's entry has the first piece, their count, the line, and the winding at the cell's middle, which outlines alone use.

So that the CPU and a GPU pass can fill the same words (agreed with `render-research`):

- the half floats are rounded to nearest even by one named function, since `f32tof16` may round either way by driver;
- cutting a curve into pieces depends only on the curve, its widths and the tolerance, in single IEEE operations;
- a list has no order. The Gaussian's share and the mean width are therefore sums of integers, and of two pieces equally near the one earlier in its line is the nearest.

## What it asks of others

- **The shape of the record in the package:** numbers on `PathData`'s points (and on what makes paths: a morph's two sides, the drawings bent by marks), an edge paint as a node, and a picture's `along`. The schema's number is given at the merge.
- `C3` (agreed, 2026-12-24): in `cpp/curve`, `path`, `trim`, `dash`, `warp`, `stroke` and `flatten` carry the two numbers; a path without them keeps today's bits. `morph.{h,cpp}` stays as it is, since a change of shape becomes a `LinearPath`, whose sum gets the two as columns. One function splits a curve with its numbers, for trim and for C3's pairing alike. The distance along of a trimmed path is that of the whole path, so a brush does not crawl while a line is drawn on. The evaluator's side starts when `c3/core` is in.
- `C2-rigs`: the matrix of a bent drawing also makes the widths, or keeps them.
- `render-research`: agrees the record above; makes the lists on the GPU when lines that change in every frame need it.
- `light-transport`: a draw's place at rest, which the grain reads so that paper does not slide on a bending arm. Until it is there the grain follows the draw's own space.
- `C5-3d-light`, `C2-rigs`: `man.light(lamp)` lays such shapes; this gives them the brush.

## Built in the same kernels: brighter than white

`C4`'s layers with a distance hold light above white (`docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md`). The same lines of the paint kernels take it, so this work does (agreed with `C4-frame-output`, 2026-12-24):

- a draw has a `brightness` b, 1 by default and then absent from its hash: a factor `encode(b)` on its encoded premultiplied colour, its alpha untouched. That is the definition;
- the blends above white follow the camera page (`2026-12-23-c4-one-camera-design.md`, "Blend modes above white"); a flat drawing keeps today's cut and today's bits;
- a blurred picture's cells hold shares of the brightest part, and the draw carries the factor; a shadow takes none;
- the author writes `brightness=3` or `.set_brightness(3)`. The property, its inheritance (a product down the tree) and the refusal outside a layer with a distance are `C4`'s.

## Order

1. **Lines of varying width,** from `P.trace`'s measured widths to the frame. CPU only. The geometry is done (`c2/line-widths`, 2026-12-24): `PathD.numbers` holds any of width, softness and distance along for each point; trim, dash and warp carry them; `StrokeStyle.widths` strokes them. A line is the union of a round pen's circles, checked against the circles themselves on 300 random paths. Schema 49 has them on `PathData` and `InlinePath`; the evaluator takes them through trim, dash and warp to the frame, and `P.trace` measures them and writes `data-widths`, which the importer reads. A morph of such a line is refused until the morph carries numbers. Next: `stroke_width={share: number}` in the SDK, once `c3/core` is in.
2. **The edge paint** in both executors, `set_edge`, `EdgeGradient`, grain.
3. **Pictures along a line.**

1 and 2 do not wait for each other once the numbers are on the points.
