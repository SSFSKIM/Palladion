# Repeating overlay poses: one dense anchor plus exact record changes

**Measure against the current number of distinct dense products
for a repeated list, not eight and not one.** A dense anchor plus
sparse changes can cut producer work on local motion and returning
poses. It never takes less storage than one recyclable dense plane.
If the consumer requires simultaneous dense products,
expansion can leave **more** live bytes than dense alone. Retain
ordinary broadcast for a hold. Do not promote a cache format to a
new external requirement on this evidence.

## Comparison boundary

Private CPU replay, 1920×1080, standard Hybrid64, eight positions.
Same PDL v1 files as [the span study](spans.md), not newly sampled
exposures. The sequences below are either existing consecutive frames
or explicitly constructed holds, edits and return visits. The question
is how much overlay preparation and Y5 storage could be avoided **if**
an exposure has such repetition. Every step still has its own backdrop
and must still contribute; no 3D occupancy assumption, frame hold,
tone-map change, timing, GPU allocation or production change.

[Implementation](anchor.h), [counts](anchor.tsv). One Y5 record is
the complete premultiplied encoded colour, mean alpha and four point
alphas, eight binary16 fields, 16 bytes. D = 33,177,600 bytes for
one dense result. No tolerances. IDs are a different product: changes
to them neither force a new Y5 nor authorize reusing a pick. Costing
Y5 only; a requested opening ID plane still needs the current producer
and potentially 8,294,400 bytes, even on a colour hit.

The reference boundary is 395378acd cpp/render/regions/src/composite.cpp
and shaders/regions/compose.slang, **not** the older frame kernel.
The current overlay is a dense input (or absent); the previous raw
record is in general run state, not a second read of the prior Y5 slot.
A single screen overlay can be broadcast. Each of eight passes still
has access to its current input. Never charge eight retained dense products
as the only alternative:

* All-fresh: eight full resolves, 265,420,800 bytes of output writes.
* Retain each distinct dense value: one build and D bytes per distinct
  input on cold admission, with the same input hit test as the patch.
  Charge the same dropped value or changed input again on a miss.
* Recycling: **one** D slot can suffice for distinct eligible
  products with eight full writes. At cb00d6d9f, graph/src/instance.cpp
  (recycle_groups) checks one read per product, a whole first Write,
  local private storage, compatible reader, no conflicting fusion,
  judgement or carry. A single repeated hash has multiple reads; this
  declines the **entire** group. The independent shutter_trace.h
  control 0,1,2,3,4,5,6,3 checks seven screen slots, with 3D recycling
  unaffected. Thus a graph receiving our repeat schedule as four
  distinct products and eight list elements stores **4D**, not D.
  We didn't instantiate a graph for the PDLs. This qualification
  concerns repeated list elements, not a one-element broadcast.
* **Hypothetical rematerialization:** overwrite one dense slot once
  per consecutive run, regenerate on nonconsecutive returns. This
  would be seven writes to one slot in repeat. It isn't what the
  current recycler does. Neither the private adapter's partial writes
  nor a published anchor qualify for that whole-Write rule.

## Owned producer

A cache is scoped to one immutable file/path pool, one fixed resolver
and one anchor generation. Compare the ordered input draw array by
path object identity **within that live immutable pool**, fill rule,
exact affine bits and all premultiplied colour bits. Dimensions and
renderer are fixed. Compare even inactive slots. No frame indices,
entity labels, addresses across lifetimes, or output inspection in
the lookup. Snapshot the list on admission. There is no portable
content key here. An anchor loss invalidates its dependent deltas;
a new epoch must start cold, never apply old deltas to a new base.

On a nonanchor miss build the full current CPU strips. Apply the
[ordered proof](mixed.md) **independently against the anchor**. On
marked 8×8 blocks execute the exact pixel body from the pinned
resolve.cpp. Pack each candidate, XOR it with the corresponding
anchor record, and store only nonzero results. A changed block may
contain many unchanged pixels. The directory is a u64 lane mask and
a u32 starting offset per block, 388,800 bytes per nonempty patch.
An empty patch allocates none. Each marked lane uses its prefix
population as rank. No stacking of patches, and no dependence on
execution order. A true miss is rebuilt; it is not an empty patch.

