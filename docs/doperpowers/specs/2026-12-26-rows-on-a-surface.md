# Rows that lie on a thing: `P.Rows.on(thing, count)`

Design page of `C5-3d-content`, 2026-12-26. Asked for by `C5-cinematic-3d` (5d2dd6b2:126, 127), worded by `C3-Manim-Advisor` (f89c9ffe:32). Built on `c5/rows-on` (#1085) for the 53rd landing. No change of the schema: all of it is a table's formulas ([a table of rows](2026-12-24-table-of-rows.md)).

## What it is for

Hair, scales, feathers, grass and flowers on a hill, barnacles, rivets, drops on a glass, lights on a city's ground, a crowd on a slope, snow on branches, moss, brush strokes. Whoever wanted them wrote the same twenty lines: a triangle by its area, a random place in it, the normal there, a frame about it, a random turn. Where the thing moves or bends it went wrong: strokes lay up to 13 cm beside their leaf.

The general thing is a table whose rows have places on something and keep them there. What is drawn at them is `P.Copies`, as ever.

```python
hairs = P.Rows.on(bear, 60_000, seed=2, tint=lambda r: P.interpolate_color(LIGHT, DARK, r.uv[1]))
fur = P.Copies(lambda r: P.Mesh(*blade, color=r.tint), hairs)
grass = P.Rows.on(hill, gap=.03, where=lambda r: r.normal[2] > .8)          # as many as fit; none on the cliffs
trees = P.Rows.on(hill, 400, gap=2, up=P.OUT)                               # upright on a slope
drops = P.Rows.on(glass, 900, offset=.002, size=lambda r: .01 + .03 * r.chance)
```

## What it says

| Word | Meaning |
|---|---|
| `thing` | a surface, a solid, a model or a part of it, a group: by area over all of its surfaces |
| `count`, `gap=` | how many, how near two may come (metres, as the thing stands at that line). A gap alone: as many as fit. A count that does not fit the gap is refused with the number that does |
| `where=` | a function of the row: a condition, or a share from 0 to 1. The count is of those that are left |
| `up=` | the way each stands: by itself the normal; `P.OUT` for a tree. A direction, or a function of the row |
| `along=` | the way its x lies, laid into the surface: `along=P.IN` combs downwards. A function of the row may follow the time. Without it each is turned at random about its up |
| `offset=` | how far off the surface, along the normal; it grows with the thing |
| `size=` | how large each is as the thing stands at that line; it grows with the thing |
| `seed=` | another deal |
| any other | a column as in `P.Rows` |

A row has `place`, `turn`, `normal`, `uv`, `chance` (its own number from 0 to 1), `grown` (how much the thing has grown since that line), the mesh's own `value` and `color` there, and a simulation's numbers by their names, `r.foam`. A column that is stated takes the place of ours and may read it.

What a row knows of the thing beyond its surface: `r.inside`, whether it lies within another of the group's things, and `r.inside_by`, how deep; `r.color` holds the thing's own picture as it is worn, and `r.image("mask.png")` is a picture of the author's at the row's u and v.

**Within a thing:** `P.Rows.inside(body, count, gap=, where=)` spreads rows evenly through the volume of what is closed, with `r.depth`, how far below the skin each is. The deal goes along lines through the body at even paces, so a thin or bent body is filled as readily as a thick one. What lies within two solids is filled once, and sheets that only together shut a room are one solid. A thing whose form changes by itself is refused until rows can stay with its volume.

## Along a line

`P.Rows.along(cable, 18, up=P.OUT)` holds eighteen lights on a wire. `P.Rows.along(sheet, gap=.12, inset=.04, corners=True)` holds rivets round a sheet, a row at each corner. A curve, rod or rope gives its centre line, a drawing its outline. On solids and meshes the lines are rims and edges over 30 degrees; `edges="rim"`, an angle, or a function of an edge picks which. At a fork one line ends and others begin; the place they meet belongs to just one.

Measure each line once where the script asks, by length in the scene. Split a count among the spans by length, or fit as many intervals of at least the gap as possible. Meet the two ends, or meet the start again without doubling it. `corners=True` meets turns from 30 degrees too. A change of count here **moves** the places, not their first random numbers. `where=` leaves holes: taking out a light leaves its neighbours where they were. A row knows its `line`, that line’s `length` and its share `along`.

An edge gives a triangle and two shares; an inset gives a place on the sheet, the joins mitred at its corners. The x axis goes along the line, z between the two face normals or out of the one. A free line carries its up by the shortest turn from step to step, giving back any drift evenly round a loop. A changing formula keeps the parameter, not the distance; a rope reads the same rods as the skin. A drawing may move, not exchange its outline under the copies. A rig's skin in general, cloth solved after the script and an inset from a ridge with two faces to choose from are not done yet.

`P.Rows.on(hill, gap=.2, clear_of=trees)` puts the trees' places and normals, as they stand at this line, in the gap test first. Like the spacing of the trees themselves this is not a constraint on where they go later.

## What must be true

- They stay on the thing as it moves, bends, changes shape or is animated later in the script, in every frame, one drawn alone included.
- They stand by the thing's shape at the line that makes them.
- For a deal by chance the first n of a larger count are the same ones: a film tried with 300 keeps its look with 60,000. A small change of the thing moves them a little and deals none anew.
- A group that holds the thing and its copies is moved once: the copies go by the thing, whatever is done to them too.
- What has no surface to stay on (poured, torn: other triangles from moment to moment) is refused by name, and so is a thing not drawn yet as said here.

## How

- **The deal**, in the script, by numpy: candidate k has its own five numbers from `seed` and k alone (a counter-based generator, read row after row), so a longer deal begins with the shorter. Triangle by area, shares by the square root. `where=` is asked of all candidates at once, its columns as arrays. `gap=` takes them in their order and leaves out whom an earlier one is too near to (a grid of cells; two whose normals are opposed are on two sides of a leaf and don't count).
- **Constants of a row:** its part, its place, normal and direction in the part's own space, or u and v on a formula's surface; `uv`, `value`, `color`, `chance`.
- **Where it is, a formula of the row** which the GPU works out for all rows at each moment:

| The surface | Place and normal |
|---|---|
| a mesh that keeps its shape | the part's world matrix, read live, times the constants |
| a formula's | its own formula at the row's u and v, and the cross product of its slopes there |
| data by samples (`P.Mesh.from_samples`) | sampled columns: the three corners' places mixed by the shares, at the same steps. On an edge the sides and their speeds are mixed first, so that even between samples the normal is square to the face |
| bent (`bent_by`) | the copies take the bends of the thing, as copies in a bent group do |

- **A group's parts** move each by itself: the matrix is chosen by the row's part. Up to 64 parts; more are refused until parts that stand still to one another are taken together as the scene is compiled.
- **In `P.Copies`** the place is wanted in the copies' own space, and the rows say where in the scene. So as the scene is compiled the copies' node takes, in place of what the script did to it, the inverse of the world matrix of what holds it (a turn, a lean and a size, which any such matrix has), and its own space is the scene. So it holds in any nesting, mirrored or stretched unevenly too, and a move of the copies alone does nothing. A copy of the copies made together with the thing lies on the copy of the thing.
- **On a round thing** (a cylinder, a sphere, a bevel) a row lies on the round surface itself and not on the triangle it was chosen by, since the mesh is made again with more of them as the scene is compiled: half way from the triangle to the planes at its corners, by the shares, which is exact for what is curved evenly and for 24 sides a ten-thousandth of the radius off.

## Where it caps, and later

- It strews and does not pack: large things on a surface can go through each other.
- Strokes that follow the picture and not the surface (an outline's along a silhouette, hatching with an even spacing on the screen) have no fixed place on the thing: the rim runs over it as the camera turns. They are rows by the drawn picture, another table with a question of its own: which stroke of this frame is which one of the last.
- Drawings (a filled area: stipple, windows on a drawn town, letters) with 2D copies.
- A rig's skin, once skins are drawn: the same shares over the skinned corners.
- Samples are copied out for the rows, a place and a turn a row a moment. For millions of rows on a long simulation the GPU should read the shape's own blocks: an operation "the place on that surface at that triangle", behind the same words.

### Many small ones from afar

Asked for by nobody in a script: the renderer thins by how large a copy is in the picture. The form is `Palladion-advisor`'s (study 17, by eye on stills; frame times and motion not measured), after Cook, Halstead, Planck and Ryu, "Stochastic Simplification of Aggregate Detail" (2007). Strands have it already in the fine-things study (`c12/fine-things`); this is for what has a face: leaves, blades, pebbles, feathers.

- The first n rows of `P.Rows.on` are an even choice of all, by the deal above. A table of an author's own is brought into a random order once, in the build.
- No copy is drawn thinner than about 0.7 pixel over its narrowest width. Where it would be, the first 1/w of the rows are drawn, each w times as wide: together they cover as much, and colour and outline hold.
- The last tenth of those that are drawn shrink to nothing, so that none pops as the camera moves.
- *One w for a coat, not for a meadow:* a field that runs from the lens to the horizon needs its w by the row's own distance. The row's number against its own 1/w decides then, which the GPU can ask of each row as it lists them; no cells, no levels.
- Below that size the thing's own mean colour, painted on its skin, takes over. How that is made (the rows' colours averaged over the surface, with their mean normal's spread as roughness) is open.

**Built** on `c5/small-55` for the fifty-fifth landing: each copy decides by its own distance, as the list of copies is filled (`Copies.thins`, `drawnFor` in copies.slang; the narrowest width is `_thick` in `three_d/copies.py`). A thing with a part whose points are worked out isn't thinned yet ([copies with forms of their own](2026-12-28-copies-with-forms-of-their-own.md), Later).

**Measured** on an L4 at 1080p with 8 shutter steps, the same picture to the eye: 2.94 million leaves, a third of the usual size, took 35.9 ms a frame instead of 48.3 (the opaque raster 10.7 instead of 16.9, writing the list of copies 3.7 instead of 9.8). 1.09 million leaves of the usual size, few of them thinner than the limit, stayed at 32.6 ms.

Still to judge: whether a thinned meadow is as calm in a slow camera move as the full one averaged from 16 times the samples.
