# Shapes by samples: a mesh whose points are data over time

Format page for the ledger's row of the same name. Written 2026-12-25 by `C5-3d-content`, which owns the record, the word and where the samples live; `gpu-driven-rendering` owns the drawing (step 7a of [the 3D picture](2026-12-24-c12-3d-picture-design.md)); the schema's owner agreed to its shape the same day. For reading by both, `Palladion-advisor`, `C12-densities` and `C3-Manim-Advisor` (the words). Status: **read by all of them and by `C5-cinematic-3d`, whose storm it has to carry (2026-12-25), their changes in; settled; step 1 being built.**

## What it is for

Water, cloth, hair, skin, a simulation, a surface of mathematics that was solved elsewhere: a dense shape with new points at every moment. `C5-cinematic-3d` drew three of them on 2026-12-24 by detours (a formula surface over a table for each frame, a mesh for each frame shown in its turn), and the storm's sea says what they cost: 1500 x 1270 points (3.8 million triangles) take 134 MB a frame in the package, about 5 minutes pass before the first picture, a still takes 6.3 to 6.7 s, and a film of 49 frames had to be cut in two, because one resource may not pass 4 GiB (`ledgers/2026-12-24-cinematic-3d/notes/shot1-engine.md` on `worktree-cinematic-3d`).

What must be true:

- One node, whatever the number of points and moments. A frame reads the samples round its moment and nothing else, so a film of an hour opens as fast as one of a second.
- Real motion blur, and any speed of play: slower, held, backwards, between two samples.
- A frame drawn alone equals the film's.
- The renderer doesn't know who made the points. A skin, a formula and an author's own shader come in at the same place.
- What the build rounds, it states in metres.

## The meeting point: posed points

This is the contract that others build on, before the record. Whatever gives a mesh its shape at a moment writes **posed points**, for each vertex:

| | |
|---|---|
| place | in the mesh's own space, at the middle of the frame's shutter |
| normal | of length 1 |
| speed | how fast the place changes in that space, per second of the film, at that moment: the slope of `SampleTime` and the node's own time are in it, so what is held on twos or stopped has speed 0, whatever its samples say |

Samples write them, and so may a skin with shape keys, a formula surface and one day an author's shader. Raster, rays, shadows and motion blur read only these and the mesh's constant part (faces, u and v, colours), and nothing after this point asks which of them it was. Their layout on the card is `gpu-driven-rendering`'s: form `posed.points.v1`, a stream of places and normals for each moment that the frame is described at, 24 bytes a point (six floats, as every mesh is read today, so raster, light and sky work unchanged; it may get smaller inside the form), from which the rays' structure is refitted as it lies, and a stream of speeds, 8 bytes (three halves), when somebody reads it; one node of the graph for a frame's shapes. Until one drawing a frame serves the blur, a step of the shutter at `dt` from its middle shows `place + speed * dt`, which costs no second reading and no second working out.

They can be read as well as written: a point's place, normal and values at a moment, as a row's, by the author's own number of the point. That is how one thing goes from solid to points to lines without a second copy of its data. So the constant part keeps those numbers beside the build's order, as a Table's `numbers` does. The reader is a later step, refused by name until then.

Within one shutter a point moves in a straight line. A blade that turns far within a shutter is a thing with a `Turn`, not a sampled shape.

**What a picture is held to** (`C9`, 2026-12-26; `tests/reference/scene/moving.h` draws it): the mean over the shutter of the shape at each instant by itself.
- *Carried:* each point is on its cubic at every instant. The straight line above is an engine's nearness to that.
- *Mixed, today:* the places are mixed evenly at every instant, and the given speeds draw nothing (`sliding=True` says so to authors). That is the state of today and not the goal: what slides through its grid is smeared wrongly in a long shutter without the speeds. `place + speed * dt` about the shutter's middle is what is to come (owner `P3-simulation`, with the first water that writes sliding samples, after the 53rd), and the exact picture changes in the same landing.
- Values, and normals that the samples bring, are mixed evenly between two samples; normals that they don't bring are those of the triangles as they lie at the instant.

## The record

In `package.fbs`, a third source of a `Surface`:

```
/// A mesh whose points are given at moments of time.
table SampledMesh {
  /// Faces, u and v, colours and values that hold for every sample, as a MeshData without places. Absent where each
  /// sample is a mesh of its own.
  mesh:ResourceRef (id: 0);
  samples:[ShapeSample] (id: 1);
  sample_step:long (id: 2);      // flicks from one sample to the next, over 0
  between:ShapeBetween (id: 3);
}
enum ShapeBetween : ubyte { Carried = 0, Mixed = 1 }
table ShapeSample {
  points:uint (id: 0);           // an index into ScenePackage.blobs: a block, below
  mesh:ResourceRef (id: 1);      // of a sample with faces of its own: its constant part
  low:Vec3 (id: 2);              // the box round its places
  high:Vec3 (id: 3);
}
// PropertyId SampleTime: of such a Surface, the seconds along its samples, the first at 0; absent: the scene's time
```

