# Give W-3d its index stream back before adding another geometry buffer

**Test native indexed drawing of the existing pinned stream.** Preserve
draw and triangle order. Do not add a pre-transform buffer first. A
bounded reuse model needs 8.45 M vertex transformations over eight poses
instead of 23.84 M, with the same 13 draws per pose and no extra public
geometry. The slab reaches 4.01 M transforms but inserts **1.11 GB** of
logical writes and reads in one shutter. None of these is a measured
number of native invocations, cache misses, bytes at DRAM or a speedup.

[CPU study](indexed.cpp), [observations](observed.txt) at 5f6681ad6.
From the repository root on the assigned Linux CPU checkout:
`bash docs/doperpowers/ledgers/2026-12-17-indexed/run.sh`. This extracts
the hash-pinned original W-3d mesh constructors and rigid motions. No
engine or platform GPU libraries. W-3d f51, orbit camera, 60 fps,
eight steps, half shutter. All 993,444 triangles per pose including
the two coplanar panes. No labels, cards or overlay. Five opaque draws,
eight translucent. Mesh packing modeled after #490.

## What was verified

For every corner compute the vertex result three ways:

1. Fresh: pull a uint32 index by ordinal and evaluate the six floats it
   addresses, even if the last corner read the same tuple.
2. Indexed model: consume the unchanged index stream, evaluate each
   distinct index in each independent batch of 32 triangles just once.
   The checker uses stamps over the vertex domain to simulate this
   bounded lifetime; at most 96 distinct results in a batch. This is
   not a claim about batch width or scheduling on a particular GPU.
3. Pre-transform every stored vertex once per draw per pose into a
   contiguous array, then gather by the same index for every corner.

Compare clip4, world3 and transformed normal3 **byte for byte** for
every emitted corner in order. The clip varying can reuse clip position.
No sharing across transforms, no reindex, no primitive or draw reordering.
Same scalar float transform routine in all arms, contraction off. Rigid
model matrices; not a check of Slang arithmetic, driver interpolation or
normal transforms under arbitrary scale. At opening, each stream separately
feeds a 320×180 diagnostic picker: lane zero at (3/8,1/8), 1/256 pixel
snap, two-sided top-left tests, reversed float depth, later draw for ties.
All picks and their depths agreed, 33,923 covered pixels, 698 inter-draw
equal-depth encounters. The orbit opening did not exercise the near clip.
This verifies the stream and simple picking, not native final colours.

The hard-seam fixture duplicates a triangle with opposite normals,
adds a degenerate, draws twice coincident then under a translation.
A tie and the shifted-only region must pick different specified draws.
The 18 records across three draws contain just nine distinct positions
when counted per draw but **18** distinct position/normal pairs. With
normals absent, compute face normals in double then emit ordinal corners:
the flat control has nine references, nine vertex transformations in
every indexed model. Indexing cannot be credited with a win there.

## Reuse sensitivity

Per pose, reset at each draw. Independent batches have no inter-batch
reuse; LRU is a fully associative cache of transformed indices. No vertex
shader side effects. Numbers count calls in these algorithms, not
instructions (and not clocks).

| case | transformations |
|---|---:|
| corner pull, or no reuse | 2,980,332 |
| 16 / 32 / 128 consecutive triangles | 1,118,544 / 1,056,480 / 1,009,520 |
| LRU of 8 / 32 / 128 entries | 997,127 / 997,109 / 996,086 |
| one per referenced index | 500,925 |
| one per stored vertex | 500,930 |

### Where reuse comes from

This per-draw breakdown is **derived** from the original grid loops.
Its totals match the three independent counters in observed.txt.
Values are per view, combined over repeated draws only where marked.
Rows are consecutive in the original index stream.

| draw | source | corner pull | batch of 32 triangles | LRU of 32 outputs |
|---|---|---:|---:|---:|
| 1 | ground 32×32 | 6,144 | 2,176 | 2,112 |
| 2–4 | three axis bars combined | 108 | 72 | 72 |
| 5 | moving sphere 96×48 | 27,072 | 9,774 | 9,310 |
| 6 | wave 512×512 | 1,572,864 | 557,056 | 525,312 |
| 7 | torus 384×192 | 442,368 | 156,672 | 147,840 |
| 8 | saddle 256×256 | 393,216 | 139,264 | 131,584 |
| 9 | sphere 256×128 | 195,072 | 69,584 | 65,790 |
| 10 | band 512×48 | 147,456 | 52,224 | 49,248 |
| 11 | disk 256×128 | 195,840 | 69,608 | 65,791 |
| 12–13 | two panes combined | 192 | 50 | 50 |
| **all** | | **2,980,332** | **1,056,480** | **997,109** |

