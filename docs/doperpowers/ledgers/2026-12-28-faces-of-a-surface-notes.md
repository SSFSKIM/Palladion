# Faces of a surface by a formula: notes for `gpu-driven-rendering`

2026-12-28, by a designer of `C12-package-shaders`. Notes and no design: the faces are built on `c12/n4-picture-grid` ([triangles by the picture](../specs/2026-12-25-triangles-by-the-picture.md) there), and the subject stays with its owner. The task began at the row of teeth on the ring of C9's scene `mends` (`P.ParametricSurface` with its 32 faces each way).

Everything here is read in the code of `c12/n4-picture-grid` at d7ed85cd27 or worked out by hand. Nothing was built, drawn or timed for it. File and line are that branch's.

## The ring of `mends` in pixels

Its height is `.7 exp(-((r - a) / .22)^2)`, read from samples .0625 m apart; the sheet is 3.8 m wide, seen from 11 m at 34 degrees, so a pixel is 6.6 mm at 1080p. How far the middle of an edge across the crest lies under a smooth ring, all places taken at 11 m:

| Faces each way | an edge along u or v | the cells' diagonal |
|---|---:|---:|
| 32 (the default) | 6.2 px | 11.9 px |
| 128 (what `"auto"` falls back to) | .40 | .79 |
| 160 | .26 | .51 |
| For a quarter of a pixel, 1080p; 2160p | 162; 229 | 229; 324 |

- **The diagonal decides.** It is about twice as far off as a side, which is why the teeth stand where it lies across the crest.
- **The samples themselves are coarser than that.** The place is mixed in straight lines between them, so the surface as it is defined has flat pieces 9 px wide whose middles lie 1.75 px under the smooth ring. No number of faces changes that.
- **Each sample's line is a corner.** At the crest the slope jumps by 1.8 there. A cell of 4 px with such a line in its middle misses 1.5 px, so cells that ignore the samples' lines stop at the smallest cell without reaching a quarter of a pixel. An even grid has a line on every one of them only from 304 faces on.

## What the branch lacks for `mends`

1. **A surface that reads a field isn't cut by the picture** (`asked`, `cpp/render/patches/src/chooser.cpp:267`, `!d.kernel.texture_count`). With `resolution="auto"` it gets 129 x 129 samples (`BY_PICTURE`, `python/palladion/core/nodes.py:2705`), whatever the camera does.
2. **Its light comes from its corners too.** `slopes_are_meant` (`cpp/render/expr/src/lowering.cpp:435`) is false for what reads a texture and (line 438) for what reads a table along itself, so no hit is moved and the formula isn't asked for a normal. For such surfaces a change of the number of faces changes the shading.
3. **What a bound would need.** The package's kernel has the field already taken apart into `kFetch`, whose rule is `whole` (`cpp/eval/src/misses.cpp:114`), so the bound has to know the field again. For given numbers `GridField::over` has the range and the slopes over a box (`cpp/eval/include/palladion/eval/fields.h:58`), and the rule for a corner that `Sampled` has (`misses.cpp:99`) would do. The owner sees no obstacle either, for given fields; fields made on the card stay without a bound.
4. **Worth weighing: read the place by a smooth rule.** The light already takes at each sample the slope from the two beside it, 12 texels in all (`cpp/eval/src/field_kernel.cpp:76` to 118). A bicubic through the same samples with the same slopes takes 16. Then the flat pieces go, what a cell misses falls with its square, and the slopes are those of the shape, so the moved hit holds. The price: it changes what a field means between samples, for labels and simulations too, and it can overshoot them. Not tried.

## What it lacks to be the default

- **The comparison that settled the default** (step 4 in the ledger there) was with a grid that somebody chose well by hand. An author who writes nothing gets 32 x 32. Against that nothing was measured, and that is the case the advisor asked about.
- **The table has 64 tiles along the longer side at least,** some 4,000 to bound, whatever the surface (`cpp/render/patches/src/grid.cpp:27`). For one surface that is about 1 ms of a thread (the owner's figure, smooth bodies). A film with a hundred small moving surfaces would pay it for each; not measured.
- **A plane takes one patch, 512 triangles.** A formula that is linear everywhere has no steps (`Misses::steps()` is 0), so it could be told before any table is made and drawn as one cell.
- **A cell is as fine along v as along u:** one level for both (`Grid::Point::level`). A tube or a rolled sheet pays for its straight way too. The spec has it among what isn't decided.
- **A crease** is up to 2 px off at the smallest cell of 4 px (the ledger there).

## Where a jump could still come from

Read in the code, not seen in a picture. A surface changes between patches and its even grid from one frame to the next where the test in `chooser.cpp:267` changes its answer during a shot:
- An image with an alpha counts as letting light through only while the surface is translucent (`lets_light`, `cpp/scene/include/palladion/scene/description.h:787`), so one that fades in or out would switch at the first frame of its fade.
- Likewise where a value that the formula reads isn't finite in some frame (`chooser.cpp:190`).

A choice made once for a shot would take both away. I found no way to a crack: `slide` depends on the point alone.

## Who takes the grid of `u_samples` x `v_samples` for the surface

They follow a stated grid today, and the 129 x 129 where `"auto"` is written, never the drawn patches:

| Who | Where |
|---|---|
| Cut faces of a body that is opened | `cpp/render/cuts/src/in_frame.cpp:106`, `:489` |
| Measured light, at most 65 each way | `cpp/eval/src/sent_light.cpp:38`, `:936`, `:1639` |
| The range of colours by value, at most 33 | `cpp/eval/src/color_range.cpp:15`, `:87` |
| What is in sight, at most 49 | `cpp/eval/src/sight.cpp:77`, `:79` |
| The points that the build's bakes take of a surface (`cpp/daemon/jobs/src/bakes.cpp:479`) | `cpp/eval/src/surface_points.cpp:13` |
| Places in a body that its shader is examined at (`cpp/daemon/jobs/src/shader_stage.cpp:514`) | `cpp/eval/src/body_places.cpp:49` |
| A ray that asks an image whether it lets light by; it finds u and v by the cell's number | `shaders/rays/let_by.slang:115` |
| The number of a surface's places in a material's head | `cpp/render/materials/src/materials.cpp:947` |

If `"auto"` became the default, those that aren't capped would go from 33 x 33 samples to 129 x 129. `C5-3d-content` asks that the script's grid stay in the package under its own name, apart from what is drawn, and that points before a bend come at the same u and v as the cut ones.

## Settled meanwhile

A surface folded at a table's corners lost its two normals when it was cut. The owner took the finding, and since d7ed85cd27 it keeps its grid. Surfaces copied for the rows of a table keep theirs too; the count they want is one for each surface and form, by its nearest copy (`C5-3d-content`).
