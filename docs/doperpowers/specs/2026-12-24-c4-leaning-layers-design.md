# Layers that lean: floors, walls and table tops in a drawn world

> **Parent:** [one camera for everything](2026-12-23-c4-one-camera-design.md), rule 10 and step 2 of its building order (`C4`, `M6`). It extends [layers in the world](2026-12-24-c4-world-layers-engine-design.md) ("the engine page"), whose words it uses. Status: first draft; nothing is built. Binding once agreed: the record, the arithmetic, the picture's definition. The rest is `C4`'s to change by measurement.

## What it is for

The owner approved a market shot in which the camera goes from under a palm, over a paved square, to a well. Its ground runs from the camera's feet to the town. Without such a ground, a drawn world is a row of cards: figures slide over the floor as the camera moves, and the focus has nothing to run along. The prototype drew that ground; the engine can't yet.

```python
square = paving.at_distance(bottom=5, top=100)      # its lower edge is 5 ahead, its upper edge 100
wall = houses.at_distance(left=6, right=60)
```

The drawing looks as laid out until the camera moves. Then it moves as a plane in space, and its blur changes along it.

## The record

Two fields more in `WorldLayer`:

```
enum LayerTurn : ubyte { Faces = 0, Stays = 1 }
  lean:Vec2 (id: 5);        // in the layout's units: 1/D(x) = (1 + lean · (x − anchor)) / d₀. (0, 0) stands upright
  turn:LayerTurn (id: 6);   // Faces: it turns to the camera, as all do today. Stays: it is a plane fixed in the world
```

A layer that leans has `Stays`; one that doesn't may have it too (a painted flat on a stage, a turned card). Nothing else changes: `Distance` is the distance at the anchor and slides the whole plane ahead or back, `as_seen` and the shutter mean what they mean.

`1/D` is linear and not `D`, because only then is the thing a plane: straight lines stay straight, and the drawing keeps its perspective.

## The arithmetic

With the engine page's names, a point `x` of the layout stands at `D(x) = d₀ / (1 + lean · (x − anchor))` ahead, `(X, Y) = c₀ + (R(θ₀)⁻¹·L(x) − h₀) · D(x) / K₀` across, in the axes of `P₀`, then slid by `d − d₀` along `P₀`'s way ahead. A camera sees it by the engine page's formula for a point, after the turn from `P₀` to `P`.

- **Layout to frame is a homography** `H`, since `(X, Y, D) · (1 + lean · (x − anchor))` is linear in `x`. At the layout's own camera it is `frame₀` itself, as for standing layers.
- **Where it isn't seen:** points with `1 + lean · (x − anchor) ≤ 0`, or nearer than the fade near the lens ends. The fade goes by each point's own distance.
- **`1/z` is linear across the screen**, by the inverse of `H`. So the lens's disc has the diameter `|linear function of the place on the screen|`, 0 along one straight line, the line of focus. Everything below rests on that.

## The picture

1. **Sharp:** a pixel is the mean of what lies under it. Where the picture is laid down larger than, or about as large as, it was laid out, that mean is of encoded values, as for a standing layer. Where it is much smaller (the far end of a floor), it is a mean in light, or a floor of bright and dark stones would darken towards the horizon. *(Open: where the one passes into the other; settled by a picture, together with `C9`'s rule for images on surfaces.)*
2. **Blurred:** each point spreads over a disc of its own diameter, in light. A pixel `q` so gathers the points `p` with `|p − q| ≤ r(p)`, each weighted by `1 / (π r(p)²)`. With `r` linear that region is an ellipse, known in closed form. There is no ladder of widths and so no ring around a lamp.
3. **Over the shutter** as for every layer: three instants, here of `H` with its last number held at 1, a parabola through each of the other eight.
4. **What covers what** goes by the distance at the pixel, so a leaning layer has no single place in the order. Between it (`F`, alpha `f`) and a standing layer (`S`, alpha `s`) lies the line on the screen where both are at one distance. With `m` the share of `F` that is before `S`, going from 0 to 1 across that line, the two together give `S + F − (1 − m)·s·F − m·f·S`, with the alpha `s + f − s·f`. So there is no seam, and a half-transparent floor isn't laid twice.
   - The passage is as wide as `F`'s blur there: a soft floor spreads over the feet of who stands on it, as the prototype showed.
   - **Feet.** A drawn figure's toes reach below the line on which it stands. A sharp floor would cut them off. So `S` stays before `F` for a tenth of its own height below the line; `F`'s blur takes that back.
   - Two leaning layers cross in the same way, along the line where their `1/z` are equal.

## In the engine

- **`engine.lean2d`**, one run for all leaning layers of a frame: from a layer's kept parts to its picture on the screen at the shutter's middle, with a margin for blur and movement; sharp first, then gathered over the ellipse, in cells of an eighth to a quarter of the disc, chosen by tile. Its product is the frame's own. `world2d` lays it down as it lays any picture, with a projective map for the movement from the middle.
- **Kept parts of different cells.** The near end of a floor may be laid down at 8 times its size and the far end at a fiftieth. A kept part is already named by content, cells and place, so each part takes the cells its nearest visible edge needs, in steps of 2, and the reads mix two steps. While the camera travels, a part is drawn again only when its step changes.
- **Reads** follow the footprint: a long one is taken as several reads along it, 16 at most.
- **A layer that changes** (water, a crowd's shadow) comes from `engine.layers2d`, by pieces: a map to cells is affine there, so the visible part is split into bands whose scale changes by at most 2.
- **3D:** a leaning layer is one more plane in the fold's list, with its `1/z` as three numbers.

**Expected on an L4 at 1080p, not measured:** 0.3 to 0.5 ms for a full-screen floor, half of it blurred.

## What shows that it is right

| | |
|---|---|
| The arithmetic | corners and random points against projection in binary64, for poses, lenses, shifts, frames; the layout's camera gives the layout to the bit; a standing layer with `Stays` equals one with `Faces` while the camera only moves |
| The picture | `exact-2d`'s renderer by rays; a chequered floor to the horizon under a slow travel, without crawling; a point lamp on the floor through a focus pull: its light's total and its disc |
| Order | a figure whose feet stand on a sharp and on a soft floor; a wall that passes before a figure; a half-transparent floor under a figure: no line, no double layer |
| The whole | the market shot, drawn by the engine alone, beside the approved one: the owner |

## Open

- Whether a tenth of the height is right for feet, or whether the author names the ground (`figure.stands_on(square)`), which would also place the figure at the right distance by where it is drawn. The second reads better in a script; it needs `C3`.
- Shadows of standing figures on a leaning ground: a drawn shadow is part of the ground's own drawing or a leaning layer of its own. Cast by the engine only with 3D.
