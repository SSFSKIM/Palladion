# A zero-default overlay with exact dense records on demand

**For sparse math, use disjoint row runs for serial access or 4×4
rank for arbitrary access.** On the first captured position they
take 639,468 and 665,744 bytes versus 33,177,600 dense. Even the
simpler nonempty 64×4 test gets to 2,635,760 bytes. Use dense for
the full-screen illustration; every record is needed. The saving
requires a consumer able to read this form. Recreating a full buffer
for an unchanged reader still writes the entire dense result.

## What counts as a blank

[CPU probe](blank.h), [results](blank.tsv). Input is **current,
complete and validated** stock Hybrid64 strips, 64×4, standard
pattern at 1920×1080. Use the ordered commands, not last frame's
image or an alpha threshold. No command covering a pixel implies
the transparent initial colour and all four unit transmittances
survive. The eight half words of Y5 are therefore exactly +0.
A cell with commands may still resolve to all zeros. This is a
one-sided proof; no blend is approximated. A box or block may
include padding pixels, and all its records must be initialized.

The source tag matters. Declared absence or a supported empty
program can use a zero constant. An external producer with no such
proof keeps its dense Y5 input even if the local strip list is
empty. A missing or unsupported source without a valid input must
refuse, not claim a blank. The original emptiness-only control
failed that distinction. Picking is separate. Even when binary16
rounding erases all visible channels, a tiny positive paint can
change the opening ID.

Resolve **only** the payload positions of each layout, using the
original SHA-pinned CPU pixel body. At every pixel use its own
lookup to reconstruct the dense record, literal zero on a miss.
Compare all eight half values against fresh full CPU resolve.
Each case uses the same draw order, pattern, complexity and
overflow rule in all arms. This is not cross-backend validation.
No graph, external form, allocation contract or shader changed.

## One-shot layouts

* **wide:** take every nonempty strip header, no command bounds
  needed. One bit per 64×4.
* All finer layouts take the union of inclusive command spans in
  each strip row, aligned to 4×4 cells. Stop once a header's
  sixteen cells are all covered. **eight** projects the union
  onto 8×8. **four** indexes the actual 4×4 cells. All three
  ranked forms store a u32 mask and u32 exclusive base per 32
  blocks. A present bit needs one lower-bit population; a missing
  bit needs no payload. Payloads are row-major inside each block.
* **box:** the one enclosing cell-aligned rectangle, four u16
  bounds. **hull:** one enclosing horizontal interval per four-row
  strip. **runs:** every disjoint interval, with two u32 row
  indices to delimit the binary search (one shared boundary array).
  Each interval records two u16 endpoints and a u32 base. Runs
  and four cover exactly the same pixels. No payload is retained
  for a certified empty surface.

A full 1080p image costs 33,177,600 B. For a nonempty image the
box costs 8 B of metadata, hull 2,160 B, runs 1,084 + 8 per
interval. Ranked directories cost 2,032 / 8,104 / 32,400 B for
wide / eight / four. No resident alias is assumed.
The representation tag, common dimensions and payload binding
are outside these logical sizes.

## Storage, production and access

[Same PDLs](spans.md), 5197ba019 W-math at scale 1, positions
0, 1, 60, 119. Flat is W-illus frame 0 under the existing
5bbf22547 flattening recipe, not hierarchical compositing. Sizes
include logical metadata in bytes, not allocator capacities.

| Layout | Math 0 | Math 60 | Math 119 | 480 islands |
|---|---:|---:|---:|---:|
| Box | 21,135,368 | 21,135,368 | 21,135,368 | 28,688,648 |
| Row hull | 3,932,784 | 3,849,328 | 5,243,504 | 1,906,800 |
| Disjoint runs | 639,468 | 703,116 | 793,100 | 127,804 |
| 64×4 | 2,635,760 | 2,643,952 | 3,082,224 | 1,968,112 |
| 8×8 | 951,208 | 1,029,032 | 1,148,840 | 499,624 |
| 4×4 | 665,744 | 729,232 | 818,576 | 155,280 |

* Start with a real full strip build. Math 0 has 4,411 segments,
  1,178 commands. Wide needs 8,100 header counts. The common
  finer support scan takes those headers plus 1,156 command bounds
  and 16,200 temporary mask bytes. The harness constructs this
  common map even for the wide comparison, checking that nonempty
  exactly matches header presence. Each layout then walks 8,100
  wide tiles, 32,400 eights or 129,600 cells as appropriate.
