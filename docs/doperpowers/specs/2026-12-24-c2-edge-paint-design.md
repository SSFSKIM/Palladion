# A paint that knows its shape's edge, and lines whose width varies (C2): a proposal

2026-12-24, `C2-shapes-svg`. Status: proposed; the paint's formula is tried in numpy, nothing is in the engine. It asks for one schema number and for a decision on who builds which step.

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

A line of varying weight alone ranks 13th of 15, so it is not worth an engine step of its own. It is the first and cheapest part of this one.

**Tried in numpy** on a new still life (`~/.local/share/palladion-c2-edges/still.png`, by `still.py` beside it): the same shapes flat, with one blur, and with edges that are hard and soft by place, a warm band and a rim from the same shapes. The third reads as painted light; the second looks out of focus. (The third also has two plain gradients on wall and table, which the engine has today; the fruit, their shade and their shadows are the comparison.)

## One idea

**A path carries a number at each of its points, and a paint may read the edge.**

1. *Numbers on points.* Beside its x and y each point of a path, control points included, has a width. It is one more coordinate of the curve: whatever cuts, bends, mixes or chooses paths (trim, dash, warp, morph, `C2-rigs`' drawings bent by marks, `P.Drawings`) treats it as it treats x and y, so a width stays where it was drawn on the shape. A path without them has 1 everywhere, as today.
2. *An edge paint.* For a pixel it finds the nearest place on the outline: how far (`d`, less than 0 inside), how far along (`s`), and the width there (`w`). Its colour is a list of stops at `d / w`, or a picture at (`s`, `d / w`).

What each look is then, with no further machinery:

| Look | Edge paint |
|---|---|
| Light or shade, soft here and hard there | one colour, opaque at -1/2 and clear at 1/2, over the widths; clipped to the part by the `Layer` that exists |
| The warm band at the turn of light | a colour that is there only between -.2 and .6 |
| Rim light | clear further in than `w`; the widths make it uneven |
| Wash, darker at its edge | two stops near 0; one that stops short of the line begins at -.1 |
| Edge that breaks up in grain | the stops' alpha against a picture's grain, instead of a ramp |
| Brush, pencil, dry ink along a line | a picture at (`s`, `d / w`) on a stroke |

## What an author writes

```python
shade = P.Difference(face, P.Circle(1.1).shift(.4*P.UR), fill_color="#7a3b2e", fill_opacity=.5, stroke_width=0)
shade.set_edge(soft={P.LEFT: 0, P.DOWN: .3})             # hard on the left, soft by .3 units at the bottom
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

**The edge paint: in the 2D function, by cells.** What is drawn is the shape grown by its reach, which the same stroker gives. For each cell of 16 by 16 pixels that the edge's reach touches, the CPU lists the pieces of the outline that can be the nearest for some pixel in it; the kernel reads those few and no others. `cinematic-2d` measured the plain form, every pixel against all 64 pieces of a shape, at 0.65 ms for 40 shapes of 2% of the frame at 1080p and 3.3 ms at 4K (L4, by itself). Most cells have two to five candidates, so I expect a fifth of that or less; the trial measures it. It is a rare paint, in the kernels that only tiles with one run, as pictures are (`docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md`, "A paint that few draws use must not slow the others").

Considered and not chosen:

- *A blur of varying width.* It has to be made again for every bend, is never exactly hard, and knows no place along the edge.
- *Strips of gradient along the outline.* They overlap in tight corners and leave wedges at blunt ones.
- *A distance field kept as a picture.* Good for what holds still, and the edge paint can be kept in a layer as any draw is (`render-research`). Figures bend on most frames.

**The width far from the edge** is the nearest place's. Where two places are equally near it may jump, and I expected a crease there. In the still life none shows, and weighing all pieces by their distance instead changes a pixel by a few codes at most (`still2.png`, right, four times enlarged). So the cheap form goes first; a shape whose softness reaches past its own middle is what the scholar has to show.

## What it asks of others

- **A schema number**, one: numbers on `PathData`'s points (and on what makes paths: a morph's two sides, the drawings bent by marks), an edge paint as a node, and a picture's `along`.
- `C3`: trim, dash, warp and morph in `cpp/curve` are shared with it. Each handles one more coordinate; for paths without widths nothing changes.
- `C2-rigs`: the matrix of a bent drawing also makes the widths, or keeps them.
- `render-research`: the paint's kind and its cells in the 2D function.
- `C5-3d-light`, `C2-rigs`: `man.light(lamp)` lays such shapes; this gives them the brush.

## Order

1. **The rest of the trial, no engine code:** the scholar and one more new drawing, and a shape softer than it is wide. It settles the ramp and whether grain is a second kind of edge or a use of `ImagePaint`.
2. **Lines of varying width,** from `P.trace`'s measured widths to the frame. CPU only.
3. **The edge paint** in both executors, `set_edge`, `EdgeGradient`.
4. **Pictures along a line.**

2 and 3 do not wait for each other once the numbers are on the points.