**Between two samples** of one `mesh` there are two meanings, and the author says which:

- *Carried,* the points of the thing itself: cloth, skin, hair, a grid that swims with the water. A place is the cubic Hermite through both samples with their speeds, and its speed is that curve's. Where the author gives no speeds the build makes them from the neighbours (half the way from the sample before to the one after, one-sided at the ends), since a straight mix changes its direction at every sample, which is seen at once at 60 frames a second or in slow motion.
- *Mixed,* the points of a grid through which the thing moves: a height field, a sheet that is fitted to the camera anew in each frame, as the storm's sea is. The place is mixed evenly, and the speeds, which are the water's and not the points', serve the shutter alone. A curve through them would swing about.

At a sample's own moment both agree, so a film at the samples' own rate can't show a wrong choice. The build compares the way from sample to sample with the mean of the two speeds, and where they differ by more than a third for most points of a Carried shape it says which meaning fits.

**Faces of its own for each sample** are the third case: a point has no partner in the next. The nearest sample to the middle of the shutter is shown (the earlier on a tie), its points moved by their speed times the time between. Without speeds it stands still inside the shutter, and the build says so once. This is the flip book, for a face or a mesh that comes so; a liquid from a simulation is likely better kept as a field whose surface is drawn, and the record isn't bent for it.

`SampleTime` is a property as a [sampled field](2026-12-24-sampled-field.md)'s, so `animate`, an expression and a copy's own time reach it.

**Whoever writes posed points stands in a chain** (binding, 2026-12-25; [a bending over a group](2026-12-25-bending.md)): a formula, a skin or samples first, then the bends of the groups above, each reading places and writing places. And the place at rest stays readable beside the place now, for materials, for a body's [inside](2026-12-25-inside-a-body.md) and for the next in the chain.

**Why not a Table of points.** A Table gives each row's value to formulas, labels and copies; its rows are mixed one by one by kind. Millions of points want a block that goes from the disk to the card as it lies. An author may still hand over a `P.Rows`; the build packs it.

## The block

One sample, one blob under its own hash. The file is what the card reads: no copy, no decoding on the processor. Little-endian, streams one after another, each beginning at a multiple of 256 bytes, after a header of 256 (`palladion.shape/1`, a number for the form of each stream, so that a finer or a packed one can come under the same header, the number of points, the box, which streams there are).

| Stream | Bytes a point | |
|---|---|---|
| head of a group of 64 points | .5 | `float3 low; float step; float3 speed_mid; float speed_step` |
| place | 6 | three times 16 bits: `low + n * step` of its group |
| speed | 4 | 11, 11 and 10 bits round the group's middle |
| normal, if given | 4 | two times 16 bits, octahedral |
| values, if given | 1 or 2 a number | up to four numbers that change over time, 8 or 16 bits between the least and the greatest |

- **Groups (`gpu-driven-rendering`'s).** The build orders a mesh's faces into runs of at most 128 that lie together, and its points as those runs first use them (of a grid, tiles of 8 x 8), once for each `mesh`. A group is then small, so its 16 bits are fine enough whatever the size of the whole, a small thing in a large mesh stays exact, and the head is the box that a cut by clusters needs. No point is in two groups, so nothing can crack.
- **Measured** on a sea of 60 m with a point every 4 cm (4.5 million triangles, waves of .3 to 30 m): places by groups are off by up to 4 µm, 5.5 as 32-bit floats, and the normals made from them by .0015 degrees on average and .0044 at most. 16 bits of the whole box give .46 mm, .33 and .93 degrees, which a glossy surface shows as grain; 21 bits of it 14 µm, .010 and .030 at two bytes more.
- **Points and corners apart.** Faces name points. Where u and v or a colour differ at one point, a second list of three numbers a face names those. Twins of one point would land in two groups, some µm apart, and pinholes would flicker along the seam.
- **Normals are made on the card** from the places, by a list of each point's faces that the build puts into the constant part (`normals="flat"` and a crease are said by which faces are in a point's list). They are given only where an author gives them.
- **Values** are read by a material by name, and by `color_by`: foam, milky water, thinness and lace are half of the storm's sea, and where a pattern sticks to the water its own coordinates are two more. They are mixed between two samples; in a flip book they are the shown sample's. Four numbers in the first form; the header can hold more streams.
- **The storm so is 20 MB a frame** in place of 134, and 28 with its four numbers of 8 bits.
- **The error is stated.** The build holds a group's step against the spacing of its own points, and where it is coarser than a thousandth of that writes the sample as floats. It writes the largest error of the places into its report, in metres, and in pixels at the closest that the camera comes where that is known. An author can ask for `exact=True`: 32-bit floats, 12 bytes.

