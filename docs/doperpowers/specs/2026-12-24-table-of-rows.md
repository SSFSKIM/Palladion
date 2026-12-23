# A table of rows: many of one kind under one record

Format page for the ledger's row "A table of rows with columns" (settled 2026-12-24 by the schema's owner). Written by `C5-3d-content`, for reading by `C2-shapes-svg` (2D), `gpu-driven-rendering`, `3d-light`, `C12-package-shaders` and `cinematic-rendering` before it is frozen. Status: **proposed**, second draft: read by `gpu-driven-rendering`, `cinematic-rendering` and `C12-package-shaders` (2026-12-24), whose changes are in; what this page adds to the ledger's row is marked **new**.

## What it is for

Sixteen thousand rocks, a flock, ten thousand dots of a scatter plot, the letters of a title that fly in one by one, the nodes and edges of a network, a label beside each of twenty towers. Today each is a node with its own tracks, and at 16,000 the script, the build and the description of a frame cost more than the picture (`ledgers/2026-12-23-many-objects-3d.md`). A table states them once, as columns. What must be true:

- One node whatever the number of rows, in the package, in a frame's description and in the graph.
- The GPU can find the values itself. What moves by a formula takes no bytes a frame.
- A frame drawn alone equals the film's, at every moment of its shutter.
- 2D copies, 3D copies, letters and labels name the same table and need no second form.

A table holds values and says nothing of what they are for. Whoever uses it says that: which column is a copy's place, what is copied, in which order it is painted.

## The format

In `package.fbs`:

```
/// How the values of two samples mix, and what they are to whoever reads them.
enum ColumnKind : ubyte {
  Number = 0,  // width 1 to 4; linear
  Place = 1,   // width 2 or 3, in the coordinates of its user; linear
  Turn = 2,    // width 4, a quaternion x, y, z, w; the shorter way round, of length 1
  Color = 3,   // width 3 or 4, sRGB-encoded with straight alpha, as 2D colours are; mixed as light
  Light = 4,   // width 3 or 4, linear light, as a material's colours are; linear
  Whole = 5,   // width 1 to 4; not mixed: the earlier sample's. Which of several shapes, whether it is shown, a category
}
enum ColumnSource : ubyte { Constant = 0, Sampled = 1, Formula = 2 }

table Column {
  name:string (id: 0);           // unique in its table, not empty
  kind:ColumnKind (id: 1);
  width:ubyte = 1 (id: 2);
  source:ColumnSource (id: 3);
  data:ResourceRef (id: 4);      // Constant: a ColumnData of rows * width values
  formula:ExprRef (id: 5);       // Formula: `width` outputs
}

/// A moment of the sampled columns.
table TableSample {
  rows:ResourceRef (id: 0);      // a RowList: the rows that are there, ascending; absent: all
  values:[ResourceRef] (id: 1);  // a ColumnData for each Sampled column in their order, a value for each row that is there
}

/// A definition, as a StopList is: it draws nothing, has no box, no place in the paint order, and no transform, opacity
/// or visibility above it reaches it. Several users may name one.
table Table {
  rows:uint (id: 0);             // 1 to 2^24: all that there ever are
  numbers:ResourceRef (id: 1);   // a RowList: the author's own number of each, unique, below 2^24; absent: 0, 1, 2, ...
  columns:[Column] (id: 2);
  samples:[TableSample] (id: 3); // with a Sampled column, one at least
  sample_step:long (id: 4);      // flicks from one sample to the next, over 0
  sample_time:ExprRef (id: 5);   // seconds along the samples, the first at 0; absent: the scene's time
}

/// What a Column leaf reads. An entry of Composition.column_reads, which the leaf names by its index.
table ColumnRead {
  table:uint (id: 0);            // the node
  column:uint (id: 1);
  component:uint (id: 2);        // below the column's width; 0xFFFFFFFE the row, 0xFFFFFFFF its number
}
```

In `resources.fbs`: `ColumnData { singles:[float]; doubles:[double]; }`, one of the two, row after row; `RowList { rows:[uint]; }`.

In `expr.fbs`: `ExprOp.Column = 41`: `index` names the ColumnRead. Without `a` it is the value of **this row**: in a formula of that table the row that is being worked out, and in what a user copies the row of the copy. With `a` it is the row nearest to `a`, floor(a + 0.5), so that a whole number that was computed names one row in 32 bits as in 64; NaN where there is no such row or it is not there at that moment. It never mixes two rows: what is read smoothly along a surface is a `SampledFunction`.

## What it means

**Rows and numbers (new: one list of rows for all time).** `rows` counts every row there ever is, and a sample says which of them are there. So constants of a particle that lives for a second, its colour or its size, are stated once, and a row is matched from sample to sample by itself. The author's number is what a script and a pick speak of, `field[1042]`, and what a seed is made from.

**Samples.** At `s` seconds along them, k is the last sample at or before `s`; before the first it is the first, and after the last the last. The rows that are there are k's. A row that is in k + 1 too has the two values x and y mixed by the kind, w the way from k to k + 1; one that is not keeps k's until the moment of k + 1, when it is gone. So a row that appears is there whole from its first sample on, and nothing is mixed from nothing. This holds at any moment, a shutter's opening and closing included.

| Kind | Mixed |
|---|---|
| Number, Place | x + (y - x) w |
| Turn | y or -y, whichever has a dot product with x that is not negative; the linear mix, divided by its length |
| Light | of width 4 by its alpha: the mix of the colours times their alphas, over the mix of the alphas; where that is 0, x's colour |
| Color | as Light, on the decoded colours, and encoded again: the leaf gives encoded values |
| Whole | x |

