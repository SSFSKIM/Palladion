# A sampled field: numbers on a regular grid, still or over time

Format page for the ledger's row of the same name. Written 2026-12-24 by the schema's owner on a request by `science-animation`, whose study found the gap. To read before it is frozen: `C12-package-shaders`, `C12-densities`, `C5-3d-content`, `C3-Manim-Advisor`, `C9`'s exact renderers. Status: **settled. The record and what a shader reads are built** (`C12-package-shaders`, `c12/n6-field` ae3e3343f8; equal to the 64-bit definition on a processor's driver, not yet run on an L4), for the 51st; the leaf is next on the same branch, then the words.

## What it is for

The temperature of a plate, the height of a map, the charge around a molecule, the gas of an exploding star. A simulation's or an instrument's *points* have a home, the [table of rows](2026-12-24-table-of-rows.md). Its *grid* has none: a picture is 8 or 16 bit, holds colours or numbers from 0 to 1 and stands still; a surface's formula reads one-dimensional tables only; `VolumeField` is empty. So each reader was about to get a form of its own, shaders first. What must be true:

- One array from a script, stated once, is read by formulas, by shaders, by colours and by a density in the air, and gives all of them the same number at the same place and moment.
- A number keeps the precision it was given with, and stands at a place in units its author chose, never at a texel.
- A film that nothing of it changes in is still. A frame drawn alone equals the film's.

A field holds numbers and says nothing of what they are for. Whoever uses it says that, and where it lies.

## The record

It is a table of rows whose rows are the places of a grid, so it takes the table's columns, samples and time as they are and adds the axes.

```
/// One axis of a grid: sample i lies at first + i * step.
table FieldAxis { count:uint (id: 0); past:Spread (id: 1); first:double (id: 2); step:double (id: 3); }

table SampledField {
  axes:[FieldAxis] (id: 0);       // 1 to 3; along the first the values follow one another
  columns:[Column] (id: 1);       // a Table's, a row being a place of the grid; Constant or Sampled; Number, Color, Light or Whole
  samples:[TableSamples] (id: 2); // a Table's, with every row there
  sample_step:long (id: 3);       // a Table's
  /// The Sampled Number column that holds how fast the stuff itself moves, along each axis in the axis' units per second
  /// along the samples, as wide as there are axes; 0xFFFFFFFF for none. Between two samples every column is then followed
  /// along it, not mixed in place.
  flow:uint = 4294967295 (id: 4);
}
// PropertyId SampleTime: of a SampledField, the seconds along its samples, the first at 0

/// What a Field leaf (expr.fbs) reads: a component of a column.
table FieldRead { field:uint (id: 0); column:uint (id: 1); component:uint (id: 2); }   // Composition.field_reads
```

- `resources.fbs`: `ColumnData` gets a third form, `halves:[ushort]`, 16-bit floats, for tables too. One of the three is there.
- `expr.fbs`: a leaf `Field`; `index` names the FieldRead, and its operands are the place along the axes, as many as there are, and last the moment, in seconds along the samples. NaN where one of them is NaN. The moment is as a rule a read of the field's `SampleTime`, so it follows the reader's time as every read does; an author may ask for another on purpose, for the change since the start (`C12-package-shaders`, 2026-12-24).
- *Where a field stands along its samples is a property of its node* and not an expression in the record, as a table's is: so it takes a number, an expression or a track, and a script plays a gas slower with `animate`. Its reader's time counts, as for all that a definition says.
- `package.fbs`: `ShaderTexture` may name a field's node and a column in place of an image or a shader's texture.

## What it means

**Between places** the values of the 2, 4 or 8 samples around are mixed along the first axis, then the second, then the third, by the column's kind as two samples in time are; a `Number` goes as its column's `between` says, a curve where an author gave the numbers and said nothing ([the light page](2026-12-24-3d-light-definition.md), "What a grid or a table is between its samples"). A `Whole` is the nearest place's. Of a `Light` whose mixed alpha is 0 the colour is 0. Past an axis' ends, `Pad` keeps the end sample, `Repeat` starts again after `count` steps, so a longitude closes on itself, `Reflect` runs back.