A field's bricks (a gas with a coarser flow, 8 bits, no empty bricks) are blobs in a list by the same rules under a header of their own: `C12-densities` writes that when it reads one. A Table's sampled columns may later take the packed forms too: 100,000 filings are 30 bytes a thing and frame today, and could be 16.

## Where samples live

In the project's blob store, as sound and footage do, and not inside the package file.

- **The package lists them** (hash, size, box), so its own size grows by some 100 bytes a sample. A frame's key names the hashes of the blocks that it reads, the mix and the mesh: no byte of a sample is hashed inside the frame loop, and a change to one sample changes the keys of its neighbours' frames alone.
- **Opening** looks whether each file is there and has its size. A block's hash is checked when it is first read and remembered as other blobs' is.
- **Reading runs ahead** of the frames through the residency that meshes and pictures have (`ResidentStore`, a loader by hash): what the next frames need is loaded, what has passed is let go, and the memory it takes is bounded whatever the film's length.
- **The builder writes blocks itself,** one after another as it gets them, from an array, a generator or a file. Nothing of that size goes through the socket to the daemon, and the script never has to hold two samples at once.
- **One blob may serve many,** by its hash: a gas's heat and its flow, two shapes with one motion. The reading ahead has a budget in bytes, since a gas's moment may be 64 MB.
- **A list can grow.** A bake writes a block a step and names it in a list beside it; one that was stopped goes on after its last block. That list is the same kind of entry, so a bake needs no storage of its own.
- **Publishing** carries the blobs that a package names, as today.

## What an author writes

The words are `C3-Manim-Advisor`'s, proposed here:

```python
sea = P.Mesh(points, faces, fps=24)                      # points: samples x points x 3
sea = P.Mesh(points, faces, fps=24, speeds=v, values={"foam": foam}, color_by="foam", palette=P.OCEAN)
sea = P.Mesh(points, faces, fps=24, speeds=v, sliding=True)   # Mixed: the points are a grid's, the speeds the water's
face = P.Mesh.flip_book([(v0, f0), (v1, f1), ...], fps=24)
sea.animate.set(sample_time=0)                           # held, run back or slowed as a field is
```

`points` is an array, a `numpy.memmap`, a `P.Rows` from samples, a file (`.npz`; Alembic and USD in a later step), or a generator that gives one sample at a time. A sample with a value that isn't finite is refused with its moment and point. A normal that comes out as zero takes its face's, and doesn't refuse the build. `sea.width`, framing and near and far come from the boxes.

## In steps

1. The record, the blocks, the store, `P.Mesh(points, faces, fps=)` with both meanings and with values that a material reads by name, drawn through the present renderer: a step's place from place and speed, rays by the refit that large formula surfaces have. Scenes: the storm's sea from its own arrays (48 frames, `C5-cinematic-3d`'s), her shirt and hair, a solved surface of mathematics that plays slowly and stops.
2. The flip book. And `sea.at(x, y, t)` in Python over the same arrays, the height and slope at a place, for what rides on a shape while the scene is written.
3. Drawing once a frame, triangles by the size on the screen: `gpu-driven-rendering`.
4. Skins and shape keys on the same meeting point (a seat of their own if characters start): weights of a skin are constants of the mesh, its joints nodes; a shape key's weight is a number over time, and there may be hundreds. First glTF's.
5. Files: Alembic, USD.

**What it should reach** (goals from today's knowledge, on an L4): the storm's film whole in one package; its first picture as soon as that of a film without the sea, plus the reading of one block; a frame's samples on the card in 10 ms or less once they are in memory (cold, the disk sets the pace until blocks are packed, see Open); then the drawing's own goal of some 30 ms with the default shutter.

## Open

- The order inside a run and of the runs, from the timing of the storm's stand-in (`gpu-driven-rendering`).
- The blob store names files by SHA-256 and resources go by BLAKE3. SHA-256 of 20 MB costs the builder some 10 to 50 ms, by the processor. Proposed: as it is.
- Whether a block is also packed on the disk. A film of 60 s of the storm is some 30 to 40 GB as it stands, and a machine's disk is slower than its card: on an L4 machine files that aren't in memory yet come at 240 to 280 MB a second (measured 2026-12-25, eight readers at once no faster), so a storm frame's sample takes some .1 s to read cold, more than its drawing should. What was just built is still in memory. Differences to the sample before, by planes of bytes, pack well, and the card itself can undo it (`VK_NV_memory_decompression`). To be looked at with step 3, behind the same header.