The probe checks every current record against independent dense
build and resolve, including returns, transparent records and
point alphas. It separately exercises rank bits 0, 32 and 63, an
empty block and inversion. A reader returning the anchor everywhere
failed the rank control. Dense oracle copies and simultaneous
validation of the alternatives are not a proposed memory layout.

## Three consumption costs

The following compare alternatives; **do not add them together**.
Each still serves 16 bytes per requested pixel. Eight D assumes
full-raster consumption every step. A broadcast with local dispatch
can skip the overlay load for held tiles until the last step
(compose.slang:154). Costs in addition to the requested loads:

1. **Direct lookup** requires a different private reader. For each
   nonempty patch, consult the directory, test the bit and XOR the
   ranked record into the dense anchor value on a hit. Count one
   population and one 16-byte payload read per changed lane. Charge
   12 bytes per 8×8 under cooperative loading; the CPU verifier calls
   get per pixel, so without sharing charge up to 64 such reads
   per block instead. No claim about physical transactions.
2. **Expansion** uses that lookup to write a dense product for an
   unchanged reader. Even if the anchor can alias step zero, retain
   another D for each nonempty distinct patch if they must coexist.
   For the repeat case that is 34,611,456 + 3D = **134,144,256**
   bytes vs 4D = 132,710,400 retaining dense alone. Each expansion
   also reads D of anchor, the directory and changed records, and
   writes D. If serialized into one extra scratch plane, peak data
   instead is 34,611,456 + D, but nonconsecutive returns may require
   more expansions. The verifier materializes each owned position;
   the distinct expansion count is the optimistic shared schedule.
3. **Reversible serial adapter** uses the same layout and one
   *privately owned* dense buffer. After the previous read completes,
   XOR the outgoing patch again to undo, then apply the incoming one.
   An adjacent repeat needs neither operation. Restore the canonical
   anchor at the end, verified byte for byte. Per toggle charge
   388,800 directory bytes and 48 bytes per changed record (delta,
   old value, new value). No rank lookup needed in a sequential
   mask walk. This demands strict write/read ordering, no live reader
   of the previous contents and a way to bind the same changing
   private storage. It is not an in-place edit of a published
   product. A failed or interrupted update would require discarding
   or reconstructing that generation before any reuse.

## Results

Counts for cold windows. Logical Y5 data in decimal MB, excluding
the snapshots and strips below; these are not simultaneous memory
charges for all the arms. Direct extra reads assume shared directory
loads. Rolling traffic includes the final undo.

| Case | Distinct / consecutive runs | Retain dense | Anchor + deltas | Direct extra | Rolling extra |
|---|---:|---:|---:|---:|---:|
| Math 0–7 | 8 / 8 | 265.421 | 36.641 | 3.464 | 9.895 |
| Math return visits | 4 / 7 | 132.710 | 34.611 | 2.852 | 6.476 |
| Flat illustration 0–7 | 8 / 8 | 265.421 | 84.256 | 51.078 | 295.584 |
| Same math, labels change | 1 / 1 | 33.178 | 33.178 | 0 | 0 |
| Moving offscreen | 8 / 8 | 265.421 | 33.178 | 0 | 0 |
| Alternating full fills | 2 / 8 | 66.355 | 66.744 | 134.266 | 799.373 |

**Math return visits.** Constructed schedule of original file
positions 0,1,2,2,3,2,0,1. Four distinct builds either way, 17,693
segments. Instead of four dense resolves, resolve one and test
97,200 candidate block positions, execute 938 blocks (60,032 pixels)
and retain 16,716 changed records. Command lane tests fall from
1,239,040 for distinct dense to 424,992, vs 2,484,736 for rebuilding
all eight. Pay 15 key probes, 19,358 draw comparisons, 2,029,236
proof input bytes, 58,492 temporary reference bytes, 960,512 bytes
of anchor reads for comparisons and 1,433,856 bytes of final delta
storage. Also charge directory initialization, writes to changed
entries and vector growth; final sizes are not peak write traffic.
Without block sharing direct extra logical reads rise to 149,817,904
bytes, including the repeated directory. The rolling route applies
or undoes 53,916 records over ten toggles, writing 862,656 bytes of
mutable data in addition to creating the bank.

