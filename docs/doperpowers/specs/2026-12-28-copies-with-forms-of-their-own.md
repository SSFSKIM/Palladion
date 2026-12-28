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

**One product: the posed points of every form, and each copy names its form.** Copies whose rows say the same in the columns that the form reads share one form (`Palladion-advisor`'s change to this page). The build counts the distinct values; a column that changes with the time gives each copy a form of its own. So one mechanism covers one form for all (today), one for each, and what will be used most, the case between: twelve kinds of crystal, a flock on 32 moments of the beat, reeds told by 256 phases. The author sees nothing of it.

Today a bent or sampled mesh is posed by a kernel into `posed.points.v1`, 24 bytes a vertex a step, and a copied one is refused. The new node runs the same kernel over forms × vertices, reads the row's columns as the rows' own kernels do, and writes the same layout, form after form. Its points are in the space of the thing, before the copy's place, turn and size, so that the rest of the copies' path (the row's matrix, the test against the view, the look) stays. It also writes each form's own box, which the culling asks through the copy's matrix instead of the one box of the mesh. A form is posed if the view or the rays may ask for a copy of it: shadows, mirrors and arriving light ask for copies outside the picture. A mesh that a rig bends will be the same product with the skin's kernel, which `Palladion-advisor`'s study of acting crowds owns.

**The raster** finds a corner by the mesh's own index. For such a draw it adds the number of the copy's form times the mesh's vertices. The one function that reads a vertex takes that; uv, vertex colours, the values and the place at rest go on by the mesh's own index, which they share.

**Motion.** The path of copies takes one rest point through the row's matrices of two moments. Here the point is another at each moment too, as with a posed mesh alone. What takes the copies' motion for rigid (`copyCarried`, and what a still tile is told by) asks for the points.

**Rays.** One structure for a mesh and an instance a copy serves only what all share. There are two forms, chosen by how many triangles the copies have together by how many copies share a form, and by whether they travel against one another (`gpu-driven-rendering`'s reading of this page; the border is to be measured):

- *Many, small, staying where they stand* (blades, scales): about as many forms as copies: one structure for all copies of a draw. The posed points are taken through the copies' matrices, and the mesh's triangles written out copy after copy once. The hit's triangle number gives the copy and the triangle. It is refitted from the field at rest.
- *Forms that several copies share, or copies that go their own ways* (a flock): a structure for each form and an instance for each copy, in the thing's own space, all refitted from the one structure at rest that they share, in one pass (`kRestRays`, `cpp/render/rays`). One structure over a flock that travels would be stretched until rays go through half of it.

The structures at rest are built quickly (`fastBuild` with `refit`): their refit takes half the time, and rays go through them as fast.

**Who reads the posed points says so.** The raster, the lit pass, the shutter and the rays each declare the product, also where they reach it through an address in a table: a frame's memory goes to the next user after the last reader that was declared.

**The function that reads a corner takes the moment as a number,** and nothing new asks for two views: motion will come from the triangle's number and one view in the middle of the shutter.

**Cost, to be measured first.** 60,000 blades of 14 vertices and 12 triangles: 840,000 points, 20 MB a step and 10 MB more for the rays; 720,000 triangles to refit. Working out the points is a compute pass over simple formulas. What far copies save by thinning they save here only once it goes by the width at rest (below, Later), and a form that neither the view nor the rays ask for isn't posed.

**Laying along a surface.** Built on `c5/rows-lay-along`. `P.Copies(lambda r: scale.bent_by(r.on), rows)` walks the copy's x and y after its size and turn, and stands z off along the new normal. The answer is in the copy's own space. On a formula it inverts the two slopes there and takes those steps in u and v in the formula itself. On a mesh, only when asked, it measures how the normals turn over the triangle (smooth across seams, not sharp edges), three numbers a row. On a sampled mesh it mixes the edges and the changes of normal between moments before working out those three. It carries the step by that turn along an arc: exact on balls and cylinders up to the mesh's own errors, local where the curvature changes. On a torus of radii 3 and 1 m a step of 25 cm was at most 1.7 mm off among 1,000 rows, a metre up to 8.1 cm; on the formula's torus both lay on it. Use shorter pieces there. The host's own bends then act on each point exactly. The build probes a long edge after division and warns if the curve's middle lies well off its chord. A line or an interior gives no surface: `Rows.along` and `Rows.inside` refuse `r.on`. Choose the places by `uv=` or `at=` or lift them by `offset=`; `place=` leaves the surface behind and is refused.

## In steps

1. Bends that read the row, raster and rays; what stands still is kept.
2. Samples at a moment of the row's own; formulas.
3. `r.on`.

Later: far copies fewer and larger, for what bends too. What is drawn larger now is so along the thing's axes after the bend (`Copies.thins`, `drawnFor` in copies.slang), which would draw the bend out with it, ten times the lean for a reed ten times as wide; and a form's box says how far a reed leans, not how wide it is, so by it a swaying reed would go in and out of the drawn share all the time. So a thing with a part whose points are worked out isn't thinned yet. The width belongs to the shape at rest, before the bend: a few forms posed wider, picked by the rung in the upper four bits of a copy's word.

## Where it caps

- The number of points is copies × vertices. Dense things in large numbers want levels of detail, which belongs to the dense shapes ([gpu-driven rendering](2026-12-24-c12-3d-picture-design.md)).
- A cut, a mark and a body of water take a copied thing by the form that all share, and refuse one with a form of its own until somebody needs it.

## Judged by

A field of 60,000 reeds in gusts, each swaying by its own numbers, with shadows and a shutter; a flock of 2,000 by samples, none in step with its neighbour; scales on a bent back beside the same scales laid by hand as one mesh. The first of them within 3 ms a frame of the same field with one form on an L4 at 1080p, the posing, the raster and the structures told apart; with 256 forms within 1 ms of it. The reeds are 3 to 30 pixels wide: what is thinner and shows no face is a strand's.
