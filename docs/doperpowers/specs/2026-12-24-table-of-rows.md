# A table of rows: many of one kind under one record

Format page for the ledger's row "A table of rows with columns" (settled 2026-12-24 by the schema's owner). Written by `C5-3d-content`, for reading by `C2-shapes-svg` (2D), `gpu-driven-rendering`, `3d-light`, `C12-package-shaders` and `cinematic-rendering` before it is frozen. Status: **read by all of them and `C4-frame-output` (2026-12-24), their changes in; settled for the schema's owner; frozen with the schema change that brings it, whose operation and node numbers are trunk's next.** What this page adds to the ledger's row is marked **new**.

## What it is for

Sixteen thousand rocks, a flock, ten thousand dots of a scatter plot, the letters of a title that fly in one by one, the nodes and edges of a network, a label beside each of twenty towers. Today each is a node with its own tracks, and at 16,000 the script, the build and the description of a frame cost more than the picture (`ledgers/2026-12-23-many-objects-3d.md`). A table states them once, as columns. What must be true:

- One node whatever the number of rows, in the package, in a frame's description and in the graph.
- The GPU can find the values itself. What moves by a formula takes no bytes a frame.
- A frame drawn alone equals the film's, at every moment of its shutter.
- 2D copies, 3D copies, letters and labels name the same table and need no second form.

Numbers on a regular grid have a record of their own that takes this one's columns, samples and time: [a sampled field](2026-12-24-sampled-field.md).

A table holds values and says nothing of what they are for. Whoever uses it says that: which column is a copy's place, what is copied, in which order it is painted.

## The format

In `package.fbs`:

```
/// How the values of two samples mix, and what they are to whoever reads them.
enum ColumnKind : ubyte {
  Number = 0,  // width 1 to 4; linear
  Place = 1,   // width 2 or 3, in the coordinates of its user; linear
  Turn = 2,    // width 4, a quaternion x, y, z, w; the shorter way round, of length 1
  Color = 3,   // width 3 or 4, sRGB-encoded with straight alpha, as 2D colours are; linear in the encoded values, as a clip on FillColor mixes them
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
  rate:uint = 4294967295 (id: 6); // of a Sampled Number, Place or Turn: the Sampled Number column of this table that holds its
                                 // change per second along the samples; as wide as it is, a Turn's 3 wide, the angular velocity
}

/// Samples of the sampled columns that follow one another and have the same rows. One, where the rows change at each step;
/// cut elsewhere as loading wants it, which changes no frame's key.
table TableSamples {
  rows:ResourceRef (id: 0);      // a RowList: the rows that are there, ascending; absent: all
  values:[ResourceRef] (id: 1);  // a ColumnData for each Sampled column in their order, `count` samples one after another,
                                 // each with a value for each row that is there
  count:uint = 1 (id: 2);
}

/// A definition, as a StopList is: it draws nothing, has no box, no place in the paint order, and no transform, opacity
/// or visibility above it reaches it. Several users may name one.
table Table {
  rows:uint (id: 0);             // 1 to 2^24: all that there ever are
  numbers:ResourceRef (id: 1);   // a RowList: the author's own number of each, unique, below 2^24; absent: 0, 1, 2, ...
  columns:[Column] (id: 2);
  samples:[TableSamples] (id: 3); // with a Sampled column, one at least
  sample_step:long (id: 4);      // flicks from one sample to the next, over 0
}
// PropertyId SampleTime: of a Table, as of a SampledField, the seconds along its samples, the first at 0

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

**Samples.** At `s` seconds along them, k is the last sample at or before `s`; before the first it is the first, and after the last the last. The rows that are there are k's. A row that is in k + 1 too has the two values x and y mixed by the kind, w the way from k to k + 1; one that is not keeps k's until the moment of k + 1, when it is gone. So a row that appears is there whole from its first sample's moment on, which may lie inside a shutter, and nothing is mixed from nothing. This holds at any moment, a shutter's opening and closing included.

| Kind | Mixed |
|---|---|
| Number, Place, Color | x + (y - x) w |
| Turn | y or -y, whichever has a dot product with x that is not negative; the linear mix, divided by its length |
| Light | of width 4 by its alpha: the mix of the colours times their alphas, over the mix of the alphas; where that is 0, x's colour |
| Whole | x |

**Where a table stands along its samples** is the property `SampleTime` of its node (from the 52nd; an expression `sample_time` in the record before that), as a [sampled field](2026-12-24-sampled-field.md) has it, so it is animated like any quantity, `birds.animate.set(time=3)`. It plays a simulation slower, backwards, or holds it, without touching its bytes. What a script leaves out is the scene's time up to the last sample, so a film in which the simulation is over stands still. A simulation at 24 a second in a film of 60 needs only its `sample_step`. Copies inside a node with time of its own have the rows as they stand at that time.

**With a `rate`** the mix is the cubic Hermite through x and y with the slopes x' h and y' h, h the seconds from one sample to the next, as a baked spring has it: mixed linearly, a ball simulated at 24 a second goes in straight pieces in a film of 60, and slow motion shows every corner. A Turn's slope is (w, 0) q / 2 with w about the axes that the turn is given in; y and its slope take the sign that the linear mix would give them, and the result is divided by its length. A row that is not in k + 1 keeps its value. A rate is a column like any other, so a formula can read it: colour by speed.

**Formulas** take `Param` 0 the row and 1 the author's number, both exact in 32 bits (how many rows there are never changes, so a writer puts it in as a constant); time; reads, not captured; and the table's other columns or another table's. They are worked out at each moment of the shutter by itself. A crowd that goes from one arrangement to another is `a + (b - a) * tracker`, and needs no clip on a table. Columns that go round in a circle are refused, through nodes too: a formula may read a node's property and that node the table, so columns stand in the read graph beside the nodes. This also rules out a sum that runs along the rows: such a column is worked out in the script, as constants or samples. Charts will want a column made from all the rows of another, a running sum, a total, a rank; it is the fourth ColumnSource, `Made` ([data made from data](2026-12-25-data-from-data.md)), so nobody should build it beside the table.

**Reading another row (new).** An edge of a network reads the places of the two nodes it joins, a bar the one before it, and a label or a camera follows one copy. All are the one leaf with `a`. A script's `field[1042]` is turned into its row when the package is written.

**In what is copied** the leaf without `a` may stand in any expression: a property, a surface's formula, a path's points, a shader's value, a digit's choice. The format holds it everywhere; an engine refuses by name what it does not work out yet. Outside a copied subtree and a formula it is an error. Copies inside copies each have a table, and the leaf names whose.

**What is not finite** in constants and samples is refused. A copy whose place, turn or size comes out so from a formula is not drawn.

**Keys.** A frame's key covers what its rows are made of: constants by their resources, samples by the values of k and k + 1 and the share between them, and of a column with a `rate` also by the rate's values at both and the seconds from one sample to the next; never by the resource that holds them, so that an edit to one sample changes the keys of its neighbours' frames alone; or by the one sample where nothing is mixed, so that a simulation that is over stands still, formulas by their graph and what they read. It never covers which copies are in view. A film in which nothing of a table changes draws it as one still thing.

## Who uses it

Not part of the table; here to test that it fits.

| User | What a row is | What it says beside the table |
|---|---|---|
| `Copies`, 3D and 2D (one node) | a copy of one of its children | the columns for place, turn (a `Turn`, or in 2D one angle, a `Number` of width 1, which may go round more than once), size (one or per axis), shown, which child. In 2D also the paint order, a column of any source, sorted for each frame, ties by the row; without one it is the row's order. A copy is painted whole before the next, so a figure that walks through a field stands between two fields. A copy's own time (a field of barley out of step, a crowd that acts) is no column of `Copies`: the root of what is copied has a time of its own, as any layer may, and reads the column there (the ledger's row "Time of its own"). Copies with the same time share one outline |
| Letters, words and lines moved one by one | a glyph, a word, a line or a named part, as the user says: a typeset item brings the numbers of all of them, and the leaf with `a` reads the row | shift, turn, size, opacity and colour as expressions with the leaf; an item whose row does not exist stays as it is |
| Labels beside the copies | a line of one Text, which takes its place from its row; 200 names are one node | for copies in 3D the place on the screen by `scene.camera.project(...)`, which takes the row's three numbers as expressions; in 2D through `Seen` of the node that uses the table. Icons are copies, by which child |
| Edges of a network | an edge, in a table of its own | its two ends by the leaf with `a` over the nodes' table |
| Point clouds, later | a point | place, width, colour |
| A `P1` simulation or an import (USD's `PointInstancer`) | a body, a particle | a sample a step |

`casts_shadows`, two-sidedness and whether a thing is transparent belong to what is copied. At first `Copies` refuses, as not drawn yet, a change of shape for each copy, an opacity for each copy in 3D (size or shown takes one away), and a lamp in what is copied, which the street's lamps will want: place and shown from the table, brightness by the leaf.

## For the engine

Advisory.

- **A row keeps its place.** The rows that are not there are not left out by closing the ranks: a copy's triangles are numbered by its row, so that a triangle has one number at a shutter's opening, middle and closing, in motion, in a pick and at a ray's hit. In the ray structure it keeps its slot and is masked out moment by moment. One function of row and moment gives a row's values and whether it is there, for raster, rays and motion alike; what leaves rows out comes after it. "There" is a bit of its own and no NaN, which neither backend's compiler promises to keep, and "not finite" is asked of the bits.
- **From a row to its values in a sample** that names its rows: a bit for each row and a count every 32 rows, made as the resource is loaded. One read, no search.
- **Layout:** a column is `width` words of 32 bits a row, with an offset, a stride and a stride from step to step; constants lie once and samples stream by the frame. Places are kept from one origin a table, the middle of its bound rounded to 64 m, fixed as it is loaded: one that followed the camera would write every place again each frame. The ray structure's own origin is the camera's place rounded to 64 m, so what lies between the two is exact in 32 bits, and raster and rays make the same one addition. A table too large for that is cut into parts with an origin each.
- **A hash for each column** of its values in the frame. The user says which columns are shape (place, turn, size, shown, which child) and which are look, so that a tint that changes makes no shadow and no structure again. And of the shape columns, asked ahead without working out a row, the times at which they change: constants never, samples where two differ or a rate is not zero, a formula where what it reads changes. One answer for the whole table is enough at first.
- **A bound** over all rows and the mean colour by area are needed on the processor before a frame is recorded; for constants and samples the build can work them out, and a formula's colour is taken over all rows at the scene's start.
- **Another row of a formula column** is that column's formula, written in at row `a`, in the same pass.
- **The leaf in a copied surface's formula** makes the shape one of each copy's own: 1,000 copies are 1,000 evaluations. What differs only in place, turn, size or colour says so there.
- **Limits of today, refused by name:** 2^22 values a step for a stored result; rows times triangles below 2^32 for solid things and 2^28 for see-through ones.

**On the GPU from the first version on**, constants and samples as well as formulas. On the processor 64,000 rows are 0.8 ms a moment, so three moments or more a frame with blur, and 9 MB to write: a cost that follows the count, which this is here to remove. The mix is a small kernel over two samples and a share, one function in Slang for raster, rays and motion. The processor's version is the tests' oracle, and answers for one row, a label or a camera that follows it.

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

`TABLE_INVALID`, with the table's and the column's name: no rows or over 2^24; a name that is empty or used twice; a width that the kind does not have; a source without its data, or with another's; data of another length than its samples times its rows times its width; a rate that is no Sampled Number column, or of another width than it needs; numbers that are not unique; a sample's rows that are not ascending or not among the table's; values that are not finite; formulas in a circle; a leaf without a row where there is no copy; a ColumnRead of no table, column or component. `NOT_DRAWN_YET`: a user or a use of the leaf that the engine does not have yet.
