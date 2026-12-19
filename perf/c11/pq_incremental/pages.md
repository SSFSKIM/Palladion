# Can the real writer omit zeros and the reader consume pages directly?

**Yes as a private pair, no as a producer-only change.** Test a 4×4 cell
mask on dense addresses first, alongside packed cells with exactly that
mask. Both avoid the same Y5 payload traffic. Packing additionally cuts
the *cold allocation* on math 0; it does not skip another blend. Kill
both for flat 0. These are address proofs and logical counts from
[archived CPU records](blank.tsv), **not** runs of modified shaders.

## Two boundaries, not one executable

At **60a36a37b** the actual connected pair is Tier0 → frame:

* `cpp/render/tier0/src/gpu_resolve.cpp:200–326` checks, packs every
  step in one slot, sets out_base = step × W × H, then dispatches the
  simple and complex lists. At width 64, one 256-thread group per
  64×4 tile. Both lists together cover **even empty tiles**. In
  `shaders/tier0/tier0_resolve_common.slang:292–335,227–235` count
  zero still reaches store with zero colour, unit transmittances and
  zero entity. No prior clear needed, but no saving on empty stores.
* `cpp/render/frame/src/frame.cpp:518–586,605,801` binds the entire
  dense byte range and also exposes Y5 to capture and the caller.
  Both `shaders/frame/composite_{2d,3d}.slang` use 8×8. Change
  `composite_common.slang:111–115,143–155` at **both** reads.
  A varying n-step input has n current and n−1 prior full lookups,
  even when equal; a single broadcast has one production and n
  lookups. For eight varying steps, eight writes plus **15** reads,
  not eight. Preserve raw uint4 comparison and unpack after lookup.
* At that same pin the graph has the kind (`cpp/graph/src/today.cpp`)
  and the regions consumer, not `cpp/render/overlay2d`. Separately
  at **c16551c37**, that producer's `src/frame_data.cpp:25–65,107–154`
  finishes validated lists before packing. `src/node.cpp:148–245,284–291`
  assumes one contiguous dense product, separate ID texture, and
  chunks by list groups. Not a demonstration of that pair linked.

## One address per reader group for the directory

Limit the experiment to supported, validated 64×4 strips. From each
header's first index and count, OR the inclusive x0/4 through x1/4
bits for every emitted command (stop at saturation). This is
[Support](blank.h), **not** the header's complexity field: a full
simple Fill has zero complexity but every bit of support. A cell
without a covering command leaves exactly +0 in all eight halves,
even in the complex path. Some present cells will still be transparent.

Pack the top and bottom 16-bit masks of a **64×8** region into one
u32. For pixel x,y, directory index = floor(y/8) × ceil(W/64) +
floor(x/64); bit number = 16 × (floor(y/4) mod 2) + floor(x/4) mod 16.
An aligned 8×8 reader group needs just one mask address for all four
quadrants. All three choices branch **before** any payload read:

* **G64**, cheap negative control: skip writes when count is zero;
  reader needs just two presence bits per 64×8. Pack 16 such pairs
  per word, reset at each eight-row band. No bounds scan. Retain
  ordinary dense addresses. One word address per reader group.
* **G4**, same dense allocation: read the mask, use ordinary pixel
  offset only on a hit. Holes contain **arbitrary old bytes**.
* **P4**, paired mask plus u32 exclusive base in cells (one prefix
  addition per region, 4,050 at 1080p). For bit b present, cell =
  base + popcount(mask & ((1u << b) − 1)); record = out_base +
  16 × cell + 4 × (y mod 4) + x mod 4. Use unsigned shifts including
  b=31. Prefix order is region then bit, not list order or the
  [original](blank.md) flat rank order. Present cells map bijectively
  to consecutive 256-byte pages; all lanes in a cell agree on rank.
  With a miss return literal uint4 zero, never an address of −1.

No producer list filtering assumed. Keep the 8,100 groups, list
lookups and 129,600 B of existing tile headers. At width 64 count=0
is group-uniform; it needs no directory read. Keep **all lanes**
through the command/paint staging barriers in every nonempty group.
Gate only the final Y5 store. Math 0 still tests 301,568 command-lanes,
not the CPU subset's 90,976. Do not move an ID write under that gate.

## Costs at 1920×1080

Each payload column below is **one** producer write or one full reader
pass, in bytes, not both; ordinary dense = 33,177,600. A = nonempty
wide headers, E = reader groups with any active quadrant. B = bounds
words inspected after 8,100 header counts (plus first indices for
nonempty headers); avoidable for G64. Eager directory uploads per
produced step G64/G4/P4: 1,080 / 16,200 / 32,400 B, including holes.
Derive A,E from the wide/eight stored-record columns divided by 256,64;
G64 = 4096A, G4/P4 = 256 × active cells in the source row.

| Archived input | A | E | B | G64 | G4 or P4 |
|---|---:|---:|---:|---:|---:|
| math 0 / labels | 643 | 921 | 1,156 | 2,633,728 | 633,344 |
| math 1 / paint | 648 | 918 | 1,170 | 2,654,208 | 642,560 |
| math 60 | 645 | 997 | 1,329 | 2,641,920 | 696,832 |
| math 119 | 752 | 1,114 | 1,625 | 3,080,192 | 786,176 |
| islands | 480 | 480 | 480 | 1,966,080 | 122,880 |
| insert / move | 481 | 481 | 481 | 1,970,176 | 123,136 |
| tiny | 1 | 1 | 1 | 4,096 | 256 |
| flat 0 | 8,100 | 32,400 | 8,100 | 33,177,600 | 33,177,600 |

