# What a 2D picture is, exactly

> The definition that the exact renderer draws ([its plan](../plans/2026-12-24-p1-c9-exact-renderer.md)) and that the engine approximates. The package's schema (`cpp/ir/schema/package.fbs`, `common.fbs`) says what each node and field means and root `I4` how overlays meet the scene; this page adds what stood only in code or in the renderer's own documents. Written by `C9` on 2026-12-24. Confirmed on 2026-12-24 by `C2-shapes-svg` (order, groups, clips, masks, blending, strokes, points that are not finite) and `light-transport` (paints, images, blurs), whose corrections are in it; the last form of `Plus` over 3D is `C4-frame-output`'s. *(choice)* marks what is Palladion's alone.

## A pixel

At a point of the frame the drawings below it give one premultiplied colour and alpha, in sRGB-encoded values, by the rules of this page. A pixel's overlay is the mean of that over the pixel's square. Nothing is evaluated at a pixel's centre alone: a gradient, a hard stop in it, a blurred picture's edge and a clip's edge are averaged like any other. The one exception is an image that is not `pixelated` (under Paints), whose pixels are already means. Where there is 3D, `I4` also asks the alpha at points. Over the shutter each instant gives its picture, laid on what lies behind in encoded values; the instants are averaged as light. In a frame without 3D that has a layer in the world, `C4`'s design for those layers says instead which instants are taken ("One instant for all that is sharp").

In a frame without 3D the background is the lowest drawing where any draw blends otherwise than normally, so `Multiply` darkens it.

## In what order

- Siblings are painted by `ZIndex`, then `PaintRank`, then node order, each with its subtree; a NaN counts as 0. A path's fill comes before its stroke.
- `Opacity` multiplies down the tree and acts on every draw by itself. From schema 45 on it stops at a group with `isolate`, a mask, a `LayerOpacity` that is not a constant 1, or a blend mode (this last from schema 51 on): that group's own `Opacity` and all above it fade the group's picture whole, and only what is inside it still counts draw by draw. A draw's alpha is its paint's, times `FillOpacity` or `StrokeOpacity`, times that product, each held to 0 to 1.
- *A group shows as one picture* where it has a `LayerOpacity` that can differ from 1, a blend mode, a mask or `isolate`: what is inside is composited alone, on nothing, then multiplied by its clip, its mask and its `LayerOpacity`, then laid on what is below by its blend mode. A clip alone does not isolate: it only narrows each draw inside it. A clip is the fill region of its path, sharp at every point. A mask is itself a group: composited alone, on nothing, and read at each point as its alpha, or as the luminance of its premultiplied encoded colour, 0.2126 R + 0.7152 G + 0.0722 B. Light without alpha that `Plus` leaves in a group's picture is kept when the group is laid down.
- *Blending* is the W3C compositing document's formula for the mode, in encoded values. `Plus` adds colour and leaves the alpha below as it is. `Atop` lays the colour on what is below as far as that covers, `cs·ab + cb·(1 − as)`, and leaves the alpha below as it is, so a shadow inside a shape adds nothing at the shape's edge. Outside every group that blends among itself the frame lies below, whose alpha is 1, 3D or not, so it is Normal there. Every step's sum is held at white, but in the picture of a layer in the world, whose light the 3D frame uses past white (the kept-layers design, "Colours above white").
- *Where `Plus` has left more colour than alpha,* W3C's straight colours don't exist, so these are the forms (`C2-shapes-svg`'s, W3C's exactly wherever no colour exceeds its alpha). With `cs`, `cb` premultiplied and `as`, `ab` the alphas, the sum is `(1 − ab) cs + (1 − as) cb + T`, where `T` is: Multiply `cs cb`; Screen `cs ab + cb as − min(cs cb, cb as)`; Darken `min(cs ab, cb as)`; Lighten `max(cs ab, cb as)`; Overlay and SoftLight `as ab B(cb/ab, cs/as)` with both quotients held to 0 to 1, and nothing where either alpha is 0.

