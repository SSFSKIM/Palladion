# Copies, each with a form of its own

Design page of `C5-3d-content`, 2026-12-28. Status: proposed for the 55th landing, not built. It follows [a table of rows](2026-12-24-table-of-rows.md), [bending](2026-12-25-bending.md), [shapes by samples](2026-12-25-shapes-by-samples.md) and [rows on a surface](2026-12-26-rows-on-a-surface.md).

## What it is for

A copy has its own place, turn, size and look, and the form of all the others. So a meadow leans as one blade, a flock beats its wings together, and a scale laid on a curved back stands off at its ends. Whoever wanted otherwise made one great mesh by numpy, which then has no rows, no looks of its own and no motion but what was baked into it.

What is missing is one thing: **the form of what is copied may read its row.** Then these are scripts and no features:

- grass, reeds, hair and trees that each lean, curl and sway by their own numbers;
- a flock, a school, a crowd by samples, each at its own moment: `time=X.time() + r.late`;
- crystals, cells, towers and stones whose formula has the row's numbers in it, no two alike;
- strokes, scales, stitches, stickers and plates that lie along the surface they are on, however it is bent (asked for by `C5-cinematic-3d`).

## What a script says

Nothing new for the first three. What a function of the row makes may use the row wherever a form is said:

```python
reeds = P.Copies(lambda r: P.Cone(.01, 1).bent_by(lambda x, y, z: (x + r.lean * z**2 + .05 * X.sin(X.time() + r.late) * z**2, y, z)), rows)
birds = P.Copies(lambda r: P.Mesh.from_samples(24, beats, faces, time=X.time() + r.late), flock)
towers = P.Copies(lambda r: P.ParametricSurface(lambda u, v: ..., ...), rows)          # r.tall, r.twist in the formula
```

For the fourth, the way a row of `P.Rows.on` gives what lies `x`, `y` along the surface and `z` off it is one function of the row, `r.on(x, y, z)` (the word is `C3`'s to settle), and laying a thing along the surface is a bending by it: `scale.bent_by(r.on)`.

## What must be true

- A copy with a form of its own is one of the copies in all else: culled, thinned from afar, lit, shadowed, mirrored, marked, blurred by its own motion, and given its row's look.
- A form that reads no row stays what it is today: one mesh, shared by all. One that reads a row and neither the time nor anything that moves is worked out once and kept.
- The same bend said on a single thing gives the same points, to the bit.
- The limit is the card's memory, said by name when the package is made: so many copies of so many points.

## How

**The schema has it already.** `Surface.bend`, a formula's outputs and `SampleTime` are expressions. `validate.cpp` allows a row's column in a copy's look (`own_of_each_copy`) and refuses it in its form; that list grows by the three. Nothing is added to the format.

**One product: the posed points of every copy.** Today a bent or sampled mesh is posed by a kernel into `posed.points.v1`, 24 bytes a vertex a step, and a copied one is refused. The new node runs the same kernel over copies × vertices, reads the row's columns as the rows' own kernels do, and writes the same layout, copy after copy. Its points are in the space of the thing, before the copy's place, turn and size, so that the rest of the copies' path (the row's matrix, the test against the view, the look) stays. It also writes each copy's own box, which the culling asks instead of the one box of the mesh.

**The raster** finds a corner by the mesh's own index. For such a draw it adds the copy's number times the mesh's vertices. The one function that reads a vertex takes that; uv, vertex colours, the values and the place at rest go on by the mesh's own index, which they share.

**Motion.** The path of copies takes one rest point through the row's matrices of two moments. Here the point is another at each moment too, as with a posed mesh alone. What takes the copies' motion for rigid (`copyCarried`, and what a still tile is told by) asks for the points.

**Rays.** One structure for a mesh and an instance a copy serves only what all share. A structure for each copy would be tens of thousands a frame. So the copies of one draw that are there become *one* structure: the posed points taken through the copies' matrices, and the mesh's triangles written out copy after copy once. The hit's triangle number gives the copy and the triangle. It is refitted from step to step as posed meshes are.

**Cost, to be measured first.** 60,000 blades of 14 vertices and 12 triangles: 840,000 points, 20 MB a step and 10 MB more for the rays; 720,000 triangles to refit. Working out the points is a compute pass over simple formulas. What far copies save by thinning they save here too, and more: a copy that isn't drawn isn't posed.

**Laying along a surface.** `r.on(x, y, z)` for a formula's surface is the formula itself at the row's u and v moved by the steps that x and y ask for, so it is exact as far as the steps are small beside the formula's own changes. For a mesh it is the tangent plane bent by the surface's curvature at the row: three numbers a row, taken as the rows are dealt from how the normals turn over the triangles about it. The thing's own bends then act on the point, exactly. A stroke that is long beside the radius of what it lies on wants pieces, and the build says so.

## In steps

1. Bends that read the row, raster and rays; what stands still is kept.
2. Samples at a moment of the row's own; formulas.
3. `r.on`.

## Where it caps

- The number of points is copies × vertices. Dense things in large numbers want levels of detail, which belongs to the dense shapes ([gpu-driven rendering](2026-12-24-c12-3d-picture-design.md)).
- A figure on a rig, copied with a pose of its own, is the same product with the skin's kernel. It waits for `PC-characters-3d` and the study of crowds; nothing here stands in its way.
- A cut, a mark and a body of water take a copied thing by the form that all share, and refuse one with a form of its own until somebody needs it.

## Judged by

A field of 60,000 reeds in gusts, each swaying by its own numbers, with shadows and a shutter; a flock of 2,000 by samples, none in step with its neighbour; scales on a bent back beside the same scales laid by hand as one mesh. The first of them within 3 ms a frame of the same field with one form on an L4 at 1080p.