* Directory **reads**, not uploads: per group counting distinct words
  within each group only, G64 adds none for the producer, G4 adds
  4A bytes and P4 8A. Per full reader pass G64/G4 add 129,600 B
  (32,400 × 4), P4 adds 4E more if base fetched only on hit, or
  129,600 more if always fetched. Math 0 P4 thus adds 5,144 B at
  write and 133,284 B at read with lazy reader base. This counts
  neither automatic broadcasts nor actual transactions. Compare the unshared case below.
* For math 0 without sharing, the 643 active writer groups read
  164,608 masks (658,432 B); all reader lanes read 8,294,400 B of
  masks. Lazy P4 adds 39,584 base reads (158,336 B) and as many
  populations **on each side**. G64 also has a scalar reader cost
  of 8,294,400 B. Explicit sharing can cost synchronizations;
  4×4 rows also change store coalescing. None of these counts is
  bandwidth. With lazy scalar loads P4 loses its reader byte advantage
  over dense at 60% active pixels (4 + 20f ≥ 16), G4 at 75%.
* Private binding: append the directory to the existing words stream,
  bind it read-only to the composite too (additional declared binding
  and lifetime; check pipeline limits). Carry absolute directory word
  offset in a producer pad and current/prior offsets in unused frame
  uniform fields. Put **record** bases in out_base and the private
  reader's current/prior fields. Read bases from this recording, not
  `step × W × H`, cut-local list indices, cached addresses or prior
  slot contents. Recompute independent checked 64-bit prefix sums
  for words and records before narrowing. Refresh bindings on growth,
  preserve all inputs until last use. No edits in flight. Inserting
  the first island shifts 480 clean cell pages (122,880 B) in a retained
  sorted payload; a fresh whole production already rewrites them.
* Cold one-step slot example: [stock math 0](spans_captures.tsv)
  84,524 u32 including paints. Words = 4 × (5 × 8100 + 2 × 1178 +
  40672) = 334,112 B; paints 3,984 B; uniforms 256 B. With directory
  **inside words**, `ensure` (gpu_resolve.cpp:187–197) rounds words
  to 524,288, paints to 4,096, overlay to 33,554,432 G64/G4 or
  1,048,576 P4. Total **34,083,072 vs 1,577,216 B**. Flat 0:
  33,302,264 B of strip words, 482,640 B of paints; **67,633,408 B**
  cold in all arms. Assumes caps above rounded sizes. These are
  requested buffer capacities, excluding host vectors, allocation
  internals and frame resources. No shrink after a dense high-water
  mark. A header that tips words into another bucket can double it.
* Opening IDs when requested add 8,294,400 B each to producer writes
  and overlay-ID reads, 8,388,608 B to cold RHI capacity; the final
  ID write is separate. Even an empty opening in a mixed pack must
  initialize every opening ID. Tiny has **12 picks and zero nonzero
  Y5 records**. Keep view fallback for zero IDs. No output-derived
  occupancy. When every step has no command, Tier0 already returns
  null and zero steps. For individual empty steps retain their time
  and use zero without payload. Missing is not empty.

## Tail, cuts and graph failure boundary

For ragged pages clear out-of-frame cell bits and missing lower strips.
Give every allocated partial cell 16 records; its owning list group
must zero padding explicitly, never address another cell. At 65×5
with only (64,4) active, index 1 bit 16, one real record and 15 pads.
G4 clips to raster, no such pads. If commands exist but clipping
would leave **no** Y5 store in the entire pass, keep the dense path:
don't declare an unwritten resource or discard the opening ID duty.
For regions, honor the in-frame
and held tests at `shaders/regions/compose.slang:121–156`; use actual
xy after compact remap, not gid. No new barrier after divergent returns.
A cut at y=5 can revisit the same directory entry for bands [0,5)
and [5,8); charge each visit, not a second copy of those pixels.
For an ordinary nonempty rectangle count group columns from floor(x0/8)
to ceil(x1/8) exclusive, similarly rows, then exclude groups making
no read. Local held lanes still handle opening IDs and read Y5 only at
last. General state already carries prior raw; **one** current lookup
per participating pixel. Do not skip the backdrop or run update on zero.

The graph cannot use private words from another node. Its 128-byte
push is full (`cpp/render/regions/src/composite.cpp:25–41`), it rejects
split slots and registers dense motion.overlay.v1. G4/G64 holes are
not whole writes of that form. P4 would need a distinct paired form,
e.g. an in-band directory at the existing address and a specialized
reader. Charge **another 32,400 B write** at 1080p for copying that
directory from stream into the product, once per region by its top
strip group even if empty, plus source reads and any alignment padding.
Neither dense capture nor arbitrary external Y5 can interpret this.
More seriously, `cpp/graph/include/palladion/graph/exec.h:15–22,664–672`
and `src/instance.cpp:978–1029,1174–1223` ask for optional output
sizes **before** resolving hits. Computing exact page sizes by building
strips there undoes hit pruning. Changing the later sizes callback
alone doesn't resize a product. Don't promote this to a graph change.

**First discriminating test:** private, closed Tier0/frame pair with
no dense exports, poison unwritten storage on reuse and compare raw
reads, picks and final picture against ordinary dense. Include two
varying steps with disjoint support in both orders, a blank opening,
broadcast, a partial tail and flat. Reject wrong bits or stale reads.
Compare G64, G4 and P4 including preparation, both bindings and actual
consumer cost; prefer G4 over P4 absent demonstrated capacity pressure
or a measured win. Dense for external/capture, unsupported widths,
full support or metadata limits; honor existing refusal on invalid
input or infeasible dense fallback. No build, host run or timing here.