**Hold, no occupancy, broad changes.** All eight uses of math 0 with
changed labels share one colour build, no advantage over broadcast.
Eight offscreen rectangle placements have different keys but no
emitted commands. After the initial transparent plane there are
seven strip builds and proofs, zero changed records. Keys alone miss
this, but a dense producer can also detect empty lists and share
one clear. A genuinely absent overlay already costs **zero** Y5,
not a free D saving. No case assumes empty 3D coverage allows
ignoring the screen overlay. The flashing full-frame black/red
rectangle changes every record: even one delta exceeds D by the
directory size. Use dense. A pose stops saving logical data at
2,049,300 changed pixels for this directory.

**Illustration.** Full motion still costs 4,312,631 segments. Execute
8,637,376 nonanchor pixels to find 3,022,305 differences. Command
lane tests remain 412,524,864 vs 451,698,688 fresh. The proof reads
85,942,072 bytes plus 18,782,348 reference bytes; comparing against
the anchor reads another 138,198,016 bytes. Even before production
the rolling updates alone cost more logical traffic than eight dense
writes. Don't infer a win from the compressed cache size.

## Misses, edits, adapters and lifetime

* **refill**, immediately after repeat: discard the complete patch
  for pose 2, keep its input description. Exactly one miss, including
  across all three visits. Rebuild 4,372 segments, test 328 marked
  blocks, emit 5,461 changes (476,176 bytes including directory),
  versus a new D for a dense miss. No cached value is substituted.
* **edit**, same hot bank: halve all four premultiplied channels
  of every draw at the one visit to pose 3. One miss, 4,509
  segments, 982 marked blocks, 24,264 changes, 777,024 bytes.
  Retain the old pose too: five entries take 35,388,480 logical
  bytes vs five D for equally retained dense. The current window
  still needs only four distinct values. This test is not a cache
  replacement policy.
* **external**, separate cold window: pose 3 comes from an external
  dense producer. It remains dense, verified against stock, used
  directly at its step and never overwritten or counted as a patch.
  Three owned poses take 34,119,072 bytes; the extra external D
  raises simultaneous payload to 67,296,672. Owned build counters
  exclude the external producer, dense controls include it. If all
  producers are external, all original dense writes remain. Packing
  differences afterwards would require retaining or reading the
  anchor, reading the incoming dense data and writing deltas;
  it can't save that producer work. No implicit change to the ABI.
* **Lifetime.** The anchor and all deltas stay live through their
  last reads and, in the rolling arm, undo. No in-flight overlap is
  assumed. A second independent job retaining its own version pays
  again. Even the smallest bank cannot beat D for eligible recycling.
  Streaming one delta would bound the repeat payload at D + 492,384
  bytes, but would lose nonconsecutive hits and need the anchor
  restored before each new comparison. Don't combine that bound
  with the retain-all work counts.
* In addition, repeat holds 523,488 bytes of draw snapshots and
  338,096 bytes of anchor strip vectors; flat holds 4,504,640 and
  33,784,904 bytes. Flat's compact Y5 storage reaches 107,202,368
  bytes by vector capacity vs 84,256,080 logical. Account separately
  for input path ownership, builder and proof scratch, current
  strips, temporary CPU overlays, vector growth, metadata, alignment
  and scheduling. The dense and sparse controls share input binding
  and renderer settings. This is neither an RSS nor an admission test.

## Table and reproduction

Per case, after the case and row tag:

* dense: distinct requests, consecutive runs, external count, segment
  counts all/distinct, command lane tests all/distinct/consecutive.
* build: key probes, draw comparisons, owned misses, segments,
  built strip words including paints, dense anchor pixels produced,
  blocks tested and executed, lane tests including anchor, records
  changed, directory entries produced, ordered proof input words,
  temporary references posted and consumed.
* cache: retained entries, logical Y5 bytes, Y5 capacity bytes,
  largest patch bytes, logical draw snapshots and logical anchor
  strip bytes (including lists and paints; excluding pattern metadata).
* access: directory block visits in the direct arm, changed lanes,
  distinct nonempty expansions; serial toggles, directory entries
  read, records updated. Restore included.

On the assigned Linux CPU with [the same files](spans.md):

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/halves.sh" anchor
build/anchor build/captures/spikes/s1/data/W-math.pdl build/W-illus-flat.pdl | cmp - "$d/anchor.tsv"
```