**Between moments** it is the table's rule: k and k + 1 mixed by the kind, a `rate` making the mix a cubic. **With a `flow`** the value at the place `x`, `w` of the way through a step of `h` seconds, is the mix by `w` of sample k at `x - v w h` and of sample k + 1 at `x + v' (1 - w) h`, with `v` and `v'` the flow at `x` in k and in k + 1: each is carried along its own velocity, then the two are mixed. Root `I3` asks for this: stored steps of smoke or of a fluid mixed in place show two pale clouds and none that moves, at any resolution. `science-animation` drew a simulated explosion so, 150 frames from 36 grids (2026-12-24). A column can't have a `rate` in a field with a `flow`.

*What a flow can't do, and the rule that follows* (`science-animation`, 2026-12-25; taken the same day by the schema's owner as what a field with a `flow` does, with one word for the author to force either way; `C12-densities` builds the reading, nothing built yet). Two strangers liked 12 moments of the explosion, carried, less than the same 12 mixed in place: the web of threads "crumbles into speckle and re-forms". Short steps along the flow, at the speed met on the way, don't mend it (two turn the speckle into knots, three and four change nothing), so the record needs no number of steps. The cause: bright threads in shocked gas aren't stuff that travels. They are places where streams meet, and they form and go within one moment; carried, they are torn, even over one of 36 moments and however exactly. What decides is one number from the stored flow alone, `S` = the step in seconds times the flow's change per metre, its even swelling taken out: under 0.15 in debris that no shock has met, 3.5 to 6 where the web shines. The rule that made the same 12 moments hold beside the target of 36:
- *Where `S` is under 1, carry,* and mix a density by its logarithm (a plain mean of two moments of something that flies apart is 45% too bright halfway).
- *Elsewhere leave it in place and mix what the rule of light gives,* light and cover of the one moment into those of the other, not the numbers.
- *Fade between the two* from 0.5 to 1.5. A threshold of 0.5 or 1 gives the same picture; at 2 the threads go dull.

