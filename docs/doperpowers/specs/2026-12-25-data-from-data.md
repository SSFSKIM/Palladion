# Data made from data

Format page for the ledger's row of the same name. Written 2026-12-25 by the schema's owner, on `science-animation`'s reading of the plans; for `C5-water`, `C12-package-shaders`, `C12-densities` and `C3-Manim-Advisor`. Status: **settled in its shape; `C5-water` builds step 1 with the record's first form, `C12-package-shaders` reads it.** `visual-quality-advisor` builds step 2, rows by a shader, for the 54th landing, with `C12-package-shaders` for the compiler's side ([below](#rows-by-a-shader)). Whoever needs one of the other uses first builds it.

## What it is for

Rows and fields go into drawings and never come back. So a film can't show the density of a crowd that moves, the histogram that fills as the balls fall, the field of charges that are dragged about, the field lines of a live field, or smoke that dims its own light. Three pages each promise a piece and name it differently: a column made from all rows of another (a running sum, a total, a rank; [table](2026-12-24-table-of-rows.md)), a field that a shader works out once a frame ([sampled field](2026-12-24-sampled-field.md)), and a shape that a shader gives ([shapes by samples](2026-12-25-shapes-by-samples.md)). They are one thing.

## What it is

**A maker** takes data and gives data: a shader of the author's, or one of a few of the engine's own. What it gives lies where data already lies, so whatever reads a table, a field, a texture or a mesh reads it, and needn't know:

| What it gives | Where it lies | How it is said |
|---|---|---|
| numbers over a picture | a texture (`DataTexel`, there since the 49th) | `P.ShaderTexture` |
| numbers for the places of a grid | a column of a `SampledField` | a column whose source is `Made` |
| numbers for rows | a column of a `Table` | the same |
| points of a mesh, with normal and speed | the mesh's posed points | the mesh names the table |

**What it reads:** columns by row, fields by place, textures, the posed points of a mesh by the author's number of a point, and its own values, as any shader. Whatever it reads it reads whole: each thing it gives is worked out from all of what it is given and from no other thing it gives in the same run. That is what makes the result the same bits however it is split.

**When it runs is worked out and never said.** Where nothing that it reads changes, once; else at each moment that is asked for, as a formula's column is. For a field that is the middle of the shutter unless the author wants more moments; for places a column of speeds beside them serves the blur, as `rate` does.

**What needs its own last result is a bake** ([bakes](2026-12-25-bakes.md)) and is refused here by name: any frame is worked out by itself. The same maker may serve there, with its last step given to it.

## The record

```
// ColumnSource.Made = 3
// Column:  maker:uint = 4294967295 (id: 7);   // Made: the Shader or the Gather that gives it
//          output:uint;                       // which of its outputs, with DataRow
//          least:[double], greatest:[double]  // what a Made column's values lie between, stated by its author: boxes, culling and shadows ask for it,
//                                             // and nothing can read it out of a shader

// a field's column may be made by a DataTexel whose size is the counts of the axes, in several passes too (a sum by FFT): step 1 needs no more
// ShaderPoint: DataRow        // a Shader that gives rows, or a grid's places: a struct of named outputs, a column each. Called by row, or by
//                             // place in the axes' own units, and not by pixel, hence a point of its own beside DataTexel (C12-package-shaders)
//   Shader.run:uint = 1       // how many rows that follow one another one call gives: the points of a line that it follows

/// One of the engine's own.
table Gather {
  what:GatherKind (id: 0);     // Total, Running, Rank, Mean, Count (into the places of a grid or into rows), Density, Nearest
  of:ColumnRead (id: 1);       // the values; of Count and Density absent: one for each row
  by:ColumnRead (id: 2);       // of Running and Rank the order; of Count, Density and Nearest the place
  where:ColumnRead (id: 3);    // which rows count; absent: those that are there
}
// Reach, a property: how far a Density or a Nearest looks
```

- **The first form** (`C5-water`, 2026-12-25): a field of one or two axes; `maker` a `DataTexel` whose width and height are the axes' counts and whose format has as many components as the column is wide; a Number, a Light or a Whole. Texel (i, j) is the place (i, j) of the grid, and nothing is turned over, whatever a picture's rows do. `least` and `greatest`, a number a component, are required of a Made column and refused elsewhere. No Sampled column's `flow` or `rate` names a Made one. `output` comes with `DataRow`.
- **What an author states is held to.** A made value is kept between `least` and `greatest` as it is made, so a box that rests on them is never wrong and nothing is culled that should be seen. An author who stated too little sees a flat crest, and the trial of the shader says how often it came to that.
- **Whether smaller copies are made isn't in the record.** It follows from who reads: where a reader asks for a mean they are there. Until that is worked out they are always made.
- **In the shutter** a field is made at each moment at which its reader is described: a surface, which is described at two, asks the field of each, so a crest blurs as it runs (`C5-water`, 2026-12-25). The record needs nothing for it. It costs the maker twice in a frame that is blurred. A reader with one moment, a material, takes the middle.
- **What is drawn from it holds its name.** A surface's kernel names a made field by its place among the fields that it reads, so the kernel stays the same when the scene gets a node more; what the frame's key and a kept picture hold is the maker's name at that moment: its text, its values and what it reads by content.
- **`run`** is what lets a call walk: a field line, a streamline, a ray of light through a lens writes its hundred points one after another, and `Lines` draws them. So field lines follow a charge that is dragged.
- **How many there are is fixed** by the table, as everywhere, and a column says which are there. A surface out of a gas has no such number: it is drawn as a surface of the field and not made into a mesh.
- **`Gather` is the engine's because many rows land in one place** there, and a sum of floats in the order in which a card happens to finish isn't the same bits twice. Its sums run in a fixed order or in whole numbers.
- **Field lines need no Slang** (`P.FieldLines`; `C3`). They are a word of the SDK over a shader that we write and ship, a `DataRow` with `run`, and no third kind of maker: one of the engine's own is for what a shader can't do, many rows into one place or a result that the processor reads, and to walk along a field is neither. Our text then lies in the package as an author's would, and an old film keeps its lines. Two things have to be true of it. The lines of a field that a *formula* gives are walked through the formula and not through a grid of it, which near a charge is wrong at any size that fits. And a line's points lie closer where it bends.
- **`Gather` has a form on the processor too,** so that a label, a layout or an axis may read a total, a rank or a histogram, by the leaves that exist. What an author's shader makes stays on the card, and a label that asks for it is refused by name, with the way out: work it out in the script.
- **Its name in a frame's key** is the maker's text and what it reads, never its result.
- 32 bits, as all data on the card.
- **A reader far away wants the mean over many places:** a field that is made has smaller copies of itself, made on the card with it, and `mean(from, to)` reads them as it does a sampled one's.

