# When neighbouring visible draws are different meshes

Private CPU [input-stream probe](mixed.cpp), 3193ab358. Run
`bash docs/doperpowers/ledgers/2026-12-17-mixed-runs/run.sh`
in the assigned checkout. Same [instance study](../2026-12-17-instance-runs/README.md)
at width 320: same poses, visibility discovery, global IDs, pass
partition and order. The problem is the alternating field where
stable, same-mesh runs rarely have more than one instance.

## Result: rank pull for flat fragments of a draw list, not all meshes

[Observed CPU checks](observed.txt): every corner agreed, including
the 4 KiB fallback case. The table uses eight poses with four shared
topologies, a cold 1 MiB template budget, and per-record sidedness.
The grouped control can instance only one mesh per command. VS figures
are modeled transforms, not native counts.

| case | grouped calls / VS | page calls / VS | new pages / index bytes | pull calls / VS | rank bytes |
|---|---:|---:|---:|---:|---:|
| 0 stable | 96 / 20,600 | 144 / 20,600 | 4 / 3,924 | 16 / 61,608 | 16,128 |
| 1 grouped | 262 / 49,786 | 315 / 51,018 | 103 / 196,068 | 16 / 150,162 | 38,740 |
| 2 shuffled | 4,988 / 49,786 | 315 / 53,366 | 315 / 600,648 | 16 / 150,162 | 38,740 |
| 3 alternating | 9,669 / 49,632 | 318 / 53,312 | 117 / 211,776 | 16 / 148,776 | 38,560 |
| 4 on-screen | 288 / 44,318 | 284 / 45,794 | 111 / 190,980 | 16 / 132,990 | 34,456 |

For case 3 with **flat** ordinal corners, all three routes require
148,776 modeled transformations. Rank pull handles the two passes
in 16 calls with a 4,944 B peak directory per pose. It avoids the
198,368 B ticket stream but adds a block lookup, bit operations and
an ordinal lookup for every pulled vertex. Compare these two pulls
on device for many tiny flat meshes. Don't pay that per-vertex cost
blindly: the grouped control on case 0 already uses just 96 calls
and one third the transformations for shared topology.

Index pages are only plausible where topology sequences repeat
and index reuse matters. Case 3 needs 50,852 mesh-ID comparisons
and a 19,864 B slot stream in addition to its index uploads. In case
2 not a single page hits: 640,376 B retained for no second use. With
4 KiB there, the first two accepted pages use 3,952 B; 313 refused
pages add 149,238 pulled corners and 39,812 B of small rank directories.
Those pages cost more calls and directory bytes than choosing rank
pull up front. No native speed, allocation or reuse claim.

## What must reach the vertex entry

Compare each emitted **(global draw, mesh-local vertex index)** in
order against a fresh traversal of each visible mesh's original
triangle indices. Global draw determines the current step transform,
side flags, mesh, vertex address, material and pick table entry.
The output stream is not permitted to interleave passes or reorder
an opaque tie. The test checks corner identity rather than rendering
again; no validation of native vertex IDs, hardware order or timing.

All alternatives assume the per-record sidedness option of the first
study. A mixed entry also needs a way to locate the pinned resources:
for example a u32 mesh ordinal in each mesh record (not a card's
depth-plane reference), plus vertex/index addresses in a table of
16 B per distinct mesh. Four meshes here. Pin each touched resource
anew per recording, and account for any address writes, dependencies,
and extra shader loads. Retain the existing per-draw records. Neither
resident lookup nor vertex transform reuse across instances is free.

## The controls

* **Grouped indexed:** the earlier flags route. Each maximal
  compatible run needs an instance command. Affine runs need only a
  pushed base and stride, otherwise a u16 per listed instance.
* **Triangle tickets:** concatenate the pass into a non-indexed pull.
  One u32 per triangle holds u16 global draw and u16 local triangle.
  Vertex ordinal / 3 finds the ticket, ordinal % 3 the corner within it.
  Limit 65,536 triangles per source mesh. No second draw table.
* **Start ranks:** same concatenated pull, one u16 per listed draw
  and three u32s per 32 triangles. Mark each draw's first triangle;
  retain the number of starts strictly before the block, and how far
  into its previous draw the block starts. Inclusive popcount plus
  the prior count minus one gives the owner. Subtract the highest
  set bit at or before this triangle for its local offset; if none,
  add the carry instead. Handles long meshes without one ticket per
  triangle. Check empty-start words, starts on bits 0/31, all bits set
  and one mesh longer than the ticket field. Split before vertex-count
  overflow, never within a triangle. Both pull arms use one command
  per nonempty pass here. They give up native post-transform reuse.
* **Indexed pages:** split each pass every 32 listed draws. The exact
  **ordered** sequence of immutable mesh identities is the template
  key. Each u32 index contains a local slot in its high 16 bits and
  that mesh's original vertex index in its low 16. Decode through a
  fresh u16 global-draw list, never through an old entity ID. Local
  slot makes the vertex IDs distinct across transforms. The largest
  possible packed value here is 0x1fffff, below even the 24-bit device
  floor at `d0e03ca34:cpp/gpu/include/palladion/gpu/device_class.h`.
  Require mesh-local indices below 65,536, check the actual index
  capability and pin the template itself. This is a private cost
  model for acquiring a resident page, **not** dynamic indexed slots.

The dictionary starts empty for each eight-pose case. No eviction.
Budget actual index payload plus four bytes per mesh ID in the key,
not host map nodes or allocator overhead. Cost exact key comparisons,
new templates, and a slot list per successful page. On capacity
refusal, send that entire page via rank pull before publication;
charge its own rank bytes and all pulled corners. Issued commands
still equal the number of pages. Logical bytes exclude word padding.
Discovery, commands, index fetches, table reads and transforms are
different work, not additive units.

VS counts simulate an independent cache for each 32 triangles as in
[the indexed comparison](../2026-12-17-indexed/README.md); reset
for each indexed instance or page. `flat=0` uses the small shared
topologies; `flat=1` instead uses ordinal corners as for missing
normals. In that case native indexing cannot save vertex invocations.
No use of triangle ordinals as draw IDs and no reliance on a reset
of primitive ID between instances.
