# Shapes by samples: a mesh whose points are data over time

Format page for the ledger's row of the same name. Written 2026-12-25 by `C5-3d-content`, which owns the record, the word and where the samples live; `gpu-driven-rendering` owns the drawing (step 7a of [the 3D picture](2026-12-24-c12-3d-picture-design.md)); the schema's owner agreed to its shape the same day. For reading by both, `Palladion-advisor`, `C12-densities` and `C3-Manim-Advisor` (the words). Status: **draft, nothing built.**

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
| speed | how fast the place changes in that space, per second of the film, at that moment |

Samples write them, and so may a skin with shape keys, a formula surface and one day an author's shader. Raster, rays, shadows and motion blur read only these and the mesh's constant part (faces, u and v, colours), and nothing after this point asks which of them it was. Their layout on the card is `gpu-driven-rendering`'s to choose. Until one drawing a frame serves the blur, a step of the shutter at `dt` from its middle shows `place + speed * dt`, which costs no second reading and no second working out.

Within one shutter a point moves in a straight line. A blade that turns far within a shutter is a thing with a `Turn`, not a sampled shape.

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
}
table ShapeSample {
  points:uint (id: 0);           // an index into ScenePackage.blobs: a block, below
  mesh:ResourceRef (id: 1);      // of a sample with faces of its own: its constant part
  low:Vec3 (id: 2);              // the box round its places
  high:Vec3 (id: 3);
}
// PropertyId SampleTime: of such a Surface, the seconds along its samples, the first at 0; absent: the scene's time
```

**Two cases.** With one `mesh` a point is the same point in every sample: between two samples its place is the cubic Hermite through both with their speeds, or the linear mix where no speeds are given, and its speed is that curve's. With faces for each sample a point has no partner in the next: the nearest sample to the middle of the shutter is shown (the earlier on a tie), its points moved by their speed times the time between. Without speeds it stands still inside the shutter, and the build says so once. This is the flip book, for a face or a mesh that comes so; a liquid from a simulation is likely better kept as a field whose surface is drawn, and the record isn't bent for it.

`SampleTime` is a property as a [sampled field](2026-12-24-sampled-field.md)'s, so `animate`, an expression and a copy's own time reach it.

**Why not a Table of points.** A Table gives each row's value to formulas, labels and copies; its rows are mixed one by one by kind. Millions of points want a block that goes from the disk to the card as it lies. An author may still hand over a `P.Rows`; the build packs it.

## The block

One sample, one blob under its own hash. The file is what the card reads: no copy, no decoding on the processor. Little-endian, streams one after another, each beginning at a multiple of 256 bytes, after a header of 256 (`palladion.shape/1`, the number of points, the box, which streams follow).

| Stream | Bytes a point | |
|---|---|---|
| place | 8 | three times 21 bits of a cube round the sample, its side the longest of the box |
| speed, if given | 4 | 11, 11 and 10 bits of the largest speed in the sample, by component |
| normal, if given | 4 | two times 16 bits, octahedral |
| values, if given | 1 or 2 a number | up to four numbers that change over time (foam, wetness, heat), 8 or 16 bits between the least and the greatest, read by a material as `value` and by `color_by` |

- **Places in 21 bits and not 16.** Measured on a sea of 60 m with a point every 4 cm (4.5 million triangles, waves of .3 to 30 m): with 16 bits a place is off by up to .46 mm and the normals made from the places by .33 degrees on average and .93 at most, which a glossy surface shows as grain. With 21 bits it is 14 µm, .010 and .030 degrees. 16 bits with a normal beside them would be 10 bytes, so 8 bytes are both the smaller and the better form.
- **Normals are made on the card** from the places, by a list of each point's faces that the build puts into the constant part (points that lie together and differ in u and v only share one normal; `normals="flat"` and a crease are said by which faces are in a point's list). They are given only where an author gives them.
- **The storm so is 23 MB a frame** in place of 134, 15 without speeds.
- **The error is stated.** The build writes the largest error of the places in metres into its report. An author can ask for `exact=True`: 32-bit floats, 12 bytes.

A field's bricks (a gas with a coarser flow, 8 bits, no empty bricks) are blobs in a list by the same rules under a header of their own: `C12-densities` writes that when it reads one. A Table's sampled columns may later take the packed forms too: 100,000 filings are 30 bytes a thing and frame today, and could be 16.

## Where samples live

In the project's blob store, as sound and footage do, and not inside the package file.

- **The package lists them** (hash, size, box), so its own size grows by some 100 bytes a sample. A frame's key names the hashes of the blocks that it reads, the mix and the mesh: no byte of a sample is hashed inside the frame loop, and a change to one sample changes the keys of its neighbours' frames alone.
- **Opening** looks whether each file is there and has its size. A block's hash is checked when it is first read and remembered as other blobs' is.
- **Reading runs ahead** of the frames through the residency that meshes and pictures have (`ResidentStore`, a loader by hash): what the next frames need is loaded, what has passed is let go, and the memory it takes is bounded whatever the film's length.
- **The builder writes blocks itself,** one after another as it gets them, from an array, a generator or a file. Nothing of that size goes through the socket to the daemon, and the script never has to hold two samples at once.
- **A list can grow.** A bake writes a block a step and names it in a list beside it; one that was stopped goes on after its last block. That list is the same kind of entry, so a bake needs no storage of its own.
- **Publishing** carries the blobs that a package names, as today.

## What an author writes

The words are `C3-Manim-Advisor`'s, proposed here:

```python
sea = P.Mesh(points, faces, fps=24)                      # points: samples x points x 3
sea = P.Mesh(points, faces, fps=24, speeds=v, values={"foam": foam}, color_by="foam", palette=P.OCEAN)
face = P.Mesh.flip_book([(v0, f0), (v1, f1), ...], fps=24)
sea.animate.set(sample_time=0)                           # held, run back or slowed as a field is
```

`points` is an array, a `numpy.memmap`, a `P.Rows` from samples, a file (`.npz`; Alembic and USD in a later step), or a generator that gives one sample at a time. A sample with a value that isn't finite is refused with its moment and point. A normal that comes out as zero takes its face's, and doesn't refuse the build. `sea.width`, framing and near and far come from the boxes.

## In steps

1. The record, the blocks, the store, `P.Mesh(points, faces, fps=)`, drawn through the present renderer: a step's place from place and speed, rays by the refit that large formula surfaces have. Scenes: the storm's sea from its own arrays, a cloth, a solved surface of mathematics that plays slowly and stops.
2. The flip book; values over time for materials.
3. Drawing once a frame, triangles by the size on the screen: `gpu-driven-rendering`.
4. Skins and shape keys on the same meeting point (a seat of their own if characters start): weights of a skin are constants of the mesh, its joints nodes; a shape key's weight is a number over time, and there may be hundreds. First glTF's.
5. Files: Alembic, USD.

**What it should reach** (goals from today's knowledge, on an L4): the storm's film whole in one package; its first picture as soon as that of a film without the sea, plus the reading of one block; a frame's samples on the card in 10 ms or less when read ahead; then the drawing's own goal of some 30 ms with the default shutter.

## Open

- What `gpu-driven-rendering` wants of the order of points and faces (clusters) in the constant part, and whether its cut needs a box for each cluster and sample. Both would be worked out at the build.
- The blob store names files by SHA-256 and resources go by BLAKE3. SHA-256 of 23 MB costs the builder some 10 to 50 ms, by the processor. Proposed: as it is.
- Whether a block is also packed on the disk. A film of 60 s of the storm is 33 GB as it stands. Differences to the sample before pack well and would need the card or a core to undo; later, behind the same header.