## Rows by a shader

Settled 2026-12-27 by the schema's owner on `visual-quality-advisor`'s record, for the 54th landing. Its first use is a [drawing made from a performance](2026-12-27-drawn-view-design.md): ink and filled shapes that go by the posed body, the acting's values and the eye that looks; field lines come after it.

```
// ShaderPoint.DataRow          // IDataRow: rows of a table, `run` of them at a call
// ShaderFieldType.Points       // the posed points of a mesh
// ShaderFieldType.Eye          // the camera that looks at what is drawn from the rows
table ShaderPoints {
  field:string (id: 0);
  surface:uint = 4294967295 (id: 1);   // the node whose mesh it is
}
// Shader:       points:[ShaderPoints], by field, unique
//               frame:uint = 4294967295       // of a DataRow: the node in whose own space it works; none: the scene's
// Column:       output:uint                   // of a column whose maker is a DataRow: which field of its Row; else 0
// BakedShader:  run:uint = 1                  // as the source says it: rows that one call gives
//               outputs:[ShaderField]         // of a DataRow: the fields of its Row, numbers alone, each 1 to 4 wide
```

```slang
struct Cheek : IDataRow {
    struct Params { Points skin; Eye eye; [Range(0, 1)] float smile; };
    struct Row { float3 place; float width; uint there; };
    static const uint run = 125;
    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) { ... rows.put(i, row); ... }
};
```

- **Its space is a node's own,** the figure's as a rule, and what is drawn from the rows stands in the same space. A mesh that lies elsewhere is taken there by a map worked out in 64 bits on the processor, and so is the eye. So the card never takes one large number from another; bounds that are constants stay tight while the figure crosses the room; and rows that read no eye stay the same when it walks away as a whole.
- **`Points`** are by the author's number of a point: place and normal after everything that moves the mesh, at the moment that is asked for. A mesh whose points don't exist on the card so is refused by name.
- **The eye is found and not declared.** What reads it, through a maker, its table and what is drawn from that, is worked out once for each view and moment; everything else once for all views. It is another thing than a camera named by the script (`Seen`). A mirror and a lamp have no such eye: in the first form what reads one is drawn in its own view alone and casts no shadow.
- **A column's kind says what an output means;** the source says how wide it is, and whole numbers go to a `Whole`. A maker fills one table, each output one column at most, and the table's count is a multiple of `run`. A row that a call doesn't put is not there: **where a run may leave one out, one output says which are there,** or the trial of the shader refuses it, since a zero held to its bounds would be drawn. A row keeps its number when others go.
- **The trial says** how often a value had to be held to its bounds, as with a field.
- `eval` draws nothing and depends on no other call, so a run may be long. A rule that needs its own last result is a bake.
- Refused by name: a label or a layout that asks for a made row, a maker that reads its own table.

## What a script says

The words are `C3-Manim-Advisor`'s, on the [names page](2026-12-23-c3-names-for-new-entries.md): numpy's and pandas' for sums, ranks and histograms, `P.Field.density`, `P.FieldLines`, and `P.ShaderField` and `P.ShaderRows` for who writes Slang.

## A rule said once

All four authors of [the trial by lot](../ledgers/2026-12-24-science-animation-study.md) wrote a rule twice, in Python for the things and in Slang or numpy for the picture: a camera, a flow, a pendulum and its colour, the hollows of a casting. It was their largest work.

- **A formula handed to a shader.** A field of a shader's `Params` may be a formula of the shader's own arguments: the script gives a Python function as it gives one to a surface, and the build writes its Slang, as it does for a surface's kernel. `p.way.at(float3(x, y, t))` then is the rule by which the things move. In the record a list beside `Shader.textures`, `{field, formula:ExprRef}`, the arguments its Params in order; the formula's reads are values of the shader at the frame's moment; the formula's hash is part of the shader's name. By it, field lines are walked through a formula too. `C12-package-shaders`.
- **What a shader makes, read by a label or a flat drawing,** is refused today (above). That is the first form and no rule: the exact renderer has authors' functions compiled for the processor already, and the same road can carry this when a film needs it.

## In steps, by who needs one first

1. A field that an author's or the engine's shader works out at a frame's moment: `C5-water`'s sea; then smoke that dims its own light (`C12-package-shaders`, `C12-densities`).
2. [Rows by a shader](#rows-by-a-shader), `run` with it (`visual-quality-advisor`): drawings from a performance; then live field lines, `P.FieldLines` among them (`C3`). Points of a mesh by a shader.
3. `Gather`: running sums, totals and ranks for charts first (`C3`), with their processor's form; counts and densities.