**`sample_time` (new)** plays a simulation slower, backwards, or holds it, without touching its bytes. A simulation at 24 a second in a film of 60 needs only its `sample_step`.

**Formulas** take `Param` 0 the row and 1 the author's number, both exact in 32 bits (how many rows there are never changes, so a writer puts it in as a constant); time; reads, not captured; and the table's other columns or another table's. They are worked out at each moment of the shutter by itself. A crowd that goes from one arrangement to another is `a + (b - a) * tracker`, and needs no clip on a table. Columns that go round in a circle are refused, which also rules out a sum that runs along the rows: such a column is worked out in the script, as constants or samples.

**Reading another row (new).** An edge of a network reads the places of the two nodes it joins, a bar the one before it, and a label or a camera follows one copy. All are the one leaf with `a`. A script's `field[1042]` is turned into its row when the package is written.

**In what is copied** the leaf without `a` may stand in any expression: a property, a surface's formula, a path's points, a shader's value, a digit's choice. The format holds it everywhere; an engine refuses by name what it does not work out yet. Outside a copied subtree and a formula it is an error. Copies inside copies each have a table, and the leaf names whose.

**What is not finite** in constants and samples is refused. A copy whose place, turn or size comes out so from a formula is not drawn.

**Keys.** A frame's key covers what its rows are made of: constants by their resources, samples by those of k and k + 1 and the share between them, or by the one sample where nothing is mixed, so that a simulation that is over stands still, formulas by their graph and what they read. It never covers which copies are in view. A film in which nothing of a table changes draws it as one still thing.

## Who uses it

Not part of the table; here to test that it fits.

| User | What a row is | What it says beside the table |
|---|---|---|
| `Copies`, 3D and 2D (one node) | a copy of one of its children | the columns for place, turn, size (one or per axis), shown, which child, and in 2D the paint order; the row's order where none is given |
| Letters moved one by one | an item of a Text or an Equation, in reading order | shift, turn, size, opacity and colour as expressions with the leaf |
| Labels beside the copies | a copy whose child is a Text, screen-facing, at the same table's places | the words by "which child", or a number by the leaf |
| Edges of a network | an edge, in a table of its own | its two ends by the leaf with `a` over the nodes' table |
| Point clouds, later | a point | place, width, colour |
| A `P1` simulation or an import (USD's `PointInstancer`) | a body, a particle | one TableSample a step |

`casts_shadows`, two-sidedness and whether a thing is transparent belong to what is copied. At first `Copies` refuses a lamp in it, and a change of shape for each copy.

## For the engine

Advisory.

- **A row keeps its place.** The rows that are not there are not left out by closing the ranks: a copy's triangles are numbered by its row, so that a triangle has one number at a shutter's opening, middle and closing, in motion, in a pick and at a ray's hit. One function of row and moment gives a row's values and whether it is there, for raster, rays and motion alike; what leaves rows out comes after it. "There" is a bit of its own and no NaN, which neither backend's compiler promises to keep, and "not finite" is asked of the bits.
- **From a row to its values in a sample** that names its rows: a bit for each row and a count every 32 rows, made as the resource is loaded. One read, no search.
- **Layout:** a column is `width` words of 32 bits a row, with an offset, a stride and a stride from step to step; constants lie once and samples stream by the frame. Places are kept from one origin a table, the middle of its bound, fixed as it is loaded: one that followed the camera would write every place again each frame. A table too large for that is cut into parts with an origin each.
- **A bound** over all rows and the mean colour by area are needed on the processor before a frame is recorded; for constants and samples the build can work them out.
- **Another row of a formula column** is that column's formula, written in at row `a`, in the same pass.
- **The leaf in a copied surface's formula** makes the shape one of each copy's own: 1,000 copies are 1,000 evaluations. What differs only in place, turn, size or colour says so there.
- **Limits of today, refused by name:** 2^22 values a step for a stored result; rows times triangles below 2^32 for solid things and 2^28 for see-through ones.

First on the processor: constants and samples, 0.8 ms for 64,000 copies on one thread. Then formulas on the GPU, by the kernels that work out formula surfaces, with inputs from a buffer.

## What a script says

A sketch; the names go through `C3-Manim-Advisor`.

```python
rocks = P.Table(place=points, turn=turns, size=sizes, tint=colors)        # arrays, a row each
flock = P.Table(4000, place=lambda bird: path(X.time() - bird.number * .01))
field = P.Copies(P.Model("rock.glb"), rocks)                              # columns of these names are taken by themselves
field = P.Copies(lambda bird: P.Sphere(color=bird.tint), flock)
scene.add(view.label("the oldest", at=field[17]))
```

## Refusals

`TABLE_INVALID`, with the table's and the column's name: no rows or over 2^24; a name that is empty or used twice; a width that the kind does not have; a source without its data, or with another's; data of another length than its rows times its width; numbers that are not unique; a sample's rows that are not ascending or not among the table's; values that are not finite; formulas in a circle; a leaf without a row where there is no copy; a ColumnRead of no table, column or component. `NOT_DRAWN_YET`: a user or a use of the leaf that the engine does not have yet.

## Open

1. `C2-shapes-svg`: is the row's order as paint order, or a column that the user names, enough for crowds that overlap? Is an item's place in reading order the right row for letters, also where the text itself changes?
2. `C4-frame-output`: a label's place on the screen from a row's place is the camera's projection applied to three numbers, as `ReadChannel.Seen` applies it to a node. Can an expression have it for a row?
3. `3d-light`: is one function of row and moment what the ray structure wants?
