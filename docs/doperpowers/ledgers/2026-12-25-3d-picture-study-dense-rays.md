# Structures for rays of shapes with new points in every frame

*Since:* it was built for the engine on `c12/n4-clusters` and isn't in use, because rays over it never end on an L40S. Times and what is known are on the page of [dense shapes](2026-12-25-dense-shapes.md).

A study for step 7a of the [3D picture's design](../specs/2026-12-24-c12-3d-picture-design.md) (section 7) and for the format of [shapes by samples](../specs/2026-12-25-shapes-by-samples.md). The question: a sea of 1500 × 1270 points, 3.8 million triangles, gets new points in every frame; so do cloth and skin. What is the fastest way to have a structure for rays in every frame, and in what order should points and triangles be stored?

## The verdict

**Clusters of 64 triangles, made from templates (`VK_NV_cluster_acceleration_structure`): 1.4 ms in place of 4.3** for the sea on an L4, in less than half the memory. The templates are made once from the shape at rest. In every frame they are filled with the shape's points as those lie, by 32-bit numbers and at 24 bytes a point, so no pass prepares anything. Then the bottom level is built over the clusters.

- **The rays cost about what they cost today.** One ray for the picture, one to the sun, four to the sky and one for fill, for each pixel, take 2.65 ms together, with today's refit 2.49, with a tree made anew 2.39. So of the 2.9 ms saved some 2.8 remain.
- **Every answer is the same** as from a tree made anew, bit for bit, in every form and shape, and from one frame to the next. Nothing is taken from the frame before.
- **It holds where a refit gives way.** For a sheet that lay folded at rest and is then opened, the seven rays take 8.5 ms after a refit, 2.8 with clusters and 2.6 with a tree made anew.
- **Below about 250,000 triangles** a refit from shared points is as quick (0.18 against 0.20 ms); the bottom level alone takes 0.15 ms there.

**Order: triangles in runs of 64 that lie together** (of a grid, 8 × 4 cells) **and points in the order in which the runs first use them.** The runs may follow one another by rows or along a curve, which makes no difference. Only a random order, as a file may have it, is bad: the refit takes 7.7 ms in place of 2.9 and the raster 3.8 in place of 0.80. The format's runs of 128 stay, if each is two halves of 64 that lie together.

**Until the GPU layer has clusters: a refit from shared points and constant indices, 3.15 ms in place of 4.3.** It needs nothing new from the layer and drops the pass that writes the corners.

## Times

The sea with waves up to a few metres high, 3.8 million triangles in tiles, 1080p, milliseconds of GPU time on `palladion-l4`. Each form ran alone, 0.8 s of making and 0.8 s of asking, and the middle of the second half counts. The shape covers 65% of the picture; the sky's rays end at the first hit. Memory in MB: the frame's structure; what is kept beside it for all frames; scratch.

| Form | Make | Sun, 1 ray | Sky, 4 rays | Fill, 1 ray, nearest hit | Memory |
|---|---:|---:|---:|---:|---|
| Made anew, to trace fast | 18.4 | 0.39 | 1.16 | 0.46 | 266; 0; 81 |
| Made anew, to build fast | 14.9 | 0.41 | 1.21 | 0.49 | 207; 0; 31 |
| Today: refit from loose corners (written in 0.85) | 4.30 | 0.39 | 1.23 | 0.47 | 241; 241; 15, and 137 of corners |
| Refit, shared points of 12 bytes | 2.88 | 0.39 | 1.23 | 0.47 | 241; 241; 15 |
| Refit, shared points of 24 bytes | 3.15 | 0.39 | 1.24 | 0.47 | 241; 241; 15 |
| **Clusters of 64 from templates, points of 24 bytes** | **1.37** | 0.41 | 1.31 | 0.50 | 109; 40; 5 |
| the same, points of 12 bytes | 1.32 | 0.41 | 1.31 | 0.50 | the same |
| Clusters of 32 | 2.04 | 0.42 | 1.29 | 0.51 | 142; 46; 9 |
| Clusters of 128 | 1.26 | 0.54 | 1.78 | 0.60 | 100; 40; 2 |
| Clusters of 256 | 1.23 | 0.77 | 2.95 | 0.87 | 91; 38; 1 |
| Clusters of 64 built each frame, no templates | 1.88 | 0.59 | 1.85 | 0.60 | 194 (81 used); 0; 5 |

The four rows of other clusters are from a later run, in which the bold row took 1.41, 0.42, 1.31 and 0.50.

**The clock didn't hold:** 2040 MHz was asked for, and the card's power let it have 1050 to 1530 in these rows, by what the form asks of the card: the refits ran at 1070 to 1170, the clusters at 1280, the rays at 1460 to 1530. In turns of a few milliseconds a form, where the clock is a little higher, the least times are 3.98 today, 2.90 and 1.35.

**By size,** in turns, the least: today / refit from points of 24 bytes / clusters of 64.

| Triangles | Today | Refit | Clusters | Raster at 4 samples: corners pulled / clusters |
|---|---:|---:|---:|---:|
| 0.25 million | 0.22 | 0.18 | 0.20 | 0.12 / 0.12 |
| 1.0 | 0.79 | 0.55 | 0.37 | 0.28 / 0.25 |
| 3.8 | 3.98 | 2.90 | 1.35 | 0.80 / 0.64 |
| 8.0 | 8.52 | 6.03 | 2.68 | 1.52 / 1.10 |

**As the shape leaves its rest,** 3.8 million triangles: the structure and the seven rays a pixel, together.

| Shape | Made anew | Refit, 24 bytes | Clusters |
|---|---:|---:|---:|
| A ball pulled into a bent, wrung tube nine times as long | 19.7 | 4.8 | 2.7 |
| A flat sheet laid in tight folds | 19.6 | 4.4 | 2.6 |
| A sheet folded at rest, half opened | 20.8 | 11.7 | 4.2 |
| A sheet carried round by a whirl; neighbours sheared 3.5 to 1 | 23.2 | 8.5 | 6.1 |
| the same, 7 to 1 | 25.6 | 13.1 | 9.4 |
| the same, 14 to 1 | 28.5 | 26.0 | 18.3 |

- **Bending and folding hurt no form. Shearing hurts both,** and so does a rest in which parts touch that later come apart: there the refit suffers and clusters don't.
- **Where a refit no longer pays,** against a tree made anew and at seven rays: at 1 million triangles from a shear of about 5 to 1 (clusters hold to about 7 to 1), at 3.8 million from about 14 to 1.
- **The rest should be the shape laid open:** a formula surface's flat grid, a skin with its limbs apart, a cloth before it falls. If a film ends far from it, several rests, chosen by the time alone, keep a frame independent of the others (not measured).

**The raster by order,** 4 samples / 8: pulled 0.80 / 0.93 in tiles, 0.84 / 1.00 by rows, 3.79 / 5.45 at random; an index buffer 0.75 / 0.87, 0.76 / 0.93, 3.73 / 5.42; a mesh shader over the same clusters, which leaves out those outside the view, 0.64 / 0.81, 0.64 / 0.82, 0.73 / 0.91. The clusters' boxes were made beforehand and aren't in this.

**What didn't pay:** an order along a Morton curve; four to 64 structures of a part each (the refit falls to 2.5 ms with 16, the rays rise by 10%); a rest that is compacted (12% less memory, the same time) or built fast; a refit in place (0.2 ms less, but what it writes over must then be kept); one template for all clusters alike (rays 1.4 times dearer); corners copied together for each cluster (0.65 to 1 ms for the copy, 0.15 back); clusters whose numbers drop 4 bits (4% less time, and hits move).

## What to know before building it

- **A point without a place empties the whole structure.** One point of 1.9 million whose first number is NaN, and every ray misses the shape: all 1,349,717 hits of the picture's rays were gone. An ordinary build leaves out that point's triangles and nothing else. Here a triangle is left out by its indices: all three name the same point, one with a place. Points that no triangle names may be anything. Tested with a fifth of the sea cut away: exact. Where the holes change from frame to frame, as a formula surface's do, templates fit all the same, as that branch has it: a second template of a tile, whose triangles share no point, is filled with the corners of a tile that a hole touches, a missing triangle's three all at one of its points. A tile without any triangle is left out of the list. (A stride of 0, one point for a whole cluster, is no way to be rid of one: the driver takes it as closely packed, and the rays meet garbage at 100 times the price.) A bottom level over no cluster at all is met by no ray.
- **Templates want the shape's places and `PREFER_FAST_TRACE`.** Without either the rays cost 1.3 to 1.4 times as much, and nothing is won. The places may be those of a flat tile, and then one template serves every tile of the same outline: the engine makes 64 for a surface, not one a cluster, and the 40 MB beside each shape are gone. The clusters and the bottom level are built with `PREFER_FAST_BUILD`; tracing fast there changed nothing.
- **A hit's triangle.** `PrimitiveIndex` counts within the cluster. The cluster's number comes from `CommittedClusterID()` in Slang, which needs the SPIR-V capability `RayTracingClusterAccelerationStructureNV`, so the kernel is one of its own. Or the cluster's number is given as the geometry index too, and one ordinary kernel serves both kinds of structure: 0.16 ms more and 15% more memory. Both were checked: each of 1.35 million hits named its triangle.
- **Rays need nothing else.** An inline query in a compute kernel meets clusters and ordinary structures under one top level.
- **Limits and alignment** (driver 615.71.10, version 4 of the extension): 256 triangles and 256 corners a cluster; clusters at 128 bytes, templates at 32, the bottom level and the scratch at 256.
- **Sizes.** The driver's own bound for a cluster is almost twice what it takes. After the templates are made, `COMPUTE_SIZES` over them, with no points given, says the most that each cluster takes whatever its points: 109 MB, all of it used. That is one reading back when a shape is first opened, as compaction has.
- **Give the clusters their places** (`EXPLICIT_DESTINATIONS`). It is as fast as letting the driver choose, takes 109 MB in place of 194, and the addresses, 0.5 MB, stay the same for all frames. So does the list of what to fill, 32 bytes a cluster.
- **With 32-bit indices a cluster names points of the whole shape,** and `vertexCount` is how many different ones it names. The points' stride is free, 24 bytes included. The index list isn't read again once the templates are made.
- **What `cpp/gpu` lacked** (the branch adds clusters: `gpu.h`, "Clusters")**:**
  - the extension, its feature and its sizes among the facts of a device;
  - a command of a Build pass for its operations (template, instantiate, build, bottom level, sizes), whose arguments lie in memory. They are read at the build stage as `INDIRECT_COMMAND_READ`, which the layer's barriers don't allow there (`accessesOf`);
  - a bottom level that is only an address: `StructurePlace` leads to a `VkAccelerationStructureKHR`, and this kind has none. The instance's record takes the address itself;
  - the rule that a pass that asks rays also reads the clusters' slot, since the bottom level refers to them;
  - addresses of slots in the arguments, written by a kernel or while recording.
- A shape at eight steps of the shutter needs eight structures, 1.4 ms each. Its templates are the same for all.
- **Partitioned structures** (`VK_NV_partitioned_acceleration_structure`, which the driver has) serve top levels of very many things. The top level here takes 0.05 ms, so they weren't tried.

## What isn't known

- Everything here is a grid. A mesh from a file must be cut into clusters first; study 7's plain cutter gets 69 to 87 triangles into a cluster of 128. Its clusters will share fewer points, so expect a little more time.
- Another card than the L4. Apple's GPU has no such structure, and the refit from shared points is the form there.

## The program

`perf/tools/dense_rays` on the branch `c12/n4-rays-study`: `dense.cpp`, `dense.slang`, `build.sh`, and `timed.sh`, which runs it with the clock and the other processes on the card logged. It makes the shapes on the card, checks each form's answers against a tree made anew with no tolerance, asks for each twice, and draws the rasters. The driver compiles busy kernels a second time, so it drew for 14 s before the first times that count, and for 11 s before those of the main table, whose first and bold rows a later run after 14 s repeats within 4%. The first timed run shared the card with a daemon for a while, which showed as 1.25 ms too much in single rows; what it touched was timed again, with no other process on the card.