Measured against the target over 36 frames (1 = the target's own): the web's change from frame to frame .80 carried, .83 in place, **1.00** by the rule; its sharpness at the worst instant .54, .65, **.90**; its brightness .65 to 1.27, .65 to 1.06, **.91 to 1.24**. It costs two reads more only in the fade. One strongly compressible gas was tried. Smoke, where bright things do travel, is the second trial, with `P3-simulation`'s first.

**Numbers are read first and become light or colour after.** The rule from the columns to a colour, or to how much a gas sends and covers, belongs to the reader and is its author's, worked out from the mixed numbers. Colours worked out beforehand and stored in the grid turn to mud between its places. The rule is often steep: in the explosion, light as the third or fourth power of density gave threads, and anything flatter gave fog, which mattered more than the grid's fineness.

**Its coordinates are its own.** The user says where it lies: a shader or a formula computes the place it asks for, a density is placed by its node. A grid that is no regular one (pressure levels, a globe's latitude by its sine) is a formula in front of the leaf.

**Holes** in measured data are a second column that says where there is something, since a value that isn't finite is refused.

**A frame's key** covers it as it covers a table: constants by their resources, samples by the values of k and k + 1 and the share between them, never by the resource that holds them.

## Who reads it, and in which order

| | Reader | Who | When |
|---|---|---|---|
| 1 | The record, its checks and hashes, and **shaders**: exact at a place of the grid, and mixed at a place in the axes' units, so that a shader never counts texels. First the constant columns, then the frame's moment of the sampled ones | `C12-package-shaders`, in place of its "numbers as a field" | next after its `M7` |
| 2 | **The leaf in formulas**, on the processor and in a surface's kernel: a surface's height and its colour (`ColorBy.formula`), a table's formula columns (particles coloured by the field they are in), a number on screen | `C12-package-shaders`, who did a table along a surface; `C3` for the words and the processor's evaluator. From its first day the leaf has bounds over an interval of places, the least and the greatest sample that it touches, since plots and implicit curves are sampled so: a cut through a field and its contour lines then need nothing new | after 1 |
| 3 | **A density**: gas, smoke, an electron cloud, with the additions of "A gas over time" below. It wants several fields under one density, a coarse one for the whole and a fine box where the camera goes; and light from inside comes cheaply from a small coarse field of how much lies between a place and the bright spot (`science-animation`'s explosion, drawn by its own renderer) | `C12-densities` | after its clouds; the record is there before it starts |
| 4 | **A field as a flat picture**: a palette over a column, mixed as numbers and coloured after, contour lines from the same leaf | `C3` ("values painted over an area"); a package's shader draws it until then | when 1 and 2 are in use |

What an engine doesn't read yet it refuses by name, as with tables.

**Not in it.** Sparse volumes and files such as OpenVDB (`P2`). Values on the points of a mesh (`MeshData.values`). A field that a formula or a shader works out once a frame, for a surface, a density or [a shader in space](2026-12-25-shader-in-space.md) to read: that is a further `ColumnSource`, `Made` ([data made from data](2026-12-25-data-from-data.md)), so nobody should build it beside this record. `C12-package-shaders` takes it up after its first kernel in space; the first user is the explosion, whose light is dimmed by how much gas lies on its way, worked out anew as the gas moves, on a small grid and in one sweep. `SampledFunction` stays for curves and tables along one axis in 64 bits.

## For the engine

Advisory.

- **Mix in the shader, not in the sampler.** A hardware sampler's weights have 8 bits, which shows as 256 steps between two samples as soon as a camera goes in, and filtering 32-bit floats isn't there on every Apple GPU.
- **A surface over a field** is lit by slopes that are mixed too, or a coarse map shows its cells; "A table along a surface" in `N6`'s plan has the rule for one axis.
- **Seen small,** a field needs means over its places, or a fine map shimmers. Two authors have needed it by now, so a shader gets `mean(from, to)` beside the value at a place: a whole page of measured data, seen from 40 rows to 2, is that one call (`science-animation`, 2026-12-25). Its form is `C12-package-shaders`'. Means are of the numbers. A palette with a hard edge then smears, which a reader may cure by asking at more places.
- **Size.** 256 places a side at half precision are 32 MB a number and sample, 512 a side 268 MB. The format sets no limit on a package: only one resource, a FlatBuffer, stays under 2 GiB, and each sample may be a resource of its own. What limits a gas is the memory and the time to read it, which the next section is about.

## A gas over time: what comes with the density

`science-animation` measured its explosion on an L4 (2026-12-24, a program of its own with the shot's data, pictures judged at 1080p): 36 stored moments of 512 places a side, three numbers and a flow. As the record stands that is over 50 GB. Three additions bring it to 1.6. All three only add to the record, so they come with the reader that needs them (`C12-densities`) and hold nobody up.

- **A flow on a coarser grid.** At 128 a side nobody sees a difference, and the flow of all 36 moments is 43 MB. So `flow` may be a column of another field, `flow_field:uint = 4294967295 (id: 5)`, absent for the field itself: with as many axes, as many samples and the same `sample_step`, read at the same place in the axes' units. Its sample k goes with this field's sample k. A script says nothing new: a `velocity` with fewer places than the other arrays lies over the same range.
- **8 bits a number.** Not to be told from 16 in the picture, and faster. `ColumnData` gets a fourth form, `bytes:[ubyte]`, beside `least` and `greatest:[float]`, one of each a component, so that each stored moment has its own range. The record holds no curve: where small values need finer steps the author stores a root and squares it in the rule, as the explosion does with its density. An author asks for this form; no array is made coarser unasked.
- **Blocks,** with those left out that hold nothing to see, and packed: 6.3 GB, packed 1.6 (a grid of 256: 0.9 and 0.25, but the fine threads are gone). Their form is open. It should be the one that the kernels read from a pool on the card, which nobody has measured, and what unpacking costs isn't known either.

*Drawing it,* advisory: at half size with steps of 1.4 cells and another start for each pixel, 7.8 ms at 1080p, where full size or finer steps show nothing more and steps of 2.8 cells show hatching; at 4K the two moments mixed into one grid first, 21 ms against 35. The light's way out of the bright heart by one sweep over a copy of 128 a side costs 0.07 ms. Leaving empty blocks out saves memory and no drawing time when the camera is inside the cloud. In this shot blur within a shutter couldn't be seen, so one moment was enough; a gas that crosses the picture fast needs its own look.

## What a script says

The words are `C3-Manim-Advisor`'s (2026-12-24), in line with `P.Rows`.

```python
relief = P.Field(heights, y=(-90, 90), x=(-180, 180), wrap="x")      # 181 rows of 360 numbers
land = P.ParametricSurface(lambda u, v: (u, v, .01 * relief(u, v)), u_range=(-180, 180), v_range=(-90, 90))
here = P.DecimalNumber(relief(walk.value, 45), unit=" m")
gas = P.Field.from_samples(24, dict(density=d, heat=t, velocity=v), z=(-1, 1), y=(-1, 1), x=(-1, 1))
P.ShaderTexture("absorption.slang", spectrum=gas["heat"])
```

- **The axes are written in the order the array has them.** An image, a map and `np.meshgrid` have y first, `y=..., x=...`; an array `a[ix, iy]` is `x=..., y=...`. Libraries differ here and a square array can't tell, so the script says it. A read is by x, y, z whatever that order: `relief(u, v)`.
- **`(first, last)`** are the places of the first and the last sample, `(90, -90)` where the first row is the top one. Under `wrap="x"` the second number is where the axis begins again, one step after its last sample. A list of places is taken too; where they are not even, the SDK puts the table from place to index in front of the leaf.
- **One array is one column,** and calling the field reads it. A dict has several, `gas["heat"]` is one, called or handed on in the same way.
- **Numbers are mixed between the places, whole ones too,** since heights come in whole metres and an array's dtype doesn't say what it counts. A class is said: `P.Field(land_use, smooth=False, ...)`, one of several columns `smooth={"use": False}`; it is the nearest place's. True and false are so by themselves.
- **`spectrum.mean(a, b)`,** of a field of one axis, is the mean of all that lies between two places, which may change: the integral of what the reads give, over the length, exact in doubles. The SDK keeps the running sums as a column of their own, made when first asked for. With more axes, a velocity, a class or colours it is refused, with what to write. `spectrum(x, width=10)` is the mean about a place, the word that a field made by a shader has too.
- **`at=`** reads another moment than the field's own: `gas["heat"](x, y) - gas["heat"](x, y, at=0)`.
- **From plain numbers it gives a number,** by the same rule as the engine; from anything that changes, a value. So it goes wherever a formula does: a plot of a cut, a colour, a counter, and with `plot_implicit_curve` the contour lines.
- **Over a surface** a formula reads a field at each of its points (`docs/doperpowers/specs/2026-12-25-water.md`): `P.ParametricSurface(lambda u, v: (u, v, relief(u, v)), ...)`. The rows that place copies don't yet, and the build refuses them by name. The `land` above can also be the same heights as a mesh, `P.Mesh(points, faces, normals="smooth", color_by=heights)`, whose colours go by the numbers; `P.Field`'s docstring has the lines.
- **`from_samples(fps, samples, ..., time=)`** is as in `P.Rows`: moments come first in each array, and `velocity` says what happens between them. Here it is the record's `flow`; its numbers are along x, y, z, whatever the order of the axes.
- **`source=` and `unit=`** say where the numbers are from and what they are counted in, as in `P.Rows`: `unit="m"` of one column, `unit=dict(heat="K")` of several. The storyboard lists them ([what a film claims](2026-12-25-what-a-film-claims.md)), and `scene.claim(..., about=gas["heat"])` names a column.
- **In a layer that keeps time of its own** a field is read at that layer's time, as every value outside it is: a gas that a `P.Layer(..., delay=.4)` shows is .4 s late.
- A value that isn't finite is refused at the author's line, which names a second column for the holes.

## Refusals

`FIELD_INVALID`, with the field's and the column's name: no axis or over three; a count of 0; a step that is 0 or not finite; a column of another kind, or by a formula; what a table refuses of its columns and samples; a flow that isn't a Sampled Number as wide as there are axes; a `rate` beside a flow; a leaf with another number of places than there are axes; a FieldRead of nothing; more than 2^30 places. `NOT_DRAWN_YET`: a reader that the engine does not have; a field that a shader reads and one moment of which doesn't fit a texture of 16,384 a side (2^28 places).