## Points

A path's points are the evaluator's, narrowed to 32 bits; whether two of them coincide is judged on those.

A segment with a point that is not finite is left out and the rest is drawn. The pen goes to the left-out segment's end where that is finite, and the next segment starts a new run there; where it is not, the next finite segment only places the pen. A fill closes each run by itself. A `Close` after a gap draws the line back to the subpath's start where that is known, and the first run, which began there, is joined on behind it; after a move that is not finite the start is unknown and a `Close` draws nothing.

## Strokes

- The centre line is the path as the evaluator gives it (trimmed, dashed, warped), placed by the node's transform. The width is `StrokeWidth` times the inherited `StrokeScale`, in units of the frame, the same in every direction whatever the transform.
- The stroke is the union, each point once, of what the normals of half the width sweep on either side of the centre line, the joins and the caps. Where a curve turns tighter than half the width, all that its normals sweep belongs to it. Where its direction turns round at an inner point (a cusp, or a straight curve that doubles back), the disc of half the width around that point belongs to it: that is what every curve near it sweeps, and what Cairo draws.
- Joins and caps are SVG's. A miter longer than `miter_limit` times the width is bevelled; a limit under 1 counts as 1.
- *When a subpath is closed* *(choice, Manim's)*: where it has a `Close`, or its first point `(x0, y0)` and last `(x1, y1)` satisfy `|x0 − x1| ≤ 1e-6 + 1e-5 |x1|` and the same in y, in scene units, which is before the scene's camera (`Composition.view_group`) places them. A closed one has a join where it meets itself and no caps. Its last point is taken to be its first where they lie within 1/256 pixel of each other; farther apart, a line joins them.
- *Subpaths without length* (a closed one whose control points all lie within 1/256 pixel of its first counts as one)*:* open, a dot under round caps, a square along the axes under square ones, nothing under butt; closed, a dot under round caps and else nothing.
- *A closed subpath that is one line out and back* has flat ends under `Miter` and `Bevel` and half discs under `Round`, whatever its caps.
- *Lines whose width varies along them* *(choice)* (`PathData.widths`, from schema 49 on; `c2/line-widths` until it lands): each point of the path, control points included, has a share of the stroke's width, and between two points it goes as the curve does, with the same parameter. The line is the union of the circles along the centre line whose diameter is the width there. So its sides are the circles' common tangents and lean where the width grows. Joins stand on those sides; caps have the end's width, and a butt or a square one cuts straight across. A closed subpath whose width at its end is not that at its start has two caps there and no join. Where every share is 1 it is the stroke above.

## Paints

- *A colour's components are held to 0 to 1 before anything else is done with them*, a plain one's as a stop's, in encoded values: a tween may overshoot.
- *A gradient* gives every point the colour at its coordinate, mixed between the two stops around it in the stated space (encoded, linear or OKLab), premultiplied or not as it says, then held to 0 to 1 per component (OKLab leaves sRGB between two of its colours; the component is held in linear light), encoded and premultiplied. OKLab is Ottosson's, with their matrices from linear sRGB. Coordinates, spread, a radial one's circles and the degenerate cases are the schema's, which are SVG's.
- *A blurred picture* is the picture of its source by the rules of this page, at every point and not in pixels, spread by the Gaussian of `BlurSigma` in the source's own space, with no cut-off. What is averaged is premultiplied: the encoded values, or the linear light they stand for, encoded again afterwards. The engine's kept picture on a coarse grid is the approximation; its design calls its method the definition, which holds for the engine's own tests. It is within 2 codes of this from about 1.25 pixels of blur upwards and leaves it below that, by up to 9.5 codes at 1 pixel, 25 at 0.6 and 37 at 0.3 in the worst pixel of a sharp corner.
- *A picture with BlurSigma 0* is where the blur goes as it goes to 0: its source at every point, an image in it included, which is then read at points and not once for each of the frame's pixels.
- *An image's* pixels are samples at their centres, taken as encoded values times alpha. Past its edges the nearest edge pixel goes on (or the image repeats or mirrors, once a paint can ask it); only the path's outline cuts. `pixelated`: each point has the colour of the pixel it lies in, averaged over the frame's pixel by the general rule.
- *An image that is not `pixelated`* is, between its pixels, the Catmull-Rom cubic (`a = −1/2`) in x and in y, then held to an alpha within 0 to 1 and a colour within 0 to alpha. The frame's pixel takes it at the pixel's centre where the image is drawn at its own size or larger, so an image on the pixel grid shows its own bytes. Drawn smaller, the pixel takes its mean over a box in the image's pixels, along the image's own rows and columns, with sides `√max(0, w² − 1)`, where `w` is the frame's pixel's width along a row or a column, `√(a² + c²)` and `√(b² + d²)` of the linear map from the frame's pixels to the image's (`x` from `a, c`, `y` from `b, d`): the footprint less the image pixel's own. So a turned image's box turns with it, and nothing jumps as it turns or stretches. The outline's cover multiplies the result as for any paint. The engine reads halved copies that keep more fine detail than a mean does, on purpose.
- *Tinted and inverse* pictures are the schema's. The opacities on the way from the source multiply what is painted, after the inverse: an inverse picture whose source has faded to `f` has the alpha `f·(1 − α)` (`C2`'s, whose schema says it more loosely: an inner shadow's source is the shape itself, and it has to go as the shape goes). Where the source's picture is empty, an inverse one paints its plain colour, times `f`. Where a node on that way is not visible nothing is painted, inverse or not. The exact renderer refuses, by name, a blur in linear light over a source whose `Plus` left more colour than alpha: what is averaged there is not defined yet.

## Lattices

`LatticeLines` is drawn as the schema's text says, from the node's and the view's transforms, and not from the path that `evaluate()` gives, which is what reads are taken on.

## Over 3D

As root `I4` says, with its bound where `Plus` leaves more colour than alpha.

## Drawings on planes in the world

What a layer on a plane shows, how it is seen and what covers what: "The arithmetic" and "The picture" of [drawings on planes](2026-12-24-c4-leaning-layers-design.md). For the order (`C4` and `C9`, 2026-12-25):

- *All that is in one plane is one drawing,* whatever lies on what (at the shutter's three instants one part in 10⁶ of `1/z` apart at most: between them the numbers of a drawing that slides on a plane that turns stray from the plane by more than that): at each moment its layers are laid on one another place by place, each taking what is behind it to `C + T · B`, channel by channel, with its own opacity, brightness, blend and fade; the lens and the shutter take the mean of what comes of that. A pixel of it is the mean by area at every distance from the focus, so where edges of two layers coincide nothing shows between them. Who stands on one of its layers stands on all of it.
- *Paint order holds among the drawings on one plane, but nothing lies under its own ground:* **of all things whose ground is already drawn (or that have none), the one painted first is drawn next.** Drawings painted after what they lie on so keep their paint order, and one painted before its ground comes in as soon as that is drawn.
- *A ground that shows nothing is one all the same:* hidden, clear, without a drawing, or in a group that is wholly clear. What lies on it waits for it. Between a plane's drawing and an upright layer at the same distance the paint order of the first layer drawn in that plane decides, whether that one shows or not.
- *Who stands on a layer that is on no plane at that time* stands by himself, as an upright layer without a ground. What lies on such a layer is refused by name.

## Coming, each defined on its own page before it lands

- A paint that knows how far it is from its shape's edge (`2026-12-24-c2-edge-paint-design.md`).
- A paint read at a drawing's place at rest, and light mixed between the lamps' places: "What it means" in sections 1 and 2 of `2026-12-24-c2-rest-and-field-paint-design.md` (`c2/rest-light`).