A regular row of width n contributes 6n corners. Each 16-quad batch
references two strips of 17 vertices. LRU32 retains both neighbours
needed at the next quad, but not the start of the row at the next
row transition: 2(n+1) loads per row. Each sphere has two singular
rows, the disk one. There a triangle drops from every quad but vertex
indices at equal positions stay distinct: 3n corners, 65 vertices per
32-triangle batch, 2n+1 LRU loads per row. All those widths admit whole
batches. A bar has six faces with four private vertices each. Each pane
fits in one batch and is a separate draw, even with a shared resource.
Draw 6 alone supplies over half the modeled savings; it is translucent,
so an **opaque-only** pair would miss most of this opportunity.

**Do not weld by position.** Across the 13 draws, within each draw
separately and including unreferenced vertices, exact float tuple bits
leave 499,106 distinct vertices. Position bits alone leave 499,021;
canonicalizing signed zero in position only gives 498,994. In the band
(draw 10), 25,137 full tuples become 25,112 or 25,088 positions. In
each axis bar 24 become eight. Position adjacency for a geometric
silhouette and vertex identity in shading are different contracts.
This study did not infer or validate a weld across moving poses.

## Logical payload over the whole shutter

All paths use 95,370,624 index bytes. In addition:

| path | position + normal loads | transformed writes | transformed reads |
|---|---:|---:|---:|
| pull | 572,223,744 | 0 | 0 |
| indexed, batch 32 | 202,844,160 | 0 | 0 |
| transformed slab then pull | 96,178,560 | 160,297,600 | 953,706,240 |

The slab writes and reads count the actual element stores and lookups
in the checker, 40 B each, not cache-line transfers. Its largest draw
takes 10,526,760 B if draw-local storage can be recycled, 20,037,200 B
for all 13 draws together in one pose. Synchronization and dispatches
are additional. Indexed hardware already has an opportunity to reuse a
post-transform value; indexing the slab too would still pay publication
plus a separate gather. Matrix loads, raster export, constant data, GPU
internal caching, resource upload and all fragment work are excluded.
In particular unchanged resident tuples don't cross the host bus on
every frame. The numbers cannot be added to a static-sharing speedup.

## Minimum production question for C12, not changes in this branch

Read against f3bd21b9a. Verify again on any newer head.

* `cpp/render/view3d/src/mesh.cpp:56-146` already stores [float position
  and normal tuples][uint32 indices] in one resident range; metadata carries
  the index offset and count. Flat normals are computed before narrowing,
  every corner becomes its own tuple, and its index is just its ordinal.
  The current `src/view.cpp:428-443` pins that range then issues a plain
  draw for **index_count vertices**. `shaders/view3d/bind.py:54-59` then
  gathers `indices[vid]` in the vertex shader. The old RHI controller
  (`cpp/render/tier1/src/tier1.cpp:235-237`) used an indexed draw.
* The narrow comparison is a pinned resident **uint32** index range on
  the ordinary render pass, base vertex zero, no restart, same triangle
  list and one instance. Pass the native vertex ID straight to the 6-float
  pull, *not* through the index table a second time. Keep the draw push
  and face order. No vertex layout binding, new host-side reindexing,
  graph-local indirect indices or mesh shading needed. Leave cards alone.
* `cpp/gpu/include/palladion/gpu/gpu.h:967-969` offers draw and drawIndirect,
  neither indexed. Pin already carries the buffer location; recording
  retains the range (`cpp/gpu/src/core.cpp:2807-2841`). Require proof of
  the recording's pin and aligned in-range bytes rather than accepting a
  bare address. In particular use wide arithmetic for offset+4×count, and
  the actual available bytes for the Metal index range. Validate uploading
  and published memory, relocation, refusal, and the draw's trace counters.
* On Vulkan both allocation and ordering matter. The current buffer flags
  (`cpp/gpu/vulkan/device_vk.cpp:1286-1287`) lack INDEX_BUFFER. Also the
  normal upload dependency (`cpp/gpu/src/derive.cpp:334-338`) names all
  current device reads, but `vkStages`, `vkAccess` and `accessesOf`
  (`device_vk.cpp:256-295`) have **no index input/read**. Vertex shader
  and indirect argument reads are not index fetch. Cover this read in
  the upload dependency and its checker, not just the full Oracle case.
  This is a requirement of a *new* access, not a fault in the current
  pulling route. Resident pins, unlike frame-local byte slots, bypass
  the ordinary graph-use path (`pass_graph.h:96-98`).
* Decision test if authorized separately: compare stock pull with native
  indexed on the same previously uploaded resource, then cold publication
  and first use. Check complete output, picks and counts including retries,
  ties and seams, then measure raster and total cost on each backend. The
  vertex work opportunity is independent of resolution, while fragment
  work grows with area. Do not transfer a 320×180 ratio to 4K.