* Of 2,073,600 records, 21,945 are nonzero on math 0. Four and
  runs resolve 39,584 pixels and do 90,976 lane-command tests,
  vs 58,944 and 116,896 for eight. Wide produces 164,608 records
  and still tests all 301,568 command-lanes. It saves blank writes,
  not tests in painted strips.
* Full-raster random point queries on math 0: runs read 6,610,064
  directory words including binary search, vs 4,147,200 words and
  39,584 populations for four. This is a scalar logical count before
  caching or hoisting. Row-order iteration can walk the 630 runs once
  with zero gaps instead of searching for every pixel. In an aligned
  8×8 group, sharing one two-word lookup per intersecting block
  would instead need 2, 4, 8 directory words for eight, wide and
  four respectively, including zeros; not a tested GPU dispatch.
  No directory reads for a zero constant.
* One-shot vector growth isn't free. Math 0 runs have 1,058,824 B
  of vector capacity and inline box storage, four 1,080,984 B.
  A packed implementation can size from the counts first, at the
  cost of another pass or offsets. Flat has all 129,600 cells active;
  every sparse directory loses. A box spanning the canvas already
  identifies the dense case. Costs exclude allocator overhead,
  address bindings, oracle copies and strip scratch. No speed claim.

## Invalidating a private 8×8 cache

The previous strips and payloads survive only between completed
uses. Build the current strips and apply the [ordered proof](mixed.md)
to active intersections. Release disappeared tiles, allocate new
ones, and recompute all retained tiles that fail equality. Two
passes over 32,400 slots, plus the proof; don't infer sameness from
a shared position or paint ID. No mutation under a live reader.

Compare old and new compact ranks with a stable host pool: 64,800 B
u16 directory (65535 = absent), one pointer per 16-tile slab and
1,024 payload bytes per allocated tile rounded to slabs. Freed slots
link through their own first half, never returned on a lookup.
Writes cover every lane before a new slot is used. Lookup takes a
slot read, then a slab reference for present tiles. No implicit
device support for a pointer table.

* Math 0 → labels only: all 921 tiles reused, but the proof still
  reads 186,111 input words. Then math 1: 39 removals, 36 additions,
  216 retained recomputations, 666 reused. Of these **659** have
  different dense ranks. Repacking in order would relocate 674,816
  bytes of clean data, in addition to the 258,048 B of new and
  changed payload. Stable storage takes 1,015,536 B vs 948,136 B
  packed, plus 305,732 B of previous proof inputs. It still pays
  169,171 proof input words, 2,513 reference writes, 2,371 reads
  and 35,232 lane tests. Halving premultiplied RGBA of all draws
  then invalidates all 918 current tiles despite identical support.
* The islands control spaces 480 subpixel-edged squares 64 pixels
  apart. Inserting one before them, then moving it past them,
  changes the compact rank of **all 480** each time. The pool
  rewrites one tile each time. Clearing the scene returns only zeros,
  but the pool retains 572,952 B; discard it to reclaim storage.
  A final square at opacity 2⁻³⁰ reuses a free slot. All stored
  halves are zero, yet **12 pixels have a nonzero pick**.

The six one-shot readers and, on the edit chains, the stable reader
agreed at every pixel. The initial source classifier incorrectly
accepted a missing input as blank. Controls also exercise rank at
bit 31, holes, and a nonzero prefix. The source-tag tests cover the
decision boundary only; no external producer is re-encoded.

Rows after case and tag: source = segments, commands, bounds scanned,
active cells, picked pixels, picked with zero Y5, overflow merges.
Layouts = nonzero records, stored records, directory B, total B,
discovery walk, lane tests, scalar directory words, populations,
capacity B. Edit = active, new, retired, recomputed retained, reused,
reused with shifted rank, high-water slots, pool B, lane tests,
proof input words, reference writes and reads, previous proof B.
The last excludes lists (unused by the proof); pool bytes exclude
bookkeeping, pointer-vector spare capacity and previous strips.

Reproduce on the assigned Linux CPU with [these inputs](spans.md):

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/halves.sh" blank
build/blank build/captures/spikes/s1/data/W-math.pdl build/W-illus-flat.pdl | cmp - "$d/blank.tsv"
```
